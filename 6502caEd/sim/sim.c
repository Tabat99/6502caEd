#include "sim.h"
#include <stdio.h>
#include "via.h"
#include "acia.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Recompute the shared, active-high CPU IRQ input from enabled devices.
 * Device callbacks run with state_lock held (or with the worker stopped).
 * A device releasing IRQ must never release another device's request. */
void sim_update_irq(sim_t *s) {
    s->cpu.irq =
        (s->via_enable[0] && (s->via[0].IFR & s->via[0].IER & 0x7F)) ||
        (s->via_enable[1] && (s->via[1].IFR & s->via[1].IER & 0x7F)) ||
        (s->acia_enable && (s->acia.STATUS & ACIA_ST_IRQ));
}

/* ---------------------------------------------------------------------------
 * Ring buffer helpers
 * ------------------------------------------------------------------------- */
static void rb_init(sim_ringbuf_t *rb) {
    rb->head = rb->tail = 0;
    pthread_mutex_init(&rb->lock, NULL);
}
static void rb_free(sim_ringbuf_t *rb) {
    pthread_mutex_destroy(&rb->lock);
}
static bool rb_push(sim_ringbuf_t *rb, char c) {
    pthread_mutex_lock(&rb->lock);
    int next = (rb->head + 1) % SIM_TERM_BUF;
    bool ok = (next != rb->tail);
    if (ok) { rb->buf[rb->head] = c; rb->head = next; }
    pthread_mutex_unlock(&rb->lock);
    return ok;
}
static int rb_pop(sim_ringbuf_t *rb, char *c) {
    pthread_mutex_lock(&rb->lock);
    int ok = (rb->head != rb->tail);
    if (ok) { *c = rb->buf[rb->tail]; rb->tail = (rb->tail+1)%SIM_TERM_BUF; }
    pthread_mutex_unlock(&rb->lock);
    return ok;
}
/* ---------------------------------------------------------------------------
 * Simple I/O dispatch (worker holds state_lock on entry).
 * Blocking RX releases it only during the wait, then reacquires it.
 * Pause waits for the instruction to finish before returning to the UI.
 * ------------------------------------------------------------------------- */
static uint8_t simio_read(uint32_t addr, void *ud) {
    sim_t *s = ud;
    if (!s->simio.rx_enable || addr != s->simio.rx_addr) return 0xff;
    char c;
    while (s->running && !s->paused && !s->do_reset) {
        if (rb_pop(&s->term_in,&c)) return (uint8_t)c;
        pthread_mutex_unlock(&s->state_lock);
        struct timespec ts={0,1000000};
        nanosleep(&ts,NULL);
        pthread_mutex_lock(&s->state_lock);
    }
    return 0xff;
}
static void simio_write(uint32_t addr, uint8_t val, void *ud) {
    sim_t *s = ud;
    if (s->simio.tx_enable && addr == s->simio.tx_addr)
        rb_push(&s->term_out,(char)val);
}

bool sim_map_console(sim_t *s, simio_cfg_t cfg) {
    int regions=(int)cfg.tx_enable+(int)cfg.rx_enable;
    if (regions==2 && cfg.tx_addr==cfg.rx_addr) regions=1;
    if (s->mem.n_regions+regions>MEM_MAX_REGIONS) return false;
    s->simio=cfg;
    if (cfg.tx_enable && cfg.rx_enable && cfg.tx_addr==cfg.rx_addr)
        return mem_add_io(&s->mem,cfg.tx_addr,1,simio_read,simio_write,s,"CONSOLE");
    if (cfg.tx_enable)
        mem_add_io(&s->mem,cfg.tx_addr,1,NULL,simio_write,s,"CONSOLE TX");
    if (cfg.rx_enable)
        mem_add_io(&s->mem,cfg.rx_addr,1,simio_read,NULL,s,"CONSOLE RX");
    return true;
}

/* ---------------------------------------------------------------------------
 * Emulator thread
 * ------------------------------------------------------------------------- */
static void nanosleep_ns(long ns) {
    struct timespec ts = { ns / 1000000000L, ns % 1000000000L };
    nanosleep(&ts, NULL);
}

static int64_t monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * INT64_C(1000000000) + ts.tv_nsec;
}

long sim_speed_hz(sim_speed_t speed) {
    static const long hz[SIM_SPEED_COUNT] = {
        [SIM_SPEED_2MHZ]   = 2000000L,
        [SIM_SPEED_1MHZ]   = 1000000L,
        [SIM_SPEED_512KHZ] = 512000L,
        [SIM_SPEED_128KHZ] = 128000L,
        [SIM_SPEED_32KHZ]  = 32000L,
        [SIM_SPEED_8KHZ]   = 8000L,
        [SIM_SPEED_2KHZ]   = 2000L,
        [SIM_SPEED_512HZ]  = 512L,
        [SIM_SPEED_128HZ]  = 128L,
        [SIM_SPEED_32HZ]   = 32L,
        [SIM_SPEED_8HZ]    = 8L,
        [SIM_SPEED_2HZ]    = 2L,
        [SIM_SPEED_1HZ]    = 1L,
        [SIM_SPEED_MAX]    = 0L,
        [SIM_SPEED_4MHZ]   = 4000000L,
        [SIM_SPEED_8MHZ]   = 8000000L,
        [SIM_SPEED_12MHZ]  = 12000000L,
        [SIM_SPEED_6MHZ]   = 6000000L,
        [SIM_SPEED_10MHZ]  = 10000000L,
        [SIM_SPEED_16MHZ]  = 16000000L,
        [SIM_SPEED_1KHZ]   = 1000L,
        [SIM_SPEED_4KHZ]   = 4000L,
        [SIM_SPEED_16KHZ]  = 16000L,
        [SIM_SPEED_64KHZ]  = 64000L,
        [SIM_SPEED_256KHZ] = 256000L,
        [SIM_SPEED_4HZ]    = 4L,
        [SIM_SPEED_16HZ]   = 16L,
        [SIM_SPEED_64HZ]   = 64L,
        [SIM_SPEED_256HZ]  = 256L,
    };
    if ((unsigned)speed >= SIM_SPEED_COUNT)
        return hz[SIM_SPEED_1MHZ];
    return hz[speed];
}

static void *sim_thread(void *ud) {
    sim_t *s = (sim_t *)ud;
    int64_t t0_ns = monotonic_ns();
    int64_t real_cycles = 0;
    sim_speed_t last_speed = SIM_SPEED_MAX;
    int64_t cps = 0;

    while (s->running) {
        pthread_mutex_lock(&s->state_lock);

        /* Reset timing only after an actual wait, not every instruction. */
        while (s->paused && !s->do_step && !s->do_reset && s->running) {
            pthread_cond_wait(&s->step_cond, &s->state_lock);
            t0_ns = monotonic_ns();
            real_cycles = 0;
        }
        sim_speed_t speed = s->speed;
        if (speed != last_speed) {
            t0_ns = monotonic_ns();
            real_cycles = 0;
            last_speed = speed;
            cps = sim_speed_hz(speed);
        }

        if (!s->running) { pthread_mutex_unlock(&s->state_lock); break; }

        /* Reset */
        if (s->do_reset) {
            s->do_reset = false;
            s->hit_breakpoint = false;
            s->address_breakpoint_stop = s->skip_breakpoint_once = false;
            t0_ns = monotonic_ns();
            real_cycles = 0;
            cpu_reset(&s->cpu, mem_read, &s->mem);
            sim_update_irq(s);
            s->cpu.stopped = false;  /* allow running again after reset */
            pthread_mutex_unlock(&s->state_lock);
            continue;
        }

        /* Check breakpoints */
        uint32_t pc = cpu_program_address(&s->cpu);
        bool skip = s->skip_breakpoint_once;
        s->skip_breakpoint_once = false;
        for (int i = 0; !skip && i < s->n_breakpoints; i++) {
            if (s->breakpoints[i] == pc) {
                s->address_breakpoint_stop = true;
                s->breakpoint_stop_pc = pc;
                s->hit_breakpoint = true;
                s->paused = true;
                s->do_step = false;
                pthread_mutex_unlock(&s->state_lock);
                goto next_iter;
            }
        }

        /* STP halt — CPU stopped by STP instruction.
         * On first hit: pause. On subsequent iterations (do_step or run):
         * clear stopped so execution can continue. */
        if (s->cpu.stopped) {
            if (!s->do_step) {
                /* First time — pause here */
                s->paused = true;
                s->hit_breakpoint = true;
                pthread_mutex_unlock(&s->state_lock);
                goto next_iter;
            }
            /* User pressed Step or Run — clear stopped and continue */
            s->cpu.stopped = false;
        }

        /* BRK halt mode */
        uint8_t opcode = mem_debug_read(cpu_program_address(&s->cpu), &s->mem);
        if (opcode == 0x00 && s->on_brk == 1) {
            s->do_step = false;
            s->paused = true;
            s->hit_breakpoint = true;
            pthread_mutex_unlock(&s->state_lock);
            goto next_iter;
        }

        /* RTS behaviour */
        if (opcode == 0x60) {
            if (s->on_rts == 1) {
                /* Halt mode — only pause on top-level RTS (stack empty).
                 * SP=$FF means the stack is empty; the next RTS would
                 * underflow, which is the "program finished" condition.
                 * Halting on every RTS would break any use of subroutines. */
                if (s->cpu.type == CPU_65816 ? s->cpu.SP == 0x01FF : (s->cpu.SP & 0xFF) == 0xFF) {
                    s->do_step = false;
                    s->paused = true;
                    s->hit_breakpoint = true;
                    pthread_mutex_unlock(&s->state_lock);
                    goto next_iter;
                }
            } else if (s->cpu.type != CPU_65816) {
                /* Restart mode (6502/65C02) — if stack is empty (SP=$FF),
                 * re-push sentinel so RTS returns to the reset vector */
                if ((s->cpu.SP & 0xFF) == 0xFF) {
                    uint16_t rv = (uint16_t)(mem_read(0xFFFC, &s->mem)
                                | (mem_read(0xFFFD, &s->mem) << 8));
                    uint16_t sentinel = rv - 1;
                    mem_write(0x0100 | (s->cpu.SP & 0xFF),
                              (sentinel >> 8) & 0xFF, &s->mem);
                    s->cpu.SP = (s->cpu.SP - 1) & 0xFF;
                    mem_write(0x0100 | (s->cpu.SP & 0xFF),
                              sentinel & 0xFF, &s->mem);
                    s->cpu.SP = (s->cpu.SP - 1) & 0xFF;
                }
            } else {
                /* 65816 restart mode — if SP is at reset value ($01FF),
                 * directly jump to reset vector instead of RTS */
                if (s->cpu.SP == 0x01FF) {
                    uint16_t rv = (uint16_t)(mem_read(0xFFFC, &s->mem)
                                | (mem_read(0xFFFD, &s->mem) << 8));
                    s->cpu.PBR = 0;
                    s->cpu.PC = rv;
                    pthread_mutex_unlock(&s->state_lock);
                    goto next_iter;
                }
            }
        }

        /* Also resynchronise after CPU-only reset or device enable changes.
         * Pending device requests are levels, not one-shot callback events. */
        sim_update_irq(s);

        /* Execute one instruction */
        s->instruction_active = true;
        int cyc = cpu_step(&s->cpu, mem_read, mem_write, &s->mem);

        /* Tick peripherals once per CPU cycle */
        for (int _c = 0; _c < cyc; _c++) {
            if (s->via_enable[0]) via_tick(&s->via[0]);
            if (s->via_enable[1]) via_tick(&s->via[1]);
            if (s->acia_enable)   acia_tick(&s->acia);
            if (s->tick_cb)       s->tick_cb(s->tick_ud);
        }
        real_cycles += cyc;

        if (s->cpu.stopped) {
            s->hit_breakpoint = true;
            s->paused = true;
        }
        if (s->do_step) {
            s->do_step = false;
            s->paused = true;
        }
        s->instruction_active = false;
        if (s->paused || !s->running)
            pthread_cond_broadcast(&s->step_cond);
        pthread_mutex_unlock(&s->state_lock);

        /* Speed throttle: accumulate approximately 5ms of emulated cycles
         * at fast settings; throttle each instruction at slow settings.
         * Use 64-bit nanosecond arithmetic (Windows long is only 32 bits). */
        if (cps > 0) {
            int64_t check_interval = cps >= 10000 ? cps / 200 : 1;
            if (real_cycles >= check_interval) {
                int64_t target_ns = real_cycles * INT64_C(1000000000) / cps;
                int64_t deadline_ns = t0_ns + target_ns;
                int64_t remaining_ns;
                while (s->running && !s->paused && !s->do_reset && s->speed == speed &&
                       (remaining_ns = deadline_ns - monotonic_ns()) > 0) {
                    /* Sleep without the state lock; check Stop/speed again
                     * after at most 5ms of requested sleep. */
                    nanosleep_ns((long)(remaining_ns < 5000000 ?
                                       remaining_ns : 5000000));
                }
                int64_t now_ns = monotonic_ns();
                /* Keep normal scheduler overshoot in the next budget, but
                 * don't attempt to catch up after a long stall or pause. */
                if (s->paused || !s->running || s->do_reset || s->speed != speed ||
                    now_ns - deadline_ns > INT64_C(20000000))
                    t0_ns = now_ns;
                else
                    t0_ns = deadline_ns;
                real_cycles = 0;
            }
        } else {
            real_cycles = 0; /* MAX is deliberately uncapped */
        }
        continue;

    next_iter:
        t0_ns = monotonic_ns();
        real_cycles = 0;
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */
bool sim_init(sim_t *s, cpu_type_t cpu_type, size_t mem_size) {
    memset(s, 0, sizeof(*s));
    atomic_init(&s->running, false);
    atomic_init(&s->paused, true);
    atomic_init(&s->do_step, false);
    atomic_init(&s->do_reset, false);
    atomic_init(&s->hit_breakpoint, false);
    atomic_init(&s->speed, SIM_SPEED_1MHZ);
    cpu_init(&s->cpu, cpu_type);
    if (!mem_init(&s->mem, mem_size)) return false;
    rb_init(&s->term_out);
    rb_init(&s->term_in);
    pthread_mutex_init(&s->state_lock, NULL);
    pthread_cond_init(&s->step_cond, NULL);
    /* Default simple I/O */
    s->simio.tx_enable = true;  s->simio.tx_addr = 0xF000;
    s->simio.rx_enable = true;  s->simio.rx_addr = 0xF001;

    return true;
}

void sim_free(sim_t *s) {
    sim_stop(s);
    mem_free(&s->mem);
    free(s->rom_image);
    free(s->bank_rom);
    rb_free(&s->term_out);
    rb_free(&s->term_in);
    pthread_mutex_destroy(&s->state_lock);
    pthread_cond_destroy(&s->step_cond);
}

bool sim_bank_select(sim_t *s, unsigned bank) {
    size_t size=s->bank_window_size, win=s->bank_window;
    if (!s->bank_enable || !s->bank_rom || !size || bank>255 ||
        bank>=s->bank_rom_size/size || win>s->mem.ram_size ||
        size>s->mem.ram_size-win) return false;
    const uint8_t *src=s->bank_rom+bank*size;
    memcpy(s->mem.ram+win,src,size);
    if (s->rom_image && win<=s->rom_image_size && size<=s->rom_image_size-win)
        memcpy(s->rom_image+win,src,size);
    s->bank_reg=(uint8_t)bank;
    return true;
}
bool sim_bank_configure(sim_t *s, uint32_t win, uint32_t size, unsigned count) {
    if (!size || !count || count>256 || win>=65536 || size>65536-win ||
        win>s->mem.ram_size || size>s->mem.ram_size-win) return false;
    uint8_t *rom=malloc((size_t)size*count);
    if (!rom) return false;
    memset(rom,0xff,(size_t)size*count);
    if (s->bank_enable && s->bank_rom) sim_bank_select(s,0);
    const uint8_t *src=s->rom_image && win<=s->rom_image_size && size<=s->rom_image_size-win
        ? s->rom_image : s->mem.ram;
    memcpy(rom,src+win,size);
    free(s->bank_rom); s->bank_rom=rom; s->bank_rom_size=size*count;
    s->bank_window=win; s->bank_window_size=size; s->bank_enable=true;
    return sim_bank_select(s,0);
}
bool sim_bank_load_file(sim_t *s, unsigned bank, uint32_t addr, const char *path) {
    size_t size=s->bank_window_size;
    if (!s->bank_enable || !s->bank_rom || !size || bank>=s->bank_rom_size/size ||
        addr<s->bank_window || addr-s->bank_window>=size) return false;
    size_t offset=addr-s->bank_window, max=size-offset;
    FILE *f=fopen(path,"rb"); if(!f) return false;
    uint8_t *buf=malloc(max); if(!buf) { fclose(f); return false; }
    size_t n=fread(buf,1,max,f);
    bool ok=n && !ferror(f) && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if(ok) { memcpy(s->bank_rom+bank*size+offset,buf,n);
        if(bank==s->bank_reg) sim_bank_select(s,bank); }
    free(buf); return ok;
}
bool sim_start(sim_t *s) {
    s->running = true;
    if (pthread_create(&s->thread, NULL, sim_thread, s) != 0) {
        s->running = false;
        return false;
    }
    return true;
}

void sim_stop(sim_t *s) {
    /* Signal running=false so simio_rd blocking loop exits */
    s->running = false;
    pthread_mutex_lock(&s->state_lock);
    s->paused = false;
    pthread_cond_broadcast(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
    /* The worker finishes/aborts any in-flight console read before join. */
    if (s->thread) {
        pthread_join(s->thread, NULL);
        s->thread = 0;
    }
}

static void pause_locked(sim_t *s) {
    s->paused = true;
    s->do_step = false;
    /* RX may have dropped the lock in the middle of an instruction. */
    while (s->instruction_active)
        pthread_cond_wait(&s->step_cond,&s->state_lock);
}

void sim_pause(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    pause_locked(s);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_resume(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    s->skip_breakpoint_once = s->address_breakpoint_stop &&
        s->breakpoint_stop_pc == cpu_program_address(&s->cpu);
    s->address_breakpoint_stop = false;
    s->paused = false;
    s->hit_breakpoint = false;
    s->cpu.stopped = false;  /* clear STP halt so Run works after STP */
    pthread_cond_signal(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_step(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    s->skip_breakpoint_once = true;
    s->address_breakpoint_stop = false;
    s->hit_breakpoint = false;
    s->do_step = true;
    s->paused  = false;
    pthread_cond_signal(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_reset(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    s->do_reset = true;
    s->paused   = false;
    pthread_cond_signal(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_add_breakpoint(sim_t *s, uint32_t addr) {
    pthread_mutex_lock(&s->state_lock);
    if (s->n_breakpoints < SIM_MAX_BREAKPOINTS)
        s->breakpoints[s->n_breakpoints++] = addr;
    pthread_mutex_unlock(&s->state_lock);
}

void sim_clear_breakpoints(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    s->n_breakpoints = 0;
    s->address_breakpoint_stop = s->skip_breakpoint_once = false;
    s->hit_breakpoint = false;
    pthread_mutex_unlock(&s->state_lock);
}

bool sim_reload_rom(sim_t *s, const uint8_t *image, size_t image_size) {
    if (!image || !image_size) return false;
    pthread_mutex_lock(&s->state_lock);
    pause_locked(s);
    if (image_size>s->mem.ram_size) {
        pthread_mutex_unlock(&s->state_lock);
        return false;
    }
    /* Allocate before changing live RAM, preserving old image on failure. */
    uint8_t *snapshot = malloc(s->mem.ram_size);
    if (!snapshot) {
        pthread_mutex_unlock(&s->state_lock);
        return false;
    }
    if (s->bank_enable && s->bank_rom) sim_bank_select(s,0);
    /* Preserve the previous immutable ROM outside the reloaded image.
     * Only use RAM for the initial snapshot when no ROM snapshot exists. */
    if (s->rom_image) {
        size_t kept = s->rom_image_size < s->mem.ram_size ? s->rom_image_size : s->mem.ram_size;
        memcpy(snapshot,s->rom_image,kept);
        memset(snapshot+kept,0xff,s->mem.ram_size-kept);
    } else {
        memcpy(snapshot,s->mem.ram,s->mem.ram_size);
    }
    memcpy(snapshot,image,image_size);
    memcpy(s->mem.ram,image,image_size);
    free(s->rom_image);
    s->rom_image=snapshot;
    s->rom_image_size=(uint32_t)s->mem.ram_size;
    if (s->bank_enable && s->bank_rom)
        memcpy(s->bank_rom,s->mem.ram+s->bank_window,s->bank_window_size);
    s->do_reset=false;
    s->hit_breakpoint=false;
    s->address_breakpoint_stop=s->skip_breakpoint_once=false;
    cpu_reset(&s->cpu,mem_read,&s->mem);
    sim_update_irq(s);
    /* Preserve the existing top-level RTS restart convention. */
    if (s->on_rts==0 && s->cpu.type!=CPU_65816) {
        uint16_t sentinel=(uint16_t)(s->cpu.PC-1);
        mem_write(0x1ff,(uint8_t)(sentinel>>8),&s->mem);
        mem_write(0x1fe,(uint8_t)sentinel,&s->mem);
        s->cpu.SP=0xfd;
    }
    pthread_mutex_lock(&s->term_out.lock);
    s->term_out.head=s->term_out.tail=0;
    pthread_mutex_unlock(&s->term_out.lock);
    pthread_mutex_unlock(&s->state_lock);
    return true;
}

int sim_term_read(sim_t *s, char *buf, int max) {
    int n = 0;
    char c;
    while (n < max && rb_pop(&s->term_out, &c)) buf[n++] = c;
    return n;
}

void sim_term_write(sim_t *s, char ch) {
    rb_push(&s->term_in, ch);
    /* Wake thread if it's blocking on rx */
}

void sim_term_out_push(sim_t *s, char ch) {
    rb_push(&s->term_out, ch);
}

int sim_term_in_pop(sim_t *s, char *ch) {
    return rb_pop(&s->term_in, ch);
}

void sim_get_cpu(sim_t *s, cpu_state_t *out) {
    pthread_mutex_lock(&s->state_lock);
    *out = s->cpu;
    pthread_mutex_unlock(&s->state_lock);
}
