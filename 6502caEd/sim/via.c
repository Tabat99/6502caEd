#include "via.h"
#include <string.h>

/* Logical full-cycle model. See W65C22 datasheet (2024), sections 2.1–2.15.
 * A tick is the next completed PHI2 cycle after a register transaction.
 * The CPU engine currently batches peripheral ticks after an instruction,
 * so this is not a transistor- or bus-phase-exact implementation. */
static void update_irq(via_t *v) {
    bool asserted = (v->IFR & v->IER & 0x7F) != 0;
    if (asserted) v->IFR |= VIA_IRQ_ANY;
    else          v->IFR &= (uint8_t)~VIA_IRQ_ANY;
    if (asserted != v->_irq_state) {
        v->_irq_state = asserted;
        if (v->irq_fn) v->irq_fn(asserted, v->irq_ud);
    }
}
static void set_ifr(via_t *v, uint8_t bits) {
    v->IFR |= bits;
    update_irq(v);
}
static void clear_ifr(via_t *v, uint8_t bits) {
    v->IFR &= (uint8_t)~bits;
    update_irq(v);
}
static unsigned ca2_mode(const via_t *v) { return (v->PCR >> 1) & 7u; }
static unsigned cb2_mode(const via_t *v) { return (v->PCR >> 5) & 7u; }
static unsigned sr_mode(const via_t *v) { return (v->ACR >> 2) & 7u; }
static bool sr_external(unsigned mode) { return mode == 3 || mode == 7; }
static bool sr_t2(unsigned mode) { return mode == 1 || mode == 4 || mode == 5; }
bool via_ca2_output(const via_t *v) { return ca2_mode(v) >= 4; }
bool via_cb1_output(const via_t *v) {
    unsigned mode = sr_mode(v);
    return mode != 0 && !sr_external(mode);
}
bool via_cb2_output(const via_t *v) {
    unsigned mode = sr_mode(v);
    return mode ? mode >= 4 : cb2_mode(v) >= 4;
}
uint8_t via_get_pa_out(const via_t *v) { return v->ORA & v->DDRA; }
uint8_t via_get_pb_out(const via_t *v) {
    uint8_t bits = v->ORB;
    if (v->ACR & 0x80)
        bits = (uint8_t)((bits & 0x7F) | (v->T1_pb7 ? 0x80 : 0));
    /* Common model: configure DDRB7 as output as well as ACR7. */
    return bits & v->DDRB;
}
static uint8_t pa_pins(const via_t *v) {
    return via_get_pa_out(v) | (v->PA_in & (uint8_t)~v->DDRA);
}
static uint8_t pb_pins(const via_t *v) {
    return via_get_pb_out(v) | (v->PB_in & (uint8_t)~v->DDRB);
}
static bool active_edge(bool before, bool after, bool rising) {
    return before != after && after == rising;
}
static void timer2_step(via_t *v, bool pulse) {
    if (!v->T2_running) return;
    --v->T2C;
    /* WDC Figure 2-5: external pulses assert at the transition to zero;
     * timed mode is sampled at the zero-to-FFFF underflow (Figure 2-3). */
    if (v->T2_armed && v->T2C == (pulse ? 0u : 0xFFFFu)) {
        v->T2_armed = false;
        set_ifr(v, VIA_IRQ_T2);
    }
}
static void pb6_change(via_t *v, uint8_t before) {
    if ((v->ACR & 0x20) && (before & 0x40) && !(pb_pins(v) & 0x40))
        timer2_step(v, true);
}
static void ca2_config(via_t *v) {
    unsigned m = ca2_mode(v);
    v->CA2_pulse = false;
    v->CA2 = m < 4 ? v->CA2_in : m != 6;
}
static void cb_config(via_t *v) {
    unsigned m = sr_mode(v), pcr = cb2_mode(v);
    v->CB2_pulse = false;
    v->CB1 = via_cb1_output(v) ? true : v->CB1_in;
    v->CB2 = m ? (m >= 4 ? (v->SR & 0x80) != 0 : v->CB2_in)
               : (pcr < 4 ? v->CB2_in : pcr != 6);
}
void via_init(via_t *v, via_irq_fn irq_fn, void *ud) {
    memset(v, 0, sizeof(*v));
    v->irq_fn = irq_fn;
    v->irq_ud = ud;
    v->T1_pb7 = true;
}
void via_set_pb7_callback(via_t *v, via_pb7_fn fn, void *ud) {
    v->pb7_fn = fn;
    v->pb7_ud = ud;
}
void via_reset(via_t *v) {
    /* WDC reset leaves timer registers and SR unspecified/unchanged and
     * releases driven pins. Preserve external pin levels and callbacks. */
    via_t old = *v;
    via_init(v, old.irq_fn, old.irq_ud);
    v->pb7_fn = old.pb7_fn; v->pb7_ud = old.pb7_ud;
    v->T1C = old.T1C; v->T1L = old.T1L;
    v->T2C = old.T2C; v->T2L_lo = old.T2L_lo; v->SR = old.SR;
    v->PA_in = old.PA_in; v->PB_in = old.PB_in;
    v->CA1 = old.CA1; v->CA2 = v->CA2_in = old.CA2_in;
    v->CB1 = v->CB1_in = old.CB1_in;
    v->CB2 = v->CB2_in = old.CB2_in;
    if (old._irq_state && v->irq_fn) v->irq_fn(false, v->irq_ud);
}
static void timer1_tick(via_t *v) {
    if (!v->T1_running) return;
    if (v->T1_reload) {
        v->T1C = v->T1L;
        v->T1_reload = false;
        return;
    }
    if (--v->T1C != 0xFFFF) return;
    bool free_run = (v->ACR & 0x40) != 0;
    if (!v->T1_armed && !free_run) return;
    v->T1_armed = false;
    v->T1_reload = free_run; /* the extra reload cycle gives N+2 periods */
    bool old = v->T1_pb7;
    v->T1_pb7 = free_run ? !old : true;
    set_ifr(v, VIA_IRQ_T1);
    if (old != v->T1_pb7 && (v->ACR & v->DDRB & 0x80) && v->pb7_fn)
        v->pb7_fn(v->pb7_ud);
}
/* Internal clocks idle high; shift out on falling, sample input on rising.
 * Count full pulses, not individual transitions. T2-derived half-period
 * uses the low latch plus two cycles. The divider is independent in this
 * logical model (shared T2 counter/reload interactions are not modelled). */
static void sr_start(via_t *v) {
    unsigned mode = sr_mode(v);
    clear_ifr(v, VIA_IRQ_SR);
    v->SR_active = mode != 0;
    v->SR_bits_left = mode ? 8 : 0;
    v->SR_clk_count = 0;
    if (via_cb1_output(v)) v->CB1 = true;
    if (mode >= 4) v->CB2 = (v->SR & 0x80) != 0;
}
static void sr_edge(via_t *v, bool rising) {
    unsigned mode = sr_mode(v);
    if (!v->SR_active) return;
    if (!rising) {
        if (mode >= 4) {
            v->CB2 = (v->SR & 0x80) != 0;
        }
        return;
    }
    if (mode < 4)
        v->SR = (uint8_t)((v->SR << 1) | v->CB2_in);
    else
        v->SR = (uint8_t)((v->SR << 1) | v->CB2);
    if (--v->SR_bits_left != 0) return;
    if (mode != 4) set_ifr(v, VIA_IRQ_SR);
    if (mode == 4 || mode == 7)
        v->SR_bits_left = 8;
    else
        v->SR_active = false;
}
static void sr_tick(via_t *v) {
    unsigned mode = sr_mode(v);
    if (!v->SR_active || sr_external(mode)) return;
    unsigned interval = sr_t2(mode) ? (unsigned)v->T2L_lo + 2 : 1;
    if (++v->SR_clk_count < interval) return;
    v->SR_clk_count = 0;
    v->CB1 = !v->CB1;
    sr_edge(v, v->CB1);
}
void via_tick(via_t *v) {
    timer1_tick(v);
    if (!(v->ACR & 0x20)) timer2_step(v, false);
    sr_tick(v);
    if (v->CA2_pulse) { v->CA2 = true; v->CA2_pulse = false; }
    if (v->CB2_pulse) { v->CB2 = true; v->CB2_pulse = false; }
}
static void port_a_access(via_t *v) {
    unsigned m = ca2_mode(v);
    if (m == 4 || m == 5) {
        v->CA2 = false;
        v->CA2_pulse = m == 5;
    }
    clear_ifr(v, VIA_IRQ_CA1 | ((m == 1 || m == 3) ? 0 : VIA_IRQ_CA2));
}
static void port_b_access(via_t *v, bool write) {
    unsigned m = cb2_mode(v);
    if (!sr_mode(v) && write && (m == 4 || m == 5)) {
        v->CB2 = false;
        v->CB2_pulse = m == 5;
    }
    clear_ifr(v, VIA_IRQ_CB1 | ((m == 1 || m == 3) ? 0 : VIA_IRQ_CB2));
}
static uint8_t port_a_read(const via_t *v) {
    if ((v->ACR & 1) && (v->IFR & VIA_IRQ_CA1)) return v->IRA;
    return pa_pins(v);
}
static uint8_t port_b_read(const via_t *v) {
    uint8_t input = ((v->ACR & 2) && (v->IFR & VIA_IRQ_CB1)) ? v->IRB : v->PB_in;
    return via_get_pb_out(v) | (input & (uint8_t)~v->DDRB);
}
/* Peek is intentionally a pure read, not a copy of a side-effecting read. */
uint8_t via_peek(const via_t *v, uint8_t reg) {
    switch (reg & 15) {
    case VIA_ORB: return port_b_read(v);
    case VIA_ORA: case VIA_ORANHA: return port_a_read(v);
    case VIA_DDRB: return v->DDRB;
    case VIA_DDRA: return v->DDRA;
    case VIA_T1CL: return (uint8_t)v->T1C;
    case VIA_T1CH: return (uint8_t)(v->T1C >> 8);
    case VIA_T1LL: return (uint8_t)v->T1L;
    case VIA_T1LH: return (uint8_t)(v->T1L >> 8);
    case VIA_T2CL: return (uint8_t)v->T2C;
    case VIA_T2CH: return (uint8_t)(v->T2C >> 8);
    case VIA_SR: return v->SR;
    case VIA_ACR: return v->ACR;
    case VIA_PCR: return v->PCR;
    case VIA_IFR: return v->IFR;
    case VIA_IER: return v->IER | 0x80;
    }
    return 0xFF;
}
uint8_t via_read(via_t *v, uint8_t reg) {
    uint8_t result = via_peek(v, reg);
    switch (reg & 15) {
    case VIA_ORB: port_b_access(v, false); break;
    case VIA_ORA: port_a_access(v); break;
    case VIA_T1CL: clear_ifr(v, VIA_IRQ_T1); break;
    case VIA_T2CL: clear_ifr(v, VIA_IRQ_T2); break;
    case VIA_SR: sr_start(v); break;
    }
    return result;
}
void via_write(via_t *v, uint8_t reg, uint8_t val) {
    switch (reg & 15) {
    case VIA_ORB: {
        uint8_t before = pb_pins(v);
        v->ORB = val;
        port_b_access(v, true);
        pb6_change(v, before);
        break;
    }
    case VIA_ORA: v->ORA = val; port_a_access(v); break;
    case VIA_ORANHA: v->ORA = val; break;
    case VIA_DDRB: {
        uint8_t before = pb_pins(v);
        v->DDRB = val;
        pb6_change(v, before);
        break;
    }
    case VIA_DDRA: v->DDRA = val; break;
    case VIA_T1CL: case VIA_T1LL:
        v->T1L = (uint16_t)((v->T1L & 0xFF00) | val); break;
    case VIA_T1CH:
        v->T1L = (uint16_t)((v->T1L & 0x00FF) | ((uint16_t)val << 8));
        v->T1C = v->T1L;
        v->T1_running = v->T1_armed = true;
        v->T1_reload = false;
        v->T1_pb7 = false;
        clear_ifr(v, VIA_IRQ_T1);
        break;
    case VIA_T1LH:
        v->T1L = (uint16_t)((v->T1L & 0x00FF) | ((uint16_t)val << 8));
        clear_ifr(v, VIA_IRQ_T1);
        break;
    case VIA_T2CL: v->T2L_lo = val; break;
    case VIA_T2CH:
        v->T2C = (uint16_t)(((uint16_t)val << 8) | v->T2L_lo);
        v->T2_running = v->T2_armed = true;
        clear_ifr(v, VIA_IRQ_T2);
        break;
    case VIA_SR: v->SR = val; sr_start(v); break;
    case VIA_ACR: {
        unsigned prev = sr_mode(v);
        /* Enabling input latching with a pending flag captures present pins
         * rather than exposing an uninitialised latch. */
        if (!(v->ACR & 1) && (val & 1)) v->IRA = pa_pins(v);
        if (!(v->ACR & 2) && (val & 2)) v->IRB = pb_pins(v);
        v->ACR = val;
        if (prev != sr_mode(v)) {
            v->SR_active = false;
            v->SR_bits_left = 0;
            v->SR_clk_count = 0;
            cb_config(v);
            if (sr_mode(v) == 4 || sr_mode(v) == 0) clear_ifr(v, VIA_IRQ_SR);
        }
        break;
    }
    case VIA_PCR: {
        unsigned a = ca2_mode(v), b = cb2_mode(v);
        v->PCR = val;
        if (a != ca2_mode(v)) ca2_config(v);
        if (b != cb2_mode(v) && !sr_mode(v)) cb_config(v);
        break;
    }
    case VIA_IFR: clear_ifr(v, val & 0x7F); break;
    case VIA_IER:
        if (val & 0x80) v->IER |= val & 0x7F;
        else v->IER &= (uint8_t)~(val & 0x7F);
        update_irq(v);
        break;
    }
}
void via_set_pa(via_t *v, uint8_t pins) { v->PA_in = pins; }
void via_set_pb(via_t *v, uint8_t pins) {
    uint8_t before = pb_pins(v);
    v->PB_in = pins;
    pb6_change(v, before);
}
void via_set_ca1(via_t *v, bool state) {
    bool before = v->CA1;
    v->CA1 = state;
    if (!active_edge(before, state, (v->PCR & 1) != 0)) return;
    if ((v->ACR & 1) && !(v->IFR & VIA_IRQ_CA1)) v->IRA = pa_pins(v);
    if (ca2_mode(v) == 4) v->CA2 = true;
    set_ifr(v, VIA_IRQ_CA1);
}
void via_set_cb1(via_t *v, bool state) {
    v->CB1_in = state;
    if (via_cb1_output(v)) return;
    bool before = v->CB1;
    v->CB1 = state;
    if (before == state) return;
    if (sr_external(sr_mode(v))) {
        sr_edge(v, state);
        return;
    }
    if (!active_edge(before, state, (v->PCR & 0x10) != 0)) return;
    if ((v->ACR & 2) && !(v->IFR & VIA_IRQ_CB1)) v->IRB = pb_pins(v);
    if (cb2_mode(v) == 4) v->CB2 = true;
    set_ifr(v, VIA_IRQ_CB1);
}
void via_set_ca2(via_t *v, bool state) {
    v->CA2_in = state;
    if (via_ca2_output(v)) return;
    bool before = v->CA2;
    v->CA2 = state;
    if (active_edge(before, state, (ca2_mode(v) & 2) != 0)) set_ifr(v, VIA_IRQ_CA2);
}
void via_set_cb2(via_t *v, bool state) {
    v->CB2_in = state;
    if (via_cb2_output(v)) return;
    bool before = v->CB2;
    v->CB2 = state;
    if (!sr_mode(v) && active_edge(before, state, (cb2_mode(v) & 2) != 0))
        set_ifr(v, VIA_IRQ_CB2);
}
