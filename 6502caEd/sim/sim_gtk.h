#pragma once
/* sim_gtk.h — GTK4 simulator window
 * Opens as a child window of the main editor.
 * Integrates: terminal display, register panel, VIA panels, ACIA status.
 */
#include <gtk/gtk.h>
#include "sim.h"
#include "via.h"
#include "acia.h"
#include "simcfg.h"

#include "simprofile.h"
#include "lcd_gtk.h"
#include "sd_gtk.h"

typedef struct sim_win_t sim_win_t;  /* forward declaration */

#define DISASM_LINES 16        /* lines shown in disassembly view */

/* ---------------------------------------------------------------------------
 * Per-VIA UI state
 * ------------------------------------------------------------------------- */
typedef struct {
  via_t *via;
  GtkWidget *port_lbl[2][8]; /* [port 0=A,1=B][bit 0..7] */
  GtkWidget *t1_lbl, *t2_lbl, *ifr_lbl;
  GtkWidget *btn[2][8]; /* toggle buttons for input bits */
  /* CA1, CA2, CB1, CB2 — actual input/output pin levels */
  GtkWidget *control_btn[4];
} via_ui_t;

/* ---------------------------------------------------------------------------
 * Full simulator window state
 * ------------------------------------------------------------------------- */
struct sim_win_t {
  GtkWidget *window;
  GtkWidget *tv; /* terminal GtkTextView */
  GtkTextBuffer *tbuf;
  GtkTextMark *tend; /* mark at end of terminal buffer */
  int term_col;      /* current column for word wrap */
  console_cursor_t console_cursor;
  GtkWidget *cursor_overlay, *cursor_mode_dropdown, *console_wait_label;
  bool cursor_wanted;
  gint64 cursor_epoch;

  /* Toolbar buttons */
  GtkWidget *btn_run, *btn_stop, *btn_step, *btn_reset, *btn_reload;

  /* Active memory map profile */
  simprofile_t profile;

  /* Project directory for profile discovery */
  char project_dir[512];

  /* Back-pointer to app state for ROM reload */
  void *app_state; /* AppState* — opaque to avoid circular include */
  const asm_image_t *pending_assembly; /* owner retained on GtkWindow */
  cpu_type_t pending_cpu;
  bool pending_source_6502u;

  /* Behaviour dropdowns */
  GtkWidget *dd_cpu;
  GtkWidget *dd_profile; /* profile selector dropdown */
  GtkWidget *dd_on_rts;
  GtkWidget *dd_on_brk;

  /* Register labels */
  GtkWidget *lbl_pc, *lbl_a, *lbl_x, *lbl_y, *lbl_sp, *lbl_p;
  GtkWidget *lbl_bank; /* bank register (6502/65C02 banking) */
  GtkWidget *lbl_flags[8];
  GtkWidget *lbl_cycles, *lbl_native;

  /* Breakpoint entry + list */
  GtkWidget *bp_entry;
  GtkWidget *bp_list; /* GtkListBox */

  /* Disassembly labels */
  GtkWidget *disasm_labels[DISASM_LINES];

  /* VIA panels */
  via_ui_t via_ui[2];

  /* ACIA panel */
  GtkWidget *lbl_acia_settings;
  GtkWidget *lbl_acia_cpb; /* cycles per bit */
  GtkWidget *lbl_acia_conn;
  GtkWidget *chk_acia_tx_fault;
  GtkWidget *dd_acia_model;
  bool acia_controls_sync;
  GtkWidget *lbl_acia_transport;
  GtkWidget *dd_acia_transport;
  GtkWidget *entry_acia_device;
  GtkWidget *entry_acia_tcp_address;
  uint64_t hardware_profile_generation;
  uint64_t acia_request_generation;
  GtkWidget *spin_acia_port;
  GtkWidget *btn_acia_disconnect;
  GtkWidget *btn_acia_stop_listening;

  /* Speed info label — shows warning when visual updates are skipped */
  GtkWidget *lbl_speed_info;

  /* VIA output snapshot — used to detect changes at high speed */
  struct {
    uint8_t pa_out, pb_out, ddra, ddrb;
    uint8_t ifr, control;
  } via_snap[2];
  unsigned via_refresh_divider; /* periodic counter/pin display at high speed */

  /* Eight-byte debugger memory editor (GUI state; memory access is locked). */
  GtkWidget *mini_address, *mini_go, *mini_bytes[128], *mini_write, *mini_status;
  uint32_t mini_base;
  unsigned mini_mask;
  GtkWidget *mini_rows[32], *mini_ascii[32], *mini_prev, *mini_next;
  bool mini_pending[128];
  bool mini_sync, mini_dirty;
  char mini_message[128];

  /* Simulator state */
  sim_t sim;
  simcfg_t cfg;
  guint update_timer;
  bool closing;
  bool disasm_refresh_pending;

  /* Per-ROM-range userdata for IO dispatch callbacks */
  struct {
    sim_win_t *w;
    int        idx; /* index into w->profile.rom[] */
  } rom_ud[PROFILE_ROM_MAX];

  /* LCD emulation */
  lcd_ui_t lcd_ui;
  GtkWidget *lcd_panel_widget;  /* outer panel box — show/hide on enable/disable */
  GtkWidget *via_panels[2];    /* Construct once, show/hide per profile. */
  GtkWidget *acia_panel_widget;
  GtkWidget *peripheral_row;
  GtkWidget *sd_panel_widget;   /* SD card panel — show/hide on enable/disable */
  GtkWidget *bottom_col_mid;    /* middle column (LCD+SD) */
  GtkWidget *bottom_col_sep;    /* separator before middle column */
  GtkWidget *bottom_mid_sep;    /* separator between LCD and SD */

  /* SD card emulation */
  sd_ui_t    sd_ui;
  GSimpleAction *speed_action; /* owned by window action group */
  bool       embedded_profile_active; /* true when [src] embedded profile is loaded */
  GtkWidget *chk_stp_db;             /* $DB=STP checkbox — hidden for 65C02/65816 */

  /* IO memory regions route back here */
  /* (via/acia callbacks need sim_win_t*) */
};


/* Create the simulator window. parent is the main app window.
 * cfg is used to configure the simulator on first open.
 * Returns the window widget (already shown). */
sim_win_t *sim_win_create(GtkWindow *parent,const simcfg_t *cfg,gboolean dark_mode,
    const asm_image_t *image);
/* Transfers one retained image owner reference to the window. GTK-thread only. */
void sim_win_queue_assembly(sim_win_t *w,const asm_image_t *image,cpu_type_t cpu,
    bool source_6502u,gpointer owner,GDestroyNotify release_owner);

/* Destroy simulator window and stop emulation */
void sim_win_destroy(sim_win_t *w);
bool sim_win_prepare_close(sim_win_t *w);

/* Called from main GTK idle/timer to refresh UI */
gboolean sim_win_update(gpointer ud);  /* ud = sim_win_t* */

/* Send a keypress to the emulator terminal */
void sim_win_send_key(sim_win_t *w, char ch);

/* Accessors for main.c to attach data to simulator window */
GtkWidget *sim_win_get_window(sim_win_t *w);
void       sim_win_set_disasm_undoc(sim_win_t *w, bool enabled);
void       sim_win_set_hardware_security(sim_win_t *w, bool suppress);
/* Continues the profile consent sequence after an SD write decision. */
void       sim_win_request_profile_acia(sim_win_t *w);
void       sim_win_set_app_state(sim_win_t *w, void *app_state);
void       sim_win_set_project_dir(sim_win_t *w, const char *dir);
