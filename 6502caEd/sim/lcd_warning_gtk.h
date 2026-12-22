/* Shared private LCD warning UI helpers. Include after sim_gtk.h. */

#pragma once

/* CPU-side call occurs with state_lock already held. Never call sim_pause
 * here: it would attempt to lock that mutex again. No GTK calls on this path. */
static void lcd_warning_maybe_pause(struct sim_win_t *w, uint64_t previous) {
    lcd_ui_t *ui = &w->lcd_ui;
    if (ui->pause_on_warning && ui->lcd.warning_sequence != previous) {
        w->sim.paused = true;
        w->sim.do_step = false;
        ui->warning_pause_pending = true;
    }
}

static void lcd_warning_refresh(struct sim_win_t *w) {
    lcd_ui_t *ui = &w->lcd_ui;
    if (!ui->lbl_warning) return;
    pthread_mutex_lock(&w->sim.state_lock);
    lcd_warning_t warning = ui->lcd.warning;
    uint64_t cycle = ui->lcd.warning_cycle;
    bool pending = ui->warning_pause_pending;
    bool paused = w->sim.paused;
    ui->warning_pause_pending = false;
    pthread_mutex_unlock(&w->sim.state_lock);
    gchar *text;
    if (warning == LCD_WARNING_NONE)
        text = g_strdup("<span foreground='#279b42'>OK</span>");
    else
        text = g_markup_printf_escaped("<span foreground='#d99a20'>%s (cycle %llu)</span>",
            lcd_warning_message(warning), (unsigned long long)cycle);
    gtk_label_set_markup(GTK_LABEL(ui->lbl_warning), text);
    g_free(text);
    if (pending) {
        gtk_widget_set_sensitive(w->btn_run, paused);
        gtk_widget_set_sensitive(w->btn_stop, !paused);
        gtk_widget_set_sensitive(w->btn_step, paused);
    }
}

static void lcd_pause_warning_toggled(GtkCheckButton *button, gpointer ud) {
    struct sim_win_t *w = ud;
    gboolean enabled = gtk_check_button_get_active(button);
    pthread_mutex_lock(&w->sim.state_lock);
    w->lcd_ui.pause_on_warning = enabled;
    pthread_mutex_unlock(&w->sim.state_lock);
}

static void lcd_clear_warning_clicked(GtkButton *button, gpointer ud) {
    (void)button;
    struct sim_win_t *w = ud;
    pthread_mutex_lock(&w->sim.state_lock);
    lcd_clear_warning(&w->lcd_ui.lcd);
    pthread_mutex_unlock(&w->sim.state_lock);
    lcd_warning_refresh(w);
}

static void lcd_warning_controls(struct sim_win_t *w, GtkWidget *panel) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *pause = gtk_check_button_new_with_label("Pause execution on LCD warning");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(pause), w->lcd_ui.pause_on_warning);
    g_signal_connect(pause, "toggled", G_CALLBACK(lcd_pause_warning_toggled), w);
    gtk_box_append(GTK_BOX(row), pause);
    GtkWidget *clear = gtk_button_new_with_label("Clear warning");
    g_signal_connect(clear, "clicked", G_CALLBACK(lcd_clear_warning_clicked), w);
    gtk_box_append(GTK_BOX(row), clear);
    gtk_box_append(GTK_BOX(panel), row);
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 48);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_box_append(GTK_BOX(panel), label);
    w->lcd_ui.lbl_warning = label;
    lcd_warning_refresh(w);
}
