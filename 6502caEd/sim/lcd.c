/* lcd.c — HD44780 LCD controller emulation
 * See lcd.h for full description.
 */
#include "lcd.h"
#include <string.h>
#include <stddef.h>

/* Existing project ASCII bitmap shapes; supplementary original raster
 * approximations are in lcd_rom_data.h, not a manufacturer ROM dump. */
static const uint8_t lcd_ascii[256][8] = {
    [0x20] = {0},
    /* 0x21: ! */
    {0x04,0x04,0x04,0x04,0x00,0x00,0x04,0x00},
    /* 0x22: " */
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00,0x00},
    /* 0x23: # */
    {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A,0x00},
    /* 0x24: $ */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04,0x00},
    /* 0x25: % */
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03,0x00},
    /* 0x26: & */
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D,0x00},
    /* 0x27: ' */
    {0x0C,0x04,0x08,0x00,0x00,0x00,0x00,0x00},
    /* 0x28: ( */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02,0x00},
    /* 0x29: ) */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08,0x00},
    /* 0x2A: * */
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00,0x00},
    /* 0x2B: + */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00,0x00},
    /* 0x2C: , */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x04,0x08},
    /* 0x2D: - */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00,0x00},
    /* 0x2E: . */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00},
    /* 0x2F: / */
    {0x00,0x01,0x02,0x04,0x08,0x10,0x00,0x00},
    /* 0x30-0x39: 0-9 */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E,0x00}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E,0x00}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F,0x00}, /* 2 */
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E,0x00}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02,0x00}, /* 4 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E,0x00}, /* 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E,0x00}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08,0x00}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E,0x00}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C,0x00}, /* 9 */
    /* 0x3A: : */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00,0x00},
    /* 0x3B: ; */
    {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08,0x00},
    /* 0x3C: < */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02,0x00},
    /* 0x3D: = */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00,0x00},
    /* 0x3E: > */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08,0x00},
    /* 0x3F: ? */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04,0x00},
    /* 0x40: @ */
    {0x0E,0x11,0x01,0x0D,0x15,0x15,0x0E,0x00},
    /* 0x41-0x5A: A-Z */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11,0x00}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E,0x00}, /* B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E,0x00}, /* C */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C,0x00}, /* D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F,0x00}, /* E */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10,0x00}, /* F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F,0x00}, /* G */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11,0x00}, /* H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E,0x00}, /* I */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C,0x00}, /* J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11,0x00}, /* K */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F,0x00}, /* L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11,0x00}, /* M */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11,0x00}, /* N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E,0x00}, /* O */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10,0x00}, /* P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D,0x00}, /* Q */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11,0x00}, /* R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E,0x00}, /* S */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04,0x00}, /* T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E,0x00}, /* U */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04,0x00}, /* V */
    {0x11,0x11,0x15,0x15,0x15,0x15,0x0A,0x00}, /* W */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11,0x00}, /* X */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04,0x00}, /* Y */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F,0x00}, /* Z */
    /* 0x5B: [ */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E,0x00},
    /* 0x5C: \ */
    {0x00,0x10,0x08,0x04,0x02,0x01,0x00,0x00},
    /* 0x5D: ] */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E,0x00},
    /* 0x5E: ^ */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00,0x00},
    /* 0x5F: _ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F,0x00},
    /* 0x60: ` */
    {0x08,0x04,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 0x61-0x7A: a-z */
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F,0x00}, /* a */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E,0x00}, /* b */
    {0x00,0x00,0x0E,0x10,0x10,0x10,0x0E,0x00}, /* c */
    {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F,0x00}, /* d */
    {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E,0x00}, /* e */
    {0x06,0x08,0x1E,0x08,0x08,0x08,0x08,0x00}, /* f */
    {0x00,0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E}, /* g */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x11,0x00}, /* h */
    {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E,0x00}, /* i */
    {0x02,0x00,0x06,0x02,0x02,0x02,0x12,0x0C}, /* j */
    {0x10,0x10,0x11,0x12,0x1C,0x12,0x11,0x00}, /* k */
    {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E,0x00}, /* l */
    {0x00,0x00,0x1A,0x15,0x15,0x15,0x15,0x00}, /* m */
    {0x00,0x00,0x1E,0x11,0x11,0x11,0x11,0x00}, /* n */
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E,0x00}, /* o */
    {0x00,0x00,0x1E,0x11,0x11,0x1E,0x10,0x10}, /* p */
    {0x00,0x00,0x0F,0x11,0x11,0x0F,0x01,0x01}, /* q */
    {0x00,0x00,0x16,0x18,0x10,0x10,0x10,0x00}, /* r */
    {0x00,0x00,0x0E,0x10,0x0E,0x01,0x1E,0x00}, /* s */
    {0x08,0x08,0x1E,0x08,0x08,0x08,0x06,0x00}, /* t */
    {0x00,0x00,0x11,0x11,0x11,0x11,0x0F,0x00}, /* u */
    {0x00,0x00,0x11,0x11,0x11,0x0A,0x04,0x00}, /* v */
    {0x00,0x00,0x11,0x15,0x15,0x15,0x0A,0x00}, /* w */
    {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11,0x00}, /* x */
    {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E,0x00}, /* y */
    {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F,0x00}, /* z */
    /* 0x7B: { */
    {0x02,0x04,0x04,0x08,0x04,0x04,0x02,0x00},
    /* 0x7C: | */
    {0x04,0x04,0x04,0x00,0x04,0x04,0x04,0x00},
    /* 0x7D: } */
    {0x08,0x04,0x04,0x02,0x04,0x04,0x08,0x00},
    /* 0x7E: → */
    {0x00,0x04,0x02,0x1F,0x02,0x04,0x00,0x00},
    /* 0x7F: ← */
    {0x00,0x04,0x08,0x1F,0x08,0x04,0x00,0x00},
};
#include "lcd_rom_data.h"

/* -------------------------------------------------------------------------
 * Internal helpers
 * ------------------------------------------------------------------------- */

/* Map visible cells into the two 40-byte DDRAM banks or one 80-byte
 * bank. 4-row modules split each bank at the configured column count. */
static int display_span(const lcd_t *lcd) {
    return lcd->two_line ? 40 : 80;
}

static int ddram_addr(const lcd_t *lcd, int col, int row) {
    if (row < 0 || row >= lcd->rows || row >= 4 ||
        col < 0 || col >= lcd->cols) return -1;
    if (!lcd->two_line && row != 0) return -1;
    int span = display_span(lcd);
    /* Some 16×1 modules use two eight-character DDRAM banks; use
     * N=1 to select this layout, or N=0 for a linear single line. */
    if (lcd->two_line && lcd->rows == 1 && lcd->cols == 16)
        return (col >= 8 ? 0x40 : 0) + ((col % 8) + lcd->shift_offset) % 40;
    int bank = (lcd->two_line && (row & 1)) ? 0x40 : 0;
    int start = row >= 2 ? lcd->cols : 0;
    if (start + col >= span) return -1; /* impossible geometry: blank excess */
    return bank + (start + col + lcd->shift_offset) % span;
}

static void shift_display(lcd_t *lcd, int delta) {
    int span = display_span(lcd);
    lcd->shift_offset = (int8_t)((lcd->shift_offset + delta + span) % span);
}

/* Round up to a whole CPU cycle, including at sub-kHz speeds. */
static void set_busy(lcd_t *lcd, uint64_t duration_ns) {
    uint64_t cycles = (duration_ns * lcd->cpu_hz + 999999999ULL) / 1000000000ULL;
    lcd->diagnostic_busy_until_cycles = lcd->cpu_cycles + cycles;
    if (!lcd->strict_timing) return;
    lcd->busy_until_cycles = lcd->cpu_cycles + cycles;
}

/* Advance address counter with wrap */
static void advance_ac(lcd_t *lcd) {
    if (lcd->cgram_mode) {
        if (lcd->increment)
            lcd->ac = (lcd->ac + 1) & 0x3F;
        else
            lcd->ac = (lcd->ac - 1) & 0x3F;
    } else {
        /* DDRAM advance:
         * 1-line display: sequential $00-$4F (80 bytes), wraps at $50->$00
         * 2/4-line display: bank1 $00-$27, skip $28-$3F, bank2 $40-$67 */
        int next = lcd->increment ? (int)lcd->ac + 1 : (int)lcd->ac - 1;
        if (lcd->two_line) {
            /* Two-bank address space */
            if (next < 0)               next = 0x67;
            if (next >= 0x28 && next <= 0x3F)
                next = lcd->increment ? 0x40 : 0x27;
            if (next > 0x67)            next = 0x00;
        } else {
            /* Single bank: $00-$4F */
            if (next < 0)    next = 0x4F;
            if (next > 0x4F) next = 0x00;
        }
        lcd->ac = (uint8_t)next;
    }
}

/* Execute a full 8-bit command byte */
static void execute_command(lcd_t *lcd, bool rs, uint8_t data) {
    if (!rs) {
        /* Instruction register */
        if (data == 0x01) {
            /* Clear Display */
            memset(lcd->ddram, 0x20, sizeof(lcd->ddram));
            lcd->ac = 0;
            lcd->cgram_mode = false;
            lcd->shift_offset = 0;
            lcd->increment = true;
            set_busy(lcd, LCD_TIME_CLEAR_NS);
        } else if (data == 0x02 || data == 0x03) {
            /* Return Home */
            lcd->ac = 0;
            lcd->cgram_mode = false;
            lcd->shift_offset = 0;
            set_busy(lcd, LCD_TIME_CLEAR_NS);
        } else if ((data & 0xFC) == 0x04) {
            /* Entry Mode Set: I/D=bit1, S=bit0 */
            lcd->increment = (data & 0x02) != 0;
            lcd->shift_on  = (data & 0x01) != 0;
            set_busy(lcd, LCD_TIME_CMD_NS);
        } else if ((data & 0xF8) == 0x08) {
            /* Display On/Off: D=bit2, C=bit1, B=bit0 */
            lcd->display_on = (data & 0x04) != 0;
            lcd->cursor_on  = (data & 0x02) != 0;
            lcd->blink_on   = (data & 0x01) != 0;
            set_busy(lcd, LCD_TIME_CMD_NS);
        } else if ((data & 0xF0) == 0x10) {
            /* Cursor or Display Shift: S/C=bit3, R/L=bit2 */
            bool display_shift = (data & 0x08) != 0;
            bool right         = (data & 0x04) != 0;
            if (display_shift) {
                shift_display(lcd, right ? -1 : 1);
            } else {
                /* Cursor shift: temporarily override increment direction */
                bool saved = lcd->increment;
                lcd->increment = right;
                advance_ac(lcd);
                lcd->increment = saved;
            }
            set_busy(lcd, LCD_TIME_CMD_NS);
        } else if ((data & 0xE0) == 0x20) {
            /* Function Set: DL=bit4, N=bit3, F=bit2 */
            lcd->bus_8bit  = (data & 0x10) != 0;
            lcd->two_line  = (data & 0x08) != 0;
            lcd->font_5x10 = !lcd->two_line && (data & 0x04) != 0;
            lcd->shift_offset %= display_span(lcd);
            if (!lcd->initialised) {
                lcd->init_step++;
                /* Datasheet requires 3 Function Set commands before BF is valid.
                 * No busy delay during init — host code must insert delays.
                 * Commands are never silently ignored during init (see above). */
                if (lcd->init_step >= 3) lcd->initialised = true;
                set_busy(lcd, LCD_TIME_CMD_NS);
            } else {
                set_busy(lcd, LCD_TIME_CMD_NS);
            }
        } else if ((data & 0xC0) == 0x40) {
            /* Set CGRAM Address */
            lcd->ac = data & 0x3F;
            lcd->cgram_mode = true;
            set_busy(lcd, LCD_TIME_CMD_NS);
        } else if (data & 0x80) {
            /* Set DDRAM Address */
            lcd->ac = data & 0x7F;
            lcd->cgram_mode = false;
            set_busy(lcd, LCD_TIME_CMD_NS);
        }
    } else {
        /* Data register write */
        if (lcd->cgram_mode) {
            lcd->cgram[lcd->ac & 0x3F] = data;
        } else {
            if (lcd->ac < LCD_DDRAM_SIZE)
                lcd->ddram[lcd->ac] = data;
            if (lcd->shift_on) {
                shift_display(lcd, lcd->increment ? 1 : -1);
            }
        }
        advance_ac(lcd);
        set_busy(lcd, LCD_TIME_WRITE_NS);
    }
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

void lcd_init(lcd_t *lcd, int cols, int rows, uint64_t cpu_hz) {
    memset(lcd, 0, sizeof(*lcd));
    lcd->cols    = cols > 0 && cols <= 40 ? cols : 20;
    lcd->rows    = rows > 0 && rows <= 4 ? rows : 4;
    lcd->cpu_hz  = cpu_hz > 0 ? cpu_hz : 1000000;
    lcd_reset(lcd);
}

void lcd_reset(lcd_t *lcd) {
    memset(lcd->ddram, 0x20, sizeof(lcd->ddram));
    memset(lcd->cgram, 0x00, sizeof(lcd->cgram));
    lcd->ac             = 0;
    lcd->cgram_mode     = false;
    lcd->display_on     = false;
    lcd->cursor_on      = false;
    lcd->blink_on       = false;
    lcd->increment      = true;
    lcd->shift_on       = false;
    lcd->bus_8bit       = true;   /* power-on default */
    lcd->two_line       = false;
    lcd->font_5x10      = false;
    lcd->shift_offset   = 0;
    lcd->nibble_pending = false;
    lcd->nibble_high    = 0;
    lcd->nibble_rejected = false;
    lcd->nibble_rs = false;
    lcd->busy_until_cycles = 0;
    lcd->init_step      = 0;
    lcd->initialised    = false;
    lcd->warning = LCD_WARNING_NONE;
    lcd->warning_sequence = lcd->warning_cycle = 0;
    lcd->diagnostic_busy_until_cycles = 0;
    lcd->diagnostic_rs = lcd->diagnostic_rw = false;
    lcd->blink_cycle    = 0;
    lcd->blink_state    = false;
}

void lcd_tick(lcd_t *lcd) {
    lcd->cpu_cycles++;
    /* Blink: toggle every 0.4s per datasheet (0.4 * cpu_hz cycles) */
    uint64_t blink_period = (lcd->cpu_hz * 2) / 5;
    if (blink_period == 0) blink_period = 1;
    lcd->blink_cycle++;
    if (lcd->blink_cycle >= blink_period) {
        lcd->blink_cycle = 0;
        lcd->blink_state = !lcd->blink_state;
    }
}

void lcd_clear_warning(lcd_t *lcd) {
    lcd->warning = LCD_WARNING_NONE;
    lcd->warning_cycle = 0;
}

const char *lcd_warning_message(lcd_warning_t warning) {
    switch (warning) {
    case LCD_WARNING_BUSY_WRITE: return "Write while LCD busy";
    case LCD_WARNING_UNINITIALISED_DATA: return "Display data before LCD initialisation";
    case LCD_WARNING_NIBBLE_CONTROL: return "RS/RW changed between 4-bit nibbles";
    default: return "OK";
    }
}

uint8_t lcd_strobe(lcd_t *lcd, bool rs, bool rw, uint8_t data, bool *busy_out) {
    lcd_warning_t warning = LCD_WARNING_NONE;
    if (!rw && rs && !lcd->initialised)
        warning = LCD_WARNING_UNINITIALISED_DATA;
    else if (!rw && lcd->initialised && lcd->cpu_cycles < lcd->diagnostic_busy_until_cycles)
        warning = LCD_WARNING_BUSY_WRITE;
    bool control_changed = !lcd->bus_8bit && lcd->nibble_pending &&
        (rs != lcd->diagnostic_rs || rw != lcd->diagnostic_rw);
    if (!lcd->bus_8bit) {
        if (lcd->nibble_pending) {
            if (control_changed)
                warning = LCD_WARNING_NIBBLE_CONTROL;
        } else {
            lcd->diagnostic_rs = rs;
            lcd->diagnostic_rw = rw;
        }
    }
    if (warning != LCD_WARNING_NONE) {
        lcd->warning = warning;
        lcd->warning_cycle = lcd->cpu_cycles;
        lcd->warning_sequence++;
    }
    bool busy = lcd->strict_timing &&
                (lcd->cpu_cycles < lcd->busy_until_cycles);
    if (busy_out) *busy_out = busy;

    /* A four-bit transfer is one byte, not two independent operations.
     * Preserve phase even for a write rejected while busy. A change of
     * RS/RW mid-byte is invalid: discard that pair after reporting it. */
    if (control_changed) {
        lcd->nibble_pending = false;
        return 0xFF;
    }

    if (rw) {
        uint8_t result = rs ? lcd_read_data(lcd) : lcd_read_bf_ac(lcd);
        if (!lcd->bus_8bit) {
            if (!lcd->nibble_pending) {
                lcd->nibble_pending = true;
                lcd->nibble_high = result;
                return (result >> 4) & 0x0F;
            }
            lcd->nibble_pending = false;
            result = lcd->nibble_high & 0x0F;
        } else if (lcd->is_4bit_iface) {
            /* During power-on an LCD in 8-bit mode has only D4-D7 wired. */
            result >>= 4;
        }
        if (rs) {
            advance_ac(lcd);
            set_busy(lcd, LCD_TIME_READ_NS);
        }
        return result;
    }

    bool reject = busy && lcd->initialised;
    if (!lcd->bus_8bit) {
        if (!lcd->nibble_pending) {
            lcd->nibble_pending = true;
            lcd->nibble_high = (data & 0x0F) << 4;
            lcd->nibble_rs = rs;
            lcd->nibble_rejected = reject;
        } else {
            lcd->nibble_pending = false;
            if (!lcd->nibble_rejected && !reject)
                execute_command(lcd, lcd->nibble_rs,
                                lcd->nibble_high | (data & 0x0F));
        }
    } else if (!reject) {
        /* Four physical data wires during the 8-bit power-on sequence. */
        execute_command(lcd, rs, lcd->is_4bit_iface ? (uint8_t)(data << 4) : data);
    }
    return 0xFF;
}

uint8_t lcd_read_bf_ac(const lcd_t *lcd) {
    bool busy = lcd->strict_timing &&
                (lcd->cpu_cycles < lcd->busy_until_cycles);
    uint8_t result = lcd->ac & 0x7F;
    if (busy) result |= 0x80;
    return result;
}

uint8_t lcd_read_data(const lcd_t *lcd) {
    if (lcd->cgram_mode)
        return lcd->cgram[lcd->ac & 0x3F];
    return lcd->ac < LCD_DDRAM_SIZE ? lcd->ddram[lcd->ac] : 0x20;
}

uint8_t lcd_read_pins(const lcd_t *lcd, bool rs, int bus_width) {
    uint8_t value = rs ? lcd_read_data(lcd) : lcd_read_bf_ac(lcd);
    if (!lcd->bus_8bit) {
        uint8_t nibble = lcd->nibble_pending ? (lcd->nibble_high & 0x0F)
                                            : (value >> 4);
        return bus_width == 8 ? (uint8_t)(nibble << 4) : nibble;
    }
    return bus_width == 4 ? value >> 4 : value;
}

uint8_t lcd_get_char(const lcd_t *lcd, int col, int row) {
    int addr = ddram_addr(lcd, col, row);
    return lcd->display_on && addr >= 0 && addr < LCD_DDRAM_SIZE
        ? lcd->ddram[addr] : 0x20;
}

int lcd_dot_rows(const lcd_t *lcd) {
    return lcd->font_5x10 ? 11 : 8;
}

void lcd_set_rom(lcd_t *lcd, lcd_rom_t rom) {
    lcd->rom = rom == LCD_ROM_A02 ? LCD_ROM_A02 : LCD_ROM_A00;
    lcd->custom_rom = false;
}

bool lcd_set_custom_rom(lcd_t *lcd, const uint8_t *data, size_t size) {
    if (!data || size != LCD_CGROM_BYTES) return false;
    memmove(lcd->rom_data, data, size);
    lcd->custom_rom = true;
    return true;
}

void lcd_get_glyph(const lcd_t *lcd, uint8_t code,
                   uint8_t out[LCD_DOT_ROWS_MAX]) {
    memset(out, 0, LCD_DOT_ROWS_MAX);
    int rows = lcd_dot_rows(lcd);
    if (code < 0x10) {
        /* 5×10: 16 bytes per slot; code bits 1–2 select one of four
         * characters. Row 10 is the cursor row; rows 11–15 stay RAM. */
        int base = lcd->font_5x10 ? ((code >> 1) & 3) * 16 : (code & 7) * 8;
        for (int r = 0; r < rows; r++) out[r] = lcd->cgram[base+r] & 31;
    } else if (lcd->custom_rom) {
        for (int r = 0; r < rows; r++) out[r] = lcd->rom_data[16*code+r] & 31;
    } else {
        const uint8_t *glyph = NULL;
        if (lcd->rom == LCD_ROM_A02) {
            if (code == 0x5c || code >= 0x7e || code < 0x20)
                glyph = lcd_a02_extra[code];
        } else if (code == 0x5c || code >= 0x80 || code < 0x20)
            glyph = lcd_a00_extra[code];
        if (glyph) {
            for (int r = 0; r < rows; r++) out[r] = glyph[r] & 31;
        } else {
            memcpy(out, lcd_ascii[code], 8);
        }
    }
}

void lcd_get_bitmap(const lcd_t *lcd, uint8_t code, uint8_t *out) {
    uint8_t glyph[LCD_DOT_ROWS_MAX];
    lcd_get_glyph(lcd, code, glyph);
    memcpy(out, glyph, 8);
}

static bool cursor_position(const lcd_t *lcd, int col, int row) {
    int addr = ddram_addr(lcd, col, row);
    return lcd->display_on && !lcd->cgram_mode && addr >= 0 &&
           lcd->ac == (uint8_t)addr;
}

bool lcd_cursor_at(const lcd_t *lcd, int col, int row) {
    return lcd->cursor_on && cursor_position(lcd, col, row);
}

bool lcd_blink_at(const lcd_t *lcd, int col, int row) {
    return lcd_blink_on(lcd) && cursor_position(lcd, col, row);
}

void lcd_get_cell(const lcd_t *lcd, int col, int row,
                  uint8_t out[LCD_DOT_ROWS_MAX]) {
    int addr = ddram_addr(lcd, col, row);
    if (!lcd->display_on || addr < 0 || addr >= LCD_DDRAM_SIZE) {
        memset(out, 0, LCD_DOT_ROWS_MAX);
        return;
    }
    lcd_get_glyph(lcd, lcd->ddram[addr], out);
    int rows = lcd_dot_rows(lcd);
    if (lcd_blink_at(lcd, col, row))
        memset(out, 31, (size_t)rows);
    if (lcd_cursor_at(lcd, col, row)) out[rows-1] = 31;
}

bool lcd_blink_on(const lcd_t *lcd) {
    return lcd->display_on && lcd->blink_on && lcd->blink_state;
}

void lcd_set_cpu_hz(lcd_t *lcd, uint64_t cpu_hz) {
    lcd->cpu_hz = cpu_hz > 0 ? cpu_hz : 1000000;
}

void lcd_set_strict(lcd_t *lcd, bool strict) {
    lcd->strict_timing = strict;
}
