#include "sim.h"
#include <stdio.h>
#include <stdarg.h>
#include "via.h"
#include "acia.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

/* Recompute the shared, active-high CPU IRQ input from enabled devices.
 * Device callbacks run with state_lock held (or with the worker stopped).
 * A device releasing IRQ must never release another device's request. */
void sim_update_irq(sim_t *s) {
    s->cpu.irq =
        (s->via_enable[0] && (s->via[0].IFR & s->via[0].IER & 0x7F)) ||
        (s->via_enable[1] && (s->via[1].IFR & s->via[1].IER & 0x7F)) ||
        (s->acia_enable && (s->acia.CMD & 1) && (s->acia.STATUS & ACIA_ST_IRQ));
}

void sim_reset_hardware_locked(sim_t *s, unsigned mask) {
    if ((mask & SIM_HW_VIA1) && s->via_enable[0]) via_reset(&s->via[0]);
    if ((mask & SIM_HW_VIA2) && s->via_enable[1]) via_reset(&s->via[1]);
    if ((mask & SIM_HW_ACIA) && s->acia_enable) acia_hardware_reset(&s->acia);
    sim_update_irq(s);
}

/* ---------------------------------------------------------------------------
 * Ring buffer helpers
 * ------------------------------------------------------------------------- */
static bool rb_init(sim_ringbuf_t *rb) {
    rb->head = rb->tail = 0;
    return pthread_mutex_init(&rb->lock, NULL)==0;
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
        if (rb_pop(&s->term_in,&c)) {
            s->console_waiting=false;
            return (uint8_t)c;
        }
        s->console_waiting=true;
        /* Release the state lock atomically while waiting. Input, pause,
         * reset and shutdown all signal this condition under the same lock. */
        pthread_cond_wait(&s->step_cond,&s->state_lock);
        s->timing_epoch++; /* time spent waiting for input is not guest time */
    }
    s->console_waiting=false;
    return 0xff;
}
static void simio_write(uint32_t addr, uint8_t val, void *ud) {
    sim_t *s = ud;
    if (s->simio.tx_enable && addr == s->simio.tx_addr)
        rb_push(&s->term_out,(char)val);
}

/* Status snapshots never dequeue data, including when inspected by a debugger. */
static uint8_t simio_status(uint32_t addr, void *ud) {
    sim_t *s=ud;
    if (!s->simio.status_enable || addr!=s->simio.status_addr) return 0xff;
    uint8_t result=0;
    pthread_mutex_lock(&s->term_in.lock);
    if (s->simio.rx_enable && s->term_in.head!=s->term_in.tail) result|=SIM_CONSOLE_RX_READY;
    pthread_mutex_unlock(&s->term_in.lock);
    pthread_mutex_lock(&s->term_out.lock);
    if (s->simio.tx_enable && (s->term_out.head+1)%SIM_TERM_BUF!=s->term_out.tail)
        result|=SIM_CONSOLE_TX_READY;
    pthread_mutex_unlock(&s->term_out.lock);
    return result;
}

bool sim_map_console(sim_t *s, simio_cfg_t cfg) {
    int regions=(int)cfg.tx_enable+(int)cfg.rx_enable;
    bool shared=regions==2 && cfg.tx_addr==cfg.rx_addr;
    if(shared) regions=1;
    if(cfg.status_enable) {
        if((cfg.tx_enable && cfg.status_addr==cfg.tx_addr) ||
           (cfg.rx_enable && cfg.status_addr==cfg.rx_addr) ||
           cfg.status_addr>0xffffff) return false;
        for(int i=0;i<s->mem.n_regions;i++) {
            const mem_region_t *r=&s->mem.regions[i];
            /* ROM overlays use IO records too; reject genuine overlaps at
             * the profile level. Here protect any existing IO register. */
            if(r->type==MEM_IO && cfg.status_addr>=r->base &&
               cfg.status_addr-r->base<r->size) return false;
        }
        regions++;
    }
    if((cfg.tx_enable && cfg.tx_addr>0xffffff) ||
       (cfg.rx_enable && cfg.rx_addr>0xffffff) ||
       s->mem.n_regions+regions>MEM_MAX_REGIONS) return false;
    s->simio=cfg;
    s->console_waiting=false;
    if(shared)
        mem_add_io(&s->mem,cfg.tx_addr,1,simio_read,simio_write,s,"CONSOLE");
    else {
        if(cfg.tx_enable) mem_add_io(&s->mem,cfg.tx_addr,1,NULL,simio_write,s,"CONSOLE TX");
        if(cfg.rx_enable) mem_add_io(&s->mem,cfg.rx_addr,1,simio_read,NULL,s,"CONSOLE RX");
    }
    if(cfg.status_enable)
        mem_add_io_peek(&s->mem,cfg.status_addr,1,simio_status,NULL,simio_status,s,"CONSOLE STATUS");
    return true;
}

/* ---------------------------------------------------------------------------
 * Emulator thread
 * ------------------------------------------------------------------------- */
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
    uint64_t last_epoch = s->timing_epoch;

    while (s->running) {
        pthread_mutex_lock(&s->state_lock);

        /* Reset timing only after an actual wait, not every instruction. */
        while (s->paused && !s->do_step && !s->do_reset && s->running) {
            pthread_cond_wait(&s->step_cond, &s->state_lock);
            t0_ns = monotonic_ns();
            real_cycles = 0;
        }
        sim_speed_t speed = s->speed;
        uint64_t epoch=s->timing_epoch;
        if (speed != last_speed || epoch!=last_epoch) {
            last_epoch=epoch;
            t0_ns = monotonic_ns();
            real_cycles = 0;
            last_speed = speed;
            cps = sim_speed_hz(speed);
        }

        if (!s->running) { pthread_mutex_unlock(&s->state_lock); break; }

        /* Reset */
        if (s->do_reset) {
            s->do_reset = false;
            sim_clear_stop_locked(s);
            t0_ns = monotonic_ns();
            real_cycles = 0;
            cpu_reset(&s->cpu, mem_debug_read, &s->mem);
            sim_update_irq(s);
            s->cpu.stopped = false;  /* allow running again after reset */
            pthread_cond_broadcast(&s->step_cond);
            pthread_mutex_unlock(&s->state_lock);
            continue;
        }

        /* IRQ/NMI/reset and WAI can consume a step without fetching this opcode.
         * A software BRK/RTS policy must not intercept those events. */
        sim_update_irq(s);
        bool boundary_event = s->cpu.reset || s->cpu.jammed ||
            s->cpu._nmi_pending || (s->cpu.nmi && !s->cpu._nmi_prev) ||
            (s->cpu.irq && !(s->cpu.P & FLAG_I)) ||
            (s->cpu.waiting && !s->cpu.irq);
        /* Check breakpoints */
        uint32_t pc = cpu_program_address(&s->cpu);
        bool skip = s->skip_breakpoint_once;
        s->skip_breakpoint_once = false;
        for (int i = 0; !s->cpu.reset && !skip && i < s->n_breakpoints; i++) {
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
        if (s->cpu.stopped && !s->cpu.reset) {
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
        uint8_t opcode = 0xff;
        bool known_opcode = !boundary_event && mem_debug_try_read(&s->mem,pc,&opcode);
        bool skip_brk = s->skip_brk_once;
        s->skip_brk_once = false;
        if (known_opcode && opcode == 0x00 && s->on_brk == 1 && !skip_brk && !s->do_step) {
            s->brk_stop = true;
            s->brk_stop_pc = pc;
            s->do_step = false;
            s->paused = true;
            s->hit_breakpoint = true;
            pthread_mutex_unlock(&s->state_lock);
            goto next_iter;
        }

        /* Top-level RTS policy is an emulator convenience only.
         * Do not inject synthetic frames into a real subroutine's stack. */
        bool restart_rts = false;
        if (known_opcode && opcode == 0x60 &&
            (s->cpu.type == CPU_65816 ? s->cpu.SP == 0x01ff :
             (s->cpu.SP & 0xff) == 0xff)) {
            if (s->on_rts == 1) {
                s->do_step = false;
                s->paused = true;
                s->hit_breakpoint = true;
                pthread_mutex_unlock(&s->state_lock);
                goto next_iter;
            }
            restart_rts = true;
        }

        /* Execute one instruction */
        s->instruction_start = s->cpu;
        s->instruction_active = true;
        int cyc;
        if (restart_rts) {
            /* Emulator convenience: top-level RTS returns to bank-zero reset
             * vector; count the normal six cycles, without fetching next opcode. */
            uint8_t lo=mem_debug_read(0xfffc,&s->mem), hi=mem_debug_read(0xfffd,&s->mem);
            s->cpu.PBR=0; s->cpu.PC=(uint16_t)(lo | (hi<<8));
            s->cpu.cycles+=6; cyc=6;
        } else cyc=cpu_step(&s->cpu, mem_read, mem_write, &s->mem);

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
                pthread_mutex_lock(&s->state_lock);
                while (s->running && !s->paused && !s->do_reset && s->speed == speed &&
                       s->timing_epoch==last_epoch &&
                       (remaining_ns = deadline_ns - monotonic_ns()) > 0) {
                    /* Explicit control events wake immediately. Bound the
                     * fallback interval for direct atomic speed assignments. */
                    long delay=(long)(remaining_ns<50000000?remaining_ns:50000000);
                    struct timespec until;
                    clock_gettime(s->cond_monotonic?CLOCK_MONOTONIC:CLOCK_REALTIME,&until);
                    until.tv_nsec+=delay;
                    if (until.tv_nsec>=1000000000L) {
                        until.tv_nsec-=1000000000L; ++until.tv_sec;
                    }
                    pthread_cond_timedwait(&s->step_cond,&s->state_lock,&until);
                }
                pthread_mutex_unlock(&s->state_lock);
                int64_t now_ns = monotonic_ns();
                /* Keep normal scheduler overshoot in the next budget, but
                 * don't attempt to catch up after a long stall or pause. */
                if (s->paused || !s->running || s->do_reset || s->speed != speed || s->timing_epoch!=last_epoch ||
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
    atomic_init(&s->worker_started, false);
    atomic_init(&s->console_waiting, false);
    atomic_init(&s->paused, true);
    atomic_init(&s->do_step, false);
    atomic_init(&s->do_reset, false);
    atomic_init(&s->timing_epoch, 0);
    atomic_init(&s->hit_breakpoint, false);
    atomic_init(&s->speed, SIM_SPEED_1MHZ);
    cpu_init(&s->cpu, cpu_type);
    if (!mem_init(&s->mem, mem_size)) return false;
    if (!rb_init(&s->term_out)) goto fail_mem;
    if (!rb_init(&s->term_in)) goto fail_out;
    if (pthread_mutex_init(&s->state_lock,NULL)!=0) goto fail_in;
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr)!=0) goto fail_state;
#ifdef __linux__
    s->cond_monotonic=pthread_condattr_setclock(&attr,CLOCK_MONOTONIC)==0;
#endif
    int cond_result=pthread_cond_init(&s->step_cond,&attr);
    pthread_condattr_destroy(&attr);
    if (cond_result!=0) goto fail_state;
    if (pthread_mutex_init(&s->lifecycle_lock,NULL)!=0) goto fail_cond;
    /* Default simple I/O */
    s->simio.tx_enable = true;  s->simio.tx_addr = 0xF000;
    s->simio.rx_enable = true;  s->simio.rx_addr = 0xF001;

    return true;
fail_cond:
    pthread_cond_destroy(&s->step_cond);
fail_state:
    pthread_mutex_destroy(&s->state_lock);
fail_in:
    rb_free(&s->term_in);
fail_out:
    rb_free(&s->term_out);
fail_mem:
    mem_free(&s->mem);
    return false;
}

void sim_free(sim_t *s) {
    sim_stop(s);
    acia_tcp_close(&s->acia);
    mem_free(&s->mem);
    free(s->rom_image);
    free(s->bank_rom);
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) free(s->assembled_mask[b]);
    rb_free(&s->term_out);
    rb_free(&s->term_in);
    pthread_mutex_destroy(&s->lifecycle_lock);
    pthread_cond_destroy(&s->step_cond);
    pthread_mutex_destroy(&s->state_lock);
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
    pthread_mutex_lock(&s->lifecycle_lock);
    if (s->worker_started) {
        pthread_mutex_unlock(&s->lifecycle_lock);
        return true; /* never overwrite a live joinable handle */
    }
    pthread_mutex_lock(&s->state_lock);
    s->paused=true;
    s->do_step=false;
    s->do_reset=false;
    s->timing_epoch++;
    s->running=true;
    bool ok=pthread_create(&s->thread,NULL,sim_thread,s)==0;
    if (ok) s->worker_started=true;
    else s->running=false;
    pthread_mutex_unlock(&s->state_lock);
    pthread_mutex_unlock(&s->lifecycle_lock);
    return ok;
}

void sim_stop(sim_t *s) {
    pthread_mutex_lock(&s->lifecycle_lock);
    /* Request cancellation before contending with the fast CPU worker. */
    s->running=false;
    pthread_mutex_lock(&s->state_lock);
    s->paused=true;
    s->do_step=false;
    s->do_reset=false;
    s->timing_epoch++;
    pthread_cond_broadcast(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
    /* A blocked RX instruction wakes and finishes before the join returns. */
    if (s->worker_started) {
        pthread_join(s->thread,NULL);
        s->worker_started=false;
    }
    pthread_mutex_unlock(&s->lifecycle_lock);
}

static void pause_locked(sim_t *s) {
    s->paused = true;
    s->do_step = false;
    pthread_cond_broadcast(&s->step_cond);
    /* RX may be waiting in an instruction. A reset already requested by
     * the caller must also finish before returning a stable paused state. */
    while (s->instruction_active || (s->running && s->do_reset))
        pthread_cond_wait(&s->step_cond,&s->state_lock);
}

void sim_pause(sim_t *s) {
    s->paused=true;
    pthread_mutex_lock(&s->state_lock);
    pause_locked(s);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_resume(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    if (!s->running || !s->paused || s->instruction_active || s->cpu.jammed) {
        pthread_mutex_unlock(&s->state_lock); return;
    }
    s->skip_brk_once = s->brk_stop && s->brk_stop_pc == cpu_program_address(&s->cpu);
    s->brk_stop = false;
    s->skip_breakpoint_once = s->address_breakpoint_stop &&
        s->breakpoint_stop_pc == cpu_program_address(&s->cpu);
    s->address_breakpoint_stop = false;
    s->timing_epoch++;
    s->paused = false;
    s->hit_breakpoint = false;
    s->cpu.stopped = false;  /* clear STP halt so Run works after STP */
    pthread_cond_signal(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_step(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    if (!s->running || !s->paused || s->instruction_active || s->cpu.jammed) {
        pthread_mutex_unlock(&s->state_lock); return;
    }
    s->skip_brk_once = true;
    s->brk_stop = false;
    s->skip_breakpoint_once = true;
    s->address_breakpoint_stop = false;
    s->hit_breakpoint = false;
    s->do_step = true;
    s->timing_epoch++;
    s->paused  = false;
    pthread_cond_signal(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_reset(sim_t *s) {
    pthread_mutex_lock(&s->state_lock);
    s->timing_epoch++;
    s->do_step = false;
    if (s->running && s->worker_started) {
        s->do_reset=true;
        s->paused=false; /* preserve reset-and-run API semantics */
        pthread_cond_broadcast(&s->step_cond);
    } else {
        s->do_reset=false;
        pause_locked(s);
        sim_clear_stop_locked(s);
        cpu_reset(&s->cpu,mem_debug_read,&s->mem);
        sim_update_irq(s);
    }
    pthread_mutex_unlock(&s->state_lock);
}

bool sim_add_breakpoint(sim_t *s, uint32_t addr) {
    pthread_mutex_lock(&s->state_lock);
    bool ok = addr <= (s->cpu.type==CPU_65816?0xffffffu:0xffffu)
        && s->n_breakpoints < SIM_MAX_BREAKPOINTS;
    for(int i=0;ok && i<s->n_breakpoints;i++)
        if(s->breakpoints[i]==addr) ok=false;
    if(ok) s->breakpoints[s->n_breakpoints++]=addr;
    pthread_mutex_unlock(&s->state_lock);
    return ok;
}
void sim_prune_breakpoints(sim_t *s) {
    if(s->cpu.type==CPU_65816) return;
    int n=0;
    for(int i=0;i<s->n_breakpoints;i++)
        if(s->breakpoints[i]<=0xffff) s->breakpoints[n++]=s->breakpoints[i];
    s->n_breakpoints=n;
}
void sim_clear_stop_locked(sim_t *s) {
    s->address_breakpoint_stop=s->skip_breakpoint_once=false;
    s->brk_stop=s->skip_brk_once=false;
    s->hit_breakpoint=false;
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
    /* Dense reload may not replace independently loaded ROM files. */
    bool external_overlap=false;
    for(unsigned i=0;i<s->external_rom_count;i++)
        if(s->external_rom[i].start<image_size) external_overlap=true;
    if (image_size>s->mem.ram_size || external_overlap) {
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
    /* Dense data supersedes sparse ownership only within its own range.
       Otherwise a subsequent sparse reload would clear the new dense bytes. */
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
        uint8_t *mask=s->assembled_mask[b];
        size_t base=(size_t)b*ASM_BANK_SIZE;
        if(!mask || base>=image_size) continue;
        size_t count=image_size-base;
        if(count>=ASM_BANK_SIZE) {free(mask);s->assembled_mask[b]=NULL;}
        else {
            memset(mask,0,count/8);
            if(count%8) mask[count/8]&=(uint8_t)(0xffu<<(count%8));
        }
    }
    free(s->rom_image);
    s->rom_image=snapshot;
    s->rom_image_size=(uint32_t)s->mem.ram_size;
    if (s->bank_enable && s->bank_rom)
        memcpy(s->bank_rom,s->mem.ram+s->bank_window,s->bank_window_size);
    s->do_reset=false;
    sim_clear_stop_locked(s);
    cpu_reset(&s->cpu,mem_debug_read,&s->mem);
    sim_update_irq(s);
    pthread_mutex_lock(&s->term_out.lock);
    s->term_out.head=s->term_out.tail=0;
    pthread_mutex_unlock(&s->term_out.lock);
    pthread_mutex_lock(&s->term_in.lock);
    s->term_in.head=s->term_in.tail=0;
    pthread_mutex_unlock(&s->term_in.lock);
    pthread_mutex_unlock(&s->state_lock);
    return true;
}

/* P10h.5 — physical assembled image loading. No bus callbacks or flattening
 * of the assembly's unallocated banks. */
#define ASSEMBLED_MASK_BYTES (ASM_BANK_SIZE/8u)
static bool image_error(char *buf,size_t cap,const char *fmt,...) {
    if(buf && cap) {
        va_list ap;va_start(ap,fmt);vsnprintf(buf,cap,fmt,ap);va_end(ap);
    }
    return false;
}
static bool assembly_written(const asm_image_t *image,uint32_t address) {
    if(!image || address>0xffffffu) return false;
    const asm_bank_t *b=image->banks[address>>16];
    return b && b->written[address&0xffffu];
}
static bool external_at(const sim_t *s,uint32_t address) {
    for(unsigned i=0;i<s->external_rom_count;i++)
        if(address>=s->external_rom[i].start &&
           address-s->external_rom[i].start<s->external_rom[i].size) return true;
    return false;
}
static bool mask_has(const uint8_t *mask,unsigned off) {
    return mask && (mask[off>>3] & (1u<<(off&7u)));
}
bool sim_load_external_data(sim_t *s,uint32_t address,const uint8_t *data,size_t size,
    const asm_image_t *assembly,char *error,size_t cap) {
    if(!s || !data || !size || s->running || s->worker_started ||
       s->external_rom_count>=SIM_EXTERNAL_ROM_MAX)
        return image_error(error,cap,"Invalid external ROM load request.");
    uint32_t limit=s->cpu.type==CPU_65816?0x1000000u:0x10000u;
    if(address>=limit || size>limit-address || address>=s->mem.ram_size ||
       size>s->mem.ram_size-address)
        return image_error(error,cap,"External ROM at $%06X exceeds configured CPU/memory.",address);
    for(uint32_t i=0;i<size;i++) {
        uint32_t a=address+i;
        if(assembly_written(assembly,a) || mask_has(s->assembled_mask[a>>16],a&0xffffu))
            return image_error(error,cap,"External ROM overlaps assembled byte at $%06X.",a);
        if(external_at(s,a))
            return image_error(error,cap,"External ROM files overlap at $%06X.",a);
        if(!mem_assembly_target(&s->mem,a))
            return image_error(error,cap,"External ROM conflicts with %s at $%06X.",
                mem_assembly_target_label(&s->mem,a),a);
    }
    memmove(s->mem.ram+address,data,size);
    /* The launch path has not built its immutable ROM snapshot yet; if
       called later while stopped, update an existing snapshot too. */
    if(s->rom_image && address<s->rom_image_size && size<=s->rom_image_size-address)
        memcpy(s->rom_image+address,s->mem.ram+address,size);
    unsigned idx=s->external_rom_count++;
    s->external_rom[idx].start=address;s->external_rom[idx].size=(uint32_t)size;
    return true;
}
bool sim_load_external_rom(sim_t *s,uint32_t address,const char *path,
    const asm_image_t *assembly,char *error,size_t cap) {
    if(!s || !path || !*path || address>=s->mem.ram_size)
        return image_error(error,cap,"Invalid external ROM file or load address.");
    struct stat st;
    if(stat(path,&st)!=0 || !S_ISREG(st.st_mode))
        return image_error(error,cap,"External ROM must be a readable regular file: %.200s",path);
    FILE *f=fopen(path,"rb");
    if(!f) return image_error(error,cap,"Cannot open external ROM: %.200s",path);
    long len=-1;
    if(fseek(f,0,SEEK_END)==0) len=ftell(f);
    if(len<=0 || (uint64_t)len>s->mem.ram_size-address || fseek(f,0,SEEK_SET)!=0) {
        fclose(f);
        return image_error(error,cap,"Empty, unreadable or oversized external ROM: %.200s",path);
    }
    uint8_t *bytes=malloc((size_t)len);
    if(!bytes) {fclose(f);return image_error(error,cap,"Not enough memory for external ROM.");}
    bool ok=fread(bytes,1,(size_t)len,f)==(size_t)len && !ferror(f);
    if(ok) ok=fgetc(f)==EOF && !ferror(f);
    if(fclose(f)!=0) ok=false;
    if(ok) ok=sim_load_external_data(s,address,bytes,(size_t)len,assembly,error,cap);
    else image_error(error,cap,"Incomplete external ROM read: %.200s",path);
    free(bytes);return ok;
}

bool sim_reload_assembled(sim_t *s,const asm_image_t *image,cpu_type_t cpu,
    void (*before_reset)(void *),void *ud,char *error,size_t cap) {
    if(!s || !image) return image_error(error,cap,"No assembled image.");
    uint8_t *next[ASM_BANK_COUNT]={0};
    uint8_t *snapshot=NULL;
    bool ok=false,any=false;
    /* Stop also cancels an RX wait before we inspect or modify live memory. */
    s->paused=true;
    pthread_mutex_lock(&s->state_lock);
    pause_locked(s);
    if((cpu!=CPU_6502 && cpu!=CPU_65C02 && cpu!=CPU_65816) || cpu!=s->cpu.type) {
        image_error(error,cap,"Assembled CPU does not match the active emulator CPU.");goto done;
    }
    if(cpu==CPU_65816 && s->bank_enable) {
        image_error(error,cap,"Native 65816 cannot use the software bank window.");goto done;
    }
    if(!mem_assembly_target(&s->mem,0xfffc) || !mem_assembly_target(&s->mem,0xfffd)) {
        image_error(error,cap,"Reset vector $00FFFC-$00FFFD is not mapped to RAM/ROM.");goto done;
    }
    /* A manually changed hardware map can invalidate already loaded ROMs.
       Do not commit a new image while an accessible external ROM is hidden. */
    uint32_t limit=cpu==CPU_65816?0x1000000u:0x10000u;
    for(unsigned i=0;i<s->external_rom_count;i++) {
        uint32_t start=s->external_rom[i].start,size=s->external_rom[i].size;
        for(uint32_t off=0;off<size && start+off<limit;off++) {
            uint32_t a=start+off;
            if(!mem_assembly_target(&s->mem,a)) {
                image_error(error,cap,"External ROM conflicts with %s at $%06X.",
                    mem_assembly_target_label(&s->mem,a),a);goto done;
            }
        }
    }
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
        const asm_bank_t *bank=image->banks[b];
        if(!bank) continue;
        for(unsigned off=0;off<ASM_BANK_SIZE;off++) {
            if(!bank->written[off]) continue;
            uint32_t a=(b<<16)|off;
            if((cpu!=CPU_65816 && b) || a>=s->mem.ram_size) {
                image_error(error,cap,"Assembled address $%06X exceeds configured CPU/memory.",a);goto done;
            }
            if(external_at(s,a)) {
                image_error(error,cap,"Assembled byte overlaps external ROM at $%06X.",a);goto done;
            }
            if(!mem_assembly_target(&s->mem,a)) {
                image_error(error,cap,"Assembled byte conflicts with %s at $%06X.",
                    mem_assembly_target_label(&s->mem,a),a);goto done;
            }
            if(!next[b]) {
                next[b]=calloc(1,ASSEMBLED_MASK_BYTES);
                if(!next[b]) {image_error(error,cap,"Not enough memory for assembly masks.");goto done;}
            }
            next[b][off>>3]|=(uint8_t)(1u<<(off&7u));
            any=true;
        }
    }
    if(!any) {image_error(error,cap,"Assembly contains no written bytes.");goto done;}
    snapshot=malloc(s->mem.ram_size);
    if(!snapshot) {image_error(error,cap,"Not enough memory for ROM snapshot.");goto done;}
    if(s->rom_image) {
        size_t kept=s->rom_image_size<s->mem.ram_size?s->rom_image_size:s->mem.ram_size;
        memcpy(snapshot,s->rom_image,kept);
        memset(snapshot+kept,0,s->mem.ram_size-kept);
    } else memcpy(snapshot,s->mem.ram,s->mem.ram_size);

    /* No fallible work follows. Select bank zero only after validation.
       Retain externally loaded bytes and the old immutable ROM elsewhere. */
    if(s->bank_enable && s->bank_rom) {
        sim_bank_select(s,0);
        if(s->bank_window_size && s->bank_window+s->bank_window_size<=s->mem.ram_size)
            memcpy(snapshot+s->bank_window,s->mem.ram+s->bank_window,s->bank_window_size);
    }
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
        if(!s->assembled_mask[b] && !next[b] && !(b==0 && cpu!=CPU_65816)) continue;
        const asm_bank_t *bank=image->banks[b];
        for(unsigned off=0;off<ASM_BANK_SIZE;off++) {
            uint32_t a=(b<<16)|off;
            if(a>=s->mem.ram_size) break;
            bool written=mask_has(next[b],off);
            /* Preserve the historic flat 64 KiB reset for the 8-bit cores,
               excluding independent ROM files and hardware addresses.
               65816 reload replaces just new/previous assembly-owned bytes. */
            bool clear=mask_has(s->assembled_mask[b],off) ||
                (b==0 && cpu!=CPU_65816 && mem_assembly_target(&s->mem,a));
            if(written || (clear && !external_at(s,a))) {
                uint8_t value=written?bank->data[off]:0;
                s->mem.ram[a]=snapshot[a]=value;
            }
        }
    }
    free(s->rom_image);s->rom_image=snapshot;snapshot=NULL;
    s->rom_image_size=(uint32_t)s->mem.ram_size;
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
        free(s->assembled_mask[b]);s->assembled_mask[b]=next[b];next[b]=NULL;
    }
    if(s->bank_enable && s->bank_rom)
        memcpy(s->bank_rom,s->mem.ram+s->bank_window,s->bank_window_size);
    s->do_reset=false;s->do_step=false;s->timing_epoch++;
    sim_clear_stop_locked(s);
    if(before_reset) before_reset(ud);
    cpu_reset(&s->cpu,mem_debug_read,&s->mem);
    sim_update_irq(s);
    pthread_mutex_lock(&s->term_out.lock);
    s->term_out.head=s->term_out.tail=0;
    pthread_mutex_unlock(&s->term_out.lock);
    pthread_mutex_lock(&s->term_in.lock);
    s->term_in.head=s->term_in.tail=0;
    pthread_mutex_unlock(&s->term_in.lock);
    ok=true;
done:
    free(snapshot);
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) free(next[b]);
    pthread_mutex_unlock(&s->state_lock);
    return ok;
}

int sim_term_read(sim_t *s, char *buf, int max) {
    int n = 0;
    char c;
    while (n < max && rb_pop(&s->term_out, &c)) buf[n++] = c;
    return n;
}

void sim_term_write(sim_t *s, char ch) {
    pthread_mutex_lock(&s->state_lock);
    if (rb_push(&s->term_in,ch) && s->console_waiting)
        pthread_cond_broadcast(&s->step_cond);
    pthread_mutex_unlock(&s->state_lock);
}

void sim_term_out_push(sim_t *s, char ch) {
    rb_push(&s->term_out, ch);
}

int sim_term_in_pop(sim_t *s, char *ch) {
    return rb_pop(&s->term_in, ch);
}

void sim_get_cpu(sim_t *s, cpu_state_t *out) {
    pthread_mutex_lock(&s->state_lock);
    *out = s->instruction_active ? s->instruction_start : s->cpu;
    pthread_mutex_unlock(&s->state_lock);
}
