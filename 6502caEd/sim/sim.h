#pragma once
#include "cpu.h"
#include "mem.h"
#include "via.h"
#include "acia.h"
#include "../core/asm.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <pthread.h>

/* ---------------------------------------------------------------------------
 * Simulator speed modes
 * ------------------------------------------------------------------------- */
typedef enum {
    SIM_SPEED_2MHZ   = 0,   /* genuine 2MHz throttled */
    SIM_SPEED_1MHZ   = 1,
    SIM_SPEED_512KHZ = 2,
    SIM_SPEED_128KHZ = 3,
    SIM_SPEED_32KHZ  = 4,
    SIM_SPEED_8KHZ   = 5,
    SIM_SPEED_2KHZ   = 6,
    SIM_SPEED_512HZ  = 7,
    SIM_SPEED_128HZ  = 8,
    SIM_SPEED_32HZ   = 9,
    SIM_SPEED_8HZ    = 10,
    SIM_SPEED_2HZ    = 11,
    SIM_SPEED_1HZ    = 12,
    SIM_SPEED_MAX    = 13,  /* uncapped — run as fast as host allows */
    /* Append new modes to preserve all existing sim.cfg numeric values. */
    SIM_SPEED_4MHZ   = 14,
    SIM_SPEED_8MHZ   = 15,
    SIM_SPEED_12MHZ  = 16,
    SIM_SPEED_6MHZ   = 17,
    SIM_SPEED_10MHZ  = 18,
    SIM_SPEED_16MHZ  = 19,
    SIM_SPEED_1KHZ   = 20,
    SIM_SPEED_4KHZ   = 21,
    SIM_SPEED_16KHZ  = 22,
    SIM_SPEED_64KHZ  = 23,
    SIM_SPEED_256KHZ = 24,
    SIM_SPEED_4HZ    = 25,
    SIM_SPEED_16HZ   = 26,
    SIM_SPEED_64HZ   = 27,
    SIM_SPEED_256HZ  = 28,
    SIM_SPEED_COUNT  = 29,
} sim_speed_t;

/* Clock rate in Hz; zero means MAX. Invalid values fall back to 1 MHz. */
long sim_speed_hz(sim_speed_t speed);

/* ---------------------------------------------------------------------------
 * Simple I/O ports (single-address terminal in/out)
 * ------------------------------------------------------------------------- */
typedef struct {
    bool     tx_enable;
    uint32_t tx_addr;    /* write A → terminal */
    bool     rx_enable;
    uint32_t rx_addr;    /* read → wait for keypress, return in A */
    bool status_enable;
    uint32_t status_addr; /* optional read-only, bit0 RX ready, bit1 TX room */
} simio_cfg_t;
enum { SIM_CONSOLE_RX_READY=1, SIM_CONSOLE_TX_READY=2 };

/* ---------------------------------------------------------------------------
 * Terminal I/O ring buffers (thread-safe)
 * ------------------------------------------------------------------------- */
#define SIM_TERM_BUF 4096
typedef struct {
    char     buf[SIM_TERM_BUF];
    int      head, tail;
    pthread_mutex_t lock;
} sim_ringbuf_t;

/* ---------------------------------------------------------------------------
 * Simulator state
 * ------------------------------------------------------------------------- */
typedef struct {
    cpu_state_t  cpu;
    mem_t        mem;
    _Atomic(sim_speed_t) speed;
    simio_cfg_t  simio;

    /* Run state */
    atomic_bool running;
    atomic_bool paused;
    atomic_bool do_step;   /* single-step request */
    atomic_bool do_reset;
    atomic_uint_fast64_t timing_epoch; /* new run/step cancels old throttle budget */

    /* Terminal I/O */
    sim_ringbuf_t term_out;  /* CPU → terminal display */
    sim_ringbuf_t term_in;   /* keypress → CPU */
    atomic_bool console_waiting; /* worker blocked on an empty RX queue */

    /* Breakpoints */
#define SIM_MAX_BREAKPOINTS 32
    uint32_t breakpoints[SIM_MAX_BREAKPOINTS];
    int      n_breakpoints;
    atomic_bool hit_breakpoint;
    bool address_breakpoint_stop; /* true only for an address breakpoint */
    bool skip_breakpoint_once;    /* consumed before executing one instruction */
    uint32_t breakpoint_stop_pc;
    cpu_state_t instruction_start; /* last boundary during blocking input */
    bool brk_stop;
    uint32_t brk_stop_pc;
    bool skip_brk_once;
    bool instruction_active;      /* state_lock protected, including RX wait */

    /* Peripherals — ticked per CPU cycle in sim thread */
    via_t        via[2];
    bool         via_enable[2];
    acia_t       acia;
    bool         acia_enable;

    /* Banking (6502/65C02) */
    bool         bank_enable;
    uint32_t     bank_addr;     /* IO address that selects bank */
    uint8_t      bank_reg;      /* current bank register value */
    uint8_t     *bank_rom;      /* full banked ROM (n * 65536 bytes) */
    uint32_t     bank_rom_size; /* total size of bank_rom */
    uint32_t     bank_window;   /* start of banked window in CPU space */
    uint32_t     bank_window_size; /* size of banked window */

    /* ROM image snapshot — immutable copy of mem.ram taken after the binary
     * is loaded.  Used by ROM range reads when rw_state=0 so that shadow
     * writes to mem.ram don't corrupt what the CPU reads back as ROM. */
    uint8_t     *rom_image;     /* heap copy of mem.ram at load time */
    uint32_t     rom_image_size;
    /* Per-bank bitsets retain only addresses owned by the previous assembly.
     * External ROM file ranges remain reserved across reloads. */
    uint8_t *assembled_mask[ASM_BANK_COUNT];
#define SIM_EXTERNAL_ROM_MAX 4
    struct { uint32_t start,size; } external_rom[SIM_EXTERNAL_ROM_MAX];
    unsigned external_rom_count;

    /* RTS/BRK behaviour (copied from simcfg) */
    int on_rts;   /* 0=push-reset-vector, 1=halt */
    int on_brk;   /* 0=normal, 1=halt */

    /* Optional per-cycle tick callback — used for LCD timing */
    void (*tick_cb)(void *ud);
    void  *tick_ud;

    /* Thread */
    pthread_t       thread;
    atomic_bool worker_started;  /* joinable handle, independent of pthread_t representation */
    pthread_mutex_t lifecycle_lock; /* serialises start/stop and the join */
    pthread_mutex_t state_lock;
    pthread_cond_t  step_cond;
    bool cond_monotonic; /* Linux uses monotonic absolute timed waits */
} sim_t;

/* ---------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */
bool sim_init(sim_t *s, cpu_type_t cpu_type, size_t mem_size);
void sim_free(sim_t *s);
/* Call while stopped or holding state_lock. */
bool sim_bank_configure(sim_t *s, uint32_t window, uint32_t size, unsigned count);
bool sim_bank_select(sim_t *s, unsigned bank);
bool sim_bank_load_file(sim_t *s, unsigned bank, uint32_t address, const char *path);

/* Recompute VIA1 | VIA2 | ACIA IRQ, ignoring disabled devices.
 * Caller must hold state_lock or have stopped/not started the worker. */
void sim_update_irq(sim_t *s);

enum {
    SIM_HW_VIA1 = 1u, SIM_HW_VIA2 = 2u, SIM_HW_ACIA = 4u,
    SIM_HW_SD = 8u, SIM_HW_LCD = 16u,
    SIM_HW_ALL = SIM_HW_VIA1 | SIM_HW_VIA2 | SIM_HW_ACIA | SIM_HW_SD | SIM_HW_LCD
};
/* Reset selected enabled core devices without touching CPU or memory.
 * Caller must pause the worker and hold state_lock. */
void sim_reset_hardware_locked(sim_t *s, unsigned mask);

/* Start one emulator thread, initially paused; repeated starts are harmless. */
bool sim_start(sim_t *s);

/* Stop and join the thread, leaving it paused. Repeated stops are harmless.
 * Do not call start/stop/free from a worker callback; free requires no other callers. */
void sim_stop(sim_t *s);

/* Pause / resume. Resume requires a running worker. */
void sim_pause(sim_t *s);
void sim_resume(sim_t *s);

/* Single step (must be paused first) */
void sim_step(sim_t *s);

/* Reset and run if the worker is active; otherwise reset synchronously
 * and stay paused. The GTK Reset button retains its paused-reset behaviour. */
void sim_reset(sim_t *s);

/* Breakpoints */
bool sim_add_breakpoint(sim_t *s, uint32_t addr);
/* Remove addresses unsupported by current CPU; caller holds lock or worker stopped. */
void sim_prune_breakpoints(sim_t *s);
/* Clear debugger stop bookkeeping; caller holds lock or worker stopped. */
void sim_clear_stop_locked(sim_t *s);
void sim_clear_breakpoints(sim_t *s);

/* Install exact TX/RX addresses into a newly built memory map.
 * Caller holds state_lock or has stopped the worker. */
bool sim_map_console(sim_t *s, simio_cfg_t cfg);

/* Pause at an instruction boundary, replace RAM and immutable ROM snapshot,
 * reset CPU, keep paused. Other banks beyond image_size are preserved.
 * Reject external-ROM overlap; dense bytes supersede sparse ownership. */
bool sim_reload_rom(sim_t *s, const uint8_t *image, size_t image_size);

/* Load additional physical ROM files before starting the worker. Reject
 * overlap with the assembly, other external files, or device registers. */
bool sim_load_external_rom(sim_t *s,uint32_t address,const char *path,
    const asm_image_t *assembly,char *error,size_t error_cap);
bool sim_load_external_data(sim_t *s,uint32_t address,const uint8_t *data,size_t size,
    const asm_image_t *assembly,char *error,size_t error_cap);
/* Load/reload assembled physical addresses without bus IO. CPU type must
 * match. Validation and allocation precede commit at a paused instruction
 * boundary. Optional profile-reset callback runs under lock before vector
 * fetch, on success only. Failure preserves memory and ROM snapshots. */
bool sim_reload_assembled(sim_t *s,const asm_image_t *image,cpu_type_t cpu,
    void (*before_reset)(void *),void *ud,char *error,size_t error_cap);

/* Terminal I/O — safe to call from any thread. Do not hold state_lock
 * when calling sim_term_write (it wakes the blocking RX instruction). */
int  sim_term_read (sim_t *s, char *buf, int max);   /* read output from CPU */
void sim_term_write(sim_t *s, char ch);              /* send key to CPU */

/* Pop a byte from terminal input (keypress→CPU), returns 1 if got one */
int sim_term_in_pop(sim_t *s, char *ch);

/* Push a byte directly to terminal output (CPU→display) */
void sim_term_out_push(sim_t *s, char ch);

/* Get a snapshot of CPU state (thread-safe copy) */
void sim_get_cpu(sim_t *s, cpu_state_t *out);
