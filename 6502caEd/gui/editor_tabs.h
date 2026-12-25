/* GTK4 tab strip for 6502caEd, inspired by Mike's TarboEdit.
 * Included by main.c after the document and activation helpers. */
#ifndef CAED_EDITOR_TABS_H
#define CAED_EDITOR_TABS_H

static void doc_update_tab_label(AppState *s, EditorDoc *d);
static void source_dialog_initial_folder(AppState *s, GtkFileDialog *dlg);
static void remember_source_folder(AppState *s, const char *path);
static void load_contents_into_doc(AppState *s, EditorDoc *d, const char *path,
                                   const char *contents, gsize len);
static void recent_files_add(AppState *s, const char *path);
static void recent_menu_rebuild(AppState *s);
static void set_status(AppState *s, const char *msg);

typedef struct {
  char *path;
  int cursor;
} ClosedEditorTab;

typedef struct {
  AppState *s;
  GPtrArray *pages; /* owning references; no page is removed before approval */
  guint next;
} EditorTabClose;

static EditorDoc *tab_doc(GtkWidget *page) {
  return page ? g_object_get_data(G_OBJECT(page), "app-doc") : NULL;
}
static GtkWidget *tab_row(GtkWidget *page) {
  return page ? g_object_get_data(G_OBJECT(page), "caed-tab-row") : NULL;
}
static GtkWidget *tab_current(AppState *s) {
  int i = gtk_notebook_get_current_page(s->notebook);
  return i < 0 ? NULL : gtk_notebook_get_nth_page(s->notebook, i);
}
static AppState *tab_state(GtkWidget *page) {
  GtkWidget *nb = gtk_widget_get_ancestor(page, GTK_TYPE_NOTEBOOK);
  return nb ? g_object_get_data(G_OBJECT(nb), "app-state") : NULL;
}

static void closed_tab_free(gpointer ptr) {
  ClosedEditorTab *entry = ptr;
  g_free(entry->path);
  g_free(entry);
}
static void tab_action_enabled(AppState *s, const char *name, gboolean enabled) {
  GAction *action = g_action_map_lookup_action(G_ACTION_MAP(s->app), name);
  if (action) g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled);
}
static void tab_actions_update(AppState *s, int current) {
  /* The startup machinery owns action sensitivity during session restore. */
  if (s->startup_actions) return;
  int n = gtk_notebook_get_n_pages(s->notebook);
  gboolean ready = !s->tab_close_batch;
  tab_action_enabled(s, "tab_close", ready && current >= 0);
  tab_action_enabled(s, "tab_close_left", ready && current > 0);
  tab_action_enabled(s, "tab_close_right", ready && current >= 0 && current + 1 < n);
  tab_action_enabled(s, "tab_close_others", ready && n > 1);
  tab_action_enabled(s, "tab_close_all", ready && n > 0);
  tab_action_enabled(s, "tab_reopen", ready && !g_queue_is_empty(&s->closed_tabs));
}

static gboolean tab_reveal_idle(gpointer ptr) {
  GtkWidget *row = ptr;
  GtkWidget *flow = gtk_widget_get_ancestor(row, GTK_TYPE_FLOW_BOX);
  GtkWidget *scroll = gtk_widget_get_ancestor(row, GTK_TYPE_SCROLLED_WINDOW);
  graphene_rect_t bounds;
  if (flow && scroll && gtk_flow_box_child_is_selected(GTK_FLOW_BOX_CHILD(row)) &&
      gtk_widget_compute_bounds(row, flow, &bounds)) {
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
    gtk_adjustment_clamp_page(adj, bounds.origin.y, bounds.origin.y + bounds.size.height);
  }
  return G_SOURCE_REMOVE;
}
static void tab_select(AppState *s, GtkWidget *page, int index) {
  GtkWidget *row = tab_row(page);
  if (row) {
    s->tab_syncing = TRUE;
    gtk_flow_box_select_child(s->tab_flow, GTK_FLOW_BOX_CHILD(row));
    s->tab_syncing = FALSE;
    if (!s->startup_actions)
      g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, tab_reveal_idle, g_object_ref(row), g_object_unref);
  }
  tab_actions_update(s, index);
}
static void tab_selected(GtkFlowBox *flow, gpointer ptr) {
  AppState *s = ptr;
  if (s->tab_syncing || s->tab_close_batch) return;
  GList *selected = gtk_flow_box_get_selected_children(flow);
  if (selected) {
    GtkWidget *page = g_object_get_data(G_OBJECT(selected->data), "caed-tab-page");
    int i = page ? gtk_notebook_page_num(s->notebook, page) : -1;
    if (i >= 0 && i != gtk_notebook_get_current_page(s->notebook))
      gtk_notebook_set_current_page(s->notebook, i);
  }
  g_list_free(selected);
}
static void tab_activated(GtkFlowBox *flow, GtkFlowBoxChild *row, gpointer ptr) {
  (void)flow;
  AppState *s = ptr;
  if (s->tab_close_batch) return;
  GtkWidget *page = g_object_get_data(G_OBJECT(row), "caed-tab-page");
  EditorDoc *d = tab_doc(page);
  if (d) {
    int i = gtk_notebook_page_num(s->notebook, page);
    if (i >= 0) {
      gtk_notebook_set_current_page(s->notebook, i);
      gtk_widget_grab_focus(GTK_WIDGET(d->view));
    }
  }
}
static int tab_compare(GtkFlowBoxChild *a, GtkFlowBoxChild *b, gpointer ptr) {
  AppState *s = ptr;
  GtkWidget *pa = g_object_get_data(G_OBJECT(a), "caed-tab-page");
  GtkWidget *pb = g_object_get_data(G_OBJECT(b), "caed-tab-page");
  int ia = pa ? gtk_notebook_page_num(s->notebook, pa) : -1;
  int ib = pb ? gtk_notebook_page_num(s->notebook, pb) : -1;
  return (ia > ib) - (ia < ib);
}
static void tab_reordered(GtkNotebook *nb, GtkWidget *page, guint index, gpointer ptr) {
  (void)page; (void)index;
  AppState *s = ptr;
  /* Session saving and bookmark commands use the document array's order. */
  int n = gtk_notebook_get_n_pages(nb);
  if ((guint)n == s->docs->len)
    for (int i = 0; i < n; ++i)
      g_ptr_array_index(s->docs, i) = tab_doc(gtk_notebook_get_nth_page(nb, i));
  s->tab_syncing = TRUE;
  gtk_flow_box_invalidate_sort(s->tab_flow);
  s->tab_syncing = FALSE;
  tab_select(s, tab_current(s), gtk_notebook_get_current_page(nb));
}
static GdkContentProvider *tab_drag_prepare(GtkDragSource *source, double x, double y, gpointer ptr) {
  (void)source; (void)x; (void)y;
  GtkWidget *page = ptr;
  AppState *s = tab_state(page);
  if (!s || s->tab_close_batch) return NULL;
  GValue value = G_VALUE_INIT;
  g_value_init(&value, GTK_TYPE_WIDGET);
  g_value_set_object(&value, page);
  GdkContentProvider *provider = gdk_content_provider_new_for_value(&value);
  g_value_unset(&value);
  return provider;
}
static gboolean tab_drop(GtkDropTarget *target, const GValue *value,
                         double x, double y, gpointer ptr) {
  (void)target; (void)x; (void)y;
  GtkWidget *dest = ptr;
  AppState *s = tab_state(dest);
  GtkWidget *source = g_value_get_object(value);
  if (!s || s->tab_close_batch || !source || tab_state(source) != s) return FALSE;
  int from = gtk_notebook_page_num(s->notebook, source);
  int to = gtk_notebook_page_num(s->notebook, dest);
  if (from < 0 || to < 0) return FALSE;
  if (from != to) gtk_notebook_reorder_child(s->notebook, source, to);
  return TRUE;
}

static void tab_context_closed(GtkPopover *popover, gpointer ptr) {
  AppState *s = ptr;
  if (s->tab_context == GTK_WIDGET(popover)) s->tab_context = NULL;
  g_signal_handlers_disconnect_by_func(popover, G_CALLBACK(tab_context_closed), s);
  if (gtk_widget_get_parent(GTK_WIDGET(popover))) gtk_widget_unparent(GTK_WIDGET(popover));
}
static void tab_context_dismiss(AppState *s) {
  GtkWidget *p = s->tab_context;
  if (!p) return;
  s->tab_context = NULL;
  g_object_ref(p);
  g_signal_handlers_disconnect_by_func(p, G_CALLBACK(tab_context_closed), s);
  gtk_popover_popdown(GTK_POPOVER(p));
  if (gtk_widget_get_parent(p)) gtk_widget_unparent(p);
  g_object_unref(p);
}
static void tab_open_folder(GtkButton *button, gpointer ptr) {
  (void)button;
  GtkWidget *page = ptr;
  AppState *s = tab_state(page);
  EditorDoc *d = tab_doc(page);
  if (!s || !d || !d->path) return;
  GFile *file = g_file_new_for_path(d->path);
  GFile *parent = g_file_get_parent(file);
  g_object_unref(file);
  tab_context_dismiss(s);
  if (parent) {
    char *uri = g_file_get_uri(parent);
    GError *err = NULL;
    if (!g_app_info_launch_default_for_uri(uri, NULL, &err)) {
      show_error(s, err ? err->message : "Cannot open containing folder.");
      g_clear_error(&err);
    }
    g_free(uri);
    g_object_unref(parent);
  }
}
static void tab_right_click(GtkGestureClick *click, int presses, double x, double y, gpointer ptr) {
  (void)presses;
  GtkWidget *page = ptr;
  AppState *s = tab_state(page);
  EditorDoc *d = tab_doc(page);
  if (!s || !d || s->tab_close_batch) return;
  gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
  tab_context_dismiss(s);
  GtkWidget *p = gtk_popover_new();
  s->tab_context = p;
  GtkWidget *item = gtk_button_new_with_label("Open Containing Folder");
  gtk_widget_add_css_class(item, "flat");
  gtk_widget_set_sensitive(item, d->path && *d->path);
  g_signal_connect_object(item, "clicked", G_CALLBACK(tab_open_folder), page, 0);
  gtk_popover_set_child(GTK_POPOVER(p), item);
  gtk_widget_set_parent(p, gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click)));
  GdkRectangle rect = { (int)x, (int)y, 1, 1 };
  gtk_popover_set_pointing_to(GTK_POPOVER(p), &rect);
  g_signal_connect(p, "closed", G_CALLBACK(tab_context_closed), s);
  gtk_popover_popup(GTK_POPOVER(p));
}

static void tab_close_clicked(GtkButton *btn, gpointer ptr);

static void app_add_doc_tab(AppState *s, EditorDoc *d, const char *label) {
  if (!s || !s->notebook || !d) return;
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  GtkWidget *lbl = gtk_label_new(label && g_utf8_validate(label, -1, NULL) ? label : "(untitled)");
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
  gtk_label_set_width_chars(GTK_LABEL(lbl), 0);
  gtk_label_set_max_width_chars(GTK_LABEL(lbl), 48);
  gtk_widget_set_hexpand(lbl, TRUE);
  gtk_box_append(GTK_BOX(box), lbl);
  GtkWidget *dirty = gtk_label_new("•");
  gtk_widget_set_visible(dirty, FALSE);
  gtk_box_append(GTK_BOX(box), dirty);
  GtkWidget *close = gtk_button_new_from_icon_name("window-close-symbolic");
  gtk_widget_set_focusable(close, FALSE);
  gtk_widget_add_css_class(close, "flat");
  gtk_widget_add_css_class(close, "caed-tab-close");
  gtk_widget_set_tooltip_text(close, "Close Tab");
  gtk_box_append(GTK_BOX(box), close);
  g_signal_connect_object(close, "clicked", G_CALLBACK(tab_close_clicked), d->scroller, 0);

  GtkWidget *row = gtk_flow_box_child_new();
  gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(row), box);
  g_object_set_data(G_OBJECT(row), "caed-tab-page", d->scroller);
  g_object_set_data(G_OBJECT(d->scroller), "tab-label", lbl);
  g_object_set_data(G_OBJECT(d->scroller), "tab-dirty", dirty);
  g_object_set_data(G_OBJECT(d->scroller), "app-doc", d);

  GtkDragSource *source = gtk_drag_source_new();
  gtk_drag_source_set_actions(source, GDK_ACTION_MOVE);
  g_signal_connect_object(source, "prepare", G_CALLBACK(tab_drag_prepare), d->scroller, 0);
  gtk_widget_add_controller(lbl, GTK_EVENT_CONTROLLER(source));
  GtkDropTarget *target = gtk_drop_target_new(GTK_TYPE_WIDGET, GDK_ACTION_MOVE);
  g_signal_connect_object(target, "drop", G_CALLBACK(tab_drop), d->scroller, 0);
  gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(target));
  GtkGesture *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_SECONDARY);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
  g_signal_connect_object(click, "pressed", G_CALLBACK(tab_right_click), d->scroller, 0);
  gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(click));

  int page = gtk_notebook_append_page(s->notebook, d->scroller, NULL);
  s->tab_syncing = TRUE;
  gtk_flow_box_insert(s->tab_flow, row, -1);
  g_object_set_data(G_OBJECT(d->scroller), "caed-tab-row", row);
  s->tab_syncing = FALSE;
  doc_update_tab_label(s, d);
  gtk_notebook_set_current_page(s->notebook, page);
  tab_select(s, d->scroller, page);
}

static void tab_record_closed(AppState *s, EditorDoc *d) {
  if (!d->path || !*d->path) return;
  ClosedEditorTab *entry = g_new0(ClosedEditorTab, 1);
  entry->path = g_strdup(d->path);
  GtkTextIter at;
  GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
  gtk_text_buffer_get_iter_at_mark(tb, &at, gtk_text_buffer_get_insert(tb));
  entry->cursor = gtk_text_iter_get_offset(&at);
  g_queue_push_head(&s->closed_tabs, entry);
  while (g_queue_get_length(&s->closed_tabs) > 16)
    closed_tab_free(g_queue_pop_tail(&s->closed_tabs));
}
static void tab_remove(AppState *s, GtkWidget *page) {
  EditorDoc *d = tab_doc(page);
  int i = gtk_notebook_page_num(s->notebook, page);
  if (!d || i < 0) return;
  tab_record_closed(s, d);
  GtkWidget *row = tab_row(page);
  s->tab_syncing = TRUE;
  g_object_set_data(G_OBJECT(page), "caed-tab-row", NULL);
  g_object_set_data(G_OBJECT(page), "tab-label", NULL);
  g_object_set_data(G_OBJECT(page), "tab-dirty", NULL);
  if (row) gtk_flow_box_remove(s->tab_flow, row);
  s->tab_syncing = FALSE;
  gtk_notebook_remove_page(s->notebook, i);
  g_object_set_data(G_OBJECT(page), "app-doc", NULL);
  g_object_set_data(G_OBJECT(d->buf), "editor-doc", NULL);
  g_signal_handlers_disconnect_by_data(d->buf, s);
  g_ptr_array_remove(s->docs, d);
}

static void tab_close_end(EditorTabClose *batch) {
  AppState *s = batch->s;
  s->tab_close_batch = NULL;
  g_ptr_array_unref(batch->pages);
  g_free(batch);
  tab_select(s, tab_current(s), gtk_notebook_get_current_page(s->notebook));
}
static void tab_close_next(EditorTabClose *batch);

static gboolean tab_save_target(AppState *s, EditorDoc *d, const char *path) {
  GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
  GtkTextIter a, b;
  gtk_text_buffer_get_bounds(tb, &a, &b);
  /* Include invisible (folded) lines; never touch another tab's buffer. */
  char *contents = gtk_text_buffer_get_text(tb, &a, &b, TRUE);
  GError *err = NULL;
  gboolean ok = g_file_set_contents(path, contents, -1, &err);
  g_free(contents);
  if (!ok) {
    show_error(s, err ? err->message : "Save failed.");
    g_clear_error(&err);
    return FALSE;
  }
  if (g_strcmp0(d->path, path)) {
    g_free(d->path);
    d->path = g_strdup(path);
  }
  if (s->active_doc == d) app_state_set_path(s, d->path);
  remember_source_folder(s, d->path);
  gtk_text_buffer_set_modified(tb, FALSE);
  doc_update_tab_label(s, d);
  set_status(s, "Saved.");
  return TRUE;
}
static void tab_save_as_finished(GObject *source, GAsyncResult *res, gpointer ptr) {
  EditorTabClose *batch = ptr;
  AppState *s = batch->s;
  GError *err = NULL;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &err);
  if (!file) {
    if (err && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) &&
        !g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED))
      show_error(s, err->message);
    g_clear_error(&err);
    tab_close_end(batch);
    return;
  }
  char *raw = g_file_get_path(file);
  g_object_unref(file);
  /* Use the filename confirmed by the native Save dialog exactly, so we
   * never silently overwrite a different file after appending an extension. */
  EditorDoc *d = tab_doc(g_ptr_array_index(batch->pages, batch->next));
  gboolean ok = FALSE;
  if (!raw) show_error(s, "Only local files can be saved.");
  else if (app_notebook_page_for_path(s, raw) >= 0)
    show_error(s, "That file is already open in another tab. Choose a different name.");
  else if (d) ok = tab_save_target(s, d, raw);
  g_free(raw);
  if (!ok) { tab_close_end(batch); return; }
  ++batch->next;
  tab_close_next(batch);
}
static void tab_close_response(GtkDialog *dialog, int response, gpointer ptr) {
  EditorTabClose *batch = ptr;
  AppState *s = batch->s;
  EditorDoc *d = tab_doc(g_ptr_array_index(batch->pages, batch->next));
  gtk_window_destroy(GTK_WINDOW(dialog));
  if (!d || (response != GTK_RESPONSE_YES && response != GTK_RESPONSE_NO)) {
    tab_close_end(batch);
    return;
  }
  if (response == GTK_RESPONSE_YES) {
    if (d->path && *d->path) {
      if (!tab_save_target(s, d, d->path)) { tab_close_end(batch); return; }
    } else {
      GtkFileDialog *dlg = gtk_file_dialog_new();
      gtk_file_dialog_set_title(dlg, "Save Tab As");
      char *name = g_strdup_printf("untitled%s", s->src_ext[0] ? s->src_ext : ".asm");
      gtk_file_dialog_set_initial_name(dlg, name);
      g_free(name);
      source_dialog_initial_folder(s, dlg);
      gtk_file_dialog_save(dlg, s->win, NULL, tab_save_as_finished, batch);
      g_object_unref(dlg);
      return;
    }
  }
  ++batch->next;
  tab_close_next(batch);
}
static void tab_close_next(EditorTabClose *batch) {
  AppState *s = batch->s;
  while (batch->next < batch->pages->len) {
    EditorDoc *d = tab_doc(g_ptr_array_index(batch->pages, batch->next));
    if (d && gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(d->buf))) {
      char *name = d->path ? g_filename_display_name(d->path) : g_strdup("(untitled)");
      GtkWidget *dlg = gtk_message_dialog_new(s->win, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                         GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "Save changes to %s?", name);
      g_free(name);
      gtk_dialog_add_button(GTK_DIALOG(dlg), "Cancel", GTK_RESPONSE_CANCEL);
      gtk_dialog_add_button(GTK_DIALOG(dlg), "Discard", GTK_RESPONSE_NO);
      gtk_dialog_add_button(GTK_DIALOG(dlg), "Save", GTK_RESPONSE_YES);
      gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_YES);
      g_signal_connect(dlg, "response", G_CALLBACK(tab_close_response), batch);
      gtk_window_present(GTK_WINDOW(dlg));
      return;
    }
    ++batch->next;
  }
  /* All decisions have been obtained before removing a single document. */
  if ((guint)gtk_notebook_get_n_pages(s->notebook) == batch->pages->len) {
    EditorDoc *fresh = app_doc_new(s, NULL);
    if (!fresh) { tab_close_end(batch); return; }
    g_ptr_array_add(s->docs, fresh);
    app_add_doc_tab(s, fresh, "(untitled)");
  }
  for (guint i = 0; i < batch->pages->len; ++i)
    tab_remove(s, g_ptr_array_index(batch->pages, i));
  tab_close_end(batch);
}

typedef enum { TAB_ONE, TAB_LEFT, TAB_RIGHT, TAB_OTHERS, TAB_ALL } TabCloseMode;

static gboolean tab_close_matches(TabCloseMode mode, int i, int anchor) {
  return mode == TAB_ALL || (mode == TAB_ONE && i == anchor) ||
         (mode == TAB_LEFT && i < anchor) || (mode == TAB_RIGHT && i > anchor) ||
         (mode == TAB_OTHERS && i != anchor);
}
static void tab_start_close(AppState *s, GtkWidget *page, TabCloseMode mode) {
  if (!s || s->tab_close_batch || !page) return;
  int anchor = gtk_notebook_page_num(s->notebook, page);
  if (anchor < 0) return;
  GPtrArray *pages = g_ptr_array_new_with_free_func(g_object_unref);
  GtkWidget *active = tab_current(s);
  gboolean close_active = FALSE;
  for (int i = 0; i < gtk_notebook_get_n_pages(s->notebook); ++i) {
    if (!tab_close_matches(mode, i, anchor)) continue;
    GtkWidget *candidate = gtk_notebook_get_nth_page(s->notebook, i);
    EditorDoc *d = tab_doc(candidate);
    if (!d || d->mem_view) {
      g_ptr_array_unref(pages);
      show_error(s, "Close the affected tab's Memory Viewer before closing its tab.");
      return;
    }
    if (candidate == active) close_active = TRUE;
    else g_ptr_array_add(pages, g_object_ref(candidate));
  }
  if (close_active) g_ptr_array_add(pages, g_object_ref(active));
  if (!pages->len) { g_ptr_array_unref(pages); return; }
  tab_context_dismiss(s);
  EditorTabClose *batch = g_new0(EditorTabClose, 1);
  batch->s = s;
  batch->pages = pages;
  s->tab_close_batch = batch;
  tab_actions_update(s, anchor);
  tab_close_next(batch);
}
static void tab_close_clicked(GtkButton *btn, gpointer ptr) {
  (void)btn;
  GtkWidget *page = ptr;
  tab_start_close(tab_state(page), page, TAB_ONE);
}
static void action_tab_close(GSimpleAction *action, GVariant *p, gpointer ptr) {
  (void)p;
  AppState *s = ptr;
  const char *name = g_action_get_name(G_ACTION(action));
  TabCloseMode mode = TAB_ONE;
  if (!strcmp(name, "tab_close_left")) mode = TAB_LEFT;
  else if (!strcmp(name, "tab_close_right")) mode = TAB_RIGHT;
  else if (!strcmp(name, "tab_close_others")) mode = TAB_OTHERS;
  else if (!strcmp(name, "tab_close_all")) mode = TAB_ALL;
  tab_start_close(s, tab_current(s), mode);
}
static void action_tab_reopen(GSimpleAction *action, GVariant *p, gpointer ptr) {
  (void)action; (void)p;
  AppState *s = ptr;
  if (s->tab_close_batch) return;
  ClosedEditorTab *entry = g_queue_peek_head(&s->closed_tabs);
  if (!entry) return;
  int existing = app_notebook_page_for_path(s, entry->path);
  EditorDoc *d;
  if (existing >= 0) {
    gtk_notebook_set_current_page(s->notebook, existing);
    d = tab_doc(gtk_notebook_get_nth_page(s->notebook, existing));
    /* Do not move the cursor or replace edits in an already open document. */
  } else {
    GError *err = NULL;
    char *contents = NULL;
    gsize len = 0;
    if (!g_file_test(entry->path, G_FILE_TEST_IS_REGULAR)) {
      show_error(s, "The closed tab file is missing or is not a regular file.");
      return;
    }
    if (!g_file_get_contents(entry->path, &contents, &len, &err) ||
        len > G_MAXINT || !g_utf8_validate(contents, (gssize)len, NULL)) {
      show_error(s, err ? err->message : "File is too large or is not valid UTF-8 text.");
      g_clear_error(&err);
      g_free(contents);
      return; /* keep the history entry so it can be retried */
    }
    d = s->active_doc;
    if (!d || d->path || d->mem_view || gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(d->buf)) ||
        gtk_text_buffer_get_char_count(GTK_TEXT_BUFFER(d->buf)) != 0) {
      d = app_doc_new(s, entry->path);
      g_ptr_array_add(s->docs, d);
      app_add_doc_tab(s, d, NULL);
    }
    load_contents_into_doc(s, d, entry->path, contents, len);
    g_free(contents);
    GtkTextBuffer *tb = GTK_TEXT_BUFFER(d->buf);
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_offset(tb, &at, MIN(entry->cursor, gtk_text_buffer_get_char_count(tb)));
    gtk_text_buffer_place_cursor(tb, &at);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(d->view), gtk_text_buffer_get_insert(tb), 0, FALSE, 0, 0);
  }
  recent_files_add(s, entry->path);
  recent_menu_rebuild(s);
  if (existing < 0) gtk_bookmarks_load(s, entry->path);
  closed_tab_free(g_queue_pop_head(&s->closed_tabs));
  if (d) gtk_widget_grab_focus(GTK_WIDGET(d->view));
  tab_actions_update(s, gtk_notebook_get_current_page(s->notebook));
}

/* GTK4 removed GTK3's size-allocate signal. A tiny height-for-width
 * container makes the wrapped strip use the fewest possible rows while
 * limiting its height to one third of the window (as in TarboEdit).
 * Layout changes are coalesced outside GTK's allocation pass. */
typedef struct {
  GtkWidget parent_instance;
  GtkWidget *scroll;
  GtkFlowBox *flow;
  guint layout_idle;
  guint wanted_columns;
  int wanted_height;
} CaedTabSizer;
typedef struct { GtkWidgetClass parent_class; } CaedTabSizerClass;
G_DEFINE_TYPE(CaedTabSizer, caed_tab_sizer, GTK_TYPE_WIDGET)

static void tab_layout_geometry(guint count, int width, int tab_width,
                                int row_height, int cap, guint *columns, int *height) {
  const int gap = 2, padding = 4;
  int available = MAX(1, width - padding);
  *columns = MAX(1u, MIN(count, (guint)MAX(1, (available + gap) / (tab_width + gap))));
  guint rows = count ? (count - 1) / *columns + 1 : 1;
  guint fit = (guint)MAX(1, (cap - padding + gap) / (row_height + gap));
  *height = (int)MIN(rows, fit) * (row_height + gap) - gap + padding;
}
static void tab_sizer_dimensions(CaedTabSizer *self, int width,
                                 int *minimum, guint *columns, int *height) {
  int tab_width = 1, row_height = 1;
  guint count = 0;
  const int padding = 4;
  for (GtkWidget *row = gtk_widget_get_first_child(GTK_WIDGET(self->flow));
       row; row = gtk_widget_get_next_sibling(row)) {
    int w = 0, h = 0, natural = 0;
    gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, &w, &natural, NULL, NULL);
    gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, -1, &h, &natural, NULL, NULL);
    tab_width = MAX(tab_width, w);
    row_height = MAX(row_height, h);
    ++count;
  }
  *minimum = tab_width + padding;
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(self));
  int window_height = root ? gtk_widget_get_height(GTK_WIDGET(root)) : 0;
  int cap = window_height > 1 ? window_height / 3 : 150;
  tab_layout_geometry(count, width, tab_width, row_height, cap, columns, height);
}
static GtkSizeRequestMode tab_sizer_request_mode(GtkWidget *widget) {
  (void)widget;
  return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH;
}
static void tab_sizer_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                              int *minimum, int *natural, int *min_baseline, int *nat_baseline) {
  CaedTabSizer *self = (CaedTabSizer *)widget;
  int width = for_size >= 0 ? for_size : gtk_widget_get_width(widget);
  guint columns;
  int w, h;
  tab_sizer_dimensions(self, width > 1 ? width : 640, &w, &columns, &h);
  *minimum = *natural = orientation == GTK_ORIENTATION_HORIZONTAL ? w : h;
  if (min_baseline) *min_baseline = -1;
  if (nat_baseline) *nat_baseline = -1;
}
static gboolean tab_sizer_apply(gpointer ptr) {
  CaedTabSizer *self = ptr;
  self->layout_idle = 0;
  guint previous = gtk_flow_box_get_min_children_per_line(self->flow);
  guint columns = self->wanted_columns;
  if (columns > previous) gtk_flow_box_set_max_children_per_line(self->flow, columns);
  if (columns != previous) gtk_flow_box_set_min_children_per_line(self->flow, columns);
  if (columns < previous) gtk_flow_box_set_max_children_per_line(self->flow, columns);
  gtk_widget_queue_resize(GTK_WIDGET(self));
  return G_SOURCE_REMOVE;
}
static void tab_sizer_allocate(GtkWidget *widget, int width, int height, int baseline) {
  CaedTabSizer *self = (CaedTabSizer *)widget;
  guint columns;
  int w, h;
  tab_sizer_dimensions(self, width, &w, &columns, &h);
  if (columns != self->wanted_columns || h != self->wanted_height) {
    self->wanted_columns = columns;
    self->wanted_height = h;
    if (!self->layout_idle) self->layout_idle = g_idle_add(tab_sizer_apply, self);
  }
  gtk_widget_allocate(self->scroll, width, height, baseline, NULL);
  GList *selected = gtk_flow_box_get_selected_children(self->flow);
  if (selected) tab_reveal_idle(selected->data);
  g_list_free(selected);
}
static void tab_sizer_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  CaedTabSizer *self = (CaedTabSizer *)widget;
  gtk_widget_snapshot_child(widget, self->scroll, snapshot);
}
static void tab_sizer_dispose(GObject *obj) {
  CaedTabSizer *self = (CaedTabSizer *)obj;
  if (self->layout_idle) {
    g_source_remove(self->layout_idle);
    self->layout_idle = 0;
  }
  if (self->scroll) {
    gtk_widget_unparent(self->scroll);
    self->scroll = NULL;
    self->flow = NULL;
  }
  G_OBJECT_CLASS(caed_tab_sizer_parent_class)->dispose(obj);
}
static void caed_tab_sizer_class_init(CaedTabSizerClass *klass) {
  GtkWidgetClass *widget = GTK_WIDGET_CLASS(klass);
  widget->get_request_mode = tab_sizer_request_mode;
  widget->measure = tab_sizer_measure;
  widget->size_allocate = tab_sizer_allocate;
  widget->snapshot = tab_sizer_snapshot;
  G_OBJECT_CLASS(klass)->dispose = tab_sizer_dispose;
}
static void caed_tab_sizer_init(CaedTabSizer *self) {
  self->wanted_columns = 1;
  self->wanted_height = -1;
  gtk_widget_set_overflow(GTK_WIDGET(self), GTK_OVERFLOW_HIDDEN);
}
static GtkWidget *tab_sizer_new(GtkWidget *scroll, GtkFlowBox *flow) {
  CaedTabSizer *self = g_object_new(caed_tab_sizer_get_type(), NULL);
  self->scroll = scroll;
  self->flow = flow;
  gtk_widget_set_parent(scroll, GTK_WIDGET(self));
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  return GTK_WIDGET(self);
}

static GtkWidget *tab_strip_new(AppState *s) {
  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_widget_add_css_class(bar, "caed-tab-bar");
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_widget_add_css_class(scroll, "caed-tab-scroll");
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroll), TRUE);
  gtk_widget_set_hexpand(scroll, TRUE);
  gtk_widget_set_vexpand(scroll, FALSE);
  s->tab_flow = GTK_FLOW_BOX(gtk_flow_box_new());
  gtk_widget_add_css_class(GTK_WIDGET(s->tab_flow), "caed-tab-strip");
  gtk_flow_box_set_selection_mode(s->tab_flow, GTK_SELECTION_BROWSE);
  gtk_flow_box_set_activate_on_single_click(s->tab_flow, TRUE);
  gtk_flow_box_set_min_children_per_line(s->tab_flow, 1);
  gtk_flow_box_set_max_children_per_line(s->tab_flow, 1);
  gtk_flow_box_set_column_spacing(s->tab_flow, 2);
  gtk_flow_box_set_row_spacing(s->tab_flow, 2);
  gtk_flow_box_set_homogeneous(s->tab_flow, FALSE);
  gtk_widget_set_valign(GTK_WIDGET(s->tab_flow), GTK_ALIGN_START);
  gtk_widget_set_halign(GTK_WIDGET(s->tab_flow), GTK_ALIGN_START);
  gtk_flow_box_set_sort_func(s->tab_flow, tab_compare, s, NULL);
  g_signal_connect(s->tab_flow, "selected-children-changed", G_CALLBACK(tab_selected), s);
  g_signal_connect(s->tab_flow, "child-activated", G_CALLBACK(tab_activated), s);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), GTK_WIDGET(s->tab_flow));
  gtk_box_append(GTK_BOX(bar), tab_sizer_new(scroll, s->tab_flow));
  GtkWidget *plus = gtk_button_new_with_label("+");
  gtk_widget_add_css_class(plus, "flat");
  gtk_widget_add_css_class(plus, "caed-tab-close");
  gtk_widget_set_valign(plus, GTK_ALIGN_START);
  gtk_widget_set_tooltip_text(plus, "New Tab");
  g_signal_connect(plus, "clicked", G_CALLBACK(tab_plus_clicked), s);
  gtk_box_append(GTK_BOX(bar), plus);
  return bar;
}
#endif
