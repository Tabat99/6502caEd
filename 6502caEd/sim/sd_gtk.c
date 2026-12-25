#include <glib/gstdio.h>
/* sd_gtk.c — GTK4 SD card emulation panel */
#include "sd_gtk.h"
#include "sim_gtk.h"
#include "via.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* -------------------------------------------------------------------------
 * Pin reading helpers (same pattern as lcd_gtk.c)
 * ---------------------------------------------------------------------- */

static int read_spi_pin(struct sim_win_t *w, const spi_pin_t *pin) {
    via_t *v = &w->sim.via[pin->via - 1];
    uint8_t out = (pin->port == 0) ? via_get_pa_out(v) : via_get_pb_out(v);
    return (out >> pin->bit) & 1;
}

static void write_spi_pin(struct sim_win_t *w, const spi_pin_t *pin, int val) {
    via_t *v = &w->sim.via[pin->via - 1];
    uint8_t mask = (uint8_t)(1 << pin->bit);
    uint8_t cur  = (pin->port == 0) ? v->PA_in : v->PB_in;
    if (val) cur |= mask; else cur &= ~mask;
    if (pin->port == 0) via_set_pa(v, cur);
    else                via_set_pb(v, cur);
}

/* -------------------------------------------------------------------------
 * Diagnostics — print SPI bytes to terminal when enabled
 * ---------------------------------------------------------------------- */


static void sd_diag_push(struct sim_win_t *w, const char *s) {
    (void)w;
    FILE *f = w->sd_ui.diag_fp ? w->sd_ui.diag_fp : stderr;
    fputs(s, f);
    fflush(f);
}

static void sd_diag_byte(struct sim_win_t *w, const char *prefix,
                         uint8_t mosi_byte, uint8_t miso_byte) {
    if (!w->sd_ui.diag_enabled) return;
    char buf[32];
    snprintf(buf, sizeof(buf), "%s MOSI:%02X MISO:%02X\n",
             prefix, mosi_byte, miso_byte);
    sd_diag_push(w, buf);
}

/* -------------------------------------------------------------------------
 * VIA change handler — called every VIA write
 * ---------------------------------------------------------------------- */

void sd_ui_via_changed(struct sim_win_t *w, int via_idx) {
    sd_ui_t *ui = &w->sd_ui;

    if (!ui->cfg.enabled) return;

    /* If no card and diagnostics on, still show pin state */
    spi_cfg_t *c = &ui->cfg;
    bool relevant = (c->sck.via  - 1 == via_idx) ||
                    (c->mosi.via - 1 == via_idx) ||
                    (c->cs.via   - 1 == via_idx);
    if (!relevant) return;

    bool cs   = read_spi_pin(w, &c->cs)   != 0;
    bool sck  = read_spi_pin(w, &c->sck)  != 0;
    bool mosi = read_spi_pin(w, &c->mosi) != 0;

    if (!sd_inserted(&ui->sd)) {
        /* No card — drive MISO high, log state if diag on */
        if (w->sd_ui.diag_enabled) {
            
            
            if (cs != ui->last_cs2) {
                char buf[64];
                snprintf(buf, sizeof(buf),
                         "[SD] NO CARD  CS=%d->%d\n", ui->last_cs2, cs);
                sd_diag_push(w, buf);
                ui->last_cs2 = cs;
                ui->no_card_sck_count = 0;
            } else if (!cs) {
                /* CS selected but no card — count SCK pulses */
                bool sck_last2 = ui->sd.sck_last;
                if (!sck_last2 && sck) {
                    ui->no_card_sck_count++;
                    if (ui->no_card_sck_count <= 16 || (ui->no_card_sck_count % 8)==0) {
                        char buf[48];
                        snprintf(buf, sizeof(buf),
                                 "[SD] NO CARD  SCK pulse #%d\n",
                                 ui->no_card_sck_count);
                        sd_diag_push(w, buf);
                    }
                }
            }
        }
        /* Still need to track SCK for diagnostics */
        ui->sd.sck_last = sck;
        ui->sd.cs_last  = cs;
        write_spi_pin(w, &c->miso, 1);
        return;
    }

    /* Track bit count for diagnostics */
    
    
    
    

    bool sck_last = ui->sd.sck_last;
    bool sck_rise = !sck_last && sck;
    bool cs_fall  = ui->diag_cs_last && !cs;

    if (cs_fall) {
        ui->diag_bits = 0;
        ui->diag_mosi_byte = 0;
        ui->diag_miso_byte = 0;
        if (w->sd_ui.diag_enabled) sd_diag_push(w, "[SD] CS low\n");
    }
    if (cs && !ui->diag_cs_last && w->sd_ui.diag_enabled) sd_diag_push(w, "[SD] CS high\n");
    ui->diag_cs_last = cs;

    int miso = sd_update(&ui->sd, cs, sck, mosi);
    write_spi_pin(w, &c->miso, miso);
    ui->miso_last = miso;

    /* Accumulate bits for diagnostics — limit to first 64 bytes */
    if (w->sd_ui.diag_enabled && !cs && sck_rise) {
        
        if (cs_fall) ui->diag_total_bytes = 0;
        ui->diag_mosi_byte = (ui->diag_mosi_byte << 1) | (mosi ? 1 : 0);
        ui->diag_miso_byte = (ui->diag_miso_byte << 1) | (miso ? 1 : 0);
        ui->diag_bits++;
        if (ui->diag_bits == 8) {
            if (ui->diag_total_bytes < 64) {
                sd_diag_byte(w, "[SD]", ui->diag_mosi_byte, ui->diag_miso_byte);
                ui->diag_total_bytes++;
                if (ui->diag_total_bytes == 64) {
                    sd_diag_push(w, "[SD] ... (truncated at 64 bytes)\n");
                }
            }
            ui->diag_bits = 0;
            ui->diag_mosi_byte = 0;
            ui->diag_miso_byte = 0;
        }
    }
}

/* -------------------------------------------------------------------------
 * UI callbacks
 * ---------------------------------------------------------------------- */

static void update_status_label(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    char buf[600];
    if (!sd_inserted(&ui->sd)) {
        snprintf(buf, sizeof(buf), "No card inserted");
    } else {
        /* Format size nicely */
        uint64_t sz = ui->sd.capacity;
        char szbuf[32];
        if      (sz >= (1ULL<<40)) snprintf(szbuf,sizeof(szbuf),"%.3g TiB",(double)sz/(1ULL<<40));
        else if (sz >= 1024ULL*1024*1024) snprintf(szbuf,sizeof(szbuf),"%.4g GiB",(double)sz/(1ULL<<30));
        else if (sz >= 1024ULL*1024)      snprintf(szbuf,sizeof(szbuf),"%.4g MiB",(double)sz/(1ULL<<20));
        else                              snprintf(szbuf,sizeof(szbuf),"%.4g KiB",(double)sz/(1ULL<<10));
        /* Filename only */
        const char *slash = strrchr(ui->sd.image_path, '/');
#ifdef _WIN32
        const char *bslash = strrchr(ui->sd.image_path, '\\');
        if (bslash > slash) slash = bslash;
#endif
        const char *fname = ui->sd.ram ? "RAM card (temporary)" : slash ? slash + 1 : ui->sd.image_path;
        snprintf(buf, sizeof(buf), "Inserted: %s  (%s %s%s)",
                 fname, szbuf, sd_card_type_name(&ui->sd),
                 ui->sd.read_only ? ", read-only" : ", writable");
    }
    if (ui->lbl_status)
        gtk_label_set_text(GTK_LABEL(ui->lbl_status), buf);
    if(ui->btn_attach) gtk_widget_set_sensitive(ui->btn_attach,!ui->sd.ram);
    if(ui->btn_create) gtk_widget_set_sensitive(ui->btn_create,!ui->sd.ram);
    if (ui->btn_eject)
        gtk_widget_set_sensitive(ui->btn_eject,     sd_inserted(&ui->sd));
    if (ui->btn_duplicate)
        gtk_widget_set_sensitive(ui->btn_duplicate, sd_inserted(&ui->sd));
    bool writable = sd_inserted(&ui->sd) && !ui->sd.read_only;
    if (ui->btn_wipe)
        gtk_widget_set_sensitive(ui->btn_wipe, writable);
    if (ui->btn_format)
        gtk_widget_set_sensitive(ui->btn_format, writable);
}

/* File dialog response handlers as static functions */
/* Keep the editable profile consistent with explicit Insert/Eject actions.
 * Saving the profile remains an explicit user action. */
static void remember_sd_image(struct sim_win_t *w) {
    snprintf(w->sd_ui.cfg.image_path,sizeof(w->sd_ui.cfg.image_path),"%s",w->sd_ui.sd.image_path);
    w->sd_ui.cfg.image_specified = true;
    w->sd_ui.cfg.ram_bytes = w->sd_ui.sd.ram ? w->sd_ui.sd.capacity : 0;
    w->profile.sd = w->sd_ui.cfg;
}

static void attach_response_cb(GObject *src, GAsyncResult *res, gpointer ud) {
    g_autoptr(GtkWindow) parent = GTK_WINDOW(ud);
    struct sim_win_t *w = g_object_get_data(G_OBJECT(parent),"sim-owner");
    if (!w || w->closing) return;
    GtkFileDialog *dlg = GTK_FILE_DIALOG(src);
    GError *err = NULL;
    GFile *file = gtk_file_dialog_open_finish(dlg, res, &err);
    if (!file) { if (err) g_error_free(err); return; }
    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (path && !w->sd_ui.sd.ram) {
        sim_pause(&w->sim);
        if (sd_open(&w->sd_ui.sd, path)) {
            remember_sd_image(w);
            update_status_label(w);
        } else {
            GtkAlertDialog *ad = gtk_alert_dialog_new(
                "Failed to open image file:\n%s", path);
            gtk_alert_dialog_show(ad, GTK_WINDOW(w->window));
            g_object_unref(ad);
        }
    }
    g_free(path);
}

static void on_sd_diag_toggled(GtkCheckButton *chk, gpointer ud) {
    struct sim_win_t *w = (struct sim_win_t *)ud;
    pthread_mutex_lock(&w->sim.state_lock);
    w->sd_ui.diag_enabled = gtk_check_button_get_active(chk);
    if (w->sd_ui.diag_enabled) {
        gchar *path=NULL;
        int fd=g_file_open_tmp("6502caed-sd-diag-XXXXXX",&path,NULL);
        w->sd_ui.diag_fp=fd>=0 ? fdopen(fd,"w") : NULL;
        if(fd>=0 && !w->sd_ui.diag_fp) { g_close(fd,NULL); if(path) remove(path); }
        FILE *f = w->sd_ui.diag_fp ? w->sd_ui.diag_fp : stderr;
        if (w) {
            sd_ui_t *ui = &w->sd_ui;
            fprintf(f, "[SD] Diag ON  enabled=%d fp=%s cfg.enabled=%d\n",
                    ui->sd.enabled,
                    ui->sd.ram ? "RAM" : ui->sd.fp ? ui->sd.image_path : "NULL",
                    ui->cfg.enabled);
            fflush(f);
        }
        /* Print log path to stderr so user knows where to look */
        fprintf(stderr, "[SD] Logging to: %s\n",
                w->sd_ui.diag_fp ? path : "stderr");
        g_free(path);
        fflush(stderr);
    } else {
        if (w->sd_ui.diag_fp) { fclose(w->sd_ui.diag_fp); w->sd_ui.diag_fp = NULL; }
        fprintf(stderr, "[SD] Diag OFF\n");
        fflush(stderr);
    }
    pthread_mutex_unlock(&w->sim.state_lock);
}

static void on_attach_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = (struct sim_win_t *)ud;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Attach SD Card Image");
    GtkFileFilter *ff = gtk_file_filter_new();
    gtk_file_filter_set_name(ff, "Disk images");
    gtk_file_filter_add_pattern(ff, "*.img");
    gtk_file_filter_add_pattern(ff, "*.bin");
    gtk_file_filter_add_pattern(ff, "*.sd");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, ff);
    gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
    gtk_file_dialog_open(dlg, GTK_WINDOW(w->window), NULL,
                         attach_response_cb, g_object_ref(w->window));
    g_object_unref(ff);
    g_object_unref(filters);
    g_object_unref(dlg);
}

typedef struct { GMainLoop *loop; int choice; GFile *file; } RamDialogResult;
static void ram_choice_done(GObject *obj,GAsyncResult *res,gpointer ud) {
    RamDialogResult *r=ud;
    r->choice=gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(obj),res,NULL);
    g_main_loop_quit(r->loop);
}
static void ram_save_done(GObject *obj,GAsyncResult *res,gpointer ud) {
    RamDialogResult *r=ud;
    r->file=gtk_file_dialog_save_finish(GTK_FILE_DIALOG(obj),res,NULL);
    g_main_loop_quit(r->loop);
}
bool sd_ui_finish_ram(struct sim_win_t *w) {
    sd_ui_t *ui=&w->sd_ui;
    if(!ui->sd.ram) return true;
    if(ui->ram_prompt_active || w->closing) return false;
    ui->ram_prompt_active=true;
    sim_pause(&w->sim);
    /* Keep the simulator window alive across nested dialogs. */
    g_autoptr(GtkWindow) parent=g_object_ref(GTK_WINDOW(w->window));
    RamDialogResult r={g_main_loop_new(NULL,FALSE),-1,NULL};
    const char *buttons[]={"Cancel","Discard","Save image…",NULL};
    GtkAlertDialog *ad=gtk_alert_dialog_new(
        "Keep the temporary RAM SD card?\n\nIts contents will be lost unless saved to a new disk image.");
    gtk_alert_dialog_set_buttons(ad,buttons);
    gtk_alert_dialog_set_cancel_button(ad,0);
    gtk_alert_dialog_set_default_button(ad,0);
    gtk_alert_dialog_set_modal(ad,TRUE);
    gtk_alert_dialog_choose(ad,parent,NULL,ram_choice_done,&r);
    g_main_loop_run(r.loop); g_object_unref(ad);
    bool done=r.choice==1;
    if(r.choice==2 && !w->closing) {
        GtkFileDialog *dlg=gtk_file_dialog_new();
        gtk_file_dialog_set_title(dlg,"Save RAM SD Card As");
        gtk_file_dialog_set_initial_name(dlg,"sdcard_ram.img");
        gtk_file_dialog_set_modal(dlg,TRUE);
        gtk_file_dialog_save(dlg,parent,NULL,ram_save_done,&r);
        g_main_loop_run(r.loop);g_object_unref(dlg);
        if(r.file && !w->closing) {
            char *path=g_file_get_path(r.file);
            done=path && sd_save_mounted(&ui->sd,path);
            g_free(path);
            if(!done) {
                GtkAlertDialog *err=gtk_alert_dialog_new("Unable to save RAM image. Choose a new local filename, check free disk space, and ensure no guest erase is pending. The card has been retained.");
                gtk_alert_dialog_show(err,parent);g_object_unref(err);
            }
        }
        g_clear_object(&r.file);
    }
    g_main_loop_unref(r.loop);
    if(done && !w->closing) {
        sd_close(&ui->sd);
        remember_sd_image(w);update_status_label(w);
    }
    ui->ram_prompt_active=false;
    return done && !w->closing;
}

static void on_eject_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = (struct sim_win_t *)ud;
    if(!sd_ui_finish_ram(w)) return;
    sim_pause(&w->sim);
    sd_close(&w->sd_ui.sd);
    remember_sd_image(w);
    update_status_label(w);
}

/* Destructive operations use the already mounted handle, not its pathname.
 * A modal dialog prevents changing the mount while confirmation is pending. */
typedef struct {
    GtkWindow *window;
    FILE *fp;
    uint8_t *ram;
    uint64_t capacity;
    char path[sizeof(((sd_t *)0)->image_path)];
    GtkWidget *dialog;
    GtkWidget *dd_format;
    GtkWidget *entry_label;
    sd_image_format_t formats[4];
    unsigned count;
} MountedImageCtx;

static bool mounted_image_matches(struct sim_win_t *w, const MountedImageCtx *ctx) {
    sd_t *sd = &w->sd_ui.sd;
    return !w->closing && sd_inserted(sd) && sd->fp == ctx->fp && sd->ram==ctx->ram && !sd->read_only &&
           sd->capacity == ctx->capacity && !strcmp(sd->image_path, ctx->path);
}

static void mounted_operation_finished(struct sim_win_t *w, bool ok,
                                       const char *action, GtkWindow *parent) {
    remember_sd_image(w);
    update_status_label(w);
    if (w->sd_ui.cfg.enabled)
        write_spi_pin(w, &w->sd_ui.cfg.miso, sd_miso(&w->sd_ui.sd));
    GtkAlertDialog *ad;
    if(ok && w->sd_ui.sd.ram && !strcmp(action,"Wipe")) { w->sd_ui.cfg.ram_format=SD_IMAGE_RAW; remember_sd_image(w); }
    if (ok)
        ad = gtk_alert_dialog_new("%s complete. The card is still attached. Reset the guest program before running again.", action);
    else
        ad = gtk_alert_dialog_new("%s failed. Check the card is writable, no SPI erase is pending, the volume label is valid and there is sufficient disk space. If the card was ejected, its contents may be incomplete.", action);
    gtk_alert_dialog_show(ad, parent);
    g_object_unref(ad);
}

static void wipe_confirmed(GObject *source, GAsyncResult *res, gpointer ud) {
    MountedImageCtx *ctx = ud;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, NULL);
    struct sim_win_t *w = g_object_get_data(G_OBJECT(ctx->window), "sim-owner");
    if (choice == 1 && w && !w->closing) {
        sim_pause(&w->sim);
        bool ok = mounted_image_matches(w, ctx) && sd_wipe(&w->sd_ui.sd);
        mounted_operation_finished(w, ok, "Wipe", ctx->window);
    }
    g_object_unref(ctx->window);
    g_free(ctx);
}

static void on_wipe_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = ud;
    sd_t *sd = &w->sd_ui.sd;
    if (!sd_inserted(sd) || sd->read_only || w->closing) return;
    sim_pause(&w->sim);
    MountedImageCtx *ctx = g_new0(MountedImageCtx, 1);
    ctx->window = g_object_ref(GTK_WINDOW(w->window));
    ctx->fp = sd->fp; ctx->ram=sd->ram;
    ctx->capacity = sd->capacity;
    g_strlcpy(ctx->path, sd->image_path, sizeof ctx->path);
    GtkAlertDialog *ad = gtk_alert_dialog_new(
        "Wipe this SD image?\n\n%s\n\nAll sectors will be cleared to zero. All files and filesystem structures will be lost. The image size will not change. This is not secure erasure.", ctx->ram ? "Temporary RAM card" : ctx->path);
    const char *buttons[] = {"Cancel", "Wipe", NULL};
    gtk_alert_dialog_set_buttons(ad, buttons);
    gtk_alert_dialog_set_default_button(ad, 0);
    gtk_alert_dialog_set_cancel_button(ad, 0);
    gtk_alert_dialog_set_modal(ad, TRUE);
    gtk_alert_dialog_choose(ad, ctx->window, NULL, wipe_confirmed, ctx);
    g_object_unref(ad);
}

static void format_mounted_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    MountedImageCtx *ctx = ud;
    struct sim_win_t *w = g_object_get_data(G_OBJECT(ctx->window), "sim-owner");
    if (!w || w->closing) return;
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_format));
    if (i >= ctx->count) return;
    const char *label = gtk_editable_get_text(GTK_EDITABLE(ctx->entry_label));
    /* Validate the label before starting a destructive operation. */
    for (const unsigned char *c = (const unsigned char *)label; *c; ++c) {
        if (*c < 32 || *c > 126 || strchr("\"*+,./:;<=>?[\\]|", *c)) {
            GtkAlertDialog *ad = gtk_alert_dialog_new("Use up to 11 ASCII characters in the volume label, without filesystem-reserved punctuation.");
            gtk_alert_dialog_show(ad, GTK_WINDOW(ctx->dialog));
            g_object_unref(ad);
            return;
        }
    }
    sim_pause(&w->sim);
    bool ok = mounted_image_matches(w, ctx) &&
              sd_format_mounted(&w->sd_ui.sd, ctx->formats[i], label);
    if(ok && ctx->ram) w->sd_ui.cfg.ram_format=ctx->formats[i];
    /* Finish before closing, because the dialog owns ctx. */
    mounted_operation_finished(w, ok, "Format", ctx->window);
    gtk_window_close(GTK_WINDOW(ctx->dialog));
}

static void on_format_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = ud;
    sd_t *sd = &w->sd_ui.sd;
    if (!sd_inserted(sd) || sd->read_only || w->closing) return;
    sim_pause(&w->sim);
    MountedImageCtx *ctx = g_new0(MountedImageCtx, 1);
    ctx->window = GTK_WINDOW(w->window);
    ctx->fp = sd->fp; ctx->ram=sd->ram;
    ctx->capacity = sd->capacity;
    g_strlcpy(ctx->path, sd->image_path, sizeof ctx->path);
    const char *names[] = {"FAT12", "FAT16", "FAT32", "exFAT (partitioned)"};
    const char *choices[5] = {NULL};
    guint preferred = 0;
    for (unsigned i = 0; i < 4; ++i) {
        sd_image_format_t fmt = (sd_image_format_t)(SD_IMAGE_FAT12 + i);
        if (sd_image_format_supported(sd->capacity, fmt)) {
            if (fmt == SD_IMAGE_FAT16 ||
                (fmt == SD_IMAGE_EXFAT && sd->capacity > SD_SDHC_MAX_BYTES))
                preferred = ctx->count;
            ctx->formats[ctx->count] = fmt;
            choices[ctx->count++] = names[i];
        }
    }
    if (!ctx->count) {
        GtkAlertDialog *ad = gtk_alert_dialog_new("No supported filesystem fits this card size.");
        gtk_alert_dialog_show(ad, ctx->window);
        g_object_unref(ad);
        g_free(ctx);
        return;
    }

    GtkWidget *dlg = gtk_window_new();
    ctx->dialog = dlg;
    gtk_window_set_title(GTK_WINDOW(dlg), "Format SD Card");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), ctx->window);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 420, -1);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16); gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 16); gtk_widget_set_margin_bottom(box, 16);
    gtk_window_set_child(GTK_WINDOW(dlg), box);
    GtkWidget *path = gtk_label_new(ctx->ram ? "Temporary RAM card" : ctx->path);
    gtk_label_set_wrap(GTK_LABEL(path), TRUE);
    gtk_label_set_selectable(GTK_LABEL(path), TRUE);
    gtk_box_append(GTK_BOX(box), path);
    GtkWidget *warn = gtk_label_new("All existing files and filesystem structures will be lost. Card capacity will not change. Back up important data first.");
    gtk_label_set_wrap(GTK_LABEL(warn), TRUE);
    gtk_box_append(GTK_BOX(box), warn);
    gtk_box_append(GTK_BOX(box), gtk_label_new("Filesystem:"));
    ctx->dd_format = gtk_drop_down_new_from_strings(choices);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->dd_format), preferred);
    gtk_box_append(GTK_BOX(box), ctx->dd_format);
    if (sd->capacity > SD_SDHC_MAX_BYTES) {
        GtkWidget *hint = gtk_label_new("exFAT is the standard SDXC filesystem. FAT32 on SDXC is for testing.");
        gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
        gtk_box_append(GTK_BOX(box), hint);
    }
    gtk_box_append(GTK_BOX(box), gtk_label_new("Volume label (up to 11 characters):"));
    ctx->entry_label = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(ctx->entry_label), 11);
    gtk_editable_set_text(GTK_EDITABLE(ctx->entry_label), "6502CAED");
    gtk_box_append(GTK_BOX(box), ctx->entry_label);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(row, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *format = gtk_button_new_with_label("Format");
    gtk_widget_add_css_class(format, "destructive-action");
    gtk_box_append(GTK_BOX(row), cancel);
    gtk_box_append(GTK_BOX(row), format);
    gtk_box_append(GTK_BOX(box), row);
    gtk_window_set_default_widget(GTK_WINDOW(dlg), cancel);
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_close), dlg);
    g_signal_connect(format, "clicked", G_CALLBACK(format_mounted_clicked), ctx);
    g_object_set_data_full(G_OBJECT(dlg), "ctx", ctx, g_free);
    gtk_window_present(GTK_WINDOW(dlg));
}

/* Create dialog state */
typedef struct {
    struct sim_win_t *w;
    GtkWidget *entry_path;
    GtkWidget *dd_storage;
    GtkWidget *dd_size;
    GtkWidget *dd_format;
    GtkWidget *entry_label;
    GtkWidget *lbl_format;
    GtkWidget *btn_ok;
    GtkWidget *dialog;
} CreateCtx;

static void create_selection_changed(GObject *object, GParamSpec *pspec, gpointer ud) {
    (void)object; (void)pspec;
    CreateCtx *ctx = ud;
    guint size = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_size));
    guint fmt = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_format));
    bool valid = size < SD_SIZE_COUNT && fmt <= SD_IMAGE_EXFAT &&
        sd_image_format_supported(sd_size_bytes((sd_size_id_t)size), (sd_image_format_t)fmt);
    uint64_t bytes = size < SD_SIZE_COUNT ? sd_size_bytes((sd_size_id_t)size) : 0;
    bool card_ok = sd_card_size_supported(bytes,ctx->w->sd_ui.cfg.card_mode);
    bool ram=gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_storage))==1;
    bool ram_ok=!ram || sd_ram_memory_available(bytes);
    gtk_widget_set_sensitive(ctx->entry_path,!ram);
    bool large_raw = fmt == SD_IMAGE_RAW && bytes > SD_SDHC_MAX_BYTES;
    bool large_fat = bytes > SD_SDHC_MAX_BYTES && fmt == SD_IMAGE_FAT32;
    const char *message = !ram_ok ? "RAM card exceeds the 128 MiB limit or available memory budget." : !card_ok ? "Size is incompatible with the configured card type." :
        large_raw ? "Attach an externally created SDXC raw image; raw creation above 32 GiB is disabled to avoid huge blocking writes." :
        !valid ? "Choose another size for this filesystem." :
        large_fat ? "Sparse FAT32 image for testing (not standard SDXC exFAT); no partition table." :
        fmt == SD_IMAGE_EXFAT ? "Sparse exFAT volume with MBR partition. Guest software needs an exFAT driver." :
        fmt == SD_IMAGE_RAW ? "Blank raw sectors; no filesystem." :
        "Empty formatted volume; no partition table. Existing files are never overwritten.";
    gtk_label_set_text(GTK_LABEL(ctx->lbl_format), message);
    gtk_widget_set_sensitive(ctx->entry_label, fmt != SD_IMAGE_RAW);
    gtk_widget_set_sensitive(ctx->btn_ok, valid && card_ok && !large_raw && ram_ok);
}

static void create_ok_cb(GtkButton *btn, gpointer ud) {
    (void)btn;
    CreateCtx *ctx = (CreateCtx *)ud;
    struct sim_win_t *w = ctx->w;
    const char *path = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->entry_path)));
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_size));
    if (sel >= SD_SIZE_COUNT) sel = SD_SIZE_2GB;

    uint64_t sz = sd_size_bytes((sd_size_id_t)sel);
    bool ram=gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_storage))==1;
    if (!ram && (!path || !path[0])) {
        GtkAlertDialog *ad = gtk_alert_dialog_new("Please enter a file path.");
        gtk_alert_dialog_show(ad, GTK_WINDOW(w->window));
        g_object_unref(ad);
        return;
    }
    guint fmt = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->dd_format));
    const char *label = gtk_entry_buffer_get_text(
        gtk_entry_get_buffer(GTK_ENTRY(ctx->entry_label)));
    if(ram) {
        sim_pause(&w->sim);
        if(!w->sd_ui.sd.ram && sd_open_ram(&w->sd_ui.sd,sz,(sd_image_format_t)fmt,label)) {
            w->sd_ui.cfg.ram_format=(sd_image_format_t)fmt;
            remember_sd_image(w); update_status_label(w);
            gtk_window_close(GTK_WINDOW(ctx->dialog));
        } else {
            GtkAlertDialog *ad=gtk_alert_dialog_new("Could not allocate or format the RAM card. Check memory budget, card geometry and volume label.");
            gtk_alert_dialog_show(ad,GTK_WINDOW(ctx->dialog));g_object_unref(ad);
        }
        return;
    }
    if (!sd_card_size_supported(sz,w->sd_ui.cfg.card_mode) ||
        (fmt == SD_IMAGE_RAW && sz > SD_SDHC_MAX_BYTES) ||
        !sd_create_formatted(path, sz, (sd_image_format_t)fmt,
                              fmt == SD_IMAGE_RAW ? "NO NAME" : label)) {
        GtkAlertDialog *ad = gtk_alert_dialog_new(
            "Failed to create image:\n%s\n\nUse a new filename, a compatible size, and a volume label of at most 11 ASCII characters without punctuation such as / : * ?. Check disk space and folder permissions.", path);
        gtk_alert_dialog_show(ad, GTK_WINDOW(w->window));
        g_object_unref(ad);
        return;
    }
    sim_pause(&w->sim);
        if (sd_open(&w->sd_ui.sd, path)) {
        remember_sd_image(w);
        update_status_label(w);
    } else {
        GtkAlertDialog *ad = gtk_alert_dialog_new(
            "Image was created, but could not be attached:\n%s\n\nCheck the selected card type and image permissions.", path);
        gtk_alert_dialog_show(ad, GTK_WINDOW(w->window));
        g_object_unref(ad);
    }
    gtk_window_close(GTK_WINDOW(ctx->dialog));
}

static void on_create_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = (struct sim_win_t *)ud;
    CreateCtx *ctx = g_new0(CreateCtx, 1);
    ctx->w = w;

    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Create SD Card Image");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(w->window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 420, -1);
    ctx->dialog = dlg;

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);
    gtk_window_set_child(GTK_WINDOW(dlg), vbox);

    gtk_box_append(GTK_BOX(vbox),gtk_label_new("Storage:"));
    const char *storage_names[]={"Disk image","Temporary RAM card",NULL};
    ctx->dd_storage=gtk_drop_down_new_from_strings(storage_names);
    gtk_box_append(GTK_BOX(vbox),ctx->dd_storage);
    /* Path entry */
    gtk_box_append(GTK_BOX(vbox), gtk_label_new("Image file path:"));
    GtkWidget *entry = gtk_entry_new();
    /* Default path in home dir */
    char def_path[512];
    snprintf(def_path, sizeof(def_path), "%s/sdcard.img", g_get_home_dir());
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(entry)),
                              def_path, -1);
    ctx->entry_path = entry;
    gtk_box_append(GTK_BOX(vbox), entry);

    /* Size dropdown */
    gtk_box_append(GTK_BOX(vbox), gtk_label_new("Card size:"));
    const char *size_names[SD_SIZE_COUNT + 1];
    for (int i = 0; i < SD_SIZE_COUNT; i++) size_names[i] = sd_size_label(i);
    size_names[SD_SIZE_COUNT] = NULL;
    GtkWidget *dd = gtk_drop_down_new_from_strings(size_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd), SD_SIZE_32MB); /* default 32MB */
    ctx->dd_size = dd;
    gtk_box_append(GTK_BOX(vbox), dd);

    gtk_box_append(GTK_BOX(vbox), gtk_label_new("Format:"));
    const char *format_names[] = {"Raw image", "FAT12", "FAT16", "FAT32", "exFAT (partitioned)", NULL};
    ctx->dd_format = gtk_drop_down_new_from_strings(format_names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->dd_format), SD_IMAGE_FAT16);
    gtk_box_append(GTK_BOX(vbox), ctx->dd_format);
    gtk_box_append(GTK_BOX(vbox), gtk_label_new("Volume label (up to 11 characters):"));
    ctx->entry_label = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(ctx->entry_label), 11);
    gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(ctx->entry_label)), "6502CAED", -1);
    gtk_box_append(GTK_BOX(vbox), ctx->entry_label);
    ctx->lbl_format = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(ctx->lbl_format), TRUE);
    gtk_box_append(GTK_BOX(vbox), ctx->lbl_format);

    /* Warning */
    GtkWidget *warn = gtk_label_new(
        "⚠ Large images (≥1GB) may take a while to create.");
    gtk_widget_add_css_class(warn, "dim-label");
    gtk_box_append(GTK_BOX(vbox), warn);

    /* Buttons */
    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(hbox, GTK_ALIGN_END);
    GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *btn_ok     = gtk_button_new_with_label("Create & Attach");
    gtk_widget_add_css_class(btn_ok, "suggested-action");
    ctx->btn_ok = btn_ok;
    g_signal_connect(ctx->dd_storage, "notify::selected", G_CALLBACK(create_selection_changed), ctx);
    g_signal_connect(ctx->dd_size, "notify::selected", G_CALLBACK(create_selection_changed), ctx);
    g_signal_connect(ctx->dd_format, "notify::selected", G_CALLBACK(create_selection_changed), ctx);
    create_selection_changed(NULL, NULL, ctx);
    g_signal_connect_swapped(btn_cancel, "clicked",
                             G_CALLBACK(gtk_window_close), dlg);
    g_signal_connect(btn_ok, "clicked", G_CALLBACK(create_ok_cb), ctx);
    gtk_box_append(GTK_BOX(hbox), btn_cancel);
    gtk_box_append(GTK_BOX(hbox), btn_ok);
    gtk_box_append(GTK_BOX(vbox), hbox);

    g_object_set_data_full(G_OBJECT(dlg), "ctx", ctx, g_free);
    gtk_window_present(GTK_WINDOW(dlg));
}

static void duplicate_save_cb(GObject *src, GAsyncResult *res, gpointer ud) {
    g_autoptr(GtkWindow) parent = GTK_WINDOW(ud);
    struct sim_win_t *w = g_object_get_data(G_OBJECT(parent),"sim-owner");
    if (!w || w->closing) return;
    GtkFileDialog *dlg = GTK_FILE_DIALOG(src);
    GError *err = NULL;
    GFile *file = gtk_file_dialog_save_finish(dlg, res, &err);
    if (!file) { if (err) g_error_free(err); return; }
    char *dest = g_file_get_path(file);
    g_object_unref(file);
    if (!dest) return;

    sim_pause(&w->sim);
    if (!sd_save_mounted(&w->sd_ui.sd,dest)) {
        GtkAlertDialog *ad=gtk_alert_dialog_new("Duplicate failed. Choose a new filename, check disk space, and ensure the mounted image has not changed size or started a guest erase.");
        gtk_alert_dialog_show(ad,GTK_WINDOW(w->window)); g_object_unref(ad);
    }
    g_free(dest);
}

static void on_duplicate_clicked(GtkButton *btn, gpointer ud) {
    (void)btn;
    struct sim_win_t *w = (struct sim_win_t *)ud;
    if (!sd_inserted(&w->sd_ui.sd)) return;

    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Save Duplicate Image As");
    gtk_file_dialog_set_initial_name(dlg, "sdcard_copy.img");
    gtk_file_dialog_save(dlg, GTK_WINDOW(w->window), NULL,
                         duplicate_save_cb, g_object_ref(w->window));
    g_object_unref(dlg);
}

static void timing_sync_widgets(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    const sd_timing_t *t = &ui->cfg.timing;
    double values[] = {t->read_us, t->write_us, t->erase_us, t->max_spi_hz};
    ui->timing_sync = true;
    for (int i = 0; i < 4; ++i)
        if (ui->timing_spin[i])
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->timing_spin[i]), values[i]);
    ui->timing_sync = false;
}

static void timing_changed(GtkSpinButton *spin, gpointer ud) {
    (void)spin;
    struct sim_win_t *w = ud;
    sd_ui_t *ui = &w->sd_ui;
    if (ui->timing_sync) return;
    sd_timing_t t = {
        (uint32_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ui->timing_spin[0])),
        (uint32_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ui->timing_spin[1])),
        (uint32_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ui->timing_spin[2])),
        (uint32_t)gtk_spin_button_get_value(GTK_SPIN_BUTTON(ui->timing_spin[3]))
    };
    pthread_mutex_lock(&w->sim.state_lock);
    sd_set_timing(&ui->sd, &t);
    ui->cfg.timing = ui->sd.timing;
    w->profile.sd.timing = ui->cfg.timing;
    pthread_mutex_unlock(&w->sim.state_lock);
}

static void timing_defaults(GtkButton *button, gpointer ud) {
    (void)button;
    struct sim_win_t *w = ud;
    pthread_mutex_lock(&w->sim.state_lock);
    w->sd_ui.cfg.timing = (sd_timing_t)SD_TIMING_DEFAULTS;
    sd_set_timing(&w->sd_ui.sd, &w->sd_ui.cfg.timing);
    w->profile.sd.timing = w->sd_ui.cfg.timing;
    pthread_mutex_unlock(&w->sim.state_lock);
    timing_sync_widgets(w);
}

static void on_strict_toggled(GtkCheckButton *chk, gpointer ud) {
    struct sim_win_t *w = (struct sim_win_t *)ud;
    bool strict = gtk_check_button_get_active(chk);
    pthread_mutex_lock(&w->sim.state_lock);
    w->sd_ui.cfg.strict = strict;
    w->profile.sd.strict = strict;
    w->sd_ui.sd.strict  = strict;
    pthread_mutex_unlock(&w->sim.state_lock);
}

/* Synchronise the widget after a profile change or failed reopen.
 * Block its callback so programmatic changes never reopen the card. */
static void read_only_sync_widget(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    if (!ui->btn_read_only) return;
    ui->read_only_sync = true;
    gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->btn_read_only),
                                ui->cfg.read_only);
    ui->read_only_sync = false;
}

static void on_read_only_toggled(GtkCheckButton *chk, gpointer ud) {
    struct sim_win_t *w = ud;
    sd_ui_t *ui = &w->sd_ui;
    if (ui->read_only_sync || w->closing) return;
    bool requested = gtk_check_button_get_active(chk);
    bool ok = false;
    sim_pause(&w->sim);
    pthread_mutex_lock(&w->sim.state_lock);
    bool stopped = w->sim.paused && !w->sim.do_step &&
                   !w->sim.instruction_active;
    if (stopped) {
        ok = sd_set_read_only(&ui->sd, requested);
        if (ok) {
            ui->cfg.read_only = requested;
            w->profile.sd.read_only = requested;
            if (ui->cfg.enabled)
                write_spi_pin(w, &ui->cfg.miso, sd_miso(&ui->sd));
        }
    }
    pthread_mutex_unlock(&w->sim.state_lock);

    read_only_sync_widget(w);
    update_status_label(w);
    if (!ok) {
        GtkAlertDialog *ad = gtk_alert_dialog_new(
            "Unable to change SD card write protection. The original mode "
            "has been retained. Check file permissions and ensure no erase "
            "operation is pending. If the image was moved, replaced or resized, "
            "restore the original image or eject and attach the intended card.");
        gtk_alert_dialog_show(ad, GTK_WINDOW(w->window));
        g_object_unref(ad);
    }
}

typedef struct {
    GtkWindow *window;
    char path[sizeof(((sd_t *)0)->image_path)];
    uint64_t profile_generation;
} SourceWriteRequest;

static void source_write_confirmed(GObject *source, GAsyncResult *res, gpointer ud) {
    SourceWriteRequest *request = ud;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, NULL);
    struct sim_win_t *w = g_object_get_data(G_OBJECT(request->window), "sim-owner");
    /* Approval is for this window and this image only, not a later mount.
     * Reuse the same guarded setter/callback as the user's checkbox. */
    bool current = w && !w->closing && w->hardware_profile_generation == request->profile_generation;
    if (choice == 1 && current && w->sd_ui.cfg.enabled &&
        w->sd_ui.sd.enabled && w->sd_ui.sd.fp &&
        w->sd_ui.sd.read_only && w->sd_ui.btn_read_only &&
        !strcmp(w->sd_ui.sd.image_path, request->path))
        gtk_check_button_set_active(GTK_CHECK_BUTTON(w->sd_ui.btn_read_only), FALSE);
    if (current) sim_win_request_profile_acia(w);
    g_object_unref(request->window);
    g_free(request);
}

bool sd_ui_confirm_source_write(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    if (w->closing || !ui->cfg.enabled || !ui->sd.enabled ||
        !ui->sd.fp || !ui->sd.read_only || !ui->sd.image_path[0])
        return false;
    SourceWriteRequest *request = g_new0(SourceWriteRequest, 1);
    request->window = g_object_ref(GTK_WINDOW(w->window));
    request->profile_generation = w->hardware_profile_generation;
    g_strlcpy(request->path, ui->sd.image_path, sizeof request->path);
    GtkAlertDialog *ad = gtk_alert_dialog_new(
        "The profile requests write access to this SD image:\n\n%s\n\n"
        "The emulated program may modify or erase its contents. Only allow "
        "writes if you trust the program and have a backup.", request->path);
    const char *buttons[] = {"Keep read-only", "Allow writes", NULL};
    gtk_alert_dialog_set_buttons(ad, buttons);
    gtk_alert_dialog_set_cancel_button(ad, 0);
    gtk_alert_dialog_set_default_button(ad, 0);
    gtk_alert_dialog_set_modal(ad, TRUE);
    gtk_alert_dialog_choose(ad, GTK_WINDOW(w->window), NULL,
                            source_write_confirmed, request);
    g_object_unref(ad);
    return true;
}

/* -------------------------------------------------------------------------
 * Panel creation
 * ---------------------------------------------------------------------- */

GtkWidget *sd_ui_create(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;

    GtkWidget *panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(panel, "sim-section");
    ui->panel = panel;

    /* Header row */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    GtkWidget *title = gtk_label_new("SD Card (SPI)");
    gtk_widget_add_css_class(title, "sim-section-title");
    gtk_box_append(GTK_BOX(hdr), title);

    GtkWidget *chk_strict = gtk_check_button_new_with_label("Strict timing");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_strict), ui->cfg.strict);
    g_signal_connect(chk_strict, "toggled", G_CALLBACK(on_strict_toggled), w);
    gtk_box_append(GTK_BOX(hdr), chk_strict);
    ui->btn_strict = chk_strict;

    ui->btn_read_only = gtk_check_button_new_with_label("Read-only");
    read_only_sync_widget(w);
    g_signal_connect(ui->btn_read_only, "toggled",
                     G_CALLBACK(on_read_only_toggled), w);
    gtk_widget_set_tooltip_text(ui->btn_read_only,
        "Changing write protection pauses emulation. A mounted card is reopened "
        "and reset; reset the guest program before running again. "
        "Source profiles requesting a writable automatic mount ask for approval. "
        "Your changes override the active profile for this session.");
    gtk_box_append(GTK_BOX(hdr), ui->btn_read_only);

    gtk_box_append(GTK_BOX(panel), hdr);

    GtkWidget *expander = gtk_expander_new("Card timing");
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    const char *labels[] = {"Read latency (µs)", "Write busy (µs)",
                            "Erase busy (µs)", "Maximum SPI (Hz; 0 disables limit)"};
    double limits[] = {1000000, 1000000, 10000000, SD_SPI_HIGH_HZ};
    for (int i = 0; i < 4; ++i) {
        gtk_grid_attach(GTK_GRID(grid), gtk_label_new(labels[i]), 0, i, 1, 1);
        ui->timing_spin[i] = gtk_spin_button_new_with_range(0, limits[i], 1);
        gtk_grid_attach(GTK_GRID(grid), ui->timing_spin[i], 1, i, 1, 1);
    }
    timing_sync_widgets(w);
    for (int i = 0; i < 4; ++i)
        g_signal_connect(ui->timing_spin[i], "value-changed", G_CALLBACK(timing_changed), w);
    GtkWidget *defaults = gtk_button_new_with_label("Defaults");
    g_signal_connect(defaults, "clicked", G_CALLBACK(timing_defaults), w);
    gtk_grid_attach(GTK_GRID(grid), defaults, 1, 4, 1, 1);
    ui->lbl_clock = gtk_label_new("SPI clock violations: 0");
    gtk_grid_attach(GTK_GRID(grid), ui->lbl_clock, 0, 5, 2, 1);
    gtk_widget_set_tooltip_text(expander,
        "Representative presets, not measured card averages. Enforced with Strict timing. "
        "Initialisation is limited to 400 kHz. Save through profile settings; "
        "for embedded profiles also update the source. Change timing while stopped.");
    gtk_expander_set_child(GTK_EXPANDER(expander), grid);
    gtk_box_append(GTK_BOX(panel), expander);

    /* Status label */
    ui->lbl_status = gtk_label_new("No card inserted");
    gtk_widget_set_halign(ui->lbl_status, GTK_ALIGN_START);
    gtk_widget_add_css_class(ui->lbl_status, "sim-reg");
    gtk_box_append(GTK_BOX(panel), ui->lbl_status);

    /* Pin mapping row */
    GtkWidget *pins_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const char *pin_labels[] = {"SCK:", "MOSI:", "MISO:", "CS:"};
    spi_pin_t  *pins[] = {
        &ui->cfg.sck, &ui->cfg.mosi, &ui->cfg.miso, &ui->cfg.cs
    };
    for (int i = 0; i < 4; i++) {
        gtk_box_append(GTK_BOX(pins_box), gtk_label_new(pin_labels[i]));
        char pinbuf[8];
        spi_pin_format(pins[i], pinbuf, sizeof(pinbuf));
        GtkWidget *entry = gtk_entry_new();
        gtk_entry_set_max_length(GTK_ENTRY(entry), 3);
        gtk_widget_set_size_request(entry, 48, -1);
        gtk_entry_buffer_set_text(gtk_entry_get_buffer(GTK_ENTRY(entry)),
                                  pinbuf, -1);
        gtk_box_append(GTK_BOX(pins_box), entry);
    }
    gtk_box_append(GTK_BOX(panel), pins_box);

    /* Two aligned rows of image-management buttons. */
    GtkWidget *btn_grid = gtk_grid_new();
    gtk_grid_set_column_homogeneous(GTK_GRID(btn_grid), TRUE);
    gtk_grid_set_column_spacing(GTK_GRID(btn_grid), 6);
    gtk_grid_set_row_spacing(GTK_GRID(btn_grid), 4);
    ui->btn_attach = gtk_button_new_with_label("Attach…");
    ui->btn_create = gtk_button_new_with_label("Create…");
    ui->btn_eject = gtk_button_new_with_label("Eject");
    ui->btn_duplicate = gtk_button_new_with_label("Duplicate…");
    ui->btn_wipe = gtk_button_new_with_label("Wipe…");
    ui->btn_format = gtk_button_new_with_label("Format…");
    gtk_widget_set_tooltip_text(ui->btn_wipe, "Clear all sectors of the writable image to zero (confirmation required).");
    gtk_widget_set_tooltip_text(ui->btn_format, "Create an empty filesystem on the writable image (confirmation required).");

    g_signal_connect(ui->btn_attach, "clicked", G_CALLBACK(on_attach_clicked), w);
    g_signal_connect(ui->btn_create, "clicked", G_CALLBACK(on_create_clicked), w);
    g_signal_connect(ui->btn_eject, "clicked", G_CALLBACK(on_eject_clicked), w);
    g_signal_connect(ui->btn_duplicate, "clicked", G_CALLBACK(on_duplicate_clicked), w);
    g_signal_connect(ui->btn_wipe, "clicked", G_CALLBACK(on_wipe_clicked), w);
    g_signal_connect(ui->btn_format, "clicked", G_CALLBACK(on_format_clicked), w);

    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_attach, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_create, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_eject, 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_duplicate, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_wipe, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(btn_grid), ui->btn_format, 2, 1, 1, 1);
    gtk_box_append(GTK_BOX(panel), btn_grid);

    /* MISO indicator + SPI diagnostics toggle */
    GtkWidget *miso_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    ui->lbl_miso = gtk_label_new("MISO: 1");
    gtk_widget_set_halign(ui->lbl_miso, GTK_ALIGN_START);
    gtk_widget_add_css_class(ui->lbl_miso, "sim-reg");
    gtk_box_append(GTK_BOX(miso_row), ui->lbl_miso);

    GtkWidget *chk_diag = gtk_check_button_new_with_label("SPI diag");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(chk_diag), FALSE);
    g_signal_connect(chk_diag, "toggled", G_CALLBACK(on_sd_diag_toggled), w);
    gtk_box_append(GTK_BOX(miso_row), chk_diag);
    gtk_box_append(GTK_BOX(panel), miso_row);

    update_status_label(w);
    return panel;
}

/* -------------------------------------------------------------------------
 * Public API
 * ---------------------------------------------------------------------- */

void sd_ui_update(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    if (!ui->panel) return;
    if (ui->btn_read_only)
        gtk_widget_set_sensitive(ui->btn_read_only,
            ui->cfg.enabled && !w->closing);
    if (ui->lbl_clock) {
        char text[96];
        snprintf(text, sizeof(text), "SPI clock violations: %llu%s",
            (unsigned long long)ui->sd.clock_violations,
            ui->sd.clock_fault ? " (release CS or reset)" : "");
        gtk_label_set_text(GTK_LABEL(ui->lbl_clock), text);
    }
    int miso = sd_miso(&ui->sd);
    if (miso != ui->miso_last) {
        char buf[16];
        snprintf(buf, sizeof(buf), "MISO: %d", miso);
        gtk_label_set_text(GTK_LABEL(ui->lbl_miso), buf);
        ui->miso_last = miso;
    }
}

void sd_ui_apply_cfg(struct sim_win_t *w, const spi_cfg_t *cfg) {
    sd_ui_t *ui = &w->sd_ui;
    char mounted_path[sizeof(ui->sd.image_path)];
    g_strlcpy(mounted_path, ui->sd.image_path, sizeof mounted_path);
    int old_mode = ui->sd.card_mode;
    bool old_read_only = ui->sd.read_only;
    ui->cfg = *cfg;
    sd_set_timing(&ui->sd, &cfg->timing);
    timing_sync_widgets(w);
    ui->sd.strict = cfg->strict;
    ui->sd.enabled = cfg->enabled;
    ui->ram_failed = false;
    /* Disabled profiles may retain a configured path, but must not open,
     * allocate or change access to any host image. Eject an existing disk
     * mount; RAM removal is already handled by profile_apply's save prompt. */
    if (!cfg->enabled) {
        if (ui->sd.fp) sd_close(&ui->sd);
    } else {
        ui->sd.card_mode = (int)cfg->card_mode;
        ui->sd.read_only = cfg->read_only;
        const char *path = cfg->image_specified || cfg->image_path[0] ? cfg->image_path : mounted_path;
        if(cfg->ram_bytes) {
            if(!ui->sd.ram) {
                if(!sd_open_ram(&ui->sd,cfg->ram_bytes,cfg->ram_format,"6502CAED")) {
                    ui->ram_failed=true;
                    /* Restore safe disk mode if allocation failed, and report. */
                    sd_close(&ui->sd);
                    g_warning("SD profile: RAM card allocation/format failed");
                }
            } else sd_reset(&ui->sd);
        } else if(!ui->sd.ram) {
            if(cfg->image_specified && !path[0]) sd_close(&ui->sd);
            if(path[0] && (!ui->sd.fp || old_mode != ui->sd.card_mode ||
                            old_read_only != cfg->read_only || strcmp(path,mounted_path))) {
                if(!sd_open(&ui->sd,path)) {
                    sd_close(&ui->sd);
                    g_warning("SD profile: unable to open image: %s",path);
                }
            }
        }
    }
    if (ui->btn_strict)
        gtk_check_button_set_active(GTK_CHECK_BUTTON(ui->btn_strict),
                                    cfg->strict);
    read_only_sync_widget(w);
    if (ui->panel)
        gtk_widget_set_visible(ui->panel, cfg->enabled);
    /* Update middle column visibility */
    if (w->bottom_col_mid) {
        bool mid = cfg->enabled || w->lcd_ui.cfg.enabled;
        gtk_widget_set_visible(w->bottom_col_mid, mid);
        if (w->bottom_col_sep) gtk_widget_set_visible(w->bottom_col_sep, mid);
        if (w->bottom_mid_sep)
            gtk_widget_set_visible(w->bottom_mid_sep,
                                   cfg->enabled && w->lcd_ui.cfg.enabled);
    }
    update_status_label(w);
}

void sd_ui_set_cpu_hz(struct sim_win_t *w, uint64_t cpu_hz) {
    sd_set_cpu_hz(&w->sd_ui.sd, cpu_hz);
}

void sd_ui_reset(struct sim_win_t *w) {
    sd_ui_t *ui = &w->sd_ui;
    sd_reset(&ui->sd);
    ui->diag_cs_last = ui->last_cs2 = true;
    ui->diag_bits = ui->diag_total_bytes = ui->no_card_sck_count = 0;
    ui->diag_mosi_byte = ui->diag_miso_byte = 0;
    ui->miso_last = sd_miso(&ui->sd);
    if (ui->lbl_miso)
        gtk_label_set_text(GTK_LABEL(ui->lbl_miso), ui->miso_last ? "MISO: 1" : "MISO: 0");
    if (ui->cfg.enabled)
        write_spi_pin(w, &ui->cfg.miso, ui->miso_last);
}
