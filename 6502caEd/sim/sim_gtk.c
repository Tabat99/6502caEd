/* sim_gtk.c — GTK4 simulator window
 *
 * Layout:
 *   ┌─ toolbar: Run / Stop / Step / Reset ──────────────────────────┐
 *   ├─ left pane (terminal) ──┬─ right pane (registers/debug) ──────┤
 *   │  scrolled text view     │  register grid                      │
 *   │                         │  flags row                          │
 *   │                         │  cycle counter                      │
 *   │                         │  breakpoints                        │
 *   │                         │  disassembly list                   │
 *   ├─────────────────────────┴─────────────────────────────────────┤
 *   │  VIA1 panel │ VIA2 panel │ ACIA panel                         │
 *   └────────────────────────────────────────────────────────────────┘
 */
#include "sim_gtk.h"
#include "assembled_profile.h"
#include "cpu.h"
#include "lcd_warning_gtk.h"
#include "lcd_rom_gtk.h"
#include "mini_memory_gtk.h"
#include "debugger.h"
#include "simprofile.h"
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>


/* ---------------------------------------------------------------------------
 * Colours for VIA port bit indicators
 * ------------------------------------------------------------------------- */
#define CSS_SIM                                                                \
  "label.bit-high  { background: #2d7a2d; color: #e8ffe8; "                    \
  "                  border-radius: 4px; padding: 2px 5px; "                   \
  "                  font-family: monospace; font-size: 11px; }\n"             \
  "label.bit-low   { background: #7a2d2d; color: #ffe8e8; "                    \
  "                  border-radius: 4px; padding: 2px 5px; "                   \
  "                  font-family: monospace; font-size: 11px; }\n"             \
  "label.bit-input { background: #444; color: #aaa; "                          \
  "                  border-radius: 4px; padding: 2px 5px; "                   \
  "                  font-family: monospace; font-size: 11px; }\n"             \
  "label.reg-val   { font-family: monospace; font-size: 13px; "                \
  "                  font-weight: bold; }\n"                                   \
  "label.reg-name  { font-family: monospace; font-size: 11px; "                \
  "                  color: #888; }\n"                                         \
  "label.flag-set  { font-family: monospace; font-weight: bold; "              \
  "                  color: #6af; }\n"                                         \
  "label.flag-clr  { font-family: monospace; color: #555; }\n"                 \
  "label.pc-label  { font-family: monospace; font-size: 14px; "                \
  "                  font-weight: bold; color: #fa0; }\n"                      \
  "textview.terminal { font-family: monospace; font-size: 13px; "              \
  "                    background: #0a0a0a; color: #d0d0d0; }\n"               \
  ".sim-section    { border: 1px solid #333; border-radius: 4px; "             \
  "                  padding: 4px; margin: 2px; }\n"                           \
  "label.section-title { font-size: 10px; color: #666; "                       \
  "                      font-weight: bold; }\n"                               \
  "label.acia-conn  { color: #2d7; font-weight: bold; }\n"                     \
  "label.acia-disc  { color: #744; }\n"                                        \
  "label.speed-warn { font-family: monospace; font-size: 11px; font-weight: "  \
  "bold; color: #f80; background: rgba(255,136,0,0.15); border-radius: 4px; "  \
  "padding: 2px 6px; min-width: 220px; }\n"

#define UPDATE_INTERVAL_MS 100 /* UI refresh rate */
/* Types and sim_win_t struct defined in sim_gtk.h */

/* ---------------------------------------------------------------------------
 * LCD GTK rendering — inlined from lcd_gtk.c
 * ------------------------------------------------------------------------- */
/* lcd_gtk.c — GTK4 rendering for HD44780 LCD emulation */

/* -------------------------------------------------------------------------
 * Drawing constants
 * ------------------------------------------------------------------------- */
#define LCD_PIX_W 3      /* pixels per LCD dot (embedded) */
#define LCD_PIX_H 4      /* pixels per LCD dot (embedded) */
#define LCD_PIX_W_POP 5  /* pixels per LCD dot (pop-out) */
#define LCD_PIX_H_POP 7  /* pixels per LCD dot (pop-out) */
#define LCD_GAP_X 1      /* gap between pixels horizontally */
#define LCD_GAP_Y 1      /* gap between pixels vertically */
#define LCD_CELL_PAD_X 2 /* padding between characters horizontally */
#define LCD_CELL_PAD_Y 4 /* padding between characters vertically */
#define LCD_MARGIN 6     /* outer margin */

/* LCD green background and pixel colours */
static const double LCD_BG_R = 0.13, LCD_BG_G = 0.37, LCD_BG_B = 0.13;
static const double LCD_ON_R = 0.07, LCD_ON_G = 0.15, LCD_ON_B = 0.07;
static const double LCD_OFF_R = 0.17, LCD_OFF_G = 0.47, LCD_OFF_B = 0.17;

/* -------------------------------------------------------------------------
 * Read a single pin from the VIA output state
 * Returns 0 or 1
 * ------------------------------------------------------------------------- */
static int read_pin(struct sim_win_t *w, const lcd_pin_t *pin) {
  via_t *v = &w->sim.via[pin->via - 1];
  uint8_t out = (pin->port == 0) ? via_get_pa_out(v) : via_get_pb_out(v);
  return (out >> pin->bit) & 1;
}

/* Read 8-bit data bus (or 4-bit nibble for 4-bit mode) from VIA pins */
static uint8_t read_data_pins(struct sim_win_t *w) {
  lcd_cfg_t *cfg = &w->lcd_ui.cfg;
  int nbits = (cfg->bus_width == 4) ? 4 : 8;
  uint8_t val = 0;
  for (int i = 0; i < nbits; i++) {
    if (read_pin(w, &cfg->data[i]))
      val |= (1 << i);
  }
  return val;
}

/* Write a pin back to the VIA input (for read operations from LCD) */
static void write_pin(struct sim_win_t *w, const lcd_pin_t *pin, int value) {
  via_t *v = &w->sim.via[pin->via - 1];
  uint8_t mask = (uint8_t)(1 << pin->bit);
  uint8_t cur = (pin->port == 0) ? v->PA_in : v->PB_in;
  if (value)
    cur |= mask;
  else
    cur &= ~mask;
  if (pin->port == 0)
    via_set_pa(v, cur);
  else
    via_set_pb(v, cur);
}

/* Write the data bus back to VIA input pins (for LCD→CPU reads) */
static void write_data_pins(struct sim_win_t *w, uint8_t val) {
  lcd_cfg_t *cfg = &w->lcd_ui.cfg;
  int nbits = (cfg->bus_width == 4) ? 4 : 8;
  for (int i = 0; i < nbits; i++)
    write_pin(w, &cfg->data[i], (val >> i) & 1);
}

/* -------------------------------------------------------------------------
 * E-strobe detection and LCD command dispatch
 * ------------------------------------------------------------------------- */
void lcd_ui_via_changed(struct sim_win_t *w, int via_idx) {
  lcd_ui_t *ui = &w->lcd_ui;
  if (!ui->cfg.enabled)
    return;

  /* Check if the E pin belongs to this VIA */
  if (ui->cfg.e.via - 1 != via_idx)
    return;

  bool e_now = read_pin(w, &ui->cfg.e) != 0;

  bool rs = read_pin(w, &ui->cfg.rs) != 0;
  bool rw = read_pin(w, &ui->cfg.rw) != 0;

  /* Real HD44780 read timing:
   * When RW=1, the LCD drives DB0-DB7 while E is high.  The CPU/VIA
   * must therefore be able to read the data bus before E falls.
   *
   * Minimal simulator fix: on E rising edge, pre-drive the VIA input
   * pins with the LCD read value.  The existing falling-edge strobe is
   * kept below so read-side effects still occur at the end of the E
   * pulse, while writes continue to latch on E falling edge as before.
   */
  if (!ui->e_last && e_now && rw) {
    uint8_t result = lcd_read_pins(&ui->lcd, rs, ui->cfg.bus_width);
    write_data_pins(w, result);
  }

  /* Detect falling edge of E — write data is latched on E↓ */
  if (ui->e_last && !e_now) {
    uint8_t data = rw ? 0 : read_data_pins(w);
    /* An eight-wire connection can run the controller in 4-bit mode.
     * lcd_strobe expects a nibble in bits 0..3 in that mode. Select
     * physical D4..D7, rather than mistaking D0..D3 for the nibble.
     * Decide before the strobe: this transfer may change bus_8bit. */
    if (!rw && ui->cfg.bus_width == 8 && !ui->lcd.bus_8bit)
      data >>= 4;

    bool busy = false;
    uint64_t previous_warning = ui->lcd.warning_sequence;
    (void)lcd_strobe(&ui->lcd, rs, rw, data, &busy);
    lcd_warning_maybe_pause(w, previous_warning);
    /* Keep the value driven at E rising until the next read. */
  }
  ui->e_last = e_now;
}

/* -------------------------------------------------------------------------
 * Drawing
 * ------------------------------------------------------------------------- */
static void draw_lcd(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                     gpointer ud) {
  struct sim_win_t *w = (struct sim_win_t *)ud;
  lcd_ui_t *ui = &w->lcd_ui;
  /* Render a coherent snapshot while the CPU updates the live LCD. */
  pthread_mutex_lock(&w->sim.state_lock);
  lcd_t snapshot = ui->lcd;
  bool enabled = ui->cfg.enabled;
  pthread_mutex_unlock(&w->sim.state_lock);
  lcd_t *lcd = &snapshot;
  int cols = lcd->cols;
  int rows = lcd->rows;
  bool popout = (GTK_WIDGET(area) == ui->popout_drawing);

  int pw = popout ? LCD_PIX_W_POP : LCD_PIX_W;
  int ph = popout ? LCD_PIX_H_POP : LCD_PIX_H;

  /* Character cell: five columns and eight or eleven dot rows. */
  int cell_w = 5 * (pw + LCD_GAP_X) - LCD_GAP_X + LCD_CELL_PAD_X;
  int dots = lcd_dot_rows(lcd);
  int cell_h = dots * (ph + LCD_GAP_Y) - LCD_GAP_Y + LCD_CELL_PAD_Y;

  int total_h = LCD_MARGIN * 2 + rows * cell_h;

  /* Background — fill full allocated widget area to avoid border artifacts */
  /* Visual status cue, not a model of a physical backlight circuit. */
  bool lit = enabled && lcd->initialised;
  double light = lit ? 1.0 : 0.28;
  cairo_set_source_rgb(cr, LCD_BG_R * light, LCD_BG_G * light,
                       LCD_BG_B * light);
  cairo_rectangle(cr, 0, 0, width, height);
  cairo_fill(cr);

  if (!enabled) {
    /* Show "LCD disabled" message */
    cairo_set_source_rgb(cr, LCD_OFF_R, LCD_OFF_G, LCD_OFF_B);
    cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                           CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, LCD_MARGIN, total_h / 2);
    cairo_show_text(cr, "LCD disabled");
    return;
  }

  /* Draw each character */
  for (int row = 0; row < rows; row++) {
    for (int col = 0; col < cols; col++) {
      uint8_t pixels[LCD_DOT_ROWS_MAX];
      lcd_get_cell(lcd, col, row, pixels);

      int cx = LCD_MARGIN + col * cell_w;
      int cy = LCD_MARGIN + row * cell_h;

      for (int py = 0; py < dots; py++) {
        for (int px = 0; px < 5; px++) {
          bool on = (pixels[py] >> (4-px)) & 1;

          double r = (on ? LCD_ON_R : LCD_OFF_R) * light;
          double g = (on ? LCD_ON_G : LCD_OFF_G) * light;
          double b = (on ? LCD_ON_B : LCD_OFF_B) * light;

          cairo_set_source_rgb(cr, r, g, b);
          cairo_rectangle(cr, cx + px * (pw + LCD_GAP_X),
                          cy + py * (ph + LCD_GAP_Y), pw, ph);
          cairo_fill(cr);
        }
      }
    }
  }
}

/* -------------------------------------------------------------------------
 * Pop-out window
 * ------------------------------------------------------------------------- */
static void on_popout_close(GtkWindow *win, gpointer ud) {
  (void)win;
  struct sim_win_t *w = (struct sim_win_t *)ud;
  w->lcd_ui.popout_win = NULL;
  w->lcd_ui.popout_drawing = NULL;
}

static void on_popout_clicked(GtkButton *btn, gpointer ud) {
  (void)btn;
  struct sim_win_t *w = (struct sim_win_t *)ud;
  lcd_ui_t *ui = &w->lcd_ui;

  if (ui->popout_win) {
    gtk_window_present(GTK_WINDOW(ui->popout_win));
    return;
  }

  GtkWidget *win = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(win), "LCD Display");
  gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(w->window));
  gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);
  gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

  /* Match dark/light */
  if (gtk_widget_has_css_class(w->window, "dark"))
    gtk_widget_add_css_class(win, "dark");

  pthread_mutex_lock(&w->sim.state_lock);
  int cols = ui->lcd.cols;
  int rows = ui->lcd.rows;
  int dots = lcd_dot_rows(&ui->lcd);
  pthread_mutex_unlock(&w->sim.state_lock);
  int cell_w = 5 * (LCD_PIX_W_POP + LCD_GAP_X) - LCD_GAP_X + LCD_CELL_PAD_X;
  int cell_h = dots * (LCD_PIX_H_POP + LCD_GAP_Y) - LCD_GAP_Y + LCD_CELL_PAD_Y;
  int tw = LCD_MARGIN * 2 + cols * cell_w;
  int th = LCD_MARGIN * 2 + rows * cell_h;

  GtkWidget *da = gtk_drawing_area_new();
  gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(da), tw);
  gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(da), th);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(da), draw_lcd, w, NULL);
  gtk_window_set_child(GTK_WINDOW(win), da);

  ui->popout_win = win;
  ui->popout_drawing = da;

  g_signal_connect(win, "destroy", G_CALLBACK(on_popout_close), w);
  gtk_window_present(GTK_WINDOW(win));
}

/* -------------------------------------------------------------------------
 * Strict mode toggle
 * ------------------------------------------------------------------------- */
static void on_strict_toggled(GtkCheckButton *btn, gpointer ud) {
  struct sim_win_t *w = (struct sim_win_t *)ud;
  bool strict = gtk_check_button_get_active(btn);
  pthread_mutex_lock(&w->sim.state_lock);
  w->lcd_ui.cfg.strict = strict;
  lcd_set_strict(&w->lcd_ui.lcd, strict);
  pthread_mutex_unlock(&w->sim.state_lock);
}

/* -------------------------------------------------------------------------
 * Panel creation
 * ------------------------------------------------------------------------- */
/* Resize the embedded LCD drawing area to match current cols/rows */
static const struct { int cols, rows; } lcd_sizes[] = {
    {20,4},{16,2},{8,1},{16,1},{20,1},{40,1},{8,2},{20,2},{40,2},{16,4}
};
static const char *lcd_size_names[] = {
    "20x4","16x2","8x1","16x1","20x1","40x1","8x2","20x2","40x2","16x4","Profile size",NULL
};
static guint lcd_size_index(int cols,int rows) {
  for (guint i=0;i<G_N_ELEMENTS(lcd_sizes);i++)
    if(lcd_sizes[i].cols==cols && lcd_sizes[i].rows==rows) return i;
  return G_N_ELEMENTS(lcd_sizes);
}
static void on_lcd_size_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  struct sim_win_t *w = ud;
  lcd_ui_t *ui = &w->lcd_ui;
  guint sel = gtk_drop_down_get_selected(dd);
  if(sel >= G_N_ELEMENTS(lcd_sizes)) return;
  int cols=lcd_sizes[sel].cols, rows=lcd_sizes[sel].rows;
  pthread_mutex_lock(&w->sim.state_lock);
  if(ui->lcd.cols != cols || ui->lcd.rows != rows) {
    ui->cfg.cols=cols; ui->cfg.rows=rows;
    /* Reset controller state but preserve ROM choice and custom ROM bytes. */
    ui->lcd.cols=cols; ui->lcd.rows=rows;
    lcd_reset(&ui->lcd);
    ui->e_last=false;
  }
  pthread_mutex_unlock(&w->sim.state_lock);
  lcd_ui_update(w);
}

GtkWidget *lcd_ui_create(struct sim_win_t *w) {
  lcd_ui_t *ui = &w->lcd_ui;
  lcd_cfg_t *cfg = &ui->cfg;

  /* Initialise LCD core */
  lcd_init(&ui->lcd, cfg->cols, cfg->rows,
           ui->lcd.cpu_hz ? ui->lcd.cpu_hz : 1000000);
  lcd_set_rom(&ui->lcd, cfg->rom);
  lcd_set_strict(&ui->lcd, cfg->strict);
  ui->lcd.is_4bit_iface = (cfg->bus_width == 4);
  ui->e_last = false;

  /* Outer panel */
  GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_add_css_class(panel, "sim-section");
  ui->panel = panel;

  /* Header row */
  GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  GtkWidget *title = gtk_label_new("LCD");
  gtk_widget_add_css_class(title, "section-title");
  gtk_widget_set_hexpand(title, TRUE);
  gtk_widget_set_halign(title, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(hdr), title);

  /* Mode label */
  char mode_str[64];
  snprintf(mode_str, sizeof(mode_str), "%dx%d  %d-bit  %s", cfg->cols,
           cfg->rows, cfg->bus_width, cfg->strict ? "Strict" : "Permissive");
  GtkWidget *lbl = gtk_label_new(mode_str);
  gtk_widget_add_css_class(lbl, "reg-name");
  gtk_box_append(GTK_BOX(hdr), lbl);
  ui->lbl_mode = lbl;

  /* Strict toggle */
  GtkWidget *chk = gtk_check_button_new_with_label("Strict timing");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(chk), cfg->strict);
  gtk_widget_add_css_class(chk, "reg-name");
  g_signal_connect(chk, "toggled", G_CALLBACK(on_strict_toggled), w);
  gtk_box_append(GTK_BOX(hdr), chk);
  ui->btn_strict = chk;

  /* Size toggle dropdown */
  GtkWidget *dd_size =
      gtk_drop_down_new_from_strings(lcd_size_names);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_size),
                             lcd_size_index(cfg->cols,cfg->rows));
  ui->dd_size = dd_size;
  gtk_widget_set_tooltip_text(dd_size, "Switch display size (resets LCD)");
  g_signal_connect(dd_size, "notify::selected", G_CALLBACK(on_lcd_size_changed),
                   w);
  gtk_box_append(GTK_BOX(hdr), dd_size);

  /* Pop-out button */
  GtkWidget *btn = gtk_button_new_with_label("⤢");
  gtk_widget_set_tooltip_text(btn, "Pop out LCD display");
  g_signal_connect(btn, "clicked", G_CALLBACK(on_popout_clicked), w);
  gtk_box_append(GTK_BOX(hdr), btn);
  ui->btn_popout = btn;

  gtk_box_append(GTK_BOX(panel), hdr);

  /* Drawing area */
  int cell_w = 5 * (LCD_PIX_W + LCD_GAP_X) - LCD_GAP_X + LCD_CELL_PAD_X;
  int cell_h = lcd_dot_rows(&ui->lcd) * (LCD_PIX_H + LCD_GAP_Y) - LCD_GAP_Y + LCD_CELL_PAD_Y;
  int tw = LCD_MARGIN * 2 + cfg->cols * cell_w;
  int th = LCD_MARGIN * 2 + cfg->rows * cell_h;

  GtkWidget *da = gtk_drawing_area_new();
  gtk_widget_set_size_request(da, tw, th);
  gtk_widget_set_hexpand(da, FALSE);
  gtk_widget_set_halign(da, GTK_ALIGN_START);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(da), draw_lcd, w, NULL);
  gtk_box_append(GTK_BOX(panel), da);
  ui->drawing = da;

  lcd_rom_controls(w, panel);
  lcd_warning_controls(w, panel);
  return panel;
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */
void lcd_ui_update(struct sim_win_t *w) {
  lcd_warning_refresh(w);
  lcd_ui_t *ui = &w->lcd_ui;
  pthread_mutex_lock(&w->sim.state_lock);
  bool enabled = ui->cfg.enabled;
  int cols = ui->lcd.cols, rows = ui->lcd.rows, dots = lcd_dot_rows(&ui->lcd);
  bool custom = ui->lcd.custom_rom;
  lcd_rom_t rom = ui->lcd.rom;
  int bus = ui->cfg.bus_width;
  bool strict = ui->cfg.strict;
  pthread_mutex_unlock(&w->sim.state_lock);
  if (!enabled) return;
  GtkWidget *areas[] = { ui->drawing, ui->popout_drawing };
  for (int i=0;i<2;i++) {
    if (!areas[i]) continue;
    int pw = i ? LCD_PIX_W_POP : LCD_PIX_W;
    int ph = i ? LCD_PIX_H_POP : LCD_PIX_H;
    int tw = LCD_MARGIN*2 + cols*(5*(pw+LCD_GAP_X)-LCD_GAP_X+LCD_CELL_PAD_X);
    int th = LCD_MARGIN*2 + rows*(dots*(ph+LCD_GAP_Y)-LCD_GAP_Y+LCD_CELL_PAD_Y);
    int oldw, oldh;
    gtk_widget_get_size_request(areas[i], &oldw, &oldh);
    if (oldw != tw || oldh != th) {
      gtk_widget_set_size_request(areas[i], tw, th);
      gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(areas[i]), tw);
      gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(areas[i]), th);
      if (i && ui->popout_win)
        gtk_window_set_default_size(GTK_WINDOW(ui->popout_win),tw,th);
    }
    gtk_widget_queue_draw(areas[i]);
  }
  if (ui->lbl_mode) {
    char mode[96];
    snprintf(mode,sizeof(mode),"%dx%d  %d-bit  %s  %s  %s",cols,rows,bus,
             dots==11?"5x10":"5x8", custom?"Custom ROM":rom==LCD_ROM_A02?"A02 approx.":"A00 approx.",
             strict?"Strict":"Permissive");
    if (strcmp(gtk_label_get_text(GTK_LABEL(ui->lbl_mode)),mode))
      gtk_label_set_text(GTK_LABEL(ui->lbl_mode),mode);
  }
}

void lcd_ui_reset(struct sim_win_t *w) {
  lcd_reset(&w->lcd_ui.lcd);
  w->lcd_ui.e_last = false;
}

void lcd_ui_apply_cfg(struct sim_win_t *w, const lcd_cfg_t *cfg) {
  lcd_ui_t *ui = &w->lcd_ui;
  ui->cfg = *cfg;
  lcd_init(&ui->lcd, cfg->cols, cfg->rows, ui->lcd.cpu_hz);
  lcd_set_rom(&ui->lcd, cfg->rom);
  lcd_set_strict(&ui->lcd, cfg->strict);
  ui->lcd.is_4bit_iface = (cfg->bus_width == 4);
  ui->e_last = false;
  if (ui->btn_strict) {
    g_signal_handlers_block_by_func(ui->btn_strict,G_CALLBACK(on_strict_toggled),w);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->btn_strict),cfg->strict);
    g_signal_handlers_unblock_by_func(ui->btn_strict,G_CALLBACK(on_strict_toggled),w);
  }

  /* Show or hide the LCD panel widget */
  if (w->lcd_panel_widget)
    gtk_widget_set_visible(w->lcd_panel_widget, cfg->enabled);
  /* Update middle column visibility */
  if (w->bottom_col_mid) {
    bool mid = cfg->enabled || w->sd_ui.cfg.enabled;
    gtk_widget_set_visible(w->bottom_col_mid, mid);
    if (w->bottom_col_sep)
      gtk_widget_set_visible(w->bottom_col_sep, mid);
    if (w->bottom_mid_sep)
      gtk_widget_set_visible(w->bottom_mid_sep,
                             cfg->enabled && w->sd_ui.cfg.enabled);
  }

  if (ui->dd_size) {
    g_signal_handlers_block_by_func(ui->dd_size, G_CALLBACK(on_lcd_size_changed), w);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ui->dd_size),lcd_size_index(cfg->cols,cfg->rows));
    g_signal_handlers_unblock_by_func(ui->dd_size, G_CALLBACK(on_lcd_size_changed), w);
  }
  /* Update mode label */
  if (ui->lbl_mode) {
    char mode_str[64];
    snprintf(mode_str, sizeof(mode_str), "%dx%d  %d-bit  %s", cfg->cols,
             cfg->rows, cfg->bus_width, cfg->strict ? "Strict" : "Permissive");
    gtk_label_set_text(GTK_LABEL(ui->lbl_mode), mode_str);
  }
}

void lcd_ui_set_cpu_hz(struct sim_win_t *w, uint64_t cpu_hz) {
  lcd_set_cpu_hz(&w->lcd_ui.lcd, cpu_hz);
}

/* ---------------------------------------------------------------------------
 * I/O dispatch callbacks
 * ------------------------------------------------------------------------- */
static uint8_t via1_rd(uint32_t addr, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  return via_read(&w->sim.via[0], (uint8_t)(addr - w->cfg.via1_base));
}
static void via1_wr(uint32_t addr, uint8_t val, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  via_write(&w->sim.via[0], (uint8_t)(addr - w->cfg.via1_base), val);
  lcd_ui_via_changed(w, 0); /* notify LCD of VIA1 output change */
  sd_ui_via_changed(w, 0);  /* notify SD  of VIA1 output change */
}
static uint8_t via2_rd(uint32_t addr, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  return via_read(&w->sim.via[1], (uint8_t)(addr - w->cfg.via2_base));
}
static void via2_wr(uint32_t addr, uint8_t val, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  via_write(&w->sim.via[1], (uint8_t)(addr - w->cfg.via2_base), val);
  lcd_ui_via_changed(w, 1); /* notify LCD of VIA2 output change */
  sd_ui_via_changed(w, 1);  /* notify SD  of VIA2 output change */
}
static uint8_t acia_rd(uint32_t addr, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  return acia_read(&w->sim.acia, (uint8_t)(addr - w->cfg.acia_base));
}
static void acia_wr(uint32_t addr, uint8_t val, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  acia_write(&w->sim.acia, (uint8_t)(addr - w->cfg.acia_base), val);
}
/* Debugger peeks must never acknowledge interrupts or consume serial data. */
static uint8_t via1_peek(uint32_t addr, void *ud) {
  sim_win_t *w = ud;
  return via_peek(&w->sim.via[0],(uint8_t)(addr-w->cfg.via1_base));
}
static uint8_t via2_peek(uint32_t addr, void *ud) {
  sim_win_t *w = ud;
  return via_peek(&w->sim.via[1],(uint8_t)(addr-w->cfg.via2_base));
}
static uint8_t acia_peek_io(uint32_t addr, void *ud) {
  sim_win_t *w = ud;
  return acia_peek(&w->sim.acia,(uint8_t)(addr-w->cfg.acia_base));
}
/* LCD per-cycle tick callback — called from sim thread */
static void lcd_tick_cb(void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  if (w->lcd_ui.cfg.enabled)
    lcd_tick(&w->lcd_ui.lcd);
  if (w->sd_ui.cfg.enabled)
    sd_tick(&w->sd_ui.sd);
}

/* Forward declarations for callbacks used in sim_apply_profile */
static uint8_t via1_rd(uint32_t addr, void *ud);
static void via1_wr(uint32_t addr, uint8_t val, void *ud);
static uint8_t via2_rd(uint32_t addr, void *ud);
static void via2_wr(uint32_t addr, uint8_t val, void *ud);
static uint8_t acia_rd(uint32_t addr, void *ud);
static void acia_wr(uint32_t addr, uint8_t val, void *ud);
static void bank_wr(uint32_t addr, uint8_t val, void *ud);
static bool ensure_65816_ram(sim_win_t *w);
static void acia_irq_cb(bool asserted, void *ud);
static bool profile_ed_save_and_apply(GtkWidget *dlg, void *ctx);
static void on_profile_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud);

/* -----------------------------------------------------------------------
 * ROM control register IO handler
 */
static uint8_t rom_ctrl_rd(uint32_t addr, void *ud) {
  (void)addr;
  sim_win_t *w = (sim_win_t *)ud;
  return simprofile_ctrl_read(&w->profile);
}
static void rom_ctrl_wr(uint32_t addr, uint8_t val, void *ud) {
  (void)addr;
  sim_win_t *w = (sim_win_t *)ud;
  simprofile_ctrl_write(&w->profile, val);
}

/* -----------------------------------------------------------------------
 * Apply a profile to the simulator — rebuilds IO map from profile settings.
 * Call after sim_init() and after loading ROM data.
 * profile is copied into w->profile.
 */
/* ---------------------------------------------------------------------------
 * ROM range IO callbacks
 *
 * Each enabled ROM range is registered as a MEM_IO region so that reads
 * and writes can be dispatched based on the range's current rw_state:
 *
 *   rw_state=0 (default): ROM mode
 *     reads  → return the ROM image byte from backing RAM
 *     writes → go to backing RAM (shadow write-through)
 *
 *   rw_state=1: RAM overlay mode
 *     reads  → return the backing RAM byte (overlay)
 *     writes → silently discarded
 *
 * This is called from mem_read/mem_write with the per-range rom_ud as ud.
 * The backing data is always w->sim.mem.ram[addr], which holds the
 * assembled binary (ROM image).  In rw_state=0 shadow mode the CPU can
 * write to RAM beneath the ROM (e.g. self-modifying code workarounds),
 * but reads still come from the ROM image — this matches the hardware
 * behaviour described in the profile spec.
 * ------------------------------------------------------------------------- */
static uint8_t rom_range_rd(uint32_t addr, void *ud) {
  typeof(((sim_win_t *)NULL)->rom_ud[0]) *ru = ud;
  sim_win_t *w = ru->w;
  int idx = ru->idx;
  const profile_rom_t *r = &w->profile.rom[idx];
  uint32_t a = addr;

  if (!r->rw_state) {
    /* rw_state=0: ROM mode — read from the immutable ROM image snapshot.
     * Shadow writes go to mem.ram but reads must still return ROM content. */
    if (w->sim.rom_image && a < w->sim.rom_image_size)
      return w->sim.rom_image[a];
    return 0xFF;
  } else {
    /* rw_state=1: RAM overlay mode — read from live mem.ram */
    return a < w->sim.mem.ram_size ? w->sim.mem.ram[a] : 0xff;
  }
}

static uint8_t *rom_debug_storage(uint32_t addr, void *ud) {
  typeof(((sim_win_t *)NULL)->rom_ud[0]) *ru = ud;
  sim_win_t *w = ru->w;
  if (w->profile.rom[ru->idx].rw_state)
    return addr < w->sim.mem.ram_size ? w->sim.mem.ram + addr : NULL;
  return w->sim.rom_image && addr < w->sim.rom_image_size ?
         w->sim.rom_image + addr : NULL;
}

static void rom_range_wr(uint32_t addr, uint8_t val, void *ud) {
  typeof(((sim_win_t *)NULL)->rom_ud[0]) *ru = ud;
  sim_win_t *w = ru->w;
  int idx = ru->idx;
  const profile_rom_t *r = &w->profile.rom[idx];

  if (!r->rw_state) {
    /* rw_state=0: shadow write — goes to backing RAM beneath the ROM */
    if (addr < w->sim.mem.ram_size) w->sim.mem.ram[addr] = val;
  }
  /* rw_state=1: RAM overlay — writes are lost (hardware behaviour) */
}

static void acia_sync_controls(sim_win_t *w);

static void sync_profile_speed(sim_win_t *w);
static void profile_ram_error(sim_win_t *w) {
  if(!w->sd_ui.ram_failed || !w->window) return;
  GtkAlertDialog *ad=gtk_alert_dialog_new("The requested temporary RAM SD card could not be allocated or formatted. Check the available memory, card size and filesystem. No card is attached.");
  gtk_alert_dialog_show(ad,GTK_WINDOW(w->window));g_object_unref(ad);
}

static void sim_apply_profile(sim_win_t *w, const simprofile_t *prof,
                              const simcfg_t *cfg) {
  /* Invalidate approvals for any previously applied profile. */
  ++w->hardware_profile_generation;
  ++w->acia_request_generation;
  simcfg_t effective = cfg ? *cfg : w->cfg;
  if (prof->acia_model >= 0)
    effective.acia_model = (acia_model_t)prof->acia_model;
  if (prof->acia_tx_bug >= 0)
    effective.acia_w65c51n_tx_fault = prof->acia_tx_bug != 0;
  if (prof->acia_transport >= 0)
    effective.acia_transport = prof->acia_transport;
  if (prof->acia_tcp_port)
    effective.acia_tcp_port = prof->acia_tcp_port;
  if (prof->acia_tcp_address[0])
    snprintf(effective.acia_tcp_address, sizeof(effective.acia_tcp_address),
             "%s", prof->acia_tcp_address);
  if (prof->acia_serial_device[0])
    snprintf(effective.acia_serial_device, sizeof(effective.acia_serial_device),
             "%s", prof->acia_serial_device);
  cfg = &effective;
  if(prof->speed_hz) {
    for(int i=0;i<SIM_SPEED_COUNT;i++)
      if(sim_speed_hz((sim_speed_t)i)==prof->speed_hz) {w->sim.speed=(sim_speed_t)i;break;}
  }
  /* Copy profile into window */
  w->profile = *prof;
  simprofile_reset_locks(&w->profile);

  /* Apply LCD config from profile */
  lcd_ui_apply_cfg(w, &prof->lcd);

  /* Apply SD card config from profile */
  sd_ui_apply_cfg(w, &prof->sd);

  const simprofile_t *p = &w->profile;

  /* ROM ranges — registered as IO regions so reads/writes can be
   * dispatched dynamically based on rw_state (set via ctrl register).
   * They are added after the flat RAM region so find_region() (which
   * searches in reverse) finds them first. */
  for (int i = 0; i < PROFILE_ROM_MAX; i++) {
    const profile_rom_t *r = &p->rom[i];
    if (!r->enabled)
      continue;
    w->rom_ud[i].w = w;
    w->rom_ud[i].idx = i;
    uint32_t sz = (uint32_t)(r->to - r->from + 1);
    if (!mem_add_banked_io_peek(&w->sim.mem, r->from, sz, r->bank,
                        p->cpu_type == PROFILE_CPU_65816,
                        &w->sim.bank_enable, &w->sim.bank_reg,
                        rom_range_rd, rom_range_wr, rom_range_rd,
                        &w->rom_ud[i], "ROM"))
      g_warning("Simulator: cannot map ROM range %d", i);
    else {
      mem_region_t *mapped=&w->sim.mem.regions[w->sim.mem.n_regions-1];
      mapped->debug_storage=rom_debug_storage;
      mapped->assembled_rom=true;
    }
  }

  /* VIA1: mapping alone is not enough; the execution loop gates its clock. */
  w->sim.via_enable[0] = p->via1.enabled;
  if (p->via1.enabled)
    mem_add_io_peek(&w->sim.mem, p->via1.addr, 16, via1_rd, via1_wr, via1_peek, w, "VIA1");

  /* VIA2: also clear the clock gate when a profile disables the device. */
  w->sim.via_enable[1] = p->via2.enabled;
  if (p->via2.enabled)
    mem_add_io_peek(&w->sim.mem, p->via2.addr, 16, via2_rd, via2_wr, via2_peek, w, "VIA2");

  /* Use the same clock as the CPU throttle for every timed peripheral. */
  int cpu_hz = (int)sim_speed_hz(w->sim.speed);
  lcd_ui_set_cpu_hz(w, (uint64_t)cpu_hz);
  sd_ui_set_cpu_hz(w, (uint64_t)cpu_hz);

  /* ACIA */
  acia_init(&w->sim.acia, cfg ? cfg->acia_tcp_port : 6551, cpu_hz, acia_irq_cb,
            w);
  acia_set_model(&w->sim.acia, cfg ? cfg->acia_model : w->cfg.acia_model);
  acia_set_w65c51n_tx_fault(&w->sim.acia, cfg ? cfg->acia_w65c51n_tx_fault
                                              : w->cfg.acia_w65c51n_tx_fault);
  w->sim.acia.transport =
      cfg->acia_transport ? ACIA_TRANSPORT_SERIAL : ACIA_TRANSPORT_TCP;
  snprintf(w->sim.acia.tcp_address, sizeof(w->sim.acia.tcp_address), "%s",
           cfg->acia_tcp_address);
  snprintf(w->sim.acia.serial_path, sizeof(w->sim.acia.serial_path), "%s",
           cfg->acia_serial_device);
  w->sim.acia_enable = p->acia.enabled;
  if (p->acia.enabled) {
    mem_add_io_peek(&w->sim.mem, p->acia.addr, 4, acia_rd, acia_wr, acia_peek_io, w, "ACIA");
    /* No host resource is opened here. After the profile is applied, the
     * window requests permission for the effective endpoint. */
  }

  /* TX and RX can be independently disabled, separated, or share one address. */
  simio_cfg_t console = {
      .tx_enable = p->simio_tx.enabled, .tx_addr = p->simio_tx.addr,
      .rx_enable = p->simio_rx.enabled, .rx_addr = p->simio_rx.addr,
      .status_enable = p->simio_status.enabled, .status_addr = p->simio_status.addr
  };
  if (!sim_map_console(&w->sim,console))
    g_warning("Simulator: unable to map console ports");

  /* ROM control register */
  if (p->rom_ctrl.enabled)
    mem_add_io_peek(&w->sim.mem, p->rom_ctrl.addr, 1, rom_ctrl_rd, rom_ctrl_wr, rom_ctrl_rd, w,
               "ROMCTRL");

  /* Banking (6502/65C02 only) */
  if (w->sim.bank_enable && w->sim.bank_rom) sim_bank_select(&w->sim,0);
  w->sim.bank_enable = false;
  if (p->bank_reg.enabled && p->cpu_type != PROFILE_CPU_65816 &&
      sim_bank_configure(&w->sim,p->bank_window,p->bank_window_sz,p->bank_num)) {
    w->sim.bank_addr = p->bank_reg.addr;
    mem_add_io(&w->sim.mem, p->bank_reg.addr, 1, NULL, bank_wr, w, "BANK");
  }

  /* Update VIA base address fields used by rd/wr callbacks */
  /* (callbacks use cfg fields — patch them from profile) */
  if (cfg) {
    /* We can't easily modify cfg (const), so we patch sim-level
     * via the cfg copy stored in w->cfg */
    w->cfg.via1_base = p->via1.addr;
    w->cfg.via1_enable = p->via1.enabled;
    w->cfg.via2_base = p->via2.addr;
    w->cfg.via2_enable = p->via2.enabled;
    w->cfg.acia_base = p->acia.addr;
    w->cfg.acia_enable = p->acia.enabled;
    w->cfg.simio_enable = p->simio_tx.enabled || p->simio_rx.enabled;
    w->cfg.simio_tx_addr = p->simio_tx.addr;
    w->cfg.simio_rx_addr = p->simio_rx.addr;
  }
  sim_update_irq(&w->sim);
  acia_sync_controls(w);
}

static void bank_wr(uint32_t addr, uint8_t val, void *ud) {
  (void)addr;
  sim_win_t *w = (sim_win_t *)ud;
  sim_t *s = &w->sim;
  sim_bank_select(s, val);
}

/* All peripheral callbacks recompute the same shared IRQ signal. */
static void via_irq_cb(bool asserted, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  (void)asserted; /* The device has already updated its pending state. */
  sim_update_irq(&w->sim);
}
/* Only timer-driven PB7 transitions need this additional notification.
 * Writes to VIA registers already notify these devices via via*_wr. */
static void via_timer_pb7(sim_win_t *w, int idx) {
  int vi = idx + 1;
  const lcd_pin_t *e = &w->lcd_ui.cfg.e;
  if (w->lcd_ui.cfg.enabled && e->via == vi && e->port == 1 && e->bit == 7)
    lcd_ui_via_changed(w, idx);
  const spi_cfg_t *sd = &w->sd_ui.cfg;
  if (sd->enabled &&
      ((sd->sck.via == vi && sd->sck.port == 1 && sd->sck.bit == 7) ||
       (sd->cs.via == vi && sd->cs.port == 1 && sd->cs.bit == 7) ||
       (sd->mosi.via == vi && sd->mosi.port == 1 && sd->mosi.bit == 7)))
    sd_ui_via_changed(w, idx);
}
static void via1_timer_pb7(void *ud) { via_timer_pb7(ud, 0); }
static void via2_timer_pb7(void *ud) { via_timer_pb7(ud, 1); }
static void acia_irq_cb(bool asserted, void *ud) {
  sim_win_t *w = (sim_win_t *)ud;
  (void)asserted;
  sim_update_irq(&w->sim);
}

/* ---------------------------------------------------------------------------
 * Terminal append (called from update timer — main thread only)
 * ------------------------------------------------------------------------- */
#define TERM_COLS 80       /* wrap column */
#define TERM_MAX_LINES 500 /* clear oldest lines when exceeded */

/* Flush a run of text with one GTK buffer mutation, rather than one
 * mutation per byte. Console control bytes are handled by terminal_append. */
static void terminal_flush(sim_win_t *w, GString *pending) {
  if (!pending->len)
    return;
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(w->tbuf, &end);
  if (g_utf8_validate(pending->str, pending->len, NULL)) {
    gtk_text_buffer_insert(w->tbuf, &end, pending->str, (gint)pending->len);
  } else {
    /* GTK requires valid UTF-8, including for arbitrary guest output. */
    char *valid = g_utf8_make_valid(pending->str, pending->len);
    gtk_text_buffer_insert(w->tbuf, &end, valid, -1);
    g_free(valid);
  }
  g_string_truncate(pending, 0);
}

typedef struct { sim_win_t *win; GString *pending; } TerminalEmit;
static void terminal_emit(void *ud, unsigned char ch) {
    TerminalEmit *e=ud;
    sim_win_t *w=e->win;
    GString *pending=e->pending;
    if (ch == '\r')
      return;
    if (ch == '\n' || ch == '\0') {
      g_string_append_c(pending, '\n');
      w->term_col = 0;
      return;
    }
    if (ch == '\b') {
      /* Flush before deleting so backspace can cross a drain boundary. */
      terminal_flush(w, pending);
      if (w->term_col > 0) {
        GtkTextIter bs_end, bs_start;
        gtk_text_buffer_get_end_iter(w->tbuf, &bs_end);
        bs_start = bs_end;
        gtk_text_iter_backward_char(&bs_start);
        gtk_text_buffer_delete(w->tbuf, &bs_start, &bs_end);
        w->term_col--;
      }
      return;
    }

    if (w->term_col >= TERM_COLS) {
      g_string_append_c(pending, '\n');
      w->term_col = 0;
    }
    g_string_append_c(pending, ch);
    w->term_col++;
}

static void terminal_append(sim_win_t *w, const char *text, int len) {
  GString *pending = g_string_sized_new(len);
  TerminalEmit emit={w,pending};
  for(int i=0;i<len;i++)
    console_cursor_feed(&w->console_cursor,(unsigned char)text[i],terminal_emit,&emit);
  terminal_flush(w, pending);
  g_string_free(pending, TRUE);

  /* Trim old lines if buffer is too large */
  int lines = gtk_text_buffer_get_line_count(w->tbuf);
  if (lines > TERM_MAX_LINES) {
    GtkTextIter from, to;
    gtk_text_buffer_get_start_iter(w->tbuf, &from);
    gtk_text_buffer_get_iter_at_line(w->tbuf, &to, lines - TERM_MAX_LINES);
    gtk_text_buffer_delete(w->tbuf, &from, &to);
  }

  /* Scroll to end */
  gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(w->tv), w->tend);
}

/* The graphical caret is overlaid, never inserted into the text buffer.
 * It follows the end mark even when the text view is read-only or unfocused. */
static void terminal_cursor_draw(GtkDrawingArea *area, cairo_t *cr, int width,
                                 int height, gpointer ud) {
  sim_win_t *w=ud;
  if(!w->cursor_wanted || (g_get_monotonic_time()-w->cursor_epoch)/500000%2) return;
  GtkTextIter end;
  GdkRectangle loc,visible;
  GtkTextView *view=GTK_TEXT_VIEW(w->tv);
  gtk_text_buffer_get_end_iter(w->tbuf,&end);
  gtk_text_view_get_iter_location(view,&end,&loc);
  gtk_text_view_get_visible_rect(view,&visible);
  if(loc.x<visible.x || loc.x>visible.x+visible.width ||
     loc.y+loc.height<=visible.y || loc.y>=visible.y+visible.height) return;
  int x,y;
  gtk_text_view_buffer_to_window_coords(view,GTK_TEXT_WINDOW_WIDGET,loc.x,loc.y,&x,&y);
  graphene_point_t from=GRAPHENE_POINT_INIT(x,y),to;
  if(!gtk_widget_compute_point(w->tv,GTK_WIDGET(area),&from,&to)) return;
  if(to.x<0 || to.x>=width || to.y+loc.height<=0 || to.y>=height) return;
  GdkRGBA color;
  gtk_style_context_get_color(gtk_widget_get_style_context(w->tv),&color);
  cairo_set_source_rgba(cr,color.red,color.green,color.blue,color.alpha);
  cairo_rectangle(cr,to.x,to.y,2,loc.height>0?loc.height:14);
  cairo_fill(cr);
}

static void terminal_cursor_refresh(sim_win_t *w) {
  if(!w->cursor_overlay || w->closing) return;
  bool running=w->sim.running && !w->sim.paused && !w->sim.do_reset;
  bool waiting=running && w->sim.console_waiting;
  bool show=console_cursor_visible(w->cfg.console_cursor_mode,w->console_cursor,running,waiting);
  bool changed=show!=w->cursor_wanted;
  if(changed) {w->cursor_wanted=show;w->cursor_epoch=g_get_monotonic_time();}
  if(show || changed) gtk_widget_queue_draw(w->cursor_overlay);
  const char *label=waiting?"Waiting for input":"";
  if(strcmp(gtk_label_get_text(GTK_LABEL(w->console_wait_label)),label))
    gtk_label_set_text(GTK_LABEL(w->console_wait_label),label);
}

static void terminal_cursor_mode_changed(GtkDropDown *dd,GParamSpec *ps,gpointer ud) {
  (void)ps;
  sim_win_t *w=ud;
  guint mode=gtk_drop_down_get_selected(dd);
  if(mode>CURSOR_NEVER) return;
  w->cfg.console_cursor_mode=(cursor_mode_t)mode;
  char cfgpath[1024];
  snprintf(cfgpath,sizeof cfgpath,"%s/sim.cfg",g_get_home_dir());
  simcfg_save(&w->cfg,cfgpath);
  terminal_cursor_refresh(w);
}

/* ---------------------------------------------------------------------------
 * Key press on terminal view → send to simulator
 * ------------------------------------------------------------------------- */
/* Forward declarations for toolbar callbacks used in key handler */
static void on_run(GtkButton *b, gpointer ud);
static void on_stop(GtkButton *b, gpointer ud);
static void on_step(GtkButton *b, gpointer ud);
static void on_reset(GtkButton *b, gpointer ud);
static void on_cpu_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud);

static gboolean on_control_key_press(GtkEventControllerKey *ctrl, guint keyval,
                                     guint keycode, GdkModifierType mods,
                                     gpointer ud) {
  (void)ctrl;
  (void)keycode;
  sim_win_t *w = (sim_win_t *)ud;
  bool ctrl_held = (mods & GDK_CONTROL_MASK) != 0;
  /* Capture control keys even if a child widget has focus. */
  if (keyval == GDK_KEY_F5) {
    on_run(NULL, w);
    return TRUE;
  }
  if (keyval == GDK_KEY_F6) {
    on_stop(NULL, w);
    return TRUE;
  }
  if (keyval == GDK_KEY_F7) {
    on_step(NULL, w);
    return TRUE;
  }
  if (ctrl_held && (keyval == GDK_KEY_r || keyval == GDK_KEY_R)) {
    on_reset(NULL, w);
    return TRUE;
  }

  return FALSE;
}

static gboolean on_key_press(GtkEventControllerKey *ctrl, guint keyval,
                             guint keycode, GdkModifierType mods, gpointer ud) {
  sim_win_t *w = (sim_win_t *)ud;
  (void)ctrl;
  (void)keycode;

  bool ctrl_held = (mods & GDK_CONTROL_MASK) != 0;

  /* Let address/byte/device entries handle their own text, including Ctrl+A.
   * GtkEntry may focus its internal editable GtkText child. */
  GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(w->window));
  while (focus) {
    if (GTK_IS_EDITABLE(focus))
      return FALSE;
    focus = gtk_widget_get_parent(focus);
  }

  /* Terminal input — only forward printable/control chars */
  if (keyval < 128 && !ctrl_held) {
    sim_term_write(&w->sim, (char)keyval);
    return TRUE;
  }
  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter)
    sim_term_write(&w->sim, '\r');
  else if (keyval == GDK_KEY_BackSpace)
    sim_term_write(&w->sim, '\b');
  else if (keyval == GDK_KEY_Escape)
    sim_term_write(&w->sim, 27);
  else if (ctrl_held && keyval >= GDK_KEY_a && keyval <= GDK_KEY_z)
    sim_term_write(&w->sim, (char)(keyval - GDK_KEY_a + 1)); /* Ctrl+A=1 etc */
  else
    return FALSE;
  return TRUE;
}

/* forward decl */
static void rebuild_bp_list(sim_win_t *w);

/* ---------------------------------------------------------------------------
 * Behaviour dropdown callbacks
 * ------------------------------------------------------------------------- */
/* -----------------------------------------------------------------------
 * Profile helpers
 */

/* Rebuild the profile dropdown from available profiles */
static void profile_dd_rebuild(sim_win_t *w) {
  if (!w->dd_profile)
    return;

  simprofile_list_t *list =
      simprofile_list_load(w->project_dir[0] ? w->project_dir : NULL);

  /* Build string array for dropdown */
  int n = list ? list->count : 0;
  const char **names = g_new0(const char *, n + 2);
  names[0] = "—"; /* placeholder, no action on select */
  for (int i = 0; i < n; i++)
    names[i + 1] = list->items[i]->name;
  names[n + 1] = NULL;

  /* Block signal while rebuilding to prevent spurious profile_apply calls */
  gulong hid =
      g_signal_handler_find(w->dd_profile, G_SIGNAL_MATCH_FUNC, 0, 0, NULL,
                            G_CALLBACK(on_profile_changed), NULL);
  if (hid)
    g_signal_handler_block(w->dd_profile, hid);

  GtkStringList *sl = gtk_string_list_new(names);
  gtk_drop_down_set_model(GTK_DROP_DOWN(w->dd_profile), G_LIST_MODEL(sl));

  /* Select current profile by name */
  guint sel = 0;
  for (int i = 0; i < n; i++) {
    if (strcmp(list->items[i]->name, w->profile.name) == 0) {
      sel = (guint)(i + 1);
      break;
    }
  }
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_profile), sel);

  if (hid)
    g_signal_handler_unblock(w->dd_profile, hid);

  g_free(names);
  simprofile_list_free(list);
}

/* Device widgets exist even if the starting profile disables them.
 * Apply visibility only after all profile state has been updated. */
static void refresh_peripheral_panels(sim_win_t *w) {
  const simprofile_t *p = &w->profile;
  const bool via_enabled[2] = {p->via1.enabled, p->via2.enabled};
  const unsigned via_addr[2] = {p->via1.addr, p->via2.addr};
  for (int i = 0; i < 2; i++) {
    if (w->via_panels[i]) {
      char title[32];
      snprintf(title, sizeof(title), "VIA %d  ($%04X)", i + 1, via_addr[i]);
      gtk_frame_set_label(GTK_FRAME(w->via_panels[i]), title);
      gtk_widget_set_visible(w->via_panels[i], via_enabled[i]);
    }
  }
  if (w->acia_panel_widget)
    gtk_widget_set_visible(w->acia_panel_widget, p->acia.enabled);
  if (w->peripheral_row)
    gtk_widget_set_visible(w->peripheral_row, p->via1.enabled ||
                                                  p->via2.enabled ||
                                                  p->acia.enabled);
  if (w->lcd_panel_widget)
    gtk_widget_set_visible(w->lcd_panel_widget, p->lcd.enabled);
  if (w->sd_panel_widget)
    gtk_widget_set_visible(w->sd_panel_widget, p->sd.enabled);
  bool mid_visible = p->lcd.enabled || p->sd.enabled;
  if (w->bottom_col_mid)
    gtk_widget_set_visible(w->bottom_col_mid, mid_visible);
  if (w->bottom_col_sep)
    gtk_widget_set_visible(w->bottom_col_sep, mid_visible);
  if (w->bottom_mid_sep)
    gtk_widget_set_visible(w->bottom_mid_sep, p->lcd.enabled && p->sd.enabled);
}

/* Apply a new profile — warns if running */
static void profile_apply(sim_win_t *w, simprofile_t *prof) {
  /* Copy first: eject may update the live profile pointed to by prof. */
  simprofile_t requested=*prof;
  bool replace_ram=w->sd_ui.sd.ram && (!requested.sd.enabled ||
       requested.sd.ram_bytes!=w->sd_ui.sd.capacity ||
       requested.sd.ram_format!=w->sd_ui.cfg.ram_format ||
       requested.sd.card_mode!=w->sd_ui.cfg.card_mode || requested.sd.image_path[0]);
  if(replace_ram && !sd_ui_finish_ram(w)) {profile_dd_rebuild(w);return;}
  /* An unspecified SD image retains the mounted disk image. Resolve its
   * effective path before deciding whether a write grant is required. */
  if (requested.sd.enabled && !requested.sd.ram_bytes &&
      !requested.sd.image_specified && !requested.sd.image_path[0]) {
    pthread_mutex_lock(&w->sim.state_lock);
    if (w->sd_ui.sd.fp)
      g_strlcpy(requested.sd.image_path, w->sd_ui.sd.image_path,
                sizeof requested.sd.image_path);
    pthread_mutex_unlock(&w->sim.state_lock);
  }
  bool confirm_sd_write = simprofile_prepare_sd_write(&requested,
                                w->cfg.suppress_hardware_security_warnings);
  prof=&requested;
  /* Pausing alone is not enough when an instruction is waiting for console
   * input with state_lock released. Join it before changing IO maps/devices. */
  bool restart_worker = w->sim.worker_started;
  if (restart_worker)
    sim_stop(&w->sim);
  w->sim.paused = true;
  w->sim.do_step = false;
  mini_memory_discard(w);

  /* Stop ACIA before reinit */
  acia_tcp_close(&w->sim.acia);

  /* Rebuild memory map */
  mem_clear_io(&w->sim.mem);
  cpu_type_t type=prof->cpu_type==PROFILE_CPU_65816 ? CPU_65816 :
    prof->cpu_type==PROFILE_CPU_65C02 ? CPU_65C02 : CPU_6502;
  if(type>CPU_65816 || (type==CPU_65816 && !ensure_65816_ram(w))) {
    g_warning("Simulator: cannot apply requested CPU type");
    prof->cpu_type=w->sim.cpu.type==CPU_65816 ? PROFILE_CPU_65816 :
      w->sim.cpu.type==CPU_65C02 ? PROFILE_CPU_65C02 : PROFILE_CPU_6502;
    prof->allow_undoc=-1;
    type=w->sim.cpu.type;
  }
  if(w->sim.cpu.type!=type) {
    cpu_init(&w->sim.cpu,type); w->sim.cpu.stp_on_db=w->cfg.stp_on_db;
  }
  sim_prune_breakpoints(&w->sim);
  rebuild_bp_list(w);
  w->cfg.cpu_type=type;
  sim_apply_profile(w, prof, &w->cfg);
  sync_profile_speed(w);
  profile_ram_error(w);
  if(w->sim.bank_enable) for(int i=0;i<SIMCFG_MAX_ROMS;i++)
    if(w->cfg.roms[i].enabled && w->cfg.roms[i].bank && w->cfg.roms[i].path[0])
      sim_bank_load_file(&w->sim,w->cfg.roms[i].bank,w->cfg.roms[i].load_addr,w->cfg.roms[i].path);
  refresh_peripheral_panels(w);

  /* Reset CPU */
  pthread_mutex_lock(&w->sim.state_lock);
  cpu_reset(&w->sim.cpu, mem_debug_read, &w->sim.mem);
  sim_clear_stop_locked(&w->sim);
  sim_update_irq(&w->sim);
  w->sim.paused = true;
  w->sim.do_step = false;
  pthread_cond_signal(&w->sim.step_cond);
  pthread_mutex_unlock(&w->sim.state_lock);

  /* Clear terminal */
  gtk_text_buffer_set_text(w->tbuf, "", 0);
  w->term_col = 0;
  w->console_cursor=(console_cursor_t){0};
  char stale_output[256];
  while(sim_term_read(&w->sim,stale_output,sizeof stale_output)>0) {}

  /* Update CPU dropdown to match profile (block signal to avoid recursion) */
  if (w->dd_cpu) {
    guint cpu_sel = 0;
    if (prof->cpu_type == PROFILE_CPU_65816)
      cpu_sel = 2;
    else if (prof->cpu_type == PROFILE_CPU_65C02)
      cpu_sel = 1;
    gulong hid = g_signal_handler_find(w->dd_cpu, G_SIGNAL_MATCH_FUNC, 0, 0,
                                       NULL, G_CALLBACK(on_cpu_changed), NULL);
    if (hid)
      g_signal_handler_block(w->dd_cpu, hid);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_cpu), cpu_sel);
    if (hid)
      g_signal_handler_unblock(w->dd_cpu, hid);
  }

  /* Reset button states */
  gtk_widget_set_sensitive(w->btn_run, TRUE);
  gtk_widget_set_sensitive(w->btn_stop, FALSE);
  gtk_widget_set_sensitive(w->btn_step, TRUE);
  if (restart_worker && !sim_start(&w->sim)) {
    w->sim.running = false;
    GtkAlertDialog *error = gtk_alert_dialog_new(
        "Could not restart the simulator worker after applying the profile.");
    gtk_alert_dialog_show(error, GTK_WINDOW(w->window));
    g_object_unref(error);
  }
  sim_win_update(w);

  /* Sequential modals: SD write approval first, then ACIA endpoint approval. */
  if (!confirm_sd_write || !sd_ui_confirm_source_write(w))
    sim_win_request_profile_acia(w);

  /* Persist the last-used profile filepath to sim.cfg
   * but NOT if it's a temporary embedded profile (those are deleted after load)
   */
  if (prof->filepath[0] && !strstr(prof->filepath, "_embedded.simprofile")) {
    snprintf(w->cfg.last_profile, sizeof(w->cfg.last_profile), "%s",
             prof->filepath);
    char cfgpath[1024];
    snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
    simcfg_save(&w->cfg, cfgpath);
  }
}

static void on_profile_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  sim_win_t *w = (sim_win_t *)ud;
  guint sel = gtk_drop_down_get_selected(dd);
  if (sel == 0)
    return; /* placeholder — no action */

  simprofile_list_t *list =
      simprofile_list_load(w->project_dir[0] ? w->project_dir : NULL);
  if (!list)
    return;

  int idx = (int)sel - 1;
  if (idx >= 0 && idx < list->count) {
    profile_apply(w, list->items[idx]);
  }
  simprofile_list_free(list);
}

/* Show the profile editor dialog */
static void show_profile_editor(sim_win_t *w, simprofile_t *prof, bool is_new);

static void on_profile_edit(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;
  show_profile_editor(w, &w->profile, false);
}

static void on_profile_new(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;
  simprofile_t *prof = calloc(1, sizeof(*prof));
  simprofile_defaults(prof);
  show_profile_editor(w, prof, true);
  free(prof);
}

static void on_profile_delete_confirmed(GtkButton *b, gpointer ud) {
  (void)b;
  GtkWidget *dlg = GTK_WIDGET(ud);
  sim_win_t *w = (sim_win_t *)g_object_get_data(G_OBJECT(dlg), "del_win");
  const char *path = (const char *)g_object_get_data(G_OBJECT(dlg), "del_path");
  if (path && w) {
    if(!sd_ui_finish_ram(w)) {gtk_window_destroy(GTK_WINDOW(dlg));return;}
    remove(path);
    /* Clear current profile and refresh dropdown */
    simprofile_defaults(&w->profile);
    w->profile.filepath[0] = '\0';
    profile_apply(w, &w->profile);
    profile_dd_rebuild(w);
  }
  gtk_window_destroy(GTK_WINDOW(dlg));
}

static void on_profile_delete(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;

  /* Don't delete if it's the only profile or has no filepath */
  if (!w->profile.filepath[0]) {
    return;
  }

  /* Build confirmation dialog */
  GtkWidget *dlg = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(dlg), "Delete Profile");
  gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
  gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(w->window));
  gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dlg), 360, -1);
  if (gtk_widget_has_css_class(w->window, "dark"))
    gtk_widget_add_css_class(dlg, "dark");

  GtkWidget *hdr = gtk_header_bar_new();
  gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(hdr), FALSE);
  gtk_header_bar_set_title_widget(GTK_HEADER_BAR(hdr),
                                  gtk_label_new("Delete Profile"));
  gtk_window_set_titlebar(GTK_WINDOW(dlg), hdr);

  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start(vbox, 16);
  gtk_widget_set_margin_end(vbox, 16);
  gtk_widget_set_margin_top(vbox, 16);
  gtk_widget_set_margin_bottom(vbox, 16);

  char msg[512];
  snprintf(
      msg, sizeof(msg),
      "Delete profile \"%s\"?\n\nThis will permanently remove the file:\n%s",
      w->profile.name[0] ? w->profile.name : "(unnamed)", w->profile.filepath);
  GtkWidget *lbl = gtk_label_new(msg);
  gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_box_append(GTK_BOX(vbox), lbl);

  GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(btn_row, GTK_ALIGN_END);
  GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
  GtkWidget *btn_del = gtk_button_new_with_label("Delete");
  gtk_widget_add_css_class(btn_del, "destructive-action");
  gtk_box_append(GTK_BOX(btn_row), btn_cancel);
  gtk_box_append(GTK_BOX(btn_row), btn_del);
  gtk_box_append(GTK_BOX(vbox), btn_row);
  gtk_window_set_child(GTK_WINDOW(dlg), vbox);

  /* Store filepath in dialog for use by delete callback */
  char *fpath = strdup(w->profile.filepath);
  g_object_set_data_full(G_OBJECT(dlg), "del_path", fpath, g_free);
  g_object_set_data(G_OBJECT(dlg), "del_win", w);

  g_signal_connect_swapped(btn_cancel, "clicked",
                           G_CALLBACK(gtk_window_destroy), dlg);

  /* Delete callback */
  g_signal_connect(btn_del, "clicked", G_CALLBACK(on_profile_delete_confirmed),
                   dlg);

  gtk_window_present(GTK_WINDOW(dlg));
}

static void on_stp_db_toggled(GtkCheckButton *btn, gpointer ud) {
  sim_win_t *w = (sim_win_t *)ud;
  bool on = gtk_check_button_get_active(btn);
  w->cfg.stp_on_db = on;
  w->disasm_refresh_pending = true;
  pthread_mutex_lock(&w->sim.state_lock);
  w->sim.cpu.stp_on_db = on;
  pthread_mutex_unlock(&w->sim.state_lock);
  /* Persist to sim.cfg */
  char cfgpath[1024];
  snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
  simcfg_save(&w->cfg, cfgpath);
}

/* Menu ordering is independent of persisted sim_speed_t values.
 * The Hz lookup is shared with the worker and peripheral timing. */
static const sim_speed_t mhz_modes[] = {
    SIM_SPEED_1MHZ, SIM_SPEED_2MHZ, SIM_SPEED_4MHZ, SIM_SPEED_6MHZ,
    SIM_SPEED_8MHZ, SIM_SPEED_10MHZ, SIM_SPEED_12MHZ, SIM_SPEED_16MHZ,
};
static const sim_speed_t khz_modes[] = {
    SIM_SPEED_1KHZ, SIM_SPEED_2KHZ, SIM_SPEED_4KHZ, SIM_SPEED_8KHZ,
    SIM_SPEED_16KHZ, SIM_SPEED_32KHZ, SIM_SPEED_64KHZ, SIM_SPEED_128KHZ,
    SIM_SPEED_256KHZ, SIM_SPEED_512KHZ,
};
static const sim_speed_t hz_modes[] = {
    SIM_SPEED_1HZ, SIM_SPEED_2HZ, SIM_SPEED_4HZ, SIM_SPEED_8HZ,
    SIM_SPEED_16HZ, SIM_SPEED_32HZ, SIM_SPEED_64HZ, SIM_SPEED_128HZ,
    SIM_SPEED_256HZ, SIM_SPEED_512HZ,
};

static void format_speed(sim_speed_t speed, char *label, size_t size) {
  long hz = sim_speed_hz(speed);
  if (speed == SIM_SPEED_MAX)
    snprintf(label, size, "MAX");
  else if (hz >= 1000000L)
    snprintf(label, size, "%ld MHz", hz / 1000000L);
  else if (hz >= 1000L)
    snprintf(label, size, "%ld KHz", hz / 1000L);
  else
    snprintf(label, size, "%ld Hz", hz);
}

static bool speed_display_reduced(sim_speed_t speed) {
  return speed == SIM_SPEED_MAX || sim_speed_hz(speed) > 2000;
}

static void update_speed_label(sim_win_t *w, sim_speed_t mode) {
  if (!w->lbl_speed_info)
    return;
  bool fast = speed_display_reduced(mode);
  char label[24], info[64];
  format_speed(mode, label, sizeof(label));
  snprintf(info, sizeof(info), fast ? "%s  \u26a0 display reduced" : "%s", label);
  gtk_label_set_text(GTK_LABEL(w->lbl_speed_info), info);
  gtk_widget_remove_css_class(w->lbl_speed_info, fast ? "reg-name" : "speed-warn");
  gtk_widget_add_css_class(w->lbl_speed_info, fast ? "speed-warn" : "reg-name");
}

/* A stateful action gives all menu entries one radio selection, including
 * entries in different submenus. It also preserves a window-local speed. */
static void on_speed_selected(GSimpleAction *action, GVariant *parameter,
                              gpointer ud) {
  sim_win_t *w = (sim_win_t *)ud;
  if (!parameter)
    return;
  gint32 value = g_variant_get_int32(parameter);
  if (value < 0 || value >= SIM_SPEED_COUNT)
    return;

  sim_speed_t mode = (sim_speed_t)value;
  long hz = sim_speed_hz(mode);
  pthread_mutex_lock(&w->sim.state_lock);
  w->sim.speed = mode;
  w->sim.timing_epoch++;
  pthread_cond_broadcast(&w->sim.step_cond);
  acia_set_cpu_hz(&w->sim.acia, hz);
  lcd_ui_set_cpu_hz(w, (uint64_t)hz);
  sd_ui_set_cpu_hz(w, (uint64_t)hz);
  pthread_mutex_unlock(&w->sim.state_lock);

  w->cfg.speed = mode;
  w->profile.speed_hz = hz>0 ? (uint32_t)hz:0;
  char cfgpath[1024];
  snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
  simcfg_save(&w->cfg, cfgpath);

  g_simple_action_set_state(action, parameter);
  GtkMenuButton *button = g_object_get_data(G_OBJECT(action), "speed-button");
  if (button) {
    char label[24];
    format_speed(mode, label, sizeof(label));
    gtk_menu_button_set_label(button, label);
    gtk_menu_button_popdown(button);
  }
  update_speed_label(w, mode);
}

static void sync_profile_speed(sim_win_t *w) {
  if(!w->speed_action) return;
  sim_speed_t mode=w->sim.speed;
  g_simple_action_set_state(w->speed_action,g_variant_new_int32((gint32)mode));
  GtkMenuButton *button=g_object_get_data(G_OBJECT(w->speed_action),"speed-button");
  char label[24];format_speed(mode,label,sizeof label);
  if(button) gtk_menu_button_set_label(button,label);
  update_speed_label(w,mode);
}

static void append_speed_item(GMenu *menu, sim_speed_t mode) {
  char label[24];
  format_speed(mode, label, sizeof(label));
  GMenuItem *item = g_menu_item_new(label, NULL);
  g_menu_item_set_action_and_target(item, "simclock.speed", "i", (gint32)mode);
  g_menu_append_item(menu, item);
  g_object_unref(item);
}

static void append_speed_submenu(GMenu *root, const char *label,
                                  const sim_speed_t *modes, size_t count) {
  GMenu *submenu = g_menu_new();
  for (size_t i = 0; i < count; i++)
    append_speed_item(submenu, modes[i]);
  g_menu_append_submenu(root, label, G_MENU_MODEL(submenu));
  g_object_unref(submenu);
}

static GtkWidget *build_speed_menu(sim_win_t *w) {
  sim_speed_t mode = w->sim.speed;
  if ((unsigned)mode >= SIM_SPEED_COUNT)
    mode = SIM_SPEED_1MHZ;

  GtkWidget *button = gtk_menu_button_new();
  char label[24];
  format_speed(mode, label, sizeof(label));
  gtk_menu_button_set_label(GTK_MENU_BUTTON(button), label);
  gtk_widget_set_tooltip_text(button, "Select emulator clock speed");

  /* Install a window-local action group, so multiple simulator windows
   * cannot change one another's menu selections or running speed. */
  GSimpleActionGroup *group = g_simple_action_group_new();
  GSimpleAction *action = g_simple_action_new_stateful(
      "speed", G_VARIANT_TYPE_INT32, g_variant_new_int32((gint32)mode));
  w->speed_action=action;
  g_object_set_data(G_OBJECT(action), "speed-button", button);
  g_signal_connect(action, "activate", G_CALLBACK(on_speed_selected), w);
  g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));
  gtk_widget_insert_action_group(w->window, "simclock", G_ACTION_GROUP(group));
  g_object_unref(action);
  g_object_unref(group);

  GMenu *root = g_menu_new();
  append_speed_submenu(root, "MHz", mhz_modes, G_N_ELEMENTS(mhz_modes));
  append_speed_submenu(root, "KHz", khz_modes, G_N_ELEMENTS(khz_modes));
  append_speed_submenu(root, "Hz", hz_modes, G_N_ELEMENTS(hz_modes));
  GMenu *uncapped = g_menu_new();
  append_speed_item(uncapped, SIM_SPEED_MAX);
  g_menu_append_section(root, NULL, G_MENU_MODEL(uncapped));
  g_object_unref(uncapped);

  /* GTK's nested popover mode opens each unit as a cascading submenu. */
  GtkWidget *popover = gtk_popover_menu_new_from_model_full(
      G_MENU_MODEL(root), GTK_POPOVER_MENU_NESTED);
  gtk_menu_button_set_popover(GTK_MENU_BUTTON(button), popover);
  g_object_unref(root);
  return button;
}

/* Expand the default flat RAM map when switching to 65816 in the toolbar.
 * Caller holds state_lock; existing bank-zero contents and overlays survive. */
static bool ensure_65816_ram(sim_win_t *w) {
  mem_t *m = &w->sim.mem;
  if (m->ram_size != 65536)
    return true; /* explicit non-default memory size */
  uint8_t *ram = calloc(1, MEM_MAX_SIZE);
  if (!ram)
    return false;
  memcpy(ram, m->ram, m->ram_size);
  /* A CPU-family change must grow the ROM snapshot too, preserving the
   * immutable old bank-zero bytes rather than shadow RAM writes. */
  uint8_t *snapshot=NULL;
  if(w->sim.rom_image) {
    snapshot=calloc(1,MEM_MAX_SIZE);
    if(!snapshot) {free(ram);return false;}
    size_t old=w->sim.rom_image_size;
    if(old>MEM_MAX_SIZE) old=MEM_MAX_SIZE;
    memcpy(snapshot,w->sim.rom_image,old);
  }
  for (int i = 0; i < m->n_regions; ++i) {
    mem_region_t *r = &m->regions[i];
    if (r->type == MEM_RAM || r->type == MEM_ROM) {
      size_t offset = (size_t)(r->data - m->ram);
      r->data = ram + offset;
      if (r->type == MEM_RAM && r->base == 0 && offset == 0 &&
          r->size == m->ram_size)
        r->size = MEM_MAX_SIZE;
    }
  }
  free(m->ram);
  m->ram = ram;
  m->ram_size = MEM_MAX_SIZE;
  if(snapshot) {
    free(w->sim.rom_image);w->sim.rom_image=snapshot;
    w->sim.rom_image_size=MEM_MAX_SIZE;
  }
  return true;
}

static void on_cpu_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  sim_win_t *w = (sim_win_t *)ud;
  guint sel = gtk_drop_down_get_selected(dd);
  cpu_type_t types[] = {CPU_6502, CPU_65C02, CPU_65816};
  if (sel >= 3)
    return;
  if(w->closing) return;
  bool was_paused=w->sim.paused;
  simprofile_t next=w->profile;
  next.cpu_type=types[sel]==CPU_65816 ? PROFILE_CPU_65816 :
       types[sel]==CPU_65C02 ? PROFILE_CPU_65C02 : PROFILE_CPU_6502;
  next.allow_undoc=next.cpu_type==PROFILE_CPU_6502?0:-1;
  profile_apply(w,&next);
  if(!was_paused && w->sim.worker_started) sim_resume(&w->sim);
}

static void on_rts_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  sim_win_t *w = ud;
  pthread_mutex_lock(&w->sim.state_lock);
  w->sim.on_rts = (int)gtk_drop_down_get_selected(dd);
  pthread_mutex_unlock(&w->sim.state_lock);
}
static void on_brk_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  sim_win_t *w = ud;
  pthread_mutex_lock(&w->sim.state_lock);
  w->sim.on_brk = (int)gtk_drop_down_get_selected(dd);
  pthread_mutex_unlock(&w->sim.state_lock);
}

/* ---------------------------------------------------------------------------
 * Toolbar callbacks
 * ------------------------------------------------------------------------- */
static void on_run(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;
  if(w->sim.paused) mini_memory_discard(w);
  sim_resume(&w->sim);
  if(w->sim.paused) return;
  gtk_widget_set_sensitive(w->btn_run, FALSE);
  gtk_widget_set_sensitive(w->btn_stop, TRUE);
  gtk_widget_set_sensitive(w->btn_step, FALSE);
  /* Ensure the UI polling timer is alive — it can be missing if it was
   * removed while sim.running was false (e.g. before first start). */
  if (!w->update_timer)
    w->update_timer = g_timeout_add(UPDATE_INTERVAL_MS, sim_win_update, w);
}
static void on_stop(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;
  sim_pause(&w->sim);
  gtk_widget_set_sensitive(w->btn_run, TRUE);
  gtk_widget_set_sensitive(w->btn_stop, FALSE);
  gtk_widget_set_sensitive(w->btn_step, TRUE);
  terminal_cursor_refresh(w);
  sim_win_update(w);
}
static void on_step(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;
  if(!w->sim.paused) return;
  mini_memory_discard(w);
  sim_step(&w->sim);
}
static void reset_assembly_profile(void *ud) {
  sim_win_t *w=ud;
  simprofile_reset_locks(&w->profile);
}
static void on_reload(GtkButton *b,gpointer ud) {
  (void)b;
  sim_win_t *w=ud;
  if(w->closing || !w->pending_assembly) return;
  char error[512]={0};
  /* The pending image may have been assembled for a different CPU or for
     a hardware profile that is no longer active. Refuse, never switch
     profiles or silently discard a bank. */
  sim_pause(&w->sim);
  bool compatible=w->pending_cpu==w->sim.cpu.type;
  if(!compatible) snprintf(error,sizeof error,"Assembled CPU does not match the active emulator CPU.");
  bool ok=compatible && sim_assembly_profile_check(w->pending_assembly,&w->profile,
      w->sim.cpu.type,w->sim.mem.ram_size,error,sizeof error) &&
      sim_reload_assembled(&w->sim,w->pending_assembly,w->pending_cpu,
          reset_assembly_profile,w,error,sizeof error);
  if(ok) {
    mini_memory_discard(w);
    w->cfg.disasm_source_6502u=w->pending_source_6502u;
    gtk_text_buffer_set_text(w->tbuf,"",0);
    w->term_col=0;
    w->console_cursor=(console_cursor_t){0};
    char stale_output[256];
    while(sim_term_read(&w->sim,stale_output,sizeof stale_output)>0) {}
  } else {
    GtkAlertDialog *ad=gtk_alert_dialog_new("Reload ROM cancelled: %s",error[0]?error:"Invalid assembly image.");
    gtk_alert_dialog_show(ad,GTK_WINDOW(w->window));g_object_unref(ad);
  }
  gtk_widget_set_sensitive(w->btn_run,TRUE);
  gtk_widget_set_sensitive(w->btn_stop,FALSE);
  gtk_widget_set_sensitive(w->btn_step,TRUE);
  sim_win_update(w);
}

static void on_reset(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = (sim_win_t *)ud;

  sim_pause(&w->sim); /* wait for a complete instruction */

  pthread_mutex_lock(&w->sim.state_lock);
  simprofile_reset_locks(&w->profile); /* restore ROM mapping before vector fetch */
  cpu_reset(&w->sim.cpu, mem_debug_read, &w->sim.mem);
  sim_clear_stop_locked(&w->sim);
  sim_update_irq(&w->sim);
  w->sim.paused = true;
  w->sim.do_step = false;
  w->sim.do_reset = false;
  lcd_ui_reset(w);                     /* reset LCD to power-on state */
  sd_ui_reset(w);                      /* reset SD card state machine */
  pthread_cond_broadcast(&w->sim.step_cond);
  pthread_mutex_unlock(&w->sim.state_lock);


  mini_memory_discard(w);
  char key; while(sim_term_in_pop(&w->sim,&key)) {}
  /* Drain and discard any pending terminal output */
  char _drain[256];
  while (sim_term_read(&w->sim, _drain, sizeof(_drain)) > 0) {
  }

  /* Clear terminal display */
  gtk_text_buffer_set_text(w->tbuf, "", 0);
  w->term_col = 0;
  w->console_cursor=(console_cursor_t){0};

  /* Reset button states */
  gtk_widget_set_sensitive(w->btn_run, TRUE);
  gtk_widget_set_sensitive(w->btn_stop, FALSE);
  gtk_widget_set_sensitive(w->btn_step, TRUE);

  /* Update register display */
  sim_win_update(w);
}

/* Hardware-only reset: finish the current instruction, leave it paused,
 * and preserve CPU registers, RAM/ROM, breakpoints and card contents. */
static void on_hardware_reset(GSimpleAction *action, GVariant *parameter, gpointer ud) {
  (void)action;
  sim_win_t *w = ud;
  if (w->closing || !parameter) return;
  unsigned mask = g_variant_get_uint32(parameter);
  if (!mask || (mask & ~SIM_HW_ALL)) return;

  sim_pause(&w->sim);
  pthread_mutex_lock(&w->sim.state_lock);
  sim_reset_hardware_locked(&w->sim, mask);
  if ((mask & SIM_HW_LCD) && w->lcd_ui.cfg.enabled)
    lcd_ui_reset(w);
  /* VIA reset releases output pins, including the LCD enable line. Do not
   * interpret a reset as a guest LCD write or read. */
  if (w->lcd_ui.cfg.enabled) {
    const lcd_pin_t *e = &w->lcd_ui.cfg.e;
    if (e->via >= 1 && e->via <= 2 && e->bit >= 0 && e->bit <= 7 &&
        ((mask & SIM_HW_LCD) ||
         ((mask & (SIM_HW_VIA1 << (e->via - 1))) && w->sim.via_enable[e->via - 1]))) {
      via_t *v = &w->sim.via[e->via - 1];
      uint8_t out = e->port == 0 ? via_get_pa_out(v) : via_get_pb_out(v);
      w->lcd_ui.e_last = ((out >> e->bit) & 1) != 0;
    }
  }
  if ((mask & SIM_HW_SD) && w->sd_ui.cfg.enabled)
    sd_ui_reset(w);
  else if (w->sd_ui.cfg.enabled) {
    /* Propagate released VIA outputs to connected SPI pins without
     * resetting the card itself. */
    if ((mask & SIM_HW_VIA1) && w->sim.via_enable[0]) sd_ui_via_changed(w, 0);
    if ((mask & SIM_HW_VIA2) && w->sim.via_enable[1]) sd_ui_via_changed(w, 1);
  }
  sim_update_irq(&w->sim);
  pthread_mutex_unlock(&w->sim.state_lock);

  gtk_widget_set_sensitive(w->btn_run, TRUE);
  gtk_widget_set_sensitive(w->btn_stop, FALSE);
  gtk_widget_set_sensitive(w->btn_step, TRUE);
  sim_win_update(w);
}

static GtkWidget *build_hardware_reset_menu(sim_win_t *w) {
  GtkWidget *button = gtk_menu_button_new();
  gtk_menu_button_set_label(GTK_MENU_BUTTON(button), "Reset Hardware");
  gtk_widget_set_tooltip_text(button,
      "Pause and reset selected enabled hardware without resetting the CPU. "
      "All also resets the LCD. In-flight transfers are aborted; SD contents are retained.");
  GSimpleActionGroup *group = g_simple_action_group_new();
  GSimpleAction *action = g_simple_action_new("reset", G_VARIANT_TYPE_UINT32);
  g_signal_connect(action, "activate", G_CALLBACK(on_hardware_reset), w);
  g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));
  gtk_widget_insert_action_group(w->window, "simhardware", G_ACTION_GROUP(group));
  g_object_unref(action);
  g_object_unref(group);

  const char *labels[] = {"All", "VIA1", "VIA2", "ACIA", "SD Card"};
  const unsigned masks[] = {SIM_HW_ALL, SIM_HW_VIA1, SIM_HW_VIA2, SIM_HW_ACIA, SIM_HW_SD};
  GMenu *menu = g_menu_new();
  for (unsigned i = 0; i < G_N_ELEMENTS(labels); i++) {
    GMenuItem *item = g_menu_item_new(labels[i], NULL);
    g_menu_item_set_action_and_target_value(item, "simhardware.reset",
                                           g_variant_new_uint32(masks[i]));
    g_menu_append_item(menu, item);
    g_object_unref(item);
  }
  gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button), G_MENU_MODEL(menu));
  g_object_unref(menu);
  return button;
}

/* ---------------------------------------------------------------------------
 * Breakpoint UI
 * ------------------------------------------------------------------------- */
static void rebuild_bp_list(sim_win_t *w) {
  if(!w->bp_list) return;
  GtkWidget *child=gtk_widget_get_first_child(w->bp_list);
  while(child) {
    GtkWidget *next=gtk_widget_get_next_sibling(child);
    gtk_list_box_remove(GTK_LIST_BOX(w->bp_list),child); child=next;
  }
  uint32_t addresses[SIM_MAX_BREAKPOINTS]; int count; bool native;
  pthread_mutex_lock(&w->sim.state_lock);
  count=w->sim.n_breakpoints; native=w->sim.cpu.type==CPU_65816;
  memcpy(addresses,w->sim.breakpoints,(size_t)count*sizeof *addresses);
  pthread_mutex_unlock(&w->sim.state_lock);
  for(int i=0;i<count;i++) {
    char label[20];
    if(native) snprintf(label,sizeof label,"$%02X:%04X",addresses[i]>>16,addresses[i]&0xffff);
    else snprintf(label,sizeof label,"$%04X",addresses[i]);
    GtkWidget *row=gtk_label_new(label);
    gtk_widget_add_css_class(row,"reg-val");
    gtk_list_box_append(GTK_LIST_BOX(w->bp_list),row);
  }
}
static void on_bp_add(GtkButton *b, gpointer ud) {
  (void)b;
  sim_win_t *w = ud;
  const char *txt=gtk_editable_get_text(GTK_EDITABLE(w->bp_entry));
  uint32_t addr;
  cpu_state_t cpu; sim_get_cpu(&w->sim,&cpu);
  if(!debugger_parse_breakpoint(txt,cpu.type,&addr) || !sim_add_breakpoint(&w->sim,addr)) {
    gtk_widget_add_css_class(w->bp_entry,"error");
    gtk_widget_set_tooltip_text(w->bp_entry,"Invalid or duplicate address, or 32-breakpoint limit reached.");
    return;
  }
  gtk_widget_remove_css_class(w->bp_entry,"error");
  gtk_widget_set_tooltip_text(w->bp_entry,"Hex address; 65816 also accepts bank:offset.");
  rebuild_bp_list(w);
  gtk_editable_set_text(GTK_EDITABLE(w->bp_entry),"");
}
static void on_bp_clear(GtkButton *b, gpointer ud) {
  (void)b;sim_win_t *w=ud;
  sim_clear_breakpoints(&w->sim);rebuild_bp_list(w);
}

/* Control-line levels and direction; clock outputs are sampled for display,
 * not driven by GTK. All model accesses happen with the state lock held. */
static const char *const via_control_names[4] = {"CA1", "CA2", "CB1", "CB2"};
static uint8_t via_control_bits(const via_t *v) {
  return (uint8_t)(v->CA1 | (v->CA2 << 1) | (v->CB1 << 2) | (v->CB2 << 3) |
                  (via_ca2_output(v) << 5) | (via_cb1_output(v) << 6) |
                  (via_cb2_output(v) << 7));
}
static void via_control_refresh(via_ui_t *vu, uint8_t bits) {
  for (unsigned i = 0; i < 4; ++i) {
    if (!vu->control_btn[i]) continue;
    bool output = (bits & (0x10u << i)) != 0;
    char label[24];
    snprintf(label, sizeof(label), "%s: %u%s", via_control_names[i],
             (unsigned)((bits >> i) & 1), output ? " (out)" : "");
    const char *old = gtk_button_get_label(GTK_BUTTON(vu->control_btn[i]));
    if (!old || strcmp(old, label))
      gtk_button_set_label(GTK_BUTTON(vu->control_btn[i]), label);
    if (gtk_widget_get_sensitive(vu->control_btn[i]) == output)
      gtk_widget_set_sensitive(vu->control_btn[i], !output);
  }
}
typedef struct {
  sim_win_t *w;
  int via_idx;
  int line;
} ca_cb_t;
static void on_via_control_toggle(GtkButton *btn, gpointer ud) {
  (void)btn;
  ca_cb_t *cc = ud;
  sim_win_t *w = cc->w;
  via_t *v = &w->sim.via[cc->via_idx];
  pthread_mutex_lock(&w->sim.state_lock);
  switch (cc->line) {
  case 0: via_set_ca1(v, !v->CA1); break;
  case 1: if (!via_ca2_output(v)) via_set_ca2(v, !v->CA2); break;
  case 2: if (!via_cb1_output(v)) via_set_cb1(v, !v->CB1); break;
  case 3: if (!via_cb2_output(v)) via_set_cb2(v, !v->CB2); break;
  }
  uint8_t bits = via_control_bits(v);
  pthread_mutex_unlock(&w->sim.state_lock);
  via_control_refresh(&w->via_ui[cc->via_idx], bits);
}

/* ---------------------------------------------------------------------------
 * VIA bit toggle button callback
 * ------------------------------------------------------------------------- */
typedef struct {
  sim_win_t *w;
  int via_idx;
  int port;
  int bit;
} bit_cb_t;

static void on_bit_toggle(GtkButton *btn, gpointer ud) {
  (void)btn;
  bit_cb_t *bc = (bit_cb_t *)ud;
  sim_win_t *w = bc->w;
  int vi = bc->via_idx, po = bc->port, bi = bc->bit;
  /* Use the actual input pins, not a stale UI copy: LCD/SD can drive
   * other bits of the same port. Never toggle a configured output. */
  pthread_mutex_lock(&w->sim.state_lock);
  via_t *v = &w->sim.via[vi];
  uint8_t mask = (uint8_t)(1u << bi);
  if (po == 0 && !(v->DDRA & mask))
    via_set_pa(v, v->PA_in ^ mask);
  else if (po == 1 && !(v->DDRB & mask))
    via_set_pb(v, v->PB_in ^ mask);
  pthread_mutex_unlock(&w->sim.state_lock);
}

/* ---------------------------------------------------------------------------
 * Build a VIA panel
 * ------------------------------------------------------------------------- */
static GtkWidget *build_via_panel(sim_win_t *w, int idx, const char *title) {
  via_ui_t *vu = &w->via_ui[idx];
  vu->via = &w->sim.via[idx];

  GtkWidget *frame = gtk_frame_new(title);
  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(vbox, 4);
  gtk_widget_set_margin_end(vbox, 4);
  gtk_widget_set_margin_top(vbox, 4);
  gtk_widget_set_margin_bottom(vbox, 4);
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 160);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 260);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll),
                                                   TRUE);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), vbox);
  gtk_frame_set_child(GTK_FRAME(frame), scroll);

  /* Use a grid so header numbers and buttons share the same column widths */
  {
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 2);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 2);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), FALSE);

    /* Column 0: port label (PA/PB) — row 0 is invisible spacer for header */
    GtkWidget *spacer = gtk_label_new("PA");
    gtk_widget_add_css_class(spacer, "reg-name");
    gtk_widget_set_opacity(spacer, 0.0);
    gtk_grid_attach(GTK_GRID(grid), spacer, 0, 0, 1, 1);

    /* Header row: bit numbers 7..0 in columns 1..8 */
    for (int b = 7; b >= 0; b--) {
      char txt[4];
      snprintf(txt, sizeof(txt), "%d", b);
      GtkWidget *lbl = gtk_label_new(txt);
      gtk_widget_add_css_class(lbl, "reg-name");
      gtk_widget_set_halign(lbl, GTK_ALIGN_CENTER);
      gtk_widget_set_hexpand(lbl, TRUE);
      gtk_grid_attach(GTK_GRID(grid), lbl, 8 - b, 0, 1, 1);
    }

    /* Port rows */
    const char *port_names[] = {"PA", "PB"};
    for (int p = 0; p < 2; p++) {
      GtkWidget *port_lbl = gtk_label_new(port_names[p]);
      gtk_widget_add_css_class(port_lbl, "reg-name");
      gtk_grid_attach(GTK_GRID(grid), port_lbl, 0, p + 1, 1, 1);

      for (int b = 7; b >= 0; b--) {
        char txt[4];
        snprintf(txt, sizeof(txt), "%d", b);
        GtkWidget *bit_lbl = gtk_label_new(txt);
        gtk_widget_add_css_class(bit_lbl, "bit-input");
        gtk_widget_set_size_request(bit_lbl, 22, 18);
        vu->port_lbl[p][b] = bit_lbl;

        GtkWidget *btn = gtk_button_new();
        gtk_button_set_child(GTK_BUTTON(btn), bit_lbl);
        gtk_widget_set_tooltip_text(btn, "Click to toggle input bit");
        gtk_widget_set_hexpand(btn, TRUE);
        vu->btn[p][b] = btn;

        bit_cb_t *bc = g_new0(bit_cb_t, 1);
        bc->w = w;
        bc->via_idx = idx;
        bc->port = p;
        bc->bit = b;
        g_signal_connect_data(btn, "clicked", G_CALLBACK(on_bit_toggle), bc,
                              (GClosureNotify)g_free, 0);

        gtk_grid_attach(GTK_GRID(grid), btn, 8 - b, p + 1, 1, 1);
      }
    }
    gtk_box_append(GTK_BOX(vbox), grid);
  }

  /* Timer / IFR status row */
  GtkWidget *status_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  vu->t1_lbl = gtk_label_new("T1:0000");
  vu->t2_lbl = gtk_label_new("T2:0000");
  vu->ifr_lbl = gtk_label_new("IFR:00");
  gtk_widget_add_css_class(vu->t1_lbl, "reg-val");
  gtk_widget_add_css_class(vu->t2_lbl, "reg-val");
  gtk_widget_add_css_class(vu->ifr_lbl, "reg-val");
  gtk_box_append(GTK_BOX(status_row), vu->t1_lbl);
  gtk_box_append(GTK_BOX(status_row), vu->t2_lbl);
  gtk_box_append(GTK_BOX(status_row), vu->ifr_lbl);
  gtk_box_append(GTK_BOX(vbox), status_row);

  /* CA/CB input and output state: two compact rows. */
  GtkWidget *controls = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(controls), 4);
  gtk_grid_set_row_spacing(GTK_GRID(controls), 3);
  for (int i = 0; i < 4; ++i) {
    GtkWidget *btn = gtk_button_new_with_label(via_control_names[i]);
    vu->control_btn[i] = btn;
    gtk_widget_set_hexpand(btn, TRUE);
    gtk_widget_set_tooltip_text(btn,
      "Click to toggle an input. Outputs are driven by PCR/ACR. "
      "Fast pulses may not be visible at the GUI refresh rate.");
    ca_cb_t *cb = g_new0(ca_cb_t, 1);
    cb->w = w;
    cb->via_idx = idx;
    cb->line = i;
    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_via_control_toggle),
                          cb, (GClosureNotify)g_free, 0);
    gtk_grid_attach(GTK_GRID(controls), btn, i % 2, i / 2, 1, 1);
  }
  via_control_refresh(vu, via_control_bits(vu->via));
  gtk_box_append(GTK_BOX(vbox), controls);

  return frame;
}

/* ---------------------------------------------------------------------------
 * Build ACIA panel
 * ------------------------------------------------------------------------- */
static void update_acia_panel(sim_win_t *w);

static void acia_force_disconnect_clicked(GtkButton *button, gpointer ud) {
  (void)button;
  sim_win_t *w = ud;
  ++w->acia_request_generation;
  pthread_mutex_lock(&w->sim.state_lock);
  acia_disconnect(&w->sim.acia);
  pthread_mutex_unlock(&w->sim.state_lock);
  update_acia_panel(w);
}

static void acia_stop_listening_clicked(GtkButton *button, gpointer ud) {
  (void)button;
  sim_win_t *w = ud;
  if (w->closing) return;
  ++w->acia_request_generation;
  pthread_mutex_lock(&w->sim.state_lock);
  if (w->sim.acia.transport == ACIA_TRANSPORT_TCP)
    acia_tcp_close(&w->sim.acia);
  pthread_mutex_unlock(&w->sim.state_lock);
  update_acia_panel(w);
}

typedef struct {
  GtkWindow *window;
  uint64_t generation;
  bool manual;
  bool serial;
  int port;
  char address[ACIA_TCP_ADDRESS_SIZE];
  char device[sizeof(((acia_t *)0)->serial_path)];
} AciaEndpointRequest;

static void acia_endpoint_error(sim_win_t *w, const char *error) {
  GtkAlertDialog *dialog = gtk_alert_dialog_new("ACIA connection failed.\n%s",
      error[0] ? error : "Check the TCP port, device path and permissions.");
  gtk_alert_dialog_show(dialog, GTK_WINDOW(w->window));
  g_object_unref(dialog);
}

static void acia_open_endpoint(sim_win_t *w, const AciaEndpointRequest *request) {
  if (!w || w->closing || !w->sim.acia_enable ||
      w->acia_request_generation != request->generation) return;
  char error[256];
  pthread_mutex_lock(&w->sim.state_lock);
  acia_t *a = &w->sim.acia;
  bool already = !request->serial && acia_tcp_listening(a) &&
                 a->tcp_port == request->port && !strcmp(a->tcp_address, request->address);
  a->tcp_port = request->port;
  snprintf(a->tcp_address, sizeof(a->tcp_address), "%s", request->address);
  bool ok = already || (request->serial ? acia_serial_open(a, request->device) : acia_tcp_open(a));
  snprintf(error, sizeof(error), "%s", a->transport_error);
  pthread_mutex_unlock(&w->sim.state_lock);
  if (request->manual) {
    /* Deliberate changes inside the emulator override the source profile.
     * Only manual changes are persisted to saved connection preferences. */
    w->profile.acia_transport = w->cfg.acia_transport = request->serial;
    w->profile.acia_tcp_port = w->cfg.acia_tcp_port = request->port;
    g_strlcpy(w->profile.acia_tcp_address, request->address, sizeof w->profile.acia_tcp_address);
    g_strlcpy(w->cfg.acia_tcp_address, request->address, sizeof w->cfg.acia_tcp_address);
    g_strlcpy(w->profile.acia_serial_device, request->device, sizeof w->profile.acia_serial_device);
    g_strlcpy(w->cfg.acia_serial_device, request->device, sizeof w->cfg.acia_serial_device);
    char cfgpath[1024];
    snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
    simcfg_save(&w->cfg, cfgpath);
  }
  update_acia_panel(w);
  if (!ok) acia_endpoint_error(w, error);
}

static void acia_endpoint_confirmed(GObject *source, GAsyncResult *res, gpointer ud) {
  AciaEndpointRequest *request = ud;
  int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, NULL);
  sim_win_t *w = g_object_get_data(G_OBJECT(request->window), "sim-owner");
  if (choice == 1) acia_open_endpoint(w, request);
  g_object_unref(request->window);
  g_free(request);
}

static void acia_request_endpoint(sim_win_t *w, AciaEndpointRequest request) {
  if (w->closing || !w->sim.acia_enable) return;
  request.generation = ++w->acia_request_generation;
  if (!request.serial && (!acia_ipv4_parse(request.address, NULL) ||
                          request.port < 1 || request.port > 65535)) {
    acia_endpoint_error(w, "Enter a numeric IPv4 address, e.g. 127.0.0.1 or 0.0.0.0, and a port from 1 to 65535.");
    return;
  }
  if (request.serial && !request.device[0]) {
    acia_endpoint_error(w, "Enter a serial device path.");
    return;
  }

  bool external = !request.serial && !acia_ipv4_loopback(request.address);
  /* Manual local TCP/serial opening is already an explicit user action.
   * A profile-supplied endpoint or manual external listener needs approval. */
  hw_access_t access = hardware_access(!request.manual || external,
                                      w->cfg.suppress_hardware_security_warnings);
  if (access != HW_ACCESS_CONFIRM) {
    acia_open_endpoint(w, &request);
    return;
  }

  AciaEndpointRequest *pending = g_new(AciaEndpointRequest, 1);
  *pending = request;
  pending->window = g_object_ref(GTK_WINDOW(w->window));
  GtkAlertDialog *dialog;
  if (pending->serial) {
    dialog = gtk_alert_dialog_new(
        "The profile requests access to this physical serial device:\n\n%s\n\n"
        "The emulated program can send data to and receive data from attached hardware. "
        "Only allow this if you trust the program and the device.",
        pending->device);
  } else {
    dialog = gtk_alert_dialog_new(
        "%s TCP listener at:\n\n%s:%d\n\n%s",
        pending->manual ? "Open" : "The profile requests a",
        pending->address, pending->port,
        external ? "Other computers may be able to connect, read and send serial data. "
                   "The connection has no authentication or encryption. Do not expose it to untrusted networks."
                 : "Applications on this computer can connect, read and send serial data. "
                   "Only allow if you trust the emulated program.");
  }
  const char *buttons[] = {"Do not open", "Allow connection", NULL};
  gtk_alert_dialog_set_buttons(dialog, buttons);
  gtk_alert_dialog_set_cancel_button(dialog, 0);
  gtk_alert_dialog_set_default_button(dialog, 0);
  gtk_alert_dialog_set_modal(dialog, TRUE);
  gtk_alert_dialog_choose(dialog, GTK_WINDOW(w->window), NULL,
                          acia_endpoint_confirmed, pending);
  g_object_unref(dialog);
}

void sim_win_request_profile_acia(sim_win_t *w) {
  if (!w || w->closing || !w->sim.acia_enable || w->profile.acia_auto_connect == 0)
    return;
  AciaEndpointRequest request = {0};
  pthread_mutex_lock(&w->sim.state_lock);
  acia_t *a = &w->sim.acia;
  bool open = acia_tcp_listening(a) || acia_connected(a);
  request.serial = a->transport == ACIA_TRANSPORT_SERIAL;
  request.port = a->tcp_port;
  g_strlcpy(request.address, a->tcp_address, sizeof request.address);
  g_strlcpy(request.device, a->serial_path, sizeof request.device);
  pthread_mutex_unlock(&w->sim.state_lock);
  if (!open) acia_request_endpoint(w, request);
}

static void acia_connect_clicked(GtkButton *button, gpointer ud) {
  (void)button;
  sim_win_t *w = ud;
  if (w->closing || !w->sim.acia_enable) return;
  AciaEndpointRequest request = {.manual = true};
  request.serial = gtk_drop_down_get_selected(GTK_DROP_DOWN(w->dd_acia_transport)) == 1;
  request.port = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w->spin_acia_port));
  const char *device = gtk_editable_get_text(GTK_EDITABLE(w->entry_acia_device));
  const char *address = gtk_editable_get_text(GTK_EDITABLE(w->entry_acia_tcp_address));
  if (!request.serial && !acia_ipv4_parse(address, NULL)) {
    acia_endpoint_error(w, "Enter a numeric IPv4 address, e.g. 127.0.0.1 or 0.0.0.0.");
    return;
  }
  if (strlen(device) >= sizeof request.device ||
      (request.serial && strlen(device) >= sizeof w->profile.acia_serial_device)) {
    acia_endpoint_error(w, "Serial device path is too long.");
    return;
  }
  g_strlcpy(request.address, acia_ipv4_parse(address,NULL) ? address : ACIA_TCP_DEFAULT_ADDRESS,
            sizeof request.address);
  g_strlcpy(request.device, device, sizeof request.device);
  acia_request_endpoint(w, request);
}

static void acia_sync_controls(sim_win_t *w) {
  w->acia_controls_sync = true;
  if (w->dd_acia_model)
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_acia_model),
                               w->sim.acia.model);
  if (w->chk_acia_tx_fault) {
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->chk_acia_tx_fault),
                                w->sim.acia.tx_fault_enabled);
    gtk_widget_set_sensitive(w->chk_acia_tx_fault,
                             w->sim.acia.model == ACIA_MODEL_W65C51N);
  }
  if (w->dd_acia_transport)
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_acia_transport),
                               w->sim.acia.transport);
  if (w->entry_acia_tcp_address)
    gtk_editable_set_text(GTK_EDITABLE(w->entry_acia_tcp_address), w->sim.acia.tcp_address);
  if (w->spin_acia_port)
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->spin_acia_port),
                              w->sim.acia.tcp_port);
  if (w->entry_acia_device)
    gtk_entry_buffer_set_text(
        gtk_entry_get_buffer(GTK_ENTRY(w->entry_acia_device)),
        w->sim.acia.serial_path,
        -1);
  w->acia_controls_sync = false;
}

static void acia_tx_fault_changed(GtkCheckButton *button, gpointer ud) {
  sim_win_t *w = ud;
  if (w->acia_controls_sync)
    return;
  gboolean enabled = gtk_check_button_get_active(button);
  pthread_mutex_lock(&w->sim.state_lock);
  acia_set_w65c51n_tx_fault(&w->sim.acia, enabled);
  pthread_mutex_unlock(&w->sim.state_lock);
  w->cfg.acia_w65c51n_tx_fault = enabled;
  w->profile.acia_tx_bug = enabled;
  char cfgpath[1024];
  snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
  simcfg_save(&w->cfg, cfgpath);
}

static void acia_model_changed(GtkDropDown *dropdown, GParamSpec *ps,
                               gpointer ud) {
  (void)ps;
  sim_win_t *w = ud;
  if (w->acia_controls_sync)
    return;
  guint selected = gtk_drop_down_get_selected(dropdown);
  if (selected > 2)
    return;
  acia_model_t model = (acia_model_t)selected;
  gboolean fault =
      gtk_check_button_get_active(GTK_CHECK_BUTTON(w->chk_acia_tx_fault));
  pthread_mutex_lock(&w->sim.state_lock);
  acia_set_model(&w->sim.acia, model);
  acia_set_w65c51n_tx_fault(&w->sim.acia, fault);
  pthread_mutex_unlock(&w->sim.state_lock);
  w->cfg.acia_model = model;
  w->profile.acia_model = model;
  gtk_widget_set_sensitive(w->chk_acia_tx_fault, model == ACIA_MODEL_W65C51N);
  char cfgpath[1024];
  snprintf(cfgpath, sizeof(cfgpath), "%s/sim.cfg", g_get_home_dir());
  simcfg_save(&w->cfg, cfgpath);
}

static GtkWidget *build_acia_panel(sim_win_t *w) {
  GtkWidget *frame = gtk_frame_new("ACIA");
  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(vbox, 4);
  gtk_widget_set_margin_end(vbox, 4);
  gtk_widget_set_margin_top(vbox, 4);
  gtk_widget_set_margin_bottom(vbox, 4);
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 160);
  gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 260);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll),
                                                   TRUE);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), vbox);
  gtk_frame_set_child(GTK_FRAME(frame), scroll);

  w->lbl_acia_settings = gtk_label_new("9600 8N1");
  gtk_widget_add_css_class(w->lbl_acia_settings, "reg-val");

  w->lbl_acia_cpb = gtk_label_new("cpb: ---");
  gtk_widget_add_css_class(w->lbl_acia_cpb, "reg-name");
  gtk_widget_set_tooltip_text(
      w->lbl_acia_cpb, "Cycles per bit at current baud rate and CPU clock");

  w->lbl_acia_transport = gtk_label_new("");
  gtk_label_set_wrap(GTK_LABEL(w->lbl_acia_transport), TRUE);
  gtk_label_set_max_width_chars(GTK_LABEL(w->lbl_acia_transport), 24);
  gtk_widget_add_css_class(w->lbl_acia_transport, "reg-name");

  w->lbl_acia_conn = gtk_label_new("Not listening");
  gtk_label_set_wrap(GTK_LABEL(w->lbl_acia_conn), TRUE);
  gtk_label_set_max_width_chars(GTK_LABEL(w->lbl_acia_conn), 24);
  gtk_widget_add_css_class(w->lbl_acia_conn, "acia-disc");

  gtk_box_append(GTK_BOX(vbox), w->lbl_acia_settings);
  gtk_box_append(GTK_BOX(vbox), w->lbl_acia_cpb);
  gtk_box_append(GTK_BOX(vbox), w->lbl_acia_transport);
  gtk_box_append(GTK_BOX(vbox), w->lbl_acia_conn);
  /* Keep the action visible even when connection settings are collapsed. */
  GtkWidget *connect = gtk_button_new_with_label("Connect / Listen");
  gtk_widget_set_tooltip_text(connect, "Open the selected TCP listener or serial device.");
  g_signal_connect(connect, "clicked", G_CALLBACK(acia_connect_clicked), w);
  gtk_box_append(GTK_BOX(vbox), connect);
  w->btn_acia_stop_listening = gtk_button_new_with_label("Stop Listening");
  gtk_widget_set_tooltip_text(w->btn_acia_stop_listening,
                              "Close the TCP listener and any connected client.");
  gtk_widget_set_sensitive(w->btn_acia_stop_listening, FALSE);
  g_signal_connect(w->btn_acia_stop_listening, "clicked",
                   G_CALLBACK(acia_stop_listening_clicked), w);
  gtk_box_append(GTK_BOX(vbox), w->btn_acia_stop_listening);

  gtk_box_append(GTK_BOX(vbox), gtk_label_new("ACIA model:"));
  GtkWidget *model_select = gtk_drop_down_new_from_strings(
      (const char *[]){"Generic 6551", "W65C51S", "W65C51N", NULL});
  gtk_drop_down_set_selected(GTK_DROP_DOWN(model_select),
                             (guint)w->cfg.acia_model);
  gtk_widget_set_tooltip_text(
      model_select,
      "Generic / W65C51S: readiness polling, parity and basic TX IRQ. W65C51N: "
      "optional transmit fault, "
      "unbuffered TX approximation, no parity and no TX IRQ. Reset the program "
      "after switching. "
      "W65C51N writes need baud-dependent pacing, including the final byte.");
  g_signal_connect(model_select, "notify::selected",
                   G_CALLBACK(acia_model_changed), w);
  gtk_box_append(GTK_BOX(vbox), model_select);
  w->dd_acia_model = model_select;

  w->chk_acia_tx_fault =
      gtk_check_button_new_with_label("Simulate transmit bug");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(w->chk_acia_tx_fault),
                              w->cfg.acia_w65c51n_tx_fault);
  gtk_widget_set_sensitive(w->chk_acia_tx_fault,
                           w->cfg.acia_model == ACIA_MODEL_W65C51N);
  gtk_widget_set_tooltip_text(w->chk_acia_tx_fault,
                              "W65C51N only: TDRE always reads ready and early "
                              "writes replace pending TX. "
                              "Disable for comparison with correct TX "
                              "readiness. Other model traits remain. "
                              "Reset the program after changing this option.");
  g_signal_connect(w->chk_acia_tx_fault, "toggled",
                   G_CALLBACK(acia_tx_fault_changed), w);
  gtk_box_append(GTK_BOX(vbox), w->chk_acia_tx_fault);

  GtkWidget *connection_settings = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  GtkWidget *connection_expander = gtk_expander_new("Connection settings");
  gtk_expander_set_child(GTK_EXPANDER(connection_expander),
                         connection_settings);
  gtk_box_append(GTK_BOX(vbox), connection_expander);
  const char *modes[] = {"TCP", "Serial device", NULL};
  w->dd_acia_transport = gtk_drop_down_new_from_strings(modes);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_acia_transport),
                             w->cfg.acia_transport ? 1 : 0);
  gtk_box_append(GTK_BOX(connection_settings), w->dd_acia_transport);
  w->entry_acia_device = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(w->entry_acia_device), 14);
  gtk_entry_buffer_set_text(
      gtk_entry_get_buffer(GTK_ENTRY(w->entry_acia_device)),
      w->cfg.acia_serial_device, -1);
  gtk_widget_set_tooltip_text(w->entry_acia_device,
                              "Windows: COM3 or COM10. Linux: /dev/ttyUSB0, "
                              "/dev/ttyACM0 or /dev/ttyS0. "
                              "Baud/framing follow ACIA registers. Native "
                              "serial uses no flow control.");
  gtk_box_append(GTK_BOX(connection_settings), w->entry_acia_device);
  gtk_box_append(GTK_BOX(connection_settings), gtk_label_new("Listen on (IPv4):"));
  w->entry_acia_tcp_address = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(w->entry_acia_tcp_address), 15);
  gtk_entry_set_placeholder_text(GTK_ENTRY(w->entry_acia_tcp_address), "127.0.0.1");
  gtk_widget_set_tooltip_text(w->entry_acia_tcp_address,
      "127.0.0.1: this computer only. A local interface IPv4: that interface only. "
      "0.0.0.0: all IPv4 interfaces. External TCP has no authentication or encryption.");
  gtk_box_append(GTK_BOX(connection_settings), w->entry_acia_tcp_address);
  gtk_box_append(GTK_BOX(connection_settings), gtk_label_new("TCP port:"));
  w->spin_acia_port = gtk_spin_button_new_with_range(1, 65535, 1);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->spin_acia_port),
                            w->cfg.acia_tcp_port);
  gtk_box_append(GTK_BOX(connection_settings), w->spin_acia_port);
  w->btn_acia_disconnect = gtk_button_new_with_label("Force Disconnect");
  g_signal_connect(w->btn_acia_disconnect, "clicked",
                   G_CALLBACK(acia_force_disconnect_clicked), w);
  gtk_widget_set_tooltip_text(w->btn_acia_disconnect,
                              "Drop the TCP client but keep listening, or "
                              "close and release the physical serial device.");
  gtk_box_append(GTK_BOX(vbox), w->btn_acia_disconnect);
  acia_sync_controls(w);

  return frame;
}

/* ---------------------------------------------------------------------------
 * Build register panel (right side)
 * ------------------------------------------------------------------------- */
static GtkWidget *build_reg_panel(sim_win_t *w) {
  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(vbox, 6);
  gtk_widget_set_margin_end(vbox, 6);
  gtk_widget_set_margin_top(vbox, 6);
  gtk_widget_set_size_request(vbox, 200, -1);

  /* PC — large */
  w->lbl_pc = gtk_label_new("PC: $FFFC");
  gtk_widget_add_css_class(w->lbl_pc, "pc-label");
  gtk_widget_set_halign(w->lbl_pc, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox), w->lbl_pc);

  /* A / X / Y / SP in a grid */
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 2);

  struct {
    const char *name;
    GtkWidget **lbl;
  } regs[] = {
      {"A", &w->lbl_a},
      {"X", &w->lbl_x},
      {"Y", &w->lbl_y},
      {"SP", &w->lbl_sp},
  };
  for (int i = 0; i < 4; i++) {
    GtkWidget *nm = gtk_label_new(regs[i].name);
    gtk_widget_add_css_class(nm, "reg-name");
    gtk_widget_set_halign(nm, GTK_ALIGN_END);
    *regs[i].lbl = gtk_label_new("$00");
    gtk_widget_add_css_class(*regs[i].lbl, "reg-val");
    gtk_widget_set_halign(*regs[i].lbl, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), nm, 0, i, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), *regs[i].lbl, 1, i, 1, 1);
  }
  gtk_box_append(GTK_BOX(vbox), grid);

  /* Flags row */
  GtkWidget *flags_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 1);
  const char *flag_names = "NV-BDIZC";
  for (int i = 0; i < 8; i++) {
    char fn[3] = {flag_names[i], 0};
    w->lbl_flags[i] = gtk_label_new(fn);
    gtk_widget_add_css_class(w->lbl_flags[i], "flag-clr");
    gtk_box_append(GTK_BOX(flags_box), w->lbl_flags[i]);
  }
  gtk_box_append(GTK_BOX(vbox), flags_box);

  /* P register hex */
  w->lbl_p = gtk_label_new("P: $00");
  gtk_widget_add_css_class(w->lbl_p, "reg-name");
  gtk_widget_set_halign(w->lbl_p, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox), w->lbl_p);

  w->lbl_native=gtk_label_new("");
  gtk_widget_set_halign(w->lbl_native,GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox),w->lbl_native);
  /* Cycle counter */
  w->lbl_cycles = gtk_label_new("Cycles: 0");
  gtk_widget_add_css_class(w->lbl_cycles, "reg-name");
  gtk_widget_set_halign(w->lbl_cycles, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox), w->lbl_cycles);

  /* Bank register label — hidden unless banking enabled */
  w->lbl_bank = gtk_label_new("Bank: $00");
  gtk_widget_add_css_class(w->lbl_bank, "reg-name");
  gtk_widget_set_halign(w->lbl_bank, GTK_ALIGN_START);
  gtk_widget_set_visible(w->lbl_bank, FALSE);
  gtk_box_append(GTK_BOX(vbox), w->lbl_bank);

  gtk_box_append(GTK_BOX(vbox), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* Breakpoints */
  GtkWidget *bp_title = gtk_label_new("BREAKPOINTS");
  gtk_widget_add_css_class(bp_title, "section-title");
  gtk_widget_set_halign(bp_title, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox), bp_title);

  GtkWidget *bp_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  w->bp_entry = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(w->bp_entry), "FFFC");
  gtk_entry_set_max_length(GTK_ENTRY(w->bp_entry), 12);
  gtk_widget_set_tooltip_text(w->bp_entry,"Hex address; 65816 also accepts bank:offset.");
  gtk_widget_set_hexpand(w->bp_entry, TRUE);
  GtkWidget *bp_add = gtk_button_new_with_label("Add");
  GtkWidget *bp_clr = gtk_button_new_with_label("Clear");
  g_signal_connect(bp_add, "clicked", G_CALLBACK(on_bp_add), w);
  g_signal_connect(bp_clr, "clicked", G_CALLBACK(on_bp_clear), w);
  gtk_box_append(GTK_BOX(bp_row), w->bp_entry);
  gtk_box_append(GTK_BOX(bp_row), bp_add);
  gtk_box_append(GTK_BOX(bp_row), bp_clr);
  gtk_box_append(GTK_BOX(vbox), bp_row);

  w->bp_list = gtk_list_box_new();
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(w->bp_list), GTK_SELECTION_NONE);
  gtk_box_append(GTK_BOX(vbox), w->bp_list);

  gtk_box_append(GTK_BOX(vbox), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* Disassembly */
  GtkWidget *dis_title = gtk_label_new("DISASSEMBLY");
  gtk_widget_add_css_class(dis_title, "section-title");
  gtk_widget_set_halign(dis_title, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(vbox), dis_title);

  GtkWidget *dis_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  for (int i = 0; i < DISASM_LINES; i++) {
    w->disasm_labels[i] = gtk_label_new("");
    gtk_widget_add_css_class(w->disasm_labels[i], "reg-val");
    gtk_widget_set_halign(w->disasm_labels[i], GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(dis_box), w->disasm_labels[i]);
  }
  GtkWidget *dis_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(dis_scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(dis_scroll), dis_box);
  gtk_widget_set_vexpand(dis_scroll, TRUE);
  gtk_box_append(GTK_BOX(vbox), dis_scroll);

  return vbox;
}

/* ---------------------------------------------------------------------------
 * CSS installation
 * ------------------------------------------------------------------------- */
static void install_css(void) {
  static bool done = false;
  if (done)
    return;
  done = true;
  GtkCssProvider *p = gtk_css_provider_new();
  gtk_css_provider_load_from_string(p, CSS_SIM);
  gtk_style_context_add_provider_for_display(
      gdk_display_get_default(), GTK_STYLE_PROVIDER(p),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(p);
}

/* ---------------------------------------------------------------------------
 * UI update (called from GLib timer, main thread)
 * ------------------------------------------------------------------------- */
/* ACIA status must refresh independently of expensive VIA/disassembly work.
 * Take a coherent snapshot under the simulator lock, then update GTK unlocked.
 */
static void update_acia_panel(sim_win_t *w) {
  if (!w->lbl_acia_conn)
    return;
  acia_t snapshot;
  pthread_mutex_lock(&w->sim.state_lock);
  snapshot = w->sim.acia;
  pthread_mutex_unlock(&w->sim.state_lock);

  char acia_cfg[32];
  acia_format_settings(&snapshot, acia_cfg, sizeof(acia_cfg));
  gtk_label_set_text(GTK_LABEL(w->lbl_acia_settings), acia_cfg);

  /* Cycles per bit + bytes/sec display */
  char cpb_str[32];
  acia_format_timing(&snapshot, cpb_str, sizeof(cpb_str));
  gtk_label_set_text(GTK_LABEL(w->lbl_acia_cpb), cpb_str);
  if (w->lbl_acia_transport) {
    char label[768];
    if (snapshot.transport == ACIA_TRANSPORT_SERIAL)
      snprintf(label, sizeof(label), "Serial: %s", snapshot.serial_path);
    else
      snprintf(label, sizeof(label), "TCP %s:%d", snapshot.tcp_address, snapshot.tcp_port);
    size_t used = strlen(label);
    snprintf(label + used, sizeof(label) - used, "\nModel: %s",
             acia_model_name(snapshot.model));
    if (snapshot.model == ACIA_MODEL_W65C51N) {
      used = strlen(label);
      snprintf(label + used, sizeof(label) - used,
               "\nTransmit bug: %s\nEarly TX writes: %llu%s%s",
               snapshot.tx_fault_enabled ? "ON" : "OFF",
               (unsigned long long)snapshot.tx_overwrites,
               (snapshot.CMD & 0x20) ? "\nParity request ignored" : "",
               (((snapshot.CMD >> 2) & 3) == 1) ? "\nTX IRQ request ignored"
                                                : "");
    }
    used = strlen(label);
    snprintf(label + used, sizeof(label) - used, "\nRX overruns: %llu%s",
             (unsigned long long)snapshot.rx_overruns,
             (snapshot.STATUS & ACIA_ST_OVRN) ? " (pending)" : "");
    if (strcmp(gtk_label_get_text(GTK_LABEL(w->lbl_acia_transport)), label))
      gtk_label_set_text(GTK_LABEL(w->lbl_acia_transport), label);
  }
  gtk_widget_set_tooltip_text(
      w->lbl_acia_conn, snapshot.transport_error[0] ? snapshot.transport_error
                        : snapshot.transport == ACIA_TRANSPORT_SERIAL
                            ? "Connected means the OS serial device is open; "
                              "it does not prove a remote peer is attached."
                            : acia_tcp_listening(&snapshot)
                                  ? "TCP listener is open on the displayed address and port."
                                  : "Click Connect / Listen to open the TCP listener.");
  if (w->btn_acia_disconnect)
    gtk_widget_set_sensitive(w->btn_acia_disconnect, acia_connected(&snapshot));
  if (w->btn_acia_stop_listening)
    gtk_widget_set_sensitive(w->btn_acia_stop_listening, acia_tcp_listening(&snapshot));
  if (acia_connected(&snapshot)) {
    gtk_label_set_text(GTK_LABEL(w->lbl_acia_conn), "Connected");
    gtk_widget_remove_css_class(w->lbl_acia_conn, "acia-disc");
    gtk_widget_add_css_class(w->lbl_acia_conn, "acia-conn");
  } else {
    bool listening = acia_tcp_listening(&snapshot);
    const char *status = listening ? "Listening — awaiting connection"
                         : snapshot.transport_error[0] ? "Connection failed"
                         : snapshot.transport == ACIA_TRANSPORT_SERIAL ? "Disconnected"
                         : "Not listening";
    gtk_label_set_text(GTK_LABEL(w->lbl_acia_conn), status);
    gtk_widget_remove_css_class(w->lbl_acia_conn, listening ? "acia-disc" : "acia-conn");
    gtk_widget_add_css_class(w->lbl_acia_conn, listening ? "acia-conn" : "acia-disc");
  }
}

gboolean sim_win_update(gpointer ud) {
  sim_win_t *w = (sim_win_t *)ud;

  /* Drain at most one ring buffer per timer invocation. A continuously
   * printing program must never monopolise the GTK main loop (F6/clicks). */
  char tbuf[SIM_TERM_BUF];
  int n = sim_term_read(&w->sim, tbuf, sizeof(tbuf) - 1);
  if (n > 0)
    terminal_append(w, tbuf, n);
  terminal_cursor_refresh(w);

  /* Reduce VIA rendering at speed; register and disassembly snapshots stay paired. */
  /* full_update: at 2KHz and below or paused, fully refresh.
   * At higher rates refresh on VIA changes; at MAX every fifth tick. */
  bool full_update;
  if (w->sim.paused) {
    full_update = true;
  } else if (!speed_display_reduced(w->sim.speed)) {
    /* Slow speeds (2KHz and below) — always full update */
    full_update = true;
  } else if (w->sim.speed == SIM_SPEED_MAX) {
    /* MAX speed — full update only every 5th call (~2/sec) */
    full_update = (++w->via_refresh_divider >= 5);
    if (full_update)
      w->via_refresh_divider = 0;
  } else {
    /* Higher fixed speeds — skip VIA rendering normally, but force full update
     * if any VIA output has changed so the display stays current */
    /* One-shot counters now keep running after timeout. Counter changes
     * alone must not force a full VIA redraw on every GUI tick. */
    pthread_mutex_lock(&w->sim.state_lock);
    full_update = (w->sim.via_enable[0] || w->sim.via_enable[1]) &&
                  (++w->via_refresh_divider >= 5);
    if (full_update) w->via_refresh_divider = 0;
    for (int vi = 0; vi < 2 && !full_update; vi++) {
      if (!w->sim.via_enable[vi])
        continue;
      via_t *v = &w->sim.via[vi];
      uint8_t pa = via_get_pa_out(v);
      uint8_t pb = via_get_pb_out(v);
      if (pa != w->via_snap[vi].pa_out || pb != w->via_snap[vi].pb_out ||
          v->DDRA != w->via_snap[vi].ddra || v->DDRB != w->via_snap[vi].ddrb ||
          v->IFR != w->via_snap[vi].ifr ||
          via_control_bits(v) != w->via_snap[vi].control)
        full_update = true;
    }
    pthread_mutex_unlock(&w->sim.state_lock);
  }

  if(w->disasm_refresh_pending) { full_update=true; w->disasm_refresh_pending=false; }

  /* VIAs and ACIA are ticked per CPU cycle in the sim thread.
   * Here we just read their state for display. */

  /* --- Registers --- */
  cpu_state_t cpu;
  char lines[DISASM_LINES][64]={{0}};
  bool bank_enabled, active, paused_snapshot;
  uint8_t bank_value;
  pthread_mutex_lock(&w->sim.state_lock);
  active=w->sim.instruction_active;
  cpu=active?w->sim.instruction_start:w->sim.cpu;
  paused_snapshot=w->sim.paused;
  bank_enabled=w->sim.bank_enable; bank_value=w->sim.bank_reg;
  if(!active) {
    debug_preview_t preview=debugger_preview_begin(&cpu);
    bool undoc=simprofile_undoc_enabled(&w->profile,w->cfg.disasm_undoc,w->cfg.disasm_source_6502u);
    for(int i=0;i<DISASM_LINES;i++)
      if(!debugger_preview_next(&preview,&cpu,&w->sim.mem,undoc,lines[i],sizeof lines[i],i==0)) break;
  } else snprintf(lines[0],sizeof lines[0],"  Waiting for instruction to complete");
  pthread_mutex_unlock(&w->sim.state_lock);
  gtk_widget_set_sensitive(w->btn_run, paused_snapshot && !cpu.jammed);
  gtk_widget_set_sensitive(w->btn_stop, !paused_snapshot);
  gtk_widget_set_sensitive(w->btn_step, paused_snapshot && !cpu.jammed);
  if(cpu.jammed && w->lbl_speed_info) gtk_label_set_text(GTK_LABEL(w->lbl_speed_info),"CPU jammed — Reset required");
  else if (cpu.unsupported && w->lbl_speed_info) {
    char warning[100]; snprintf(warning,sizeof warning,"Unsupported opcode $%02X — CPU halted",cpu.unsupported_opcode);
    gtk_label_set_text(GTK_LABEL(w->lbl_speed_info),warning);
  } else update_speed_label(w,w->sim.speed);

  char buf[64];

  /* PC — show bank for 65816 */
  if (cpu.type == CPU_65816)
    snprintf(buf, sizeof(buf), "PC: $%02X:%04X", cpu.PBR,
             (unsigned)(cpu.PC & 0xFFFF));
  else
    snprintf(buf, sizeof(buf), "PC: $%04X", (unsigned)(cpu.PC & 0xFFFF));
  gtk_label_set_text(GTK_LABEL(w->lbl_pc), buf);

  /* A/X/Y — 16-bit in native 65816 mode */
  bool wide_m = (cpu.type == CPU_65816 && !cpu.emulation && !(cpu.P & 0x20));
  bool wide_x = (cpu.type == CPU_65816 && !cpu.emulation && !(cpu.P & 0x10));
  snprintf(buf, sizeof(buf), wide_m ? "$%04X" : "$%02X",
           (unsigned)(cpu.A & (wide_m ? 0xFFFF : 0xFF)));
  gtk_label_set_text(GTK_LABEL(w->lbl_a), buf);
  snprintf(buf, sizeof(buf), wide_x ? "$%04X" : "$%02X",
           (unsigned)(cpu.X & (wide_x ? 0xFFFF : 0xFF)));
  gtk_label_set_text(GTK_LABEL(w->lbl_x), buf);
  snprintf(buf, sizeof(buf), wide_x ? "$%04X" : "$%02X",
           (unsigned)(cpu.Y & (wide_x ? 0xFFFF : 0xFF)));
  gtk_label_set_text(GTK_LABEL(w->lbl_y), buf);

  /* SP — 16-bit in native 65816 */
  if (cpu.type == CPU_65816 && !cpu.emulation)
    snprintf(buf, sizeof(buf), "$%04X", (unsigned)(cpu.SP & 0xFFFF));
  else
    snprintf(buf, sizeof(buf), "$%02X", (unsigned)(cpu.SP & 0xFF));
  gtk_label_set_text(GTK_LABEL(w->lbl_sp), buf);

  snprintf(buf, sizeof(buf), "P: $%02X", cpu.P);
  gtk_label_set_text(GTK_LABEL(w->lbl_p), buf);
  if(cpu.type==CPU_65816) {
    snprintf(buf,sizeof buf,"E:%u  DBR:$%02X  D:$%04X",cpu.emulation?1u:0u,cpu.DBR,cpu.D);
    gtk_label_set_text(GTK_LABEL(w->lbl_native),buf);
    gtk_widget_set_visible(w->lbl_native,TRUE);
  } else gtk_widget_set_visible(w->lbl_native,FALSE);
  snprintf(buf, sizeof(buf), "Cycles: %llu", (unsigned long long)cpu.cycles);
  gtk_label_set_text(GTK_LABEL(w->lbl_cycles), buf);

  /* Bank register — only shown when banking enabled */
  if (bank_enabled && w->lbl_bank) {
    snprintf(buf, sizeof(buf), "Bank: $%02X", bank_value);
    gtk_label_set_text(GTK_LABEL(w->lbl_bank), buf);
    gtk_widget_set_visible(w->lbl_bank, TRUE);
  } else if (w->lbl_bank) {
    gtk_widget_set_visible(w->lbl_bank, FALSE);
  }

  const char *fn8=debugger_flag_names(&cpu);
  for (int i = 0; i < 8; i++) {
    char fn[3] = {fn8[i], 0};
    gtk_label_set_text(GTK_LABEL(w->lbl_flags[i]), fn);
    bool set = (cpu.P & (0x80 >> i)) != 0;
    if (set) {
      gtk_widget_remove_css_class(w->lbl_flags[i], "flag-clr");
      gtk_widget_add_css_class(w->lbl_flags[i], "flag-set");
    } else {
      gtk_widget_remove_css_class(w->lbl_flags[i], "flag-set");
      gtk_widget_add_css_class(w->lbl_flags[i], "flag-clr");
    }
  }

  /* Publish the disassembly from the same lock acquisition as the PC. */
  for(int i=0;i<DISASM_LINES;i++)
    if(strcmp(gtk_label_get_text(GTK_LABEL(w->disasm_labels[i])),lines[i]))
      gtk_label_set_text(GTK_LABEL(w->disasm_labels[i]),lines[i]);

  /* --- VIA panels (skip when running at speed) --- */
  if (full_update) {
    via_t via_copy[2]; bool enabled[2];
    pthread_mutex_lock(&w->sim.state_lock);
    memcpy(via_copy,w->sim.via,sizeof via_copy);
    memcpy(enabled,w->sim.via_enable,sizeof enabled);
    pthread_mutex_unlock(&w->sim.state_lock);
    for (int vi = 0; vi < 2; vi++) {
      if (!enabled[vi])
        continue;
      via_ui_t *vu = &w->via_ui[vi];
      via_t *v = &via_copy[vi];

      for (int p = 0; p < 2; p++) {
        uint8_t ddr = (p == 0) ? v->DDRA : v->DDRB;
        uint8_t out = (p == 0) ? via_get_pa_out(v) : via_get_pb_out(v);
        uint8_t inp = (p == 0) ? v->PA_in : v->PB_in;

        for (int b = 0; b < 8; b++) {
          GtkWidget *lbl = vu->port_lbl[p][b];
          GtkWidget *btn = vu->btn[p][b];
          bool is_output = (ddr >> b) & 1;
          bool val = is_output ? ((out >> b) & 1) : ((inp >> b) & 1);
          char txt[3];
          snprintf(txt, sizeof(txt), "%d", val ? 1 : 0);
          gtk_label_set_text(GTK_LABEL(lbl), txt);

          gtk_widget_remove_css_class(lbl, "bit-high");
          gtk_widget_remove_css_class(lbl, "bit-low");
          gtk_widget_remove_css_class(lbl, "bit-input");

          if (is_output) {
            gtk_widget_add_css_class(lbl, val ? "bit-high" : "bit-low");
            gtk_widget_set_sensitive(btn, FALSE);
          } else {
            gtk_widget_add_css_class(lbl, "bit-input");
            gtk_widget_set_sensitive(btn, TRUE);
          }
        }
      }

      snprintf(buf, sizeof(buf), "T1:%04X", v->T1C);
      gtk_label_set_text(GTK_LABEL(vu->t1_lbl), buf);
      snprintf(buf, sizeof(buf), "T2:%04X", v->T2C);
      gtk_label_set_text(GTK_LABEL(vu->t2_lbl), buf);
      /* IFR: show set flags by name */
      char ifr_str[48] = "IFR:";
      if (v->IFR & 0x40)
        strcat(ifr_str, "T1 ");
      if (v->IFR & 0x20)
        strcat(ifr_str, "T2 ");
      if (v->IFR & 0x02)
        strcat(ifr_str, "CA1 ");
      if (v->IFR & 0x01)
        strcat(ifr_str, "CA2 ");
      if (v->IFR & 0x10)
        strcat(ifr_str, "CB1 ");
      if (v->IFR & 0x08)
        strcat(ifr_str, "CB2 ");
      if (v->IFR & 0x04)
        strcat(ifr_str, "SR ");
      if (!(v->IFR & 0x7F))
        strcat(ifr_str, "---");
      gtk_label_set_text(GTK_LABEL(vu->ifr_lbl), ifr_str);
      via_control_refresh(vu, via_control_bits(v));
    }

    /* Update VIA snapshots after drawing so next tick detects new changes */
    for (int vi = 0; vi < 2; vi++) {
      if (!enabled[vi])
        continue;
      via_t *v = &via_copy[vi];
      w->via_snap[vi].pa_out = via_get_pa_out(v);
      w->via_snap[vi].pb_out = via_get_pb_out(v);
      w->via_snap[vi].ddra = v->DDRA;
      w->via_snap[vi].ddrb = v->DDRB;
      w->via_snap[vi].ifr = v->IFR;
      w->via_snap[vi].control = via_control_bits(v);
    }
  } /* end full_update VIA */

  update_acia_panel(w);

  /* Update LCD panel */
  lcd_ui_update(w);
  sd_ui_update(w);
  mini_memory_refresh(w);

  /* Keep the timer alive as long as the window is open.
   * We only remove it in on_close() / sim_win_destroy().
   * Previously this returned G_SOURCE_REMOVE when !running, which
   * permanently killed the polling timer and left the UI frozen. */
  return G_SOURCE_CONTINUE;
}

/* ---------------------------------------------------------------------------
 * Window close
 * ------------------------------------------------------------------------- */
static gboolean on_close(GtkWindow *win, gpointer ud) {
  sim_win_t *w = (sim_win_t *)ud;
  if(w->closing) return FALSE;
  w->closing=true;
  if (w->update_timer) {
    g_source_remove(w->update_timer);
    w->update_timer = 0;
  }
  /* Stop joins worker before freeing peripheral state. */
  sim_stop(&w->sim);
  acia_tcp_close(&w->sim.acia);
  /* Clear active sim window reference on GtkApplication.
   * app_state is AppState* but we only need GApplication* here */
  if (w->app_state) {
    GApplication *app = g_application_get_default();
    if (app) {
      GtkWidget *cur =
          (GtkWidget *)g_object_get_data(G_OBJECT(app), "active_sim_window");
      if (cur == GTK_WIDGET(win))
        g_object_set_data(G_OBJECT(app), "active_sim_window", NULL);
    }
  }
  if(w->lcd_ui.popout_win) gtk_window_destroy(GTK_WINDOW(w->lcd_ui.popout_win));
  sd_close(&w->sd_ui.sd);
  if(w->sd_ui.diag_fp) fclose(w->sd_ui.diag_fp);
  sim_free(&w->sim);
  return FALSE; /* allow close */
}

bool sim_win_prepare_close(sim_win_t *w) {
  return !w || w->closing || sd_ui_finish_ram(w);
}
static gboolean on_close_request(GtkWindow *win,gpointer ud) {
  if(!sim_win_prepare_close(ud)) return TRUE;
  return on_close(win,ud);
}

/* -----------------------------------------------------------------------
 * Profile editor context — shared between editor dialog and its callbacks
 */
typedef struct {
  sim_win_t *win;
  simprofile_t *prof;
  bool is_new;
  /* identity */
  GtkWidget *e_name, *e_desc, *chk_global, *dd_cpu;
  /* ROM */
  GtkWidget *rom_enable[PROFILE_ROM_MAX];
  GtkWidget *rom_from[PROFILE_ROM_MAX];
  GtkWidget *rom_to[PROFILE_ROM_MAX];
  GtkWidget *rom_bank[PROFILE_ROM_MAX];
  GtkWidget *rom_rw[PROFILE_ROM_MAX];
  GtkWidget *rom_lock[PROFILE_ROM_MAX];
  /* rom ctrl */
  GtkWidget *chk_rctrl, *e_rctrl;
  /* IO */
  GtkWidget *chk_via1, *e_via1;
  GtkWidget *chk_via2, *e_via2;
  GtkWidget *chk_acia, *e_acia;
  GtkWidget *chk_tx, *e_tx;
  GtkWidget *chk_rx, *e_rx;
  GtkWidget *chk_status, *e_status;
  GtkWidget *chk_bank, *e_bank;
  GtkWidget *e_bwin, *e_bwsz, *spn_banks;
  /* LCD */
  GtkWidget *chk_lcd;
  GtkWidget *dd_lcd_bus; /* 4 or 8 bit */
  GtkWidget *spn_lcd_cols;
  GtkWidget *spn_lcd_rows;
  GtkWidget *chk_lcd_strict;
  GtkWidget *dd_lcd_rom;
  GtkWidget *e_lcd_rs, *e_lcd_rw, *e_lcd_e;
  GtkWidget *e_lcd_d[8];
  GtkWidget *lcd_d03_row; /* D0-D3 row — hidden in 4-bit mode */
  /* SD card */
  GtkWidget *chk_sd;
  GtkWidget *chk_sd_strict;
  GtkWidget *chk_sd_read_only;
  GtkWidget *dd_sd_type;
  GtkWidget *e_sd_sck, *e_sd_mosi, *e_sd_miso, *e_sd_cs;
  GtkWidget *e_sd_image;
  /* CPU options */
  GtkWidget *chk_stp_db;
} EdCtx;

static void on_lcd_bus_changed(GtkDropDown *dd, GParamSpec *ps, gpointer ud) {
  (void)ps;
  EdCtx *ctx = (EdCtx *)ud;
  if (!ctx || !ctx->lcd_d03_row)
    return;
  bool is4bit = gtk_drop_down_get_selected(dd) == 1;
  gtk_widget_set_visible(ctx->lcd_d03_row, !is4bit);
}

/* Read all editor fields into ctx->prof */
static void ed_read_fields(EdCtx *ctx) {
  simprofile_t *p = ctx->prof;
  const char *nm =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->e_name)));
  snprintf(p->name, sizeof(p->name), "%s", nm);
  const char *ds =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->e_desc)));
  snprintf(p->description, sizeof(p->description), "%s", ds);
  p->is_global = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_global));
  p->cpu_type = (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_cpu));
  p->allow_undoc=p->cpu_type==PROFILE_CPU_6502?0:p->cpu_type==PROFILE_CPU_6502U?1:-1;
  for (int i = 0; i < PROFILE_ROM_MAX; i++) {
    p->rom[i].enabled =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->rom_enable[i]));
    p->rom[i].from =
        (uint16_t)strtoul(gtk_entry_buffer_get_text(gtk_entry_get_buffer(
                              GTK_ENTRY(ctx->rom_from[i]))),
                          NULL, 16);
    p->rom[i].to =
        (uint16_t)strtoul(gtk_entry_buffer_get_text(
                              gtk_entry_get_buffer(GTK_ENTRY(ctx->rom_to[i]))),
                          NULL, 16);
    {
      guint bsel = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->rom_bank[i]));
      p->rom[i].bank = (bsel == 0 || bsel == GTK_INVALID_LIST_POSITION)
                           ? -1
                           : (int)(bsel - 1);
    }
    /* rw_bit and lock_bit: plain text entries, parse as int */
    {
      const char *rv = gtk_entry_buffer_get_text(
          gtk_entry_get_buffer(GTK_ENTRY(ctx->rom_rw[i])));
      p->rom[i].rw_bit = rv ? atoi(rv) : 0;
      if (p->rom[i].rw_bit < -1 || p->rom[i].rw_bit > 7)
        p->rom[i].rw_bit = 0;
    }
    {
      const char *lv = gtk_entry_buffer_get_text(
          gtk_entry_get_buffer(GTK_ENTRY(ctx->rom_lock[i])));
      p->rom[i].lock_bit = lv ? atoi(lv) : 0;
      if (p->rom[i].lock_bit < -1 || p->rom[i].lock_bit > 7)
        p->rom[i].lock_bit = 0;
    }
  }
  p->rom_ctrl.enabled =
      gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_rctrl));
  p->rom_ctrl.addr = (uint16_t)strtoul(
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->e_rctrl))),
      NULL, 16);
#define RD_IO(field, chk, eaddr)                                               \
  p->field.enabled = gtk_check_button_get_active(GTK_CHECK_BUTTON(chk));       \
  p->field.addr = (uint16_t)strtoul(                                           \
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(eaddr))), NULL, \
      16);
  RD_IO(via1, ctx->chk_via1, ctx->e_via1)
  RD_IO(via2, ctx->chk_via2, ctx->e_via2)
  RD_IO(acia, ctx->chk_acia, ctx->e_acia)
  RD_IO(simio_tx, ctx->chk_tx, ctx->e_tx)
  RD_IO(simio_rx, ctx->chk_rx, ctx->e_rx)
  RD_IO(simio_status, ctx->chk_status, ctx->e_status)
  RD_IO(bank_reg, ctx->chk_bank, ctx->e_bank)
#undef RD_IO
  p->bank_window = (uint16_t)strtoul(
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->e_bwin))),
      NULL, 16);
  p->bank_window_sz = (uint16_t)strtoul(
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->e_bwsz))),
      NULL, 16);
  p->bank_num =
      (uint8_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ctx->spn_banks));

  /* LCD */
  p->lcd.enabled = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_lcd));
  p->lcd.bus_width =
      (gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_lcd_bus)) == 1) ? 4 : 8;
  p->lcd.cols =
      (int)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ctx->spn_lcd_cols));
  p->lcd.rows =
      (int)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ctx->spn_lcd_rows));
  p->lcd.strict =
      gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_lcd_strict));
  p->lcd.rom = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_lcd_rom)) == 1 ? LCD_ROM_A02 : LCD_ROM_A00;
  {
    const char *rs = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->e_lcd_rs)));
    const char *rw = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->e_lcd_rw)));
    const char *e = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->e_lcd_e)));
    lcd_pin_parse(rs, &p->lcd.rs);
    lcd_pin_parse(rw, &p->lcd.rw);
    lcd_pin_parse(e, &p->lcd.e);
    if (p->lcd.bus_width == 4) {
      /* 4-bit mode: e_lcd_d[4-7] are the visible D4-D7 entries -> data[0-3] */
      for (int _i = 4; _i < 8; _i++) {
        const char *d = gtk_entry_buffer_get_text(
            gtk_entry_get_buffer(GTK_ENTRY(ctx->e_lcd_d[_i])));
        lcd_pin_parse(d, &p->lcd.data[_i - 4]);
      }
    } else {
      /* 8-bit mode: e_lcd_d[0-7] = D0-D7 -> data[0-7] */
      for (int _i = 0; _i < 8; _i++) {
        const char *d = gtk_entry_buffer_get_text(
            gtk_entry_get_buffer(GTK_ENTRY(ctx->e_lcd_d[_i])));
        lcd_pin_parse(d, &p->lcd.data[_i]);
      }
    }
  }
  /* SD card */
  if (ctx->chk_sd)
    p->sd.enabled = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_sd));
  if (ctx->dd_sd_type) {
    guint mode = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_sd_type));
    if (mode <= SD_CARD_SDXC) p->sd.card_mode = (sd_card_mode_t)mode;
  }
  if (ctx->chk_sd_read_only)
    p->sd.read_only =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_sd_read_only));
  if (ctx->chk_sd_strict)
    p->sd.strict =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->chk_sd_strict));
  if (ctx->e_sd_sck)
    spi_pin_parse(gtk_entry_buffer_get_text(
                      gtk_entry_get_buffer(GTK_ENTRY(ctx->e_sd_sck))),
                  &p->sd.sck);
  if (ctx->e_sd_mosi)
    spi_pin_parse(gtk_entry_buffer_get_text(
                      gtk_entry_get_buffer(GTK_ENTRY(ctx->e_sd_mosi))),
                  &p->sd.mosi);
  if (ctx->e_sd_miso)
    spi_pin_parse(gtk_entry_buffer_get_text(
                      gtk_entry_get_buffer(GTK_ENTRY(ctx->e_sd_miso))),
                  &p->sd.miso);
  if (ctx->e_sd_cs)
    spi_pin_parse(gtk_entry_buffer_get_text(
                      gtk_entry_get_buffer(GTK_ENTRY(ctx->e_sd_cs))),
                  &p->sd.cs);
  if (ctx->e_sd_image) {
    p->sd.image_specified = true;
    const char *img = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->e_sd_image)));
    if (img && img[0] && strcmp(img, "(none)") != 0) {
      p->sd.ram_bytes=0;
      snprintf(p->sd.image_path, sizeof(p->sd.image_path), "%s", img);
    }
    else
      p->sd.image_path[0] = '\0';
  }
  if(!p->sd.enabled) p->sd.ram_bytes=0;
}

/* Clipboard actions deliberately operate on the editor's working copy. A
 * confirmed import replaces the draft, not a live simulator or disk file. */
static void profile_clipboard_message(GtkWindow *parent, const char *text) {
  GtkAlertDialog *ad = gtk_alert_dialog_new("%s", text);
  gtk_alert_dialog_show(ad, parent);
  g_object_unref(ad);
}

static GtkWindow *profile_editor_from_button(GtkWidget *button) {
  GtkRoot *root = gtk_widget_get_root(button);
  if (!root || !GTK_IS_WINDOW(root) ||
      !gtk_widget_get_visible(GTK_WIDGET(root)) ||
      !g_object_get_data(G_OBJECT(root), "edctx"))
    return NULL;
  return GTK_WINDOW(root);
}

static void profile_export_confirmed(GObject *source, GAsyncResult *res, gpointer ud) {
  GtkWidget *button = GTK_WIDGET(ud);
  int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, NULL);
  GtkWindow *editor = profile_editor_from_button(button);
  if (choice == 1 && editor) {
    EdCtx *ctx = g_object_get_data(G_OBJECT(editor), "edctx");
    simprofile_t profile = *ctx->prof;
    EdCtx snapshot = *ctx;
    snapshot.prof = &profile;
    ed_read_fields(&snapshot);
    char *text = simprofile_export_comments(&profile);
    if (!text) {
      profile_clipboard_message(editor, "Could not export profile. Check for line breaks in text fields.");
    } else {
      gdk_clipboard_set_text(gtk_widget_get_clipboard(button), text);
      free(text);
      profile_clipboard_message(editor,
          "Profile copied to the clipboard. Paste the comment block into your main assembly source.");
    }
  }
  g_object_unref(button);
}

static void on_profile_export(GtkButton *btn, gpointer ud) {
  (void)ud;
  GtkWindow *editor = profile_editor_from_button(GTK_WIDGET(btn));
  if (!editor) return;
  GtkAlertDialog *ad = gtk_alert_dialog_new(
      "Export this profile as assembly comments?\n\n"
      "This replaces the clipboard contents with all current profile settings, "
      "including unsaved changes and local image/device paths. No file is exported. "
      "Check those paths before sharing the block.");
  const char *buttons[] = {"Cancel", "Copy to Clipboard", NULL};
  gtk_alert_dialog_set_buttons(ad, buttons);
  gtk_alert_dialog_set_cancel_button(ad, 0);
  gtk_alert_dialog_set_default_button(ad, 0);
  gtk_alert_dialog_choose(ad, editor, NULL, profile_export_confirmed, g_object_ref(btn));
  g_object_unref(ad);
}

typedef struct {
  simprofile_t candidate;
  GtkWidget *button; /* retained; check its root before using editor context */
} ProfileImportDraft;

static void profile_import_draft_free(gpointer ud) {
  ProfileImportDraft *draft = ud;
  g_object_unref(draft->button);
  g_free(draft);
}

static void profile_import_confirmed(GObject *source, GAsyncResult *res, gpointer ud) {
  ProfileImportDraft *draft = ud;
  int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, NULL);
  GtkWindow *editor = profile_editor_from_button(draft->button);
  if (choice == 1 && editor) {
    EdCtx *ctx = g_object_get_data(G_OBJECT(editor), "edctx");
    /* Rebuild the editor from the accepted candidate so visible and hidden
     * settings agree. The existing filepath is retained for Save/Apply. */
    show_profile_editor(ctx->win, &draft->candidate, ctx->is_new);
    gtk_window_destroy(editor);
  }
  profile_import_draft_free(draft);
}

static void profile_confirm_import(GtkWindow *editor,
                                   const ProfileImportDraft *draft) {
  ProfileImportDraft *copy = g_new(ProfileImportDraft, 1);
  *copy = *draft;
  g_object_ref(copy->button);
  GtkAlertDialog *ad = gtk_alert_dialog_new(
      "Overwrite the current profile?\n\n"
      "Imported settings will replace the current profile editor values, including "
      "any unsaved edits. Missing or rejected settings remain unchanged. "
      "The existing profile file is not changed until you choose Save or Apply. "
      "Review memory mappings, image paths and write permissions before applying.");
  const char *buttons[] = {"Cancel", "OK", NULL};
  gtk_alert_dialog_set_buttons(ad, buttons);
  gtk_alert_dialog_set_cancel_button(ad, 0);
  gtk_alert_dialog_set_default_button(ad, 0);
  gtk_alert_dialog_choose(ad, editor, NULL, profile_import_confirmed, copy);
  g_object_unref(ad);
}

typedef struct { GString *text; unsigned total; } ProfileImportErrors;

static void profile_import_error(void *ud, unsigned line, const char *source,
                                 const char *message) {
  ProfileImportErrors *errors = ud;
  errors->total++;
  /* Bound error text from very large or adversarial clipboard contents. */
  if (errors->total > 200) return;
  if (line)
    g_string_append_printf(errors->text, "Line %u: %s\n", line, message);
  else
    g_string_append_printf(errors->text, "%s\n", message);
  if (source && *source)
    g_string_append_printf(errors->text, "    %s\n", source);
}

static void profile_import_review_response(GtkDialog *dialog, int response, gpointer ud) {
  ProfileImportDraft *draft = ud;
  GtkWindow *editor = profile_editor_from_button(draft->button);
  if (response == GTK_RESPONSE_ACCEPT && editor)
    profile_confirm_import(editor, draft);
  gtk_window_destroy(GTK_WINDOW(dialog));
}

static void profile_import_review(GtkWindow *editor, ProfileImportDraft *draft,
                                  ProfileImportErrors *errors, bool partial) {
  GtkWidget *dialog = gtk_dialog_new_with_buttons(
      "Profile Import – Errors Found", editor,
      GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      "Cancel", GTK_RESPONSE_CANCEL, NULL);
  if (partial)
    gtk_dialog_add_button(GTK_DIALOG(dialog), "Import All Except Errors", GTK_RESPONSE_ACCEPT);
  gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
  gtk_window_set_default_size(GTK_WINDOW(dialog), 650, 420);
  GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
  gtk_box_set_spacing(GTK_BOX(area), 8);
  gtk_widget_set_margin_start(area, 12);
  gtk_widget_set_margin_end(area, 12);
  gtk_widget_set_margin_top(area, 12);
  gtk_widget_set_margin_bottom(area, 12);
  char *title = g_strdup_printf("%u validation error%s. %s", errors->total,
      errors->total==1?"":"s", partial ?
      "Import valid settings only, or cancel." : "This clipboard block cannot be imported.");
  GtkWidget *label = gtk_label_new(title);
  g_free(title);
  gtk_label_set_wrap(GTK_LABEL(label), TRUE);
  gtk_label_set_xalign(GTK_LABEL(label), 0);
  gtk_box_append(GTK_BOX(area), label);
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(scroll, TRUE);
  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  if (errors->total > 200)
    g_string_append_printf(errors->text, "\n%u additional errors not shown.\n", errors->total-200);
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)),
                           errors->text->str, -1);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
  gtk_box_append(GTK_BOX(area), scroll);
  g_object_set_data_full(G_OBJECT(dialog), "profile-import-draft", draft,
                        profile_import_draft_free);
  g_signal_connect(dialog, "response", G_CALLBACK(profile_import_review_response), draft);
  gtk_window_present(GTK_WINDOW(dialog));
}

static void profile_clipboard_read_done(GObject *source, GAsyncResult *res, gpointer ud) {
  GtkWidget *button = GTK_WIDGET(ud);
  GError *error = NULL;
  char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &error);
  GtkWindow *editor = profile_editor_from_button(button);
  if (!editor) goto done;
  gtk_widget_set_sensitive(button, TRUE);
  if (!text || !*text) {
    profile_clipboard_message(editor, "The clipboard does not contain readable profile text.");
    goto done;
  }
  EdCtx *ctx = g_object_get_data(G_OBJECT(editor), "edctx");
  simprofile_t base = *ctx->prof;
  EdCtx snapshot = *ctx;
  snapshot.prof = &base;
  ed_read_fields(&snapshot);
  ProfileImportDraft *draft = g_new0(ProfileImportDraft, 1);
  draft->button = g_object_ref(button);
  ProfileImportErrors errors = {g_string_new(NULL), 0};
  /* A relative image path is resolved against the current profile directory,
   * or the project directory for a new profile. No files are opened here. */
  char *path = NULL;
  if (ctx->prof->filepath[0] && !strstr(ctx->prof->filepath, "_embedded.simprofile"))
    path = g_canonicalize_filename(ctx->prof->filepath, NULL);
  else {
    const char *dir = base.is_global ? simprofile_global_dir() :
        (ctx->win->project_dir[0] ? ctx->win->project_dir : simprofile_global_dir());
    if (!dir || !*dir) {
      profile_clipboard_message(editor, "Profile directory is unavailable or its path is too long. Choose a valid profile location first.");
      profile_import_draft_free(draft);
      g_string_free(errors.text, TRUE);
      goto done;
    }
    char *joined = g_build_filename(dir, "clipboard.simprofile", NULL);
    path = g_canonicalize_filename(joined, NULL);
    g_free(joined);
  }
  simprofile_import_status_t status = simprofile_import_comments(
      &base, &draft->candidate, text, path, profile_import_error, &errors);
  g_free(path);
  if (status == PROFILE_IMPORT_OK) {
    profile_confirm_import(editor, draft);
    profile_import_draft_free(draft);
  } else {
    /* Review owns the draft; fatal errors only offer Cancel. */
    profile_import_review(editor, draft, &errors, status == PROFILE_IMPORT_PARTIAL);
  }
  g_string_free(errors.text, TRUE);
done:
  g_clear_error(&error);
  g_free(text);
  g_object_unref(button);
}

static void on_profile_import(GtkButton *btn, gpointer ud) {
  (void)ud;
  if (!profile_editor_from_button(GTK_WIDGET(btn))) return;
  gtk_widget_set_sensitive(GTK_WIDGET(btn), FALSE);
  gdk_clipboard_read_text_async(gtk_widget_get_clipboard(GTK_WIDGET(btn)), NULL,
                               profile_clipboard_read_done, g_object_ref(btn));
}

static void profile_ed_ctx_free(gpointer ud) {
  EdCtx *ctx = ud;
  free(ctx->prof);
  free(ctx);
}

static void on_profile_ed_save(GtkButton *b, gpointer ud) {
  (void)b;
  GtkWidget *dlg = GTK_WIDGET(ud);
  EdCtx *ctx = (EdCtx *)g_object_get_data(G_OBJECT(dlg), "edctx");
  ed_read_fields(ctx);

  /* Block save if ROM ranges overlap */
  const char *overlap = simprofile_check_overlaps(ctx->prof);
  if (overlap) {
    char msg[320];
    snprintf(msg, sizeof(msg),
             "ROM ranges overlap: %s\n\nOverlapping ranges may cause "
             "unpredictable reads. Please fix before saving.",
             overlap);
    GtkAlertDialog *warn = gtk_alert_dialog_new("%s", msg);
    gtk_alert_dialog_show(warn, GTK_WINDOW(dlg));
    g_object_unref(warn);
    return;
  }

  /* Save + apply, then close */
  if (profile_ed_save_and_apply(dlg, ctx))
    gtk_window_destroy(GTK_WINDOW(dlg));
}

/* Shared helper: save profile to disk and apply to simulator.
 * Returns true on success.  On failure shows an error dialog and returns false.
 * Does NOT close the editor window. */
static bool profile_ed_save_and_apply(GtkWidget *dlg, void *ud) {
  EdCtx *ctx = (EdCtx *)ud;
  simprofile_t *p = ctx->prof;
  sim_win_t *w = ctx->win;

  if(!simprofile_console_status_valid(p)) {
    GtkAlertDialog *error=gtk_alert_dialog_new("Console status address overlaps an enabled device or ROM. Choose a free address.");
    gtk_alert_dialog_show(error,GTK_WINDOW(dlg));g_object_unref(error);return false;
  }

  /* Determine save directory */
  const char *dir;
  if (p->is_global)
    dir = simprofile_global_dir();
  else if (w->project_dir[0])
    dir = w->project_dir;
  else
    dir = simprofile_global_dir();

  /* Determine save path:
   * - Existing profile (filepath set): save back to the same file so
   *   edits persist across sessions and don't create duplicates.
   * - New profile (no filepath): derive filename from profile name. */
  char path[PROFILE_PATH_CAP];
  int path_len;
  if (p->filepath[0] && !strstr(p->filepath, "_embedded.simprofile")) {
    path_len = snprintf(path, sizeof(path), "%s", p->filepath);
  } else {
    char fname[128];
    int fi = 0;
    for (const char *s = p->name; *s && fi < 120; s++) {
      char ch = *s;
      if (ch == ' ')
        ch = '_';
      if (isalnum((unsigned char)ch) || ch == '_' || ch == '-')
        fname[fi++] = ch;
    }
    fname[fi] = 0;
    if (!fi)
      snprintf(fname, sizeof(fname), "profile");
    path_len = (dir && *dir) ? snprintf(path, sizeof(path), "%s/%s.simprofile", dir, fname) : -1;
  }

  if (path_len < 0 || (size_t)path_len >= sizeof(path)) {
    GtkAlertDialog *err = gtk_alert_dialog_new("Profile directory is unavailable or the file path exceeds 511 bytes. Choose a shorter path.");
    gtk_alert_dialog_show(err, GTK_WINDOW(dlg));
    g_object_unref(err);
    return false;
  }
  errno = 0;
  if (!simprofile_save_as(p, path)) {
    GtkAlertDialog *err =
        errno == ENAMETOOLONG || errno == ERANGE ?
            gtk_alert_dialog_new("Profile path exceeds 511 bytes. Choose a shorter path.") :
            gtk_alert_dialog_new("Failed to save profile to:\n%s", path);
    gtk_alert_dialog_show(err, GTK_WINDOW(dlg));
    g_object_unref(err);
    return false;
  }

  profile_dd_rebuild(w);
  profile_apply(w, p);
  return true;
}

static void on_profile_ed_apply(GtkButton *b, gpointer ud) {
  (void)b;
  GtkWidget *dlg = GTK_WIDGET(ud);
  EdCtx *ctx = (EdCtx *)g_object_get_data(G_OBJECT(dlg), "edctx");
  ed_read_fields(ctx);

  /* Warn about overlaps but allow apply */
  const char *overlap = simprofile_check_overlaps(ctx->prof);
  if (overlap) {
    char msg[320];
    snprintf(
        msg, sizeof(msg),
        "Warning: ROM ranges overlap: %s\n\n"
        "Applying anyway — reads from overlapping areas may be unpredictable.",
        overlap);
    GtkAlertDialog *warn = gtk_alert_dialog_new("%s", msg);
    gtk_alert_dialog_show(warn, GTK_WINDOW(dlg));
    g_object_unref(warn);
  }

  /* Save + apply, keep window open */
  profile_ed_save_and_apply(dlg, ctx);
}

static void on_profile_ed_default(GtkButton *b, gpointer ud) {
  (void)b;
  GtkWidget *dlg = GTK_WIDGET(ud);
  EdCtx *ctx = (EdCtx *)g_object_get_data(G_OBJECT(dlg), "edctx");
  ed_read_fields(ctx);
  bool ok = simprofile_set_default(
      ctx->prof, ctx->win->project_dir[0] ? ctx->win->project_dir : NULL);
  GtkAlertDialog *inf = gtk_alert_dialog_new("%s", ok ? "Profile set as default." :
      "Failed to set default profile. Check the profile directory, path length and write permissions.");
  gtk_alert_dialog_show(inf, GTK_WINDOW(dlg));
  g_object_unref(inf);
}

/* -----------------------------------------------------------------------
 * Profile editor dialog
 * Shows all profile settings in a scrollable form.
 */
/* -----------------------------------------------------------------------
 * LCD Pin Picker
 */
typedef struct {
  GtkWidget *entry;
  GtkWidget *win;
  GtkWidget *btn_via[2];
  GtkWidget *btn_port[2];
  GtkWidget *btn_bit[8];
  int via, port, bit;
} PinPickerCtx;

static void pin_picker_write(PinPickerCtx *ctx) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%d%c%d", ctx->via, ctx->port == 0 ? 'A' : 'B',
           ctx->bit);
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->entry)), buf,
                            -1);
}

static void pin_picker_via(GtkButton *btn, gpointer ud) {
  PinPickerCtx *ctx = (PinPickerCtx *)ud;
  for (int i = 0; i < 2; i++) {
    bool active = (GTK_WIDGET(btn) == ctx->btn_via[i]);
    if (active)
      ctx->via = i + 1;
    if (active)
      gtk_widget_add_css_class(ctx->btn_via[i], "suggested-action");
    else
      gtk_widget_remove_css_class(ctx->btn_via[i], "suggested-action");
  }
  pin_picker_write(ctx);
}

static void pin_picker_port(GtkButton *btn, gpointer ud) {
  PinPickerCtx *ctx = (PinPickerCtx *)ud;
  for (int i = 0; i < 2; i++) {
    bool active = (GTK_WIDGET(btn) == ctx->btn_port[i]);
    if (active)
      ctx->port = i;
    if (active)
      gtk_widget_add_css_class(ctx->btn_port[i], "suggested-action");
    else
      gtk_widget_remove_css_class(ctx->btn_port[i], "suggested-action");
  }
  pin_picker_write(ctx);
}

static void pin_picker_bit(GtkButton *btn, gpointer ud) {
  PinPickerCtx *ctx = (PinPickerCtx *)ud;
  for (int i = 0; i < 8; i++) {
    bool active = (GTK_WIDGET(btn) == ctx->btn_bit[i]);
    if (active)
      ctx->bit = i;
    if (active)
      gtk_widget_add_css_class(ctx->btn_bit[i], "suggested-action");
    else
      gtk_widget_remove_css_class(ctx->btn_bit[i], "suggested-action");
  }
  pin_picker_write(ctx);
}

static void show_pin_picker(GtkWidget *entry, GtkWidget *parent_win,
                            const char *pin_name) {
  const char *cur =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(entry)));
  lcd_pin_t pin = {1, 0, 0};
  lcd_pin_parse(cur, &pin);

  PinPickerCtx *ctx = g_new0(PinPickerCtx, 1);
  ctx->via = (pin.via >= 1 && pin.via <= 2) ? pin.via : 1;
  ctx->port = (pin.port == 0 || pin.port == 1) ? pin.port : 0;
  ctx->bit = (pin.bit >= 0 && pin.bit <= 7) ? pin.bit : 0;
  ctx->entry = entry;

  char title[64];
  snprintf(title, sizeof(title), "Pin Mapping: %s", pin_name);
  GtkWidget *win = gtk_window_new();
  ctx->win = win;
  gtk_window_set_title(GTK_WINDOW(win), title);
  gtk_window_set_modal(GTK_WINDOW(win), TRUE);
  gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(parent_win));
  gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
  if (gtk_widget_has_css_class(parent_win, "dark"))
    gtk_widget_add_css_class(win, "dark");

  GtkWidget *hdr = gtk_header_bar_new();
  gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(hdr), TRUE);
  gtk_window_set_titlebar(GTK_WINDOW(win), hdr);

  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start(vbox, 16);
  gtk_widget_set_margin_end(vbox, 16);
  gtk_widget_set_margin_top(vbox, 12);
  gtk_widget_set_margin_bottom(vbox, 16);

  /* VIA row */
  GtkWidget *via_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *via_lbl = gtk_label_new("VIA:");
  gtk_widget_set_size_request(via_lbl, 52, -1);
  gtk_label_set_xalign(GTK_LABEL(via_lbl), 1.0f);
  gtk_box_append(GTK_BOX(via_box), via_lbl);
  const char *via_labels[2] = {"VIA 1", "VIA 2"};
  for (int i = 0; i < 2; i++) {
    ctx->btn_via[i] = gtk_button_new_with_label(via_labels[i]);
    gtk_widget_set_size_request(ctx->btn_via[i], 72, -1);
    if (ctx->via == i + 1)
      gtk_widget_add_css_class(ctx->btn_via[i], "suggested-action");
    g_signal_connect(ctx->btn_via[i], "clicked", G_CALLBACK(pin_picker_via),
                     ctx);
    gtk_box_append(GTK_BOX(via_box), ctx->btn_via[i]);
  }
  gtk_box_append(GTK_BOX(vbox), via_box);

  /* Port row */
  GtkWidget *port_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *port_lbl = gtk_label_new("Port:");
  gtk_widget_set_size_request(port_lbl, 52, -1);
  gtk_label_set_xalign(GTK_LABEL(port_lbl), 1.0f);
  gtk_box_append(GTK_BOX(port_box), port_lbl);
  const char *port_labels[2] = {"Port A", "Port B"};
  for (int i = 0; i < 2; i++) {
    ctx->btn_port[i] = gtk_button_new_with_label(port_labels[i]);
    gtk_widget_set_size_request(ctx->btn_port[i], 72, -1);
    if (ctx->port == i)
      gtk_widget_add_css_class(ctx->btn_port[i], "suggested-action");
    g_signal_connect(ctx->btn_port[i], "clicked", G_CALLBACK(pin_picker_port),
                     ctx);
    gtk_box_append(GTK_BOX(port_box), ctx->btn_port[i]);
  }
  gtk_box_append(GTK_BOX(vbox), port_box);

  /* Bit row */
  GtkWidget *bit_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  GtkWidget *bit_lbl = gtk_label_new("Bit:");
  gtk_widget_set_size_request(bit_lbl, 52, -1);
  gtk_label_set_xalign(GTK_LABEL(bit_lbl), 1.0f);
  gtk_box_append(GTK_BOX(bit_box), bit_lbl);
  for (int i = 0; i < 8; i++) {
    char bl[4];
    snprintf(bl, sizeof(bl), "%d", i);
    ctx->btn_bit[i] = gtk_button_new_with_label(bl);
    gtk_widget_set_size_request(ctx->btn_bit[i], 36, -1);
    if (ctx->bit == i)
      gtk_widget_add_css_class(ctx->btn_bit[i], "suggested-action");
    g_signal_connect(ctx->btn_bit[i], "clicked", G_CALLBACK(pin_picker_bit),
                     ctx);
    gtk_box_append(GTK_BOX(bit_box), ctx->btn_bit[i]);
  }
  gtk_box_append(GTK_BOX(vbox), bit_box);

  /* Separator */
  gtk_box_append(GTK_BOX(vbox), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* Done button */
  GtkWidget *done_btn = gtk_button_new_with_label("Done");
  gtk_widget_add_css_class(done_btn, "suggested-action");
  gtk_widget_set_halign(done_btn, GTK_ALIGN_END);
  g_signal_connect_swapped(done_btn, "clicked", G_CALLBACK(gtk_window_destroy),
                           win);
  gtk_box_append(GTK_BOX(vbox), done_btn);

  g_object_set_data_full(G_OBJECT(win), "ppctx", ctx, g_free);
  gtk_window_set_child(GTK_WINDOW(win), vbox);
  gtk_window_present(GTK_WINDOW(win));
}

typedef struct {
  GtkWidget *entry;
  GtkWidget *parent_win;
  char name[16];
} PinBtnData;

static void on_pin_pick_clicked(GtkButton *btn, gpointer ud) {
  (void)btn;
  PinBtnData *d = (PinBtnData *)ud;
  show_pin_picker(d->entry, d->parent_win, d->name);
}

/* Make a box with a pin entry + "..." pick button */
static GtkWidget *make_pin_row(GtkWidget *entry, GtkWidget *parent_win,
                               const char *name) {
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_box_append(GTK_BOX(box), entry);
  GtkWidget *btn = gtk_button_new_with_label("…");
  gtk_widget_set_tooltip_text(btn, "Pick pin mapping");
  PinBtnData *d = g_new0(PinBtnData, 1);
  d->entry = entry;
  d->parent_win = parent_win;
  snprintf(d->name, sizeof(d->name), "%s", name);
  g_object_set_data_full(G_OBJECT(btn), "ppd", d, g_free);
  g_signal_connect(btn, "clicked", G_CALLBACK(on_pin_pick_clicked), d);
  gtk_box_append(GTK_BOX(box), btn);
  return box;
}

/* -------------------------------------------------------------------------
 * SD card file management callbacks for profile editor
 * ---------------------------------------------------------------------- */

static void sd_img_update_warn(GtkWidget *entry, GtkWidget *warn) {
  const char *path =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(entry)));
  if (path && path[0]) {
    struct stat _st;
    gtk_label_set_text(GTK_LABEL(warn),
                       stat(path, &_st) == 0 ? "" : "⚠ File not found");
  } else {
    gtk_label_set_text(GTK_LABEL(warn), "");
  }
}

static void sd_browse_response_cb(GObject *src, GAsyncResult *res,
                                  gpointer ud) {
  g_autoptr(GtkWidget) btn = GTK_WIDGET(ud);
  if (!gtk_widget_get_root(btn)) return;
  GtkWidget *entry = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "entry");
  GtkWidget *warn = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "warn");
  GError *err = NULL;
  GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, &err);
  if (!file) {
    if (err)
      g_error_free(err);
    return;
  }
  char *path = g_file_get_path(file);
  g_object_unref(file);
  if (path) {
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(entry)), path, -1);
    sd_img_update_warn(entry, warn);
    g_free(path);
  }
}

static void on_sd_image_browse(GtkButton *btn, gpointer ud) {
  (void)ud;
  GtkWidget *win = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "win");
  GtkFileDialog *dlg = gtk_file_dialog_new();
  gtk_file_dialog_set_title(dlg, "Select SD Card Image");
  GtkFileFilter *ff = gtk_file_filter_new();
  gtk_file_filter_set_name(ff, "Disk images (*.img *.bin *.sd)");
  gtk_file_filter_add_pattern(ff, "*.img");
  gtk_file_filter_add_pattern(ff, "*.bin");
  gtk_file_filter_add_pattern(ff, "*.sd");
  GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
  g_list_store_append(filters, ff);
  gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
  gtk_file_dialog_open(dlg, GTK_WINDOW(win), NULL, sd_browse_response_cb, g_object_ref(btn));
  g_object_unref(ff);
  g_object_unref(filters);
  g_object_unref(dlg);
}

/* Create new image dialog context */
typedef struct {
  GtkWidget *entry; /* path entry in profile editor */
  GtkWidget *warn;
  GtkWidget *dialog;
  GtkWidget *path_entry;
  GtkWidget *dd_size;
  GtkWidget *dd_format;
  GtkWidget *label_entry;
  GtkWidget *format_hint;
  GtkWidget *create_button;
} SdCreateCtx;

static void sd_profile_format_changed(GObject *object, GParamSpec *pspec, gpointer ud) {
  (void)object; (void)pspec;
  SdCreateCtx *ctx = ud;
  guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_size));
  guint fmt = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_format));
  uint64_t bytes = sel < SD_SIZE_COUNT ? sd_size_bytes((sd_size_id_t)sel) : 0;
  bool large_raw = fmt == SD_IMAGE_RAW && bytes > SD_SDHC_MAX_BYTES;
  bool valid = fmt <= SD_IMAGE_EXFAT && sd_card_size_supported(bytes, SD_CARD_AUTO) &&
      sd_image_format_supported(bytes,(sd_image_format_t)fmt) && !large_raw;
  const char *hint = large_raw ? "Raw creation above 32 GiB is disabled." :
      !valid ? "Select another size or format." :
      fmt == SD_IMAGE_EXFAT ? "Sparse MBR-partitioned exFAT; guest needs an exFAT driver." :
      fmt == SD_IMAGE_RAW ? "Raw image, no filesystem; large images can take time." :
      "Formatted volume without a partition table.";
  gtk_label_set_text(GTK_LABEL(ctx->format_hint),hint);
  gtk_widget_set_sensitive(ctx->label_entry,fmt != SD_IMAGE_RAW);
  gtk_widget_set_sensitive(ctx->create_button,valid);
}

static void sd_create_ok_cb(GtkButton *b, gpointer ud) {
  (void)b;
  SdCreateCtx *ctx = (SdCreateCtx *)ud;
  const char *path = gtk_entry_buffer_get_text(
      gtk_entry_get_buffer(GTK_ENTRY(ctx->path_entry)));
  guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_size));
  if (sel >= SD_SIZE_COUNT)
    sel = SD_SIZE_32MB;
  if (!path || !path[0])
    return;
  guint fmt = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_format));
  uint64_t bytes = sd_size_bytes((sd_size_id_t)sel);
  const char *label = gtk_entry_buffer_get_text(
      gtk_entry_get_buffer(GTK_ENTRY(ctx->label_entry)));
  if (fmt > SD_IMAGE_EXFAT || !sd_card_size_supported(bytes, SD_CARD_AUTO) ||
      (fmt == SD_IMAGE_RAW && bytes > SD_SDHC_MAX_BYTES) ||
      !sd_create_formatted(path,bytes,(sd_image_format_t)fmt,
                           fmt == SD_IMAGE_RAW ? "NO NAME" : label)) {
    GtkAlertDialog *ad = gtk_alert_dialog_new(
        "Failed to create image file:\n%s\n\nUse a new filename, compatible size and format, and a valid ASCII volume label. Check disk space and permissions.", path);
    gtk_alert_dialog_show(ad, GTK_WINDOW(ctx->dialog));
    g_object_unref(ad);
    return;
  }
  /* Update the profile editor path entry */
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->entry)), path,
                            -1);
  sd_img_update_warn(ctx->entry, ctx->warn);
  gtk_window_close(GTK_WINDOW(ctx->dialog));
}

static void on_sd_create_clicked(GtkButton *btn, gpointer ud) {
  (void)ud;
  GtkWidget *entry = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "entry");
  GtkWidget *warn = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "warn");
  GtkWidget *win = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "win");

  GtkWidget *dlg = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(dlg), "Create SD Card Image");
  gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(win));
  gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dlg), 440, -1);

  SdCreateCtx *ctx = g_new0(SdCreateCtx, 1);
  ctx->entry = entry;
  ctx->warn = warn;
  ctx->dialog = dlg;
  g_object_set_data_full(G_OBJECT(dlg), "ctx", ctx, g_free);

  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_margin_start(vbox, 16);
  gtk_widget_set_margin_end(vbox, 16);
  gtk_widget_set_margin_top(vbox, 16);
  gtk_widget_set_margin_bottom(vbox, 16);
  gtk_window_set_child(GTK_WINDOW(dlg), vbox);

  gtk_box_append(GTK_BOX(vbox), gtk_label_new("Image file path:"));
  GtkWidget *path_e = gtk_entry_new();
  char def[512];
  snprintf(def, sizeof(def), "%s/sdcard.img", g_get_home_dir());
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(path_e)), def, -1);
  ctx->path_entry = path_e;
  gtk_box_append(GTK_BOX(vbox), path_e);

  gtk_box_append(GTK_BOX(vbox), gtk_label_new("Card size:"));
  const char *sznames[SD_SIZE_COUNT + 1];
  for (int i = 0; i < SD_SIZE_COUNT; i++)
    sznames[i] = sd_size_label(i);
  sznames[SD_SIZE_COUNT] = NULL;
  GtkWidget *dd = gtk_drop_down_new_from_strings(sznames);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dd), SD_SIZE_32MB);
  ctx->dd_size = dd;
  gtk_box_append(GTK_BOX(vbox), dd);

  gtk_box_append(GTK_BOX(vbox),gtk_label_new("Format:"));
  const char *formats[]={"Raw image","FAT12","FAT16","FAT32","exFAT (partitioned)",NULL};
  ctx->dd_format=gtk_drop_down_new_from_strings(formats);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->dd_format),SD_IMAGE_RAW);
  gtk_box_append(GTK_BOX(vbox),ctx->dd_format);
  gtk_box_append(GTK_BOX(vbox),gtk_label_new("Volume label (up to 11 ASCII characters):"));
  ctx->label_entry=gtk_entry_new();
  gtk_entry_set_max_length(GTK_ENTRY(ctx->label_entry),11);
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->label_entry)),"6502CAED",-1);
  gtk_box_append(GTK_BOX(vbox),ctx->label_entry);
  ctx->format_hint=gtk_label_new("");
  gtk_label_set_wrap(GTK_LABEL(ctx->format_hint),TRUE);
  gtk_box_append(GTK_BOX(vbox),ctx->format_hint);

  GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(hbox, GTK_ALIGN_END);
  GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
  GtkWidget *btn_ok = gtk_button_new_with_label("Create");
  gtk_widget_add_css_class(btn_ok, "suggested-action");
  ctx->create_button=btn_ok;
  g_signal_connect(ctx->dd_size,"notify::selected",G_CALLBACK(sd_profile_format_changed),ctx);
  g_signal_connect(ctx->dd_format,"notify::selected",G_CALLBACK(sd_profile_format_changed),ctx);
  sd_profile_format_changed(NULL,NULL,ctx);
  g_signal_connect_swapped(btn_cancel, "clicked", G_CALLBACK(gtk_window_close),
                           dlg);
  g_signal_connect(btn_ok, "clicked", G_CALLBACK(sd_create_ok_cb), ctx);
  gtk_box_append(GTK_BOX(hbox), btn_cancel);
  gtk_box_append(GTK_BOX(hbox), btn_ok);
  gtk_box_append(GTK_BOX(vbox), hbox);
  gtk_window_present(GTK_WINDOW(dlg));
}

static void sd_dup_save_cb(GObject *src, GAsyncResult *res, gpointer ud) {
  g_autoptr(GtkWidget) btn = GTK_WIDGET(ud);
  if (!gtk_widget_get_root(btn)) return;
  GtkWidget *entry = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "entry");
  GtkWidget *warn = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "warn");
  GError *err = NULL;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(src), res, &err);
  if (!file) {
    if (err)
      g_error_free(err);
    return;
  }
  char *dest = g_file_get_path(file);
  g_object_unref(file);
  if (!dest)
    return;
  const char *src_path =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(entry)));
  if (src_path && src_path[0]) {
    if (sd_duplicate_image(src_path,dest)) {
      gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(entry)), dest, -1);
      sd_img_update_warn(entry, warn);
    } else gtk_label_set_text(GTK_LABEL(warn),"Duplicate failed: use a new filename and check disk space.");
  }
  g_free(dest);
}

static void on_sd_dup_clicked(GtkButton *btn, gpointer ud) {
  (void)ud;
  GtkWidget *win = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "win");
  GtkFileDialog *dlg = gtk_file_dialog_new();
  sim_win_t *w=g_object_get_data(G_OBJECT(btn),"sim");
  if(w) sim_pause(&w->sim);
  gtk_file_dialog_set_title(dlg, "Save Duplicate As");
  gtk_file_dialog_set_initial_name(dlg, "sdcard_copy.img");
  gtk_file_dialog_save(dlg, GTK_WINDOW(win), NULL, sd_dup_save_cb, g_object_ref(btn));
  g_object_unref(dlg);
}

static void sd_delete_confirmed_cb(GtkAlertDialog *ad, GAsyncResult *res,
                                   gpointer ud) {
  g_autoptr(GtkWidget) btn = GTK_WIDGET(ud);
  if(!gtk_widget_get_root(btn)) return;
  GtkWidget *entry = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "entry");
  GtkWidget *warn = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "warn");
  int idx = gtk_alert_dialog_choose_finish(ad, res, NULL);
  if (idx != 0)
    return; /* 0 = Delete, 1 = Cancel */
  const char *path =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(entry)));
  if (path && path[0]) {
    remove(path);
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(entry)), "", -1);
    gtk_label_set_text(GTK_LABEL(warn), "");
  }
}

static void on_sd_delete_clicked(GtkButton *btn, gpointer ud) {
  (void)ud;
  GtkWidget *win = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "win");
  GtkWidget *entry = (GtkWidget *)g_object_get_data(G_OBJECT(btn), "entry");
  const char *path =
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(entry)));
  if (!path || !path[0])
    return;
  char msg[600];
  snprintf(
      msg, sizeof(msg),
      "Permanently delete this image file?\n\n%s\n\nThis cannot be undone.",
      path);
  const char *btns[] = {"Delete", "Cancel", NULL};
  GtkAlertDialog *ad = gtk_alert_dialog_new("%s", msg);
  gtk_alert_dialog_set_buttons(ad, btns);
  gtk_alert_dialog_set_cancel_button(ad, 1);
  gtk_alert_dialog_set_default_button(ad, 1);
  gtk_alert_dialog_choose(ad, GTK_WINDOW(win), NULL,
                          (GAsyncReadyCallback)sd_delete_confirmed_cb, g_object_ref(btn));
  g_object_unref(ad);
}

static void show_profile_editor(sim_win_t *w, simprofile_t *prof, bool is_new) {
  GtkWidget *dlg = gtk_window_new();
  gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
  gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(w->window));
  gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dlg), 560, 640);

  /* Match dark/light theme of the parent simulator window.
   * Must also set a GtkHeaderBar — without it the system titlebar is used
   * and CSS colour classes have no effect on it. */
  if (gtk_widget_has_css_class(w->window, "dark")) {
    gtk_widget_add_css_class(dlg, "dark");
    gtk_widget_remove_css_class(dlg, "light");
  } else {
    gtk_widget_add_css_class(dlg, "light");
    gtk_widget_remove_css_class(dlg, "dark");
  }
  GtkWidget *prof_hdr = gtk_header_bar_new();
  gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(prof_hdr), TRUE);
  gtk_header_bar_set_title_widget(
      GTK_HEADER_BAR(prof_hdr),
      gtk_label_new(is_new ? "New Profile" : "Edit Profile"));
  gtk_window_set_titlebar(GTK_WINDOW(dlg), prof_hdr);

  /* Working copy */
  simprofile_t *p = calloc(1, sizeof(*p));
  *p = *prof;

  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(GTK_WINDOW(dlg), root);

  /* Scrolled content */
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(scroll, TRUE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_box_append(GTK_BOX(root), scroll);

  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
  gtk_widget_set_margin_start(grid, 12);
  gtk_widget_set_margin_end(grid, 12);
  gtk_widget_set_margin_top(grid, 12);
  gtk_widget_set_margin_bottom(grid, 12);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), grid);

  int row = 0;
#define LABEL(txt) gtk_label_new(txt)
#define HEAD(txt)                                                              \
  {                                                                            \
    GtkWidget *h = gtk_label_new(txt);                                         \
    gtk_widget_add_css_class(h, "heading");                                    \
    gtk_widget_set_halign(h, GTK_ALIGN_START);                                 \
    gtk_widget_set_margin_top(h, 8);                                           \
    gtk_grid_attach(GTK_GRID(grid), h, 0, row++, 4, 1);                        \
  }
#define ROW2(lbl, widget)                                                      \
  {                                                                            \
    GtkWidget *l = LABEL(lbl);                                                 \
    gtk_widget_set_halign(l, GTK_ALIGN_END);                                   \
    gtk_grid_attach(GTK_GRID(grid), l, 0, row, 1, 1);                          \
    gtk_grid_attach(GTK_GRID(grid), widget, 1, row, 3, 1);                     \
    row++;                                                                     \
  }

  /* Identity */
  HEAD("Profile");
  GtkWidget *e_name = gtk_entry_new();
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_name)), p->name,
                            -1);
  ROW2("Name:", e_name);

  GtkWidget *e_desc = gtk_entry_new();
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_desc)),
                            p->description, -1);
  ROW2("Description:", e_desc);

  GtkWidget *chk_global = gtk_check_button_new_with_label("Global profile");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_global), p->is_global);
  gtk_grid_attach(GTK_GRID(grid), chk_global, 1, row++, 3, 1);

  /* CPU */
  HEAD("CPU");
  const char *cpu_opts[] = {"6502", "6502 (undoc)", "65C02", "65816", NULL};
  GtkWidget *dd_cpu = gtk_drop_down_new_from_strings(cpu_opts);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_cpu), (guint)(p->cpu_type & 3));
  ROW2("CPU Type:", dd_cpu);

  /* $DB=STP option — only for 6502/6502U */
  GtkWidget *chk_stp_db = gtk_check_button_new_with_label(
      "$DB = STP  (treat opcode $DB as halt on 6502)");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_stp_db),
                              false); /* runtime-only — see toolbar $DB=STP */
  gtk_widget_set_visible(chk_stp_db, p->cpu_type == PROFILE_CPU_6502 ||
                                         p->cpu_type == PROFILE_CPU_6502U);
  gtk_grid_attach(GTK_GRID(grid), chk_stp_db, 1, row++, 3, 1);

  /* ROM ranges */
  HEAD("ROM Ranges");
  GtkWidget *rom_enable[PROFILE_ROM_MAX];
  GtkWidget *rom_from[PROFILE_ROM_MAX];
  GtkWidget *rom_to[PROFILE_ROM_MAX];
  GtkWidget *rom_bank[PROFILE_ROM_MAX];
  GtkWidget *rom_rw[PROFILE_ROM_MAX];
  GtkWidget *rom_lock[PROFILE_ROM_MAX];

  for (int i = 0; i < PROFILE_ROM_MAX; i++) {
    char lbl[32];
    snprintf(lbl, sizeof(lbl), "ROM%d:", i);
    rom_enable[i] = gtk_check_button_new_with_label("Enable");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(rom_enable[i]),
                                p->rom[i].enabled);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new(lbl), 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), rom_enable[i], 1, row, 1, 1);
    row++;

    rom_from[i] = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(rom_from[i]), 4);
    gtk_widget_set_size_request(rom_from[i], 70, -1);
    char hx[8];
    snprintf(hx, sizeof(hx), "%04X", p->rom[i].from);
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(rom_from[i])), hx,
                              -1);
    rom_to[i] = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(rom_to[i]), 4);
    gtk_widget_set_size_request(rom_to[i], 70, -1);
    snprintf(hx, sizeof(hx), "%04X", p->rom[i].to);
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(rom_to[i])), hx,
                              -1);

    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(hbox), gtk_label_new("From $"));
    gtk_box_append(GTK_BOX(hbox), rom_from[i]);
    gtk_box_append(GTK_BOX(hbox), gtk_label_new("To $"));
    gtk_box_append(GTK_BOX(hbox), rom_to[i]);
    gtk_grid_attach(GTK_GRID(grid), hbox, 1, row++, 3, 1);

    /* Bank: "All" or 0-255 */
    GtkStringList *bank_opts = gtk_string_list_new(NULL);
    gtk_string_list_append(bank_opts, "All");
    for (unsigned bank = 0; bank < 256; ++bank) {
      char label[4];
      snprintf(label, sizeof(label), "%u", bank);
      gtk_string_list_append(bank_opts, label);
    }
    rom_bank[i] = gtk_drop_down_new(G_LIST_MODEL(bank_opts), NULL);
    {
      guint bsel = (p->rom[i].bank < 0) ? 0 : (guint)(p->rom[i].bank + 1);
      if (bsel > 256)
        bsel = 0;
      gtk_drop_down_set_selected(GTK_DROP_DOWN(rom_bank[i]), bsel);
    }
    gtk_widget_set_tooltip_text(rom_bank[i],
                                "Bank: All = active in every bank");

    /* R/W bit — plain entry: -1=none, 0-7=bit number */
    {
      char _rwtxt[8];
      snprintf(_rwtxt, sizeof(_rwtxt), "%d", p->rom[i].rw_bit);
      rom_rw[i] = gtk_entry_new();
      gtk_entry_set_max_length(GTK_ENTRY(rom_rw[i]), 2);
      gtk_widget_set_size_request(rom_rw[i], 50, -1);
      gtk_widget_set_hexpand(rom_rw[i], FALSE);
      gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(rom_rw[i])),
                                _rwtxt, -1);
      gtk_widget_set_tooltip_text(rom_rw[i],
                                  "Which bit in the ROM control register "
                                  "controls R/W for this range (0-7)");
    }

    /* Lock bit — plain entry: -1=none, 0-7=bit number */
    {
      char _lktxt[8];
      snprintf(_lktxt, sizeof(_lktxt), "%d", p->rom[i].lock_bit);
      rom_lock[i] = gtk_entry_new();
      gtk_entry_set_max_length(GTK_ENTRY(rom_lock[i]), 2);
      gtk_widget_set_size_request(rom_lock[i], 50, -1);
      gtk_widget_set_hexpand(rom_lock[i], FALSE);
      gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(rom_lock[i])),
                                _lktxt, -1);
      gtk_widget_set_tooltip_text(rom_lock[i],
                                  "Which bit in the ROM control register locks "
                                  "this range until reset (0-7)");
    }

    GtkWidget *hbox2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(hbox2), gtk_label_new("Bank:"));
    gtk_box_append(GTK_BOX(hbox2), rom_bank[i]);
    gtk_box_append(GTK_BOX(hbox2), gtk_label_new("R/W bit:"));
    gtk_box_append(GTK_BOX(hbox2), rom_rw[i]);
    gtk_box_append(GTK_BOX(hbox2), gtk_label_new("Lock bit:"));
    gtk_box_append(GTK_BOX(hbox2), rom_lock[i]);
    gtk_grid_attach(GTK_GRID(grid), hbox2, 1, row++, 3, 1);
  }

  /* ROM control register */
  HEAD("ROM Control Register");
  GtkWidget *chk_rctrl = gtk_check_button_new_with_label("Enable");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_rctrl), p->rom_ctrl.enabled);
  gtk_grid_attach(GTK_GRID(grid), chk_rctrl, 1, row++, 3, 1);
  GtkWidget *e_rctrl = gtk_entry_new();
  gtk_entry_set_max_length(GTK_ENTRY(e_rctrl), 4);
  gtk_widget_set_size_request(e_rctrl, 70, -1);
  char hx[8];
  snprintf(hx, sizeof(hx), "%04X", p->rom_ctrl.addr);
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_rctrl)), hx, -1);
  ROW2("Address $:", e_rctrl);

  /* IO devices */
  HEAD("IO Devices");
#define IO_ROW(label, chk, e_addr, io_field)                                   \
  {                                                                            \
    chk = gtk_check_button_new_with_label(label);                              \
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk), p->io_field.enabled);   \
    e_addr = gtk_entry_new();                                                  \
    gtk_entry_set_max_length(GTK_ENTRY(e_addr), 4);                            \
    gtk_widget_set_size_request(e_addr, 70, -1);                               \
    snprintf(hx, sizeof(hx), "%04X", p->io_field.addr);                        \
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_addr)), hx,     \
                              -1);                                             \
    GtkWidget *_hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);               \
    gtk_box_append(GTK_BOX(_hb), chk);                                         \
    gtk_box_append(GTK_BOX(_hb), gtk_label_new("Addr $"));                     \
    gtk_box_append(GTK_BOX(_hb), e_addr);                                      \
    gtk_grid_attach(GTK_GRID(grid), _hb, 1, row++, 3, 1);                      \
  }

  GtkWidget *chk_via1, *e_via1;
  GtkWidget *chk_via2, *e_via2;
  GtkWidget *chk_acia, *e_acia;
  GtkWidget *chk_tx, *e_tx;
  GtkWidget *chk_rx, *e_rx;
  GtkWidget *chk_status, *e_status;
  IO_ROW("VIA1", chk_via1, e_via1, via1);
  IO_ROW("VIA2", chk_via2, e_via2, via2);
  IO_ROW("ACIA", chk_acia, e_acia, acia);
  IO_ROW("Console TX", chk_tx, e_tx, simio_tx);
  IO_ROW("Console RX", chk_rx, e_rx, simio_rx);
  IO_ROW("Console status (optional)", chk_status, e_status, simio_status);

  /* Banking */
  HEAD("Banking (6502/65C02 only)");
  GtkWidget *chk_bank, *e_bank;
  IO_ROW("Bank Register", chk_bank, e_bank, bank_reg);
  GtkWidget *e_bwin = gtk_entry_new();
  gtk_entry_set_max_length(GTK_ENTRY(e_bwin), 4);
  gtk_widget_set_size_request(e_bwin, 70, -1);
  snprintf(hx, sizeof(hx), "%04X", p->bank_window);
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_bwin)), hx, -1);
  ROW2("Window $:", e_bwin);
  GtkWidget *e_bwsz = gtk_entry_new();
  gtk_entry_set_max_length(GTK_ENTRY(e_bwsz), 4);
  gtk_widget_set_size_request(e_bwsz, 70, -1);
  snprintf(hx, sizeof(hx), "%04X", p->bank_window_sz);
  gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_bwsz)), hx, -1);
  ROW2("Window Size $:", e_bwsz);
  GtkWidget *spn_banks = gtk_spin_button_new_with_range(0, 255, 1);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spn_banks), p->bank_num);
  ROW2("Num Banks:", spn_banks);

  /* LCD Display — widget variables at function scope so ctx can see them */
  GtkWidget *chk_lcd = NULL, *dd_lcd_bus = NULL, *dd_lcd_rom = NULL;
  GtkWidget *spn_lcd_cols = NULL, *spn_lcd_rows = NULL, *chk_lcd_strict = NULL;
  GtkWidget *e_lcd_rs = NULL, *e_lcd_rw = NULL, *e_lcd_e = NULL;
  GtkWidget *e_lcd_d[8] = {NULL};
  GtkWidget *lcd_d03 = NULL;
  HEAD("LCD Display (HD44780)");
  {
    /* Helper macro for compact pin entry: format "1A0"=VIA1 port A bit 0 */
#define PIN_ENTRY(field)                                                       \
  {                                                                            \
    char _pb[8];                                                               \
    lcd_pin_format(&p->lcd.field, _pb, sizeof(_pb));                           \
    e_lcd_##field = gtk_entry_new();                                           \
    gtk_entry_set_max_length(GTK_ENTRY(e_lcd_##field), 3);                     \
    gtk_widget_set_size_request(e_lcd_##field, 50, -1);                        \
    gtk_widget_set_hexpand(e_lcd_##field, FALSE);                              \
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_lcd_##field)),  \
                              _pb, -1);                                        \
    gtk_widget_set_tooltip_text(                                               \
        e_lcd_##field,                                                         \
        "Pin: VIA(1/2) Port(A/B) Bit(0-7)  e.g. 1A0 = VIA1 port A bit 0");     \
  }

    /* Enable + bus width row */
    chk_lcd = gtk_check_button_new_with_label("Enable LCD");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_lcd), p->lcd.enabled);
    dd_lcd_bus = gtk_drop_down_new_from_strings(
        (const char *[]){"8-bit", "4-bit", NULL});
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_lcd_bus),
                               p->lcd.bus_width == 4 ? 1 : 0);
    gtk_widget_set_tooltip_text(dd_lcd_bus, "Interface bus width");

    GtkWidget *lcd_top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(lcd_top), chk_lcd);
    gtk_box_append(GTK_BOX(lcd_top), gtk_label_new("Bus:"));
    gtk_box_append(GTK_BOX(lcd_top), dd_lcd_bus);
    gtk_grid_attach(GTK_GRID(grid), lcd_top, 0, row++, 4, 1);

    /* Geometry row */
    spn_lcd_cols = gtk_spin_button_new_with_range(1, 40, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(spn_lcd_cols), p->lcd.cols);
    spn_lcd_rows = gtk_spin_button_new_with_range(1, 4, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(spn_lcd_rows), p->lcd.rows);
    chk_lcd_strict = gtk_check_button_new_with_label("Strict timing");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_lcd_strict),
                                p->lcd.strict);
    GtkWidget *lcd_geom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(lcd_geom), gtk_label_new("Cols:"));
    gtk_box_append(GTK_BOX(lcd_geom), spn_lcd_cols);
    gtk_box_append(GTK_BOX(lcd_geom), gtk_label_new("Rows:"));
    gtk_box_append(GTK_BOX(lcd_geom), spn_lcd_rows);
    gtk_box_append(GTK_BOX(lcd_geom), chk_lcd_strict);
    gtk_grid_attach(GTK_GRID(grid), lcd_geom, 0, row++, 4, 1);
    dd_lcd_rom = gtk_drop_down_new_from_strings(
        (const char *[]){"A00 (Japanese, approximate)", "A02 (European, approximate)", NULL});
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_lcd_rom), p->lcd.rom == LCD_ROM_A02 ? 1 : 0);
    ROW2("Character ROM:", dd_lcd_rom);


    /* Control pins row: RS, RW, E — each with a pick button */
    PIN_ENTRY(rs);
    PIN_ENTRY(rw);
    PIN_ENTRY(e);
    GtkWidget *lcd_ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(lcd_ctrl), gtk_label_new("RS:"));
    gtk_box_append(GTK_BOX(lcd_ctrl), make_pin_row(e_lcd_rs, dlg, "RS"));
    gtk_box_append(GTK_BOX(lcd_ctrl), gtk_label_new("RW:"));
    gtk_box_append(GTK_BOX(lcd_ctrl), make_pin_row(e_lcd_rw, dlg, "RW"));
    gtk_box_append(GTK_BOX(lcd_ctrl), gtk_label_new("E:"));
    gtk_box_append(GTK_BOX(lcd_ctrl), make_pin_row(e_lcd_e, dlg, "E"));
    gtk_grid_attach(GTK_GRID(grid), lcd_ctrl, 0, row++, 4, 1);

    /* Data pins D0-D3 */
    {
      char _pb[8];
      for (int _i = 0; _i < 8; _i++) {
        /* In 4-bit mode: D4-D7 are in data[0-3], D0-D3 unused.
         * We show D4-D7 in e_lcd_d[0-3] (d03 row hidden, d47 row shows).
         * e_lcd_d[4-7] hold D4-D7 for 8-bit mode.
         * For 4-bit: e_lcd_d[0-3] = data[0-3], e_lcd_d[4-7] = same.
         * For 8-bit: e_lcd_d[0-7] = data[0-7]. */
        /* In 4-bit mode: D4-D7 stored in data[0-3]
         * so e_lcd_d[4-7] (the visible d47 row) reads from data[0-3] */
        int data_idx = (p->lcd.bus_width == 4 && _i >= 4) ? _i - 4 : _i;
        lcd_pin_format(&p->lcd.data[data_idx], _pb, sizeof(_pb));
        e_lcd_d[_i] = gtk_entry_new();
        gtk_entry_set_max_length(GTK_ENTRY(e_lcd_d[_i]), 3);
        gtk_widget_set_size_request(e_lcd_d[_i], 50, -1);
        gtk_widget_set_hexpand(e_lcd_d[_i], FALSE);
        gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_lcd_d[_i])),
                                  _pb, -1);
        gtk_widget_set_tooltip_text(
            e_lcd_d[_i], "Pin: VIA(1/2) Port(A/B) Bit(0-7)  e.g. 1A0");
      }
    }
    lcd_d03 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(lcd_d03), gtk_label_new("D0:"));
    gtk_box_append(GTK_BOX(lcd_d03), make_pin_row(e_lcd_d[0], dlg, "D0"));
    gtk_box_append(GTK_BOX(lcd_d03), gtk_label_new("D1:"));
    gtk_box_append(GTK_BOX(lcd_d03), make_pin_row(e_lcd_d[1], dlg, "D1"));
    gtk_box_append(GTK_BOX(lcd_d03), gtk_label_new("D2:"));
    gtk_box_append(GTK_BOX(lcd_d03), make_pin_row(e_lcd_d[2], dlg, "D2"));
    gtk_box_append(GTK_BOX(lcd_d03), gtk_label_new("D3:"));
    gtk_box_append(GTK_BOX(lcd_d03), make_pin_row(e_lcd_d[3], dlg, "D3"));
    gtk_grid_attach(GTK_GRID(grid), lcd_d03, 0, row++, 4, 1);
    /* Hide D0-D3 row in 4-bit mode */
    if (p->lcd.bus_width == 4)
      gtk_widget_set_visible(lcd_d03, FALSE);

    /* Data pins D4-D7 */
    GtkWidget *lcd_d47 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(lcd_d47), gtk_label_new("D4:"));
    gtk_box_append(GTK_BOX(lcd_d47), make_pin_row(e_lcd_d[4], dlg, "D4"));
    gtk_box_append(GTK_BOX(lcd_d47), gtk_label_new("D5:"));
    gtk_box_append(GTK_BOX(lcd_d47), make_pin_row(e_lcd_d[5], dlg, "D5"));
    gtk_box_append(GTK_BOX(lcd_d47), gtk_label_new("D6:"));
    gtk_box_append(GTK_BOX(lcd_d47), make_pin_row(e_lcd_d[6], dlg, "D6"));
    gtk_box_append(GTK_BOX(lcd_d47), gtk_label_new("D7:"));
    gtk_box_append(GTK_BOX(lcd_d47), make_pin_row(e_lcd_d[7], dlg, "D7"));
    gtk_grid_attach(GTK_GRID(grid), lcd_d47, 0, row++, 4, 1);

#undef PIN_ENTRY
  }

  /* ---- SD Card section ---- */
  {
    HEAD("SD Card (SPI)");

    /* Enable + strict on same row */
    GtkWidget *chk_sd = gtk_check_button_new_with_label("Enable");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_sd), p->sd.enabled);
    GtkWidget *chk_sd_strict = gtk_check_button_new_with_label("Strict timing");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_sd_strict), p->sd.strict);
    GtkWidget *sd_en_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(sd_en_row), chk_sd);
    gtk_box_append(GTK_BOX(sd_en_row), chk_sd_strict);
    GtkWidget *chk_sd_read_only =
        gtk_check_button_new_with_label("Read-only image");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_sd_read_only),
                                p->sd.read_only);
    gtk_box_append(GTK_BOX(sd_en_row), chk_sd_read_only);
    g_object_set_data(G_OBJECT(dlg), "sd_read_only", chk_sd_read_only);
    gtk_grid_attach(GTK_GRID(grid), sd_en_row, 0, row++, 4, 1);

    GtkWidget *type_lbl = gtk_label_new("Card type:");
    gtk_widget_set_halign(type_lbl, GTK_ALIGN_END);
    gtk_grid_attach(GTK_GRID(grid), type_lbl, 0, row, 1, 1);
    const char *types[] = {"Auto (by image size)", "SDSC", "SDHC (block addressed)", "SDXC", NULL};
    GtkWidget *dd_sd_type = gtk_drop_down_new_from_strings(types);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_sd_type),
        p->sd.card_mode <= SD_CARD_SDXC ? (guint)p->sd.card_mode : SD_CARD_AUTO);
    gtk_grid_attach(GTK_GRID(grid), dd_sd_type, 1, row++, 3, 1);
    g_object_set_data(G_OBJECT(dlg), "sd_type", dd_sd_type);

    /* Pin rows with picker buttons — reuse make_pin_row like LCD */
    const char *sd_pnames[] = {"SCK:", "MOSI:", "MISO:", "CS:"};
    spi_pin_t *sd_pins[] = {&p->sd.sck, &p->sd.mosi, &p->sd.miso, &p->sd.cs};
    GtkWidget *sd_pentries[4];
    for (int _i = 0; _i < 4; _i++) {
      GtkWidget *lbl = gtk_label_new(sd_pnames[_i]);
      gtk_widget_set_halign(lbl, GTK_ALIGN_END);
      gtk_grid_attach(GTK_GRID(grid), lbl, 0, row, 1, 1);
      char pb[8];
      spi_pin_format(sd_pins[_i], pb, sizeof(pb));
      GtkWidget *e = gtk_entry_new();
      gtk_entry_set_max_length(GTK_ENTRY(e), 3);
      gtk_widget_set_size_request(e, 56, -1);
      gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e)), pb, -1);
      /* Wrap in make_pin_row for the ... picker button */
      GtkWidget *pr = make_pin_row(e, dlg, sd_pnames[_i]);
      gtk_grid_attach(GTK_GRID(grid), pr, 1, row++, 3, 1);
      sd_pentries[_i] = e;
    }

    /* Card image path + status */
    GtkWidget *img_lbl = gtk_label_new("Image:");
    gtk_widget_set_halign(img_lbl, GTK_ALIGN_END);
    gtk_grid_attach(GTK_GRID(grid), img_lbl, 0, row, 1, 1);

    GtkWidget *e_img = gtk_entry_new();
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(e_img)),
                              p->sd.image_path[0] ? p->sd.image_path : "", -1);
    gtk_widget_set_hexpand(e_img, TRUE);

    /* Warn if path set but file doesn't exist */
    GtkWidget *img_warn = gtk_label_new("");
    gtk_widget_add_css_class(img_warn, "error");
    gtk_widget_set_halign(img_warn, GTK_ALIGN_START);
    if (p->sd.image_path[0]) {
      struct stat _st;
      if (stat(p->sd.image_path, &_st) != 0)
        gtk_label_set_text(GTK_LABEL(img_warn), "⚠ File not found");
    }

    /* Image row: entry + Browse button */
    GtkWidget *img_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_append(GTK_BOX(img_box), e_img);

    /* Browse button opens file chooser */
    GtkWidget *btn_browse = gtk_button_new_with_label("Browse…");
    g_object_set_data(G_OBJECT(btn_browse), "entry", e_img);
    g_object_set_data(G_OBJECT(btn_browse), "warn", img_warn);
    g_object_set_data(G_OBJECT(btn_browse), "win", dlg);
    g_signal_connect(btn_browse, "clicked", G_CALLBACK(on_sd_image_browse),
                     NULL);
    gtk_box_append(GTK_BOX(img_box), btn_browse);
    gtk_grid_attach(GTK_GRID(grid), img_box, 1, row++, 3, 1);
    gtk_grid_attach(GTK_GRID(grid), img_warn, 1, row++, 3, 1);

    /* File management buttons: Create, Duplicate, Delete */
    GtkWidget *sd_file_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn_create = gtk_button_new_with_label("Create new…");
    GtkWidget *btn_dup = gtk_button_new_with_label("Duplicate…");
    GtkWidget *btn_del = gtk_button_new_with_label("Delete…");
    gtk_widget_add_css_class(btn_del, "destructive-action");
    g_object_set_data(G_OBJECT(btn_create), "entry", e_img);
    g_object_set_data(G_OBJECT(btn_create), "warn", img_warn);
    g_object_set_data(G_OBJECT(btn_create), "win", dlg);
    g_object_set_data(G_OBJECT(btn_dup), "entry", e_img);
    g_object_set_data(G_OBJECT(btn_dup), "warn", img_warn);
    g_object_set_data(G_OBJECT(btn_dup), "win", dlg);
    g_object_set_data(G_OBJECT(btn_dup), "sim", w);
    g_object_set_data(G_OBJECT(btn_del), "entry", e_img);
    g_object_set_data(G_OBJECT(btn_del), "warn", img_warn);
    g_object_set_data(G_OBJECT(btn_del), "win", dlg);
    g_signal_connect(btn_create, "clicked", G_CALLBACK(on_sd_create_clicked),
                     NULL);
    g_signal_connect(btn_dup, "clicked", G_CALLBACK(on_sd_dup_clicked), NULL);
    g_signal_connect(btn_del, "clicked", G_CALLBACK(on_sd_delete_clicked),
                     NULL);
    gtk_box_append(GTK_BOX(sd_file_box), btn_create);
    gtk_box_append(GTK_BOX(sd_file_box), btn_dup);
    gtk_box_append(GTK_BOX(sd_file_box), btn_del);
    gtk_grid_attach(GTK_GRID(grid), sd_file_box, 1, row++, 3, 1);

    /* Store in ctx after ctx is allocated (done below) */
    g_object_set_data(G_OBJECT(dlg), "sd_chk", chk_sd);
    g_object_set_data(G_OBJECT(dlg), "sd_strict", chk_sd_strict);
    g_object_set_data(G_OBJECT(dlg), "sd_sck", sd_pentries[0]);
    g_object_set_data(G_OBJECT(dlg), "sd_mosi", sd_pentries[1]);
    g_object_set_data(G_OBJECT(dlg), "sd_miso", sd_pentries[2]);
    g_object_set_data(G_OBJECT(dlg), "sd_cs", sd_pentries[3]);
    g_object_set_data(G_OBJECT(dlg), "sd_img", e_img);
  }

#undef HEAD
#undef ROW2
#undef LABEL
#undef IO_ROW

  /* Clipboard actions have their own row to keep the dialog compact. */
  GtkWidget *clipboard_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start(clipboard_row, 12);
  gtk_widget_set_margin_end(clipboard_row, 12);
  gtk_widget_set_margin_top(clipboard_row, 8);
  GtkWidget *btn_import = gtk_button_new_with_label("Import from Clipboard…");
  GtkWidget *btn_export = gtk_button_new_with_label("Export to Clipboard…");
  gtk_widget_set_tooltip_text(btn_import, "Validate and import an assembly-comment profile");
  gtk_widget_set_tooltip_text(btn_export, "Copy the current profile as assembly comments");
  gtk_box_append(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(root), clipboard_row);
  gtk_box_append(GTK_BOX(clipboard_row), btn_import);
  gtk_box_append(GTK_BOX(clipboard_row), btn_export);

  /* Button row */
  GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start(btn_row, 12);
  gtk_widget_set_margin_end(btn_row, 12);
  gtk_widget_set_margin_top(btn_row, 8);
  gtk_widget_set_margin_bottom(btn_row, 8);
  gtk_box_append(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(root), btn_row);

  /* Make default button */
  GtkWidget *btn_default = gtk_button_new_with_label("Make Default");
  GtkWidget *btn_new_ed = gtk_button_new_with_label("New Profile");
  GtkWidget *btn_save = gtk_button_new_with_label("Save");
  GtkWidget *btn_apply = gtk_button_new_with_label("Apply");
  GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
  gtk_widget_set_tooltip_text(btn_new_ed, "Create a new profile from defaults");
  gtk_box_append(GTK_BOX(btn_row), btn_default);
  gtk_box_append(GTK_BOX(btn_row), btn_new_ed);
  GtkWidget *spacer = gtk_label_new("");
  gtk_widget_set_hexpand(spacer, TRUE);
  gtk_box_append(GTK_BOX(btn_row), spacer);
  gtk_box_append(GTK_BOX(btn_row), btn_save);
  gtk_box_append(GTK_BOX(btn_row), btn_apply);
  gtk_box_append(GTK_BOX(btn_row), btn_cancel);

  /* Collect widgets into context stored on the dialog window */
  EdCtx *ctx = calloc(1, sizeof(EdCtx));
  ctx->win = w;
  ctx->prof = p;
  ctx->is_new = is_new;
  ctx->e_name = e_name;
  ctx->e_desc = e_desc;
  ctx->chk_global = chk_global;
  ctx->dd_cpu = dd_cpu;
  for (int i = 0; i < PROFILE_ROM_MAX; i++) {
    ctx->rom_enable[i] = rom_enable[i];
    ctx->rom_from[i] = rom_from[i];
    ctx->rom_to[i] = rom_to[i];
    ctx->rom_bank[i] = rom_bank[i];
    ctx->rom_rw[i] = rom_rw[i];
    ctx->rom_lock[i] = rom_lock[i];
  }
  ctx->chk_rctrl = chk_rctrl;
  ctx->e_rctrl = e_rctrl;
  ctx->chk_via1 = chk_via1;
  ctx->e_via1 = e_via1;
  ctx->chk_via2 = chk_via2;
  ctx->e_via2 = e_via2;
  ctx->chk_acia = chk_acia;
  ctx->e_acia = e_acia;
  ctx->chk_tx = chk_tx;
  ctx->e_tx = e_tx;
  ctx->chk_rx = chk_rx;
  ctx->e_rx = e_rx;
  ctx->chk_status=chk_status;
  ctx->e_status=e_status;
  ctx->chk_bank = chk_bank;
  ctx->e_bank = e_bank;
  ctx->e_bwin = e_bwin;
  ctx->e_bwsz = e_bwsz;
  ctx->spn_banks = spn_banks;
  ctx->chk_lcd = chk_lcd;
  ctx->dd_lcd_bus = dd_lcd_bus;
  g_signal_connect(dd_lcd_bus, "notify::selected",
                   G_CALLBACK(on_lcd_bus_changed), ctx);
  ctx->spn_lcd_cols = spn_lcd_cols;
  ctx->spn_lcd_rows = spn_lcd_rows;
  ctx->chk_lcd_strict = chk_lcd_strict;
  ctx->dd_lcd_rom = dd_lcd_rom;
  ctx->e_lcd_rs = e_lcd_rs;
  ctx->e_lcd_rw = e_lcd_rw;
  ctx->e_lcd_e = e_lcd_e;
  for (int _i = 0; _i < 8; _i++)
    ctx->e_lcd_d[_i] = e_lcd_d[_i];
  ctx->lcd_d03_row = lcd_d03;
  /* SD card */
  ctx->chk_sd = NULL; /* set below in SD section */
  ctx->chk_sd_read_only =
      (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_read_only");
  ctx->dd_sd_type = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_type");
  ctx->chk_sd_strict = NULL;
  ctx->e_sd_sck = NULL;
  ctx->e_sd_mosi = NULL;
  ctx->e_sd_miso = NULL;
  ctx->e_sd_cs = NULL;
  ctx->e_sd_image = NULL;
  ctx->chk_stp_db = chk_stp_db;
  /* Pull SD widgets from dialog data store */
  ctx->chk_sd = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_chk");
  ctx->chk_sd_strict =
      (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_strict");
  ctx->e_sd_sck = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_sck");
  ctx->e_sd_mosi = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_mosi");
  ctx->e_sd_miso = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_miso");
  ctx->e_sd_cs = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_cs");
  ctx->e_sd_image = (GtkWidget *)g_object_get_data(G_OBJECT(dlg), "sd_img");
  g_object_set_data_full(G_OBJECT(dlg), "edctx", ctx, profile_ed_ctx_free);
  g_signal_connect(btn_import, "clicked", G_CALLBACK(on_profile_import), NULL);
  g_signal_connect(btn_export, "clicked", G_CALLBACK(on_profile_export), NULL);

  /* Helper to read all fields into profile */
  void (*read_fields)(EdCtx *ctx) = NULL; /* defined via lambda below */

#define READ_ENTRY_HEX(fld, widget)                                            \
  fld = (uint16_t)strtoul(                                                     \
      gtk_entry_buffer_get_text(gtk_entry_get_buffer(GTK_ENTRY(widget))),      \
      NULL, 16)
#define READ_CHECK(fld, widget)                                                \
  fld = gtk_check_button_get_active(GTK_CHECK_BUTTON(widget))

  /* Cancel */
  g_signal_connect_swapped(btn_cancel, "clicked",
                           G_CALLBACK(gtk_window_destroy), dlg);
  g_signal_connect(btn_new_ed, "clicked", G_CALLBACK(on_profile_new), w);

  g_signal_connect(btn_save, "clicked", G_CALLBACK(on_profile_ed_save), dlg);
  g_signal_connect(btn_apply, "clicked", G_CALLBACK(on_profile_ed_apply), dlg);
  g_signal_connect(btn_default, "clicked", G_CALLBACK(on_profile_ed_default),
                   dlg);

  gtk_window_present(GTK_WINDOW(dlg));
}

/* ---------------------------------------------------------------------------
 * sim_win_create
 * ------------------------------------------------------------------------- */
sim_win_t *sim_win_create(GtkWindow *parent,const simcfg_t *cfg,
                          gboolean dark_mode,const asm_image_t *image) {
  install_css();

  /* Source settings take precedence at launch. Use a local configuration
   * so the editor's saved preferences are not mutated. */
  simcfg_t launch_cfg = *cfg;
  simprofile_t source_profile;
  bool have_source_profile = cfg->override_profile[0] &&
      simprofile_load(&source_profile, cfg->override_profile);
  if(cfg->override_profile[0] && !have_source_profile) {
    GtkAlertDialog *ad=gtk_alert_dialog_new("Could not load the validated source profile; emulation was cancelled.");
    gtk_alert_dialog_show(ad,parent);g_object_unref(ad);return NULL;
  }
  bool confirm_profile_sd_write = false;
  if (have_source_profile) {
    launch_cfg.cpu_type =
        source_profile.cpu_type == PROFILE_CPU_65816 ? CPU_65816 :
        source_profile.cpu_type == PROFILE_CPU_65C02 ? CPU_65C02 : CPU_6502;
  }
  if(launch_cfg.cpu_type!=cfg->cpu_type || !image) {
    GtkAlertDialog *ad=gtk_alert_dialog_new("The source profile CPU does not match the assembled image.");
    gtk_alert_dialog_show(ad,parent);g_object_unref(ad);return NULL;
  }
  cfg = &launch_cfg;
  char load_error[512]={0};
  sim_win_t *w = g_new0(sim_win_t, 1);
  w->cfg = *cfg;

  /* Set project_dir early so simprofile_find_default finds project profiles */
  if (cfg->project_dir[0])
    snprintf(w->project_dir, sizeof(w->project_dir), "%s", cfg->project_dir);

  /* --- Initialise simulator --- */
  size_t backing_size = cfg->mem_size < 65536 ? 65536 : cfg->mem_size;
  if (cfg->cpu_type == CPU_65816 && backing_size == 65536)
    backing_size = MEM_MAX_SIZE;
  if (!sim_init(&w->sim, cfg->cpu_type, backing_size)) {
    GtkAlertDialog *ad=gtk_alert_dialog_new("Simulator: invalid configured memory size or unable to allocate RAM.");
    gtk_alert_dialog_show(ad,parent);g_object_unref(ad);g_free(w);return NULL;
  }
  /* Wire LCD tick callback */
  w->sim.tick_cb = lcd_tick_cb;
  w->sim.tick_ud = w;
  w->sim.speed = cfg->speed;
  w->sim.cpu.stp_on_db = cfg->stp_on_db;
  w->sim.cpu.stp_on_db = cfg->stp_on_db;
  w->sim.on_rts = cfg->on_rts;
  w->sim.on_brk = cfg->on_brk;

  /* Memory map: RAM fills everything initially */
  mem_add_ram(&w->sim.mem, 0x0000, (uint32_t)backing_size, 0, "RAM");

  /* VIAs — init only; IO registration done by sim_apply_profile */
  via_init(&w->sim.via[0], via_irq_cb, w);
  via_init(&w->sim.via[1], via_irq_cb, w);
  via_set_pb7_callback(&w->sim.via[0], via1_timer_pb7, w);
  via_set_pb7_callback(&w->sim.via[1], via2_timer_pb7, w);

  /* Load default profile and apply IO map */
  {
    simprofile_t prof;
    simprofile_t *found =
        simprofile_find_default(w->project_dir[0] ? w->project_dir : NULL);

    /* Override with embedded profile from source file if provided */
    if (have_source_profile) {
        free(found);
        found = NULL;
        prof = source_profile;
        /* Mark as embedded so UI can indicate it */
        if (prof.name[0] == '\0')
          snprintf(prof.name, sizeof(prof.name), "[src]");
        else {
          char tmp[sizeof(prof.name)];
          snprintf(tmp, sizeof(tmp), "[src] %.*s",
                   (int)sizeof(tmp) - 7, prof.name);
          snprintf(prof.name, sizeof(prof.name), "%s", tmp);
        }
        /* Delete the temp file now that it's loaded */
        remove(cfg->override_profile);
    }
    /* Override with last-used profile if it still exists on disk */
    else if (cfg->last_profile[0]) {
      simprofile_t *last = calloc(1, sizeof(*last));
      if (simprofile_load(last, cfg->last_profile)) {
        free(found);
        found = last;
      } else {
        free(last); /* file gone — stick with default */
      }
    }
    if (!have_source_profile) {
      if (found) {
        prof = *found;
        free(found);
      } else {
        simprofile_defaults(&prof);
        /* Built-in fallback exposes the emulated ACIA without requesting a
         * host connection. Explicit source/saved profiles default to auto. */
        prof.acia_auto_connect = 0;
      }
      /* Without source comments retain the assembled/configured CPU and opcode preference. */
      prof.allow_undoc=-1;
      if (cfg->cpu_type == CPU_65816)
        prof.cpu_type = PROFILE_CPU_65816;
      else if (cfg->cpu_type == CPU_65C02)
        prof.cpu_type = PROFILE_CPU_65C02;
      else
        prof.cpu_type = cfg->disasm_source_6502u ? PROFILE_CPU_6502U : PROFILE_CPU_6502;
    }
    if(!sim_assembly_profile_check(image,&prof,cfg->cpu_type,backing_size,
         load_error,sizeof load_error)) {
      GtkAlertDialog *ad=gtk_alert_dialog_new("Emulation cancelled: %s",load_error);
      gtk_alert_dialog_show(ad,parent);g_object_unref(ad);sim_free(&w->sim);g_free(w);return NULL;
    }
    confirm_profile_sd_write = simprofile_prepare_sd_write(&prof,
                                w->cfg.suppress_hardware_security_warnings);
    /* Initialise SD core before apply so timing is set correctly */
    spi_cfg_defaults(&w->sd_ui.cfg);
    sd_init(&w->sd_ui.sd, (uint64_t)sim_speed_hz(w->sim.speed), false);
    sim_apply_profile(w, &prof, cfg);
  }

  /* Slot zero is replaced by the assembled image. Other configured slots
     remain independent ROMs; reject ambiguous overlaps or incomplete reads. */
  bool loaded_ok=true;
  if(cfg->cpu_type!=CPU_65816 && w->profile.bank_reg.enabled && !w->sim.bank_enable) {
    snprintf(load_error,sizeof load_error,"Unable to allocate or configure the software bank window.");
    loaded_ok=false;
  }
  for(int i=1;i<SIMCFG_MAX_ROMS && loaded_ok;i++) {
    const simcfg_rom_t *r=&cfg->roms[i];
    if(!r->enabled || !r->path[0]) continue;
    if(w->sim.bank_enable && r->bank) continue; /* software-banked ROMs below */
    uint32_t addr=r->load_addr;
    if(cfg->cpu_type==CPU_65816 && addr<=0xffffu && r->bank<=255u)
      addr|=r->bank<<16;
    else if(r->bank!=0) {
      snprintf(load_error,sizeof load_error,"Invalid bank for external ROM slot %d.",i);
      loaded_ok=false;break;
    }
    loaded_ok=sim_load_external_rom(&w->sim,addr,r->path,image,load_error,sizeof load_error);
  }
  if(loaded_ok && w->sim.bank_enable && w->sim.bank_rom)
    memcpy(w->sim.bank_rom,w->sim.mem.ram+w->sim.bank_window,w->sim.bank_window_size);
  if(loaded_ok) loaded_ok=sim_reload_assembled(&w->sim,image,cfg->cpu_type,
      reset_assembly_profile,w,load_error,sizeof load_error);
  if(loaded_ok && w->sim.bank_enable) for(int i=1;i<SIMCFG_MAX_ROMS;i++) {
    const simcfg_rom_t *r=&cfg->roms[i];
    if(r->enabled && r->bank && r->path[0] &&
       !sim_bank_load_file(&w->sim,r->bank,r->load_addr,r->path)) {
      snprintf(load_error,sizeof load_error,"Cannot load software-banked ROM slot %d.",i);
      loaded_ok=false;break;
    }
  }
  if(!loaded_ok) {
    GtkAlertDialog *ad=gtk_alert_dialog_new("Emulation cancelled: %s",load_error);
    gtk_alert_dialog_show(ad,parent);g_object_unref(ad);
    acia_tcp_close(&w->sim.acia);sd_close(&w->sd_ui.sd);
    if(w->sd_ui.diag_fp) fclose(w->sd_ui.diag_fp);
    sim_free(&w->sim);g_free(w);return NULL;
  }

  /* --- GTK window --- */
  w->window = gtk_window_new();
  g_object_set_data_full(G_OBJECT(w->window),"sim-owner",w,g_free);
  gtk_window_set_title(GTK_WINDOW(w->window), "6502caEd Simulator");
  /* Apply dark/light mode to title bar */
  if (dark_mode) {
    gtk_widget_add_css_class(w->window, "dark");
    gtk_widget_remove_css_class(w->window, "light");
  } else {
    gtk_widget_add_css_class(w->window, "light");
    gtk_widget_remove_css_class(w->window, "dark");
  }
  /* Force GTK CSD title bar so our CSS colours it */
  GtkWidget *hdr = gtk_header_bar_new();
  gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(hdr), TRUE);
  gtk_window_set_titlebar(GTK_WINDOW(w->window), hdr);
  /* Set title on header bar */
  gtk_header_bar_set_title_widget(GTK_HEADER_BAR(hdr),
                                  gtk_label_new("6502caEd Simulator"));
  // gtk_window_set_default_size(GTK_WINDOW(w->window), 1280, 720);
  gtk_window_set_default_size(GTK_WINDOW(w->window), 1280, 720);
  if (parent)
    gtk_window_set_transient_for(GTK_WINDOW(w->window), parent);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(w->window), TRUE);
  /* Window-level key handler for F5/F6/F7/Ctrl+R */
  GtkEventController *control_keys = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(control_keys, GTK_PHASE_CAPTURE);
  g_signal_connect(control_keys, "key-pressed",
                   G_CALLBACK(on_control_key_press), w);
  gtk_widget_add_controller(w->window, control_keys);
  GtkEventController *win_keys = gtk_event_controller_key_new();
  g_signal_connect(win_keys, "key-pressed", G_CALLBACK(on_key_press), w);
  gtk_widget_add_controller(w->window, win_keys);

  g_signal_connect(w->window, "close-request", G_CALLBACK(on_close_request), w);
  g_signal_connect(w->window, "destroy", G_CALLBACK(on_close), w);

  /* --- Main vertical box --- */
  GtkWidget *main_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(GTK_WINDOW(w->window), main_vbox);

  /* --- Toolbar --- */
  GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start(toolbar, 6);
  gtk_widget_set_margin_end(toolbar, 6);
  gtk_widget_set_margin_top(toolbar, 4);
  gtk_widget_set_margin_bottom(toolbar, 4);

  w->btn_run = gtk_button_new_with_label("▶  Run (F5)");
  w->btn_stop = gtk_button_new_with_label("⏹  Stop (F6)");
  w->btn_step = gtk_button_new_with_label("⏭  Step (F7)");
  w->btn_reset = gtk_button_new_with_label("↺  Reset (Ctrl+R)");

  g_signal_connect(w->btn_run, "clicked", G_CALLBACK(on_run), w);
  g_signal_connect(w->btn_stop, "clicked", G_CALLBACK(on_stop), w);
  g_signal_connect(w->btn_step, "clicked", G_CALLBACK(on_step), w);
  g_signal_connect(w->btn_reset, "clicked", G_CALLBACK(on_reset), w);

  w->btn_reload = gtk_button_new_with_label("⟳  Reload ROM");
  gtk_widget_set_tooltip_text(
      w->btn_reload, "Reload assembled binary into simulator and reset");
  g_signal_connect(w->btn_reload, "clicked", G_CALLBACK(on_reload), w);

  /* Start paused — Stop is insensitive until running */
  gtk_widget_set_sensitive(w->btn_stop, FALSE);

  /* Clock selector with MHz, KHz and Hz cascading menus. */
  GtkWidget *dd_speed = build_speed_menu(w);
  GtkWidget *lbl_info = gtk_label_new("");
  gtk_widget_set_hexpand(lbl_info, TRUE);
  gtk_widget_set_halign(lbl_info, GTK_ALIGN_END);
  w->lbl_speed_info = lbl_info;
  update_speed_label(w, w->sim.speed);

  gtk_box_append(GTK_BOX(toolbar), w->btn_run);
  gtk_box_append(GTK_BOX(toolbar), w->btn_stop);
  gtk_box_append(GTK_BOX(toolbar), w->btn_step);
  gtk_box_append(GTK_BOX(toolbar), w->btn_reset);
  gtk_box_append(GTK_BOX(toolbar), build_hardware_reset_menu(w));
  gtk_box_append(GTK_BOX(toolbar), w->btn_reload);

  gtk_box_append(GTK_BOX(toolbar), gtk_separator_new(GTK_ORIENTATION_VERTICAL));

  /* Speed + info on row 1 */
  gtk_box_append(GTK_BOX(toolbar), dd_speed);
  /* Wrap speed label in a fixed-width box to prevent layout shifts
   * when warning text appears/disappears */
  /* Fixed-width container for speed label — prevents window resize when
   * warning text appears, which would shift the LCD panel horizontally */
  gtk_widget_set_hexpand(lbl_info, FALSE);
  gtk_widget_set_halign(lbl_info, GTK_ALIGN_END);
  /* Fixed character width so label never changes its natural size
   * regardless of warning text — prevents window resize */
  gtk_label_set_width_chars(GTK_LABEL(lbl_info), 28);
  gtk_label_set_max_width_chars(GTK_LABEL(lbl_info), 28);
  gtk_label_set_ellipsize(GTK_LABEL(lbl_info), PANGO_ELLIPSIZE_NONE);
  /* Spacer pushes speed label to the right without growing the window */
  GtkWidget *toolbar_spacer = gtk_label_new("");
  gtk_widget_set_hexpand(toolbar_spacer, TRUE);
  gtk_box_append(GTK_BOX(toolbar), toolbar_spacer);
  gtk_box_append(GTK_BOX(toolbar), lbl_info);

  /* Append row 1 toolbar */
  gtk_box_append(GTK_BOX(main_vbox), toolbar);
  gtk_box_append(GTK_BOX(main_vbox),
                 gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* --- Row 2 toolbar: Profile, CPU, RTS, BRK --- */
  GtkWidget *toolbar2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_widget_set_margin_start(toolbar2, 6);
  gtk_widget_set_margin_end(toolbar2, 6);
  gtk_widget_set_margin_top(toolbar2, 2);
  gtk_widget_set_margin_bottom(toolbar2, 2);

  /* Profile selector — ⚙ opens editor for current profile */
  {
    GtkWidget *lbl_prof = gtk_label_new("Profile:");
    gtk_widget_add_css_class(lbl_prof, "reg-name");
    w->dd_profile =
        gtk_drop_down_new_from_strings((const char *[]){"Default", NULL});
    gtk_widget_set_tooltip_text(
        w->dd_profile,
        "Memory map profile — controls ROM, IO and banking addresses");
    g_signal_connect(w->dd_profile, "notify::selected",
                     G_CALLBACK(on_profile_changed), w);
    GtkWidget *btn_edit_prof = gtk_button_new_with_label("⚙");
    gtk_widget_set_tooltip_text(btn_edit_prof, "Edit current profile");
    g_signal_connect(btn_edit_prof, "clicked", G_CALLBACK(on_profile_edit), w);
    GtkWidget *btn_new_prof = gtk_button_new_with_label("+");
    gtk_widget_set_tooltip_text(btn_new_prof, "New profile");
    g_signal_connect(btn_new_prof, "clicked", G_CALLBACK(on_profile_new), w);
    GtkWidget *btn_del_prof = gtk_button_new_with_label("🗑");
    gtk_widget_set_tooltip_text(btn_del_prof, "Delete current profile");
    g_signal_connect(btn_del_prof, "clicked", G_CALLBACK(on_profile_delete), w);
    gtk_box_append(GTK_BOX(toolbar2), lbl_prof);
    gtk_box_append(GTK_BOX(toolbar2), w->dd_profile);
    gtk_box_append(GTK_BOX(toolbar2), btn_edit_prof);
    gtk_box_append(GTK_BOX(toolbar2), btn_new_prof);
    gtk_box_append(GTK_BOX(toolbar2), btn_del_prof);
    /* STP on $DB checkbox */
    GtkWidget *chk_stp = gtk_check_button_new_with_label("$DB=STP");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_stp), w->cfg.stp_on_db);
    gtk_widget_set_tooltip_text(chk_stp,
                                "Treat opcode $DB as STP (halt) on 6502\n"
                                "Allows use of STP as halt on all CPU types");
    g_signal_connect(chk_stp, "toggled", G_CALLBACK(on_stp_db_toggled), w);
    gtk_box_append(GTK_BOX(toolbar2), chk_stp);
    gtk_box_append(GTK_BOX(toolbar2),
                   gtk_separator_new(GTK_ORIENTATION_VERTICAL));
  }

  /* CPU type */
  GtkWidget *lbl_cpu = gtk_label_new("CPU:");
  gtk_widget_add_css_class(lbl_cpu, "reg-name");
  const char *cpu_opts[] = {"6502", "65C02", "65816", NULL};
  w->dd_cpu = gtk_drop_down_new_from_strings(cpu_opts);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_cpu), (guint)cfg->cpu_type);
  gtk_widget_set_tooltip_text(w->dd_cpu,
                              "CPU type - changing resets the simulator");
  g_signal_connect(w->dd_cpu, "notify::selected", G_CALLBACK(on_cpu_changed),
                   w);
  gtk_box_append(GTK_BOX(toolbar2), lbl_cpu);
  gtk_box_append(GTK_BOX(toolbar2), w->dd_cpu);
  gtk_box_append(GTK_BOX(toolbar2),
                 gtk_separator_new(GTK_ORIENTATION_VERTICAL));

  /* RTS behaviour */
  GtkWidget *lbl_rts = gtk_label_new("RTS:");
  gtk_widget_add_css_class(lbl_rts, "reg-name");
  const char *rts_opts[] = {"Restart", "Halt", NULL};
  w->dd_on_rts = gtk_drop_down_new_from_strings(rts_opts);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_on_rts), (guint)cfg->on_rts);
  gtk_widget_set_tooltip_text(
      w->dd_on_rts, "RTS: Restart=jump to reset vector, Halt=pause simulator");
  g_signal_connect(w->dd_on_rts, "notify::selected", G_CALLBACK(on_rts_changed),
                   w);

  /* BRK behaviour */
  GtkWidget *lbl_brk = gtk_label_new("BRK:");
  gtk_widget_add_css_class(lbl_brk, "reg-name");
  const char *brk_opts[] = {"Normal", "Halt", NULL};
  w->dd_on_brk = gtk_drop_down_new_from_strings(brk_opts);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->dd_on_brk), (guint)cfg->on_brk);
  gtk_widget_set_tooltip_text(
      w->dd_on_brk,
      "BRK: Normal=vector to handler; Halt=pause before BRK. Step or Run executes it once.");
  g_signal_connect(w->dd_on_brk, "notify::selected", G_CALLBACK(on_brk_changed),
                   w);

  gtk_box_append(GTK_BOX(toolbar2), lbl_rts);
  gtk_box_append(GTK_BOX(toolbar2), w->dd_on_rts);
  gtk_box_append(GTK_BOX(toolbar2), lbl_brk);
  gtk_box_append(GTK_BOX(toolbar2), w->dd_on_brk);

  gtk_box_append(GTK_BOX(main_vbox), toolbar2);
  gtk_box_append(GTK_BOX(main_vbox),
                 gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* -----------------------------------------------------------------------
   * Main content area — 3 columns in top row, VIAs+ACIA below
   *
   *  +------------+----------+-----------+
   *  |            |  LCD     |           |
   *  |  Console   +----------+   Diag    |
   *  |            |  SDCard  |           |
   *  +------------+----------+-----------+
   *  |  VIA1      |  VIA2    |  ACIA     |
   *  +---------------------------------------+
   * ----------------------------------------------------------------------- */

  /* -----------------------------------------------------------------------
   * Full window content layout:
   *
   *  hpane_main: [left_vbox                    ] | [reg_panel (full height)]
   *               top_pane: [console] | [col_mid]
   *               separator
   *               bottom: VIA1 | VIA2 | ACIA
   *
   * reg_panel spans the full height of left_vbox (top area + VIA row).
   * ----------------------------------------------------------------------- */

  /* Build reg panel — full height right column */
  GtkWidget *reg_panel = build_reg_panel(w);
  gtk_widget_set_vexpand(reg_panel, TRUE);
  gtk_widget_set_hexpand(reg_panel, FALSE);

  /* ---- Build terminal ---- */
  w->tv = gtk_text_view_new();
  w->tbuf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->tv));
  gtk_text_view_set_editable(GTK_TEXT_VIEW(w->tv), FALSE);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(w->tv), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->tv), TRUE);
  gtk_widget_add_css_class(w->tv, "terminal");
  gtk_widget_set_focusable(GTK_WIDGET(w->tv), TRUE);

  /* Console gets first chance at guest keys before GtkTextView bindings. */
  GtkEventController *term_keys=gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(term_keys,GTK_PHASE_CAPTURE);
  g_signal_connect(term_keys,"key-pressed",G_CALLBACK(on_key_press),w);
  gtk_widget_add_controller(w->tv,term_keys);
  /* Click on terminal grabs focus so keys go to the console. */
  GtkGesture *click = gtk_gesture_click_new();
  g_signal_connect_swapped(click, "pressed", G_CALLBACK(gtk_widget_grab_focus),
                           w->tv);
  gtk_widget_add_controller(GTK_WIDGET(w->tv), GTK_EVENT_CONTROLLER(click));

  GtkTextIter end_iter;
  gtk_text_buffer_get_end_iter(w->tbuf, &end_iter);
  w->tend = gtk_text_buffer_create_mark(w->tbuf, "end", &end_iter, FALSE);

  GtkWidget *term_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(term_scroll),
                                 GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(term_scroll), w->tv);
  gtk_widget_set_vexpand(term_scroll, TRUE);
  gtk_widget_set_hexpand(term_scroll, TRUE);

  GtkWidget *console_box=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
  GtkWidget *console_header=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
  gtk_box_append(GTK_BOX(console_header),gtk_label_new("Cursor:"));
  w->cursor_mode_dropdown=gtk_drop_down_new_from_strings(
      (const char *[]){"Automatic","Always visible","Always hidden",NULL});
  gtk_drop_down_set_selected(GTK_DROP_DOWN(w->cursor_mode_dropdown),w->cfg.console_cursor_mode);
  gtk_box_append(GTK_BOX(console_header),w->cursor_mode_dropdown);
  w->console_wait_label=gtk_label_new("");
  gtk_box_append(GTK_BOX(console_header),w->console_wait_label);
  gtk_box_append(GTK_BOX(console_box),console_header);
  GtkWidget *overlay=gtk_overlay_new();
  gtk_overlay_set_child(GTK_OVERLAY(overlay),term_scroll);
  w->cursor_overlay=gtk_drawing_area_new();
  gtk_widget_set_can_target(w->cursor_overlay,FALSE);
  gtk_widget_set_focusable(w->cursor_overlay,FALSE);
  gtk_widget_set_halign(w->cursor_overlay,GTK_ALIGN_FILL);
  gtk_widget_set_valign(w->cursor_overlay,GTK_ALIGN_FILL);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(w->cursor_overlay),terminal_cursor_draw,w,NULL);
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay),w->cursor_overlay);
  gtk_widget_set_vexpand(overlay,TRUE);
  gtk_widget_set_hexpand(overlay,TRUE);
  gtk_box_append(GTK_BOX(console_box),overlay);
  g_signal_connect(w->cursor_mode_dropdown,"notify::selected",G_CALLBACK(terminal_cursor_mode_changed),w);

  /* ---- Build middle column: LCD + SD stacked ---- */
  GtkWidget *col_mid = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_valign(col_mid, GTK_ALIGN_START);
  gtk_widget_set_hexpand(col_mid, FALSE);
  gtk_widget_set_vexpand(col_mid, FALSE);

  /* LCD panel */
  {
    GtkWidget *lcd_panel = lcd_ui_create(w);
    gtk_widget_set_hexpand(lcd_panel, FALSE);
    gtk_widget_set_visible(lcd_panel, w->lcd_ui.cfg.enabled);
    gtk_box_append(GTK_BOX(col_mid), lcd_panel);
    w->lcd_panel_widget = lcd_panel;
  }
  GtkWidget *mid_sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_widget_set_visible(mid_sep,
                         w->lcd_ui.cfg.enabled && w->sd_ui.cfg.enabled);
  gtk_box_append(GTK_BOX(col_mid), mid_sep);
  /* SD card panel */
  // {
  //   GtkWidget *sd_panel = sd_ui_create(w);
  //   gtk_widget_set_hexpand(sd_panel, FALSE);
  //   gtk_widget_set_visible(sd_panel, w->sd_ui.cfg.enabled);
  //   gtk_box_append(GTK_BOX(col_mid), sd_panel);
  //   w->sd_panel_widget = sd_panel;
  // }
  // bool mid_visible = w->lcd_ui.cfg.enabled || w->sd_ui.cfg.enabled;
  // gtk_widget_set_visible(col_mid, mid_visible);
  // w->bottom_col_mid = col_mid;
  // w->bottom_col_sep = NULL;
  // w->bottom_mid_sep = mid_sep;

  bool mid_visible = w->lcd_ui.cfg.enabled;
  gtk_widget_set_visible(col_mid, mid_visible);
  w->bottom_col_mid = col_mid;
  w->bottom_col_sep = NULL;
  w->bottom_mid_sep = NULL;

  /* ---- Top pane: console (left, expands) | col_mid (right, natural) ---- */
  GtkWidget *top_pane = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_widget_set_vexpand(top_pane, TRUE);
  gtk_widget_set_hexpand(top_pane, TRUE);
  gtk_paned_set_resize_start_child(GTK_PANED(top_pane), TRUE);
  gtk_paned_set_resize_end_child(GTK_PANED(top_pane), FALSE);
  gtk_paned_set_shrink_start_child(GTK_PANED(top_pane), FALSE);
  gtk_paned_set_shrink_end_child(GTK_PANED(top_pane), FALSE);
  gtk_paned_set_start_child(GTK_PANED(top_pane), console_box);
  gtk_paned_set_end_child(GTK_PANED(top_pane), col_mid);

  /* ---- Stacked VIAs (left) + ACIA (right) ---- */
  GtkWidget *bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_widget_set_margin_start(bottom, 4);
  gtk_widget_set_margin_end(bottom, 4);
  gtk_widget_set_margin_top(bottom, 4);
  gtk_widget_set_margin_bottom(bottom, 4);
  gtk_widget_set_hexpand(bottom, TRUE);
  gtk_widget_set_vexpand(bottom, FALSE);

  /* Build all panels once. A later profile may enable a device that is
   * disabled at startup; hide/show instead of omitting its widgets. */
  w->peripheral_row = bottom;
  GtkWidget *via_stack = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_valign(via_stack, GTK_ALIGN_START);
  gtk_widget_set_hexpand(via_stack, FALSE);
  gtk_widget_set_halign(via_stack, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(bottom), via_stack);
  for (int vi = 0; vi < 2; vi++) {
    char vtitle[32];
    unsigned addr = vi == 0 ? w->profile.via1.addr : w->profile.via2.addr;
    snprintf(vtitle, sizeof(vtitle), "VIA %d  ($%04X)", vi + 1, addr);
    w->via_panels[vi] = build_via_panel(w, vi, vtitle);
    gtk_box_append(GTK_BOX(via_stack), w->via_panels[vi]);
  }
  GtkWidget *peripheral_gap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  /* SD card beside the VIA stack. */
  GtkWidget *sd_column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(sd_column, FALSE);
  gtk_widget_set_valign(sd_column, GTK_ALIGN_START);

  GtkWidget *sd_panel = sd_ui_create(w);
  gtk_widget_set_hexpand(sd_panel, FALSE);
  gtk_widget_set_visible(sd_panel, w->sd_ui.cfg.enabled);

  gtk_box_append(GTK_BOX(sd_column), sd_panel);
  gtk_box_append(GTK_BOX(bottom), sd_column);
  w->sd_panel_widget = sd_panel;
  gtk_widget_set_size_request(peripheral_gap, 24, -1);
  gtk_widget_set_hexpand(peripheral_gap, TRUE);
  gtk_box_append(GTK_BOX(bottom), peripheral_gap);

  w->acia_panel_widget = build_acia_panel(w);
  gtk_widget_set_hexpand(w->acia_panel_widget, FALSE);
  gtk_widget_set_halign(w->acia_panel_widget, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(bottom), w->acia_panel_widget);
  refresh_peripheral_panels(w);

  /* ---- Left vbox: top_pane + separator + bottom row ---- */
  GtkWidget *left_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(left_vbox, TRUE);
  gtk_widget_set_vexpand(left_vbox, TRUE);
  gtk_box_append(GTK_BOX(left_vbox), top_pane);
  gtk_box_append(GTK_BOX(left_vbox),
                 gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(left_vbox), bottom);

  /* ---- Main horizontal pane: left_vbox | reg_panel ---- */
  GtkWidget *hpane_main = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_widget_set_vexpand(hpane_main, TRUE);
  gtk_widget_set_hexpand(hpane_main, TRUE);
  gtk_paned_set_resize_start_child(GTK_PANED(hpane_main), TRUE);
  gtk_paned_set_resize_end_child(GTK_PANED(hpane_main), FALSE);
  gtk_paned_set_shrink_start_child(GTK_PANED(hpane_main), FALSE);
  gtk_paned_set_shrink_end_child(GTK_PANED(hpane_main), FALSE);
  gtk_paned_set_start_child(GTK_PANED(hpane_main), left_vbox);
  gtk_paned_set_end_child(GTK_PANED(hpane_main), reg_panel);

  /* Keep memory as a separate, narrow column RIGHT of PC/registers. */
  GtkWidget *content_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_hexpand(content_row, TRUE);
  gtk_widget_set_vexpand(content_row, TRUE);
  gtk_box_append(GTK_BOX(content_row), hpane_main);
  gtk_box_append(GTK_BOX(content_row),
                 gtk_separator_new(GTK_ORIENTATION_VERTICAL));
  GtkWidget *memory_panel = build_mini_memory(w);
  gtk_widget_set_vexpand(memory_panel, TRUE);
  gtk_widget_set_hexpand(memory_panel, FALSE);
  gtk_box_append(GTK_BOX(content_row), memory_panel);
  gtk_box_append(GTK_BOX(main_vbox), content_row);

  /* --- Start emulator thread (paused) --- */
  if (!sim_start(&w->sim)) {
    GtkAlertDialog *ad=gtk_alert_dialog_new("Could not start the emulator worker thread.");
    gtk_alert_dialog_show(ad,parent);g_object_unref(ad);
    on_close(GTK_WINDOW(w->window),w);
    gtk_window_destroy(GTK_WINDOW(w->window));
    return NULL;
  }

  /* --- UI refresh timer --- */
  w->update_timer = g_timeout_add(UPDATE_INTERVAL_MS, sim_win_update, w);

  gtk_window_present(GTK_WINDOW(w->window));

  /* Populate profile dropdown now window exists */
  profile_dd_rebuild(w);

  if (!confirm_profile_sd_write || !sd_ui_confirm_source_write(w))
    sim_win_request_profile_acia(w);
  profile_ram_error(w);

  return w;
}

void sim_win_queue_assembly(sim_win_t *w,const asm_image_t *image,cpu_type_t cpu,
    bool source_6502u,gpointer owner,GDestroyNotify release_owner) {
  if(!w || w->closing || !image || !owner) {
    if(owner && release_owner) release_owner(owner);
    return;
  }
  w->pending_assembly=image;w->pending_cpu=cpu;w->pending_source_6502u=source_6502u;
  g_object_set_data_full(G_OBJECT(w->window),"assembly-snapshot-owner",owner,release_owner);
}
GtkWidget *sim_win_get_window(sim_win_t *w) { return w->window; }
void sim_win_set_hardware_security(sim_win_t *w, bool suppress) {
  if (w && !w->closing) w->cfg.suppress_hardware_security_warnings = suppress;
}
void sim_win_set_disasm_undoc(sim_win_t *w, bool enabled) {
  if (!w || w->closing) return;
  w->cfg.disasm_undoc = enabled;
  w->disasm_refresh_pending = true;
}
void sim_win_set_app_state(sim_win_t *w, void *app_state) {
  w->app_state = app_state;
}
void sim_win_set_project_dir(sim_win_t *w, const char *dir) {
  if (dir)
    snprintf(w->project_dir, sizeof(w->project_dir), "%s", dir);
  else
    w->project_dir[0] = 0;
  /* Rebuild profile dropdown now we know the project */
  profile_dd_rebuild(w);
}

void sim_win_destroy(sim_win_t *w) {
  if (!w)
    return;
  gtk_window_close(GTK_WINDOW(w->window));
}

void sim_win_send_key(sim_win_t *w, char ch) { sim_term_write(&w->sim, ch); }
