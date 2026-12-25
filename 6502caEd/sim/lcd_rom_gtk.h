#pragma once
/* Shared UI for explicit, session-only custom CGROM loading.
 * Never automatically read a ROM path embedded in assembly/profile text. */
static void lcd_rom_message(GtkWindow *parent, const char *text) {
  GtkAlertDialog *alert = gtk_alert_dialog_new("%s", text);
  gtk_alert_dialog_show(alert, parent);
  g_object_unref(alert);
}

static void lcd_rom_open_done(GObject *source, GAsyncResult *result, gpointer ud) {
  GtkWindow *parent = GTK_WINDOW(ud); /* reference keeps simulator owner alive */
  GError *err = NULL;
  GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &err);
  struct sim_win_t *w = g_object_get_data(G_OBJECT(parent), "sim-owner");
  if (!file || !w || w->closing) goto done;

  char *path = g_file_get_path(file);
  GFileInfo *info = path ? g_file_query_info(file,
      G_FILE_ATTRIBUTE_STANDARD_TYPE "," G_FILE_ATTRIBUTE_STANDARD_SIZE,
      G_FILE_QUERY_INFO_NONE, NULL, NULL) : NULL;
  bool valid = info && g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR &&
               g_file_info_get_size(info) == LCD_CGROM_BYTES;
  g_clear_object(&info);
  g_free(path);
  if (!valid) {
    lcd_rom_message(parent, "Select a local 4096-byte character ROM file (256 characters × 16 bytes).");
    goto done;
  }
  /* Read no more than 4097 bytes, and never change the old ROM on error. */
  GFileInputStream *stream = g_file_read(file, NULL, NULL);
  uint8_t bytes[LCD_CGROM_BYTES+1];
  gsize count = 0;
  valid = stream && g_input_stream_read_all(G_INPUT_STREAM(stream),bytes,sizeof bytes,&count,NULL,NULL)
                 && count == LCD_CGROM_BYTES;
  if (stream) g_object_unref(stream);
  if (!valid) {
    lcd_rom_message(parent, "Unable to read an exact 4096-byte character ROM. The previous ROM is unchanged.");
    goto done;
  }
  pthread_mutex_lock(&w->sim.state_lock);
  lcd_set_custom_rom(&w->lcd_ui.lcd, bytes, count);
  pthread_mutex_unlock(&w->sim.state_lock);
  lcd_ui_update(w);
done:
  g_clear_error(&err);
  g_clear_object(&file);
  g_object_unref(parent);
}

static void lcd_rom_open_clicked(GtkButton *button, gpointer ud) {
  (void)button;
  struct sim_win_t *w = ud;
  GtkFileDialog *dialog = gtk_file_dialog_new();
  gtk_file_dialog_set_title(dialog, "Load Character ROM (4096 bytes)");
  gtk_file_dialog_set_modal(dialog, TRUE);
  gtk_file_dialog_open(dialog, GTK_WINDOW(w->window), NULL, lcd_rom_open_done,
                       g_object_ref(w->window));
  g_object_unref(dialog);
}
static void lcd_rom_restore_clicked(GtkButton *button, gpointer ud) {
  (void)button;
  struct sim_win_t *w = ud;
  pthread_mutex_lock(&w->sim.state_lock);
  lcd_set_rom(&w->lcd_ui.lcd,w->lcd_ui.cfg.rom);
  pthread_mutex_unlock(&w->sim.state_lock);
  lcd_ui_update(w);
}
static void lcd_rom_controls(struct sim_win_t *w, GtkWidget *panel) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  GtkWidget *load = gtk_button_new_with_label("Load CGROM…");
  GtkWidget *restore = gtk_button_new_with_label("Use profile ROM");
  gtk_widget_set_tooltip_text(load, "Load a local 4 KiB ROM for this simulator session");
  gtk_widget_set_tooltip_text(restore, "Restore the profile's built-in character table");
  g_signal_connect(load, "clicked", G_CALLBACK(lcd_rom_open_clicked),w);
  g_signal_connect(restore,"clicked",G_CALLBACK(lcd_rom_restore_clicked),w);
  gtk_box_append(GTK_BOX(row),load);
  gtk_box_append(GTK_BOX(row),restore);
  gtk_box_append(GTK_BOX(panel),row);
}
