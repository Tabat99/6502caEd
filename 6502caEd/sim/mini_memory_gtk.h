#pragma once
#include "mini_memory.h"
#include <stdio.h>

static inline void mini_memory_discard(sim_win_t *w) {
    w->mini_dirty=false;w->mini_message[0]=0;
    memset(w->mini_pending,0,sizeof w->mini_pending);
}

/* Four bytes per row; debugger reads must never acknowledge peripheral I/O. */
static void mini_memory_refresh(sim_win_t *w) {
    if (!w->mini_status) return;
    uint8_t bytes[128]={0}; bool valid[128]={0}, writable[128]={0};
    pthread_mutex_lock(&w->sim.state_lock);
    bool editable=!w->sim.instruction_active && (!w->sim.running || w->sim.paused);
    uint32_t limit=mini_memory_limit(&w->sim);
    bool base_changed=w->mini_base>limit;
    if(base_changed) {w->mini_base=0;w->mini_dirty=false;w->mini_message[0]=0;}
    for(unsigned i=0;i<128;i++) {
        if(w->mini_base>UINT32_MAX-i || w->mini_base+i>limit) continue;
        uint32_t addr=w->mini_base+i;
        writable[i]=mini_memory_pointer(&w->sim,&w->profile,addr)!=NULL;
        valid[i]=mem_debug_try_read(&w->sim.mem,addr,&bytes[i]);
    }
    pthread_mutex_unlock(&w->sim.state_lock);
    if(base_changed) gtk_editable_set_text(GTK_EDITABLE(w->mini_address),"0000");
    if(!editable || !w->mini_dirty) memset(w->mini_pending,0,sizeof(w->mini_pending));
    if(!editable) w->mini_dirty=false;
    w->mini_sync=true;
    w->mini_mask=0;
    for(unsigned r=0;r<32;r++) {
        char address[16],ascii[5];
        uint64_t a=(uint64_t)w->mini_base+r*4;
        if(a<=limit) snprintf(address,sizeof(address),"%04X:",(unsigned)a);
        else snprintf(address,sizeof(address),"----:");
        gtk_label_set_text(GTK_LABEL(w->mini_rows[r]),address);
        for(unsigned c=0;c<4;c++) {
            unsigned i=r*4+c;
            if(i<8 && writable[i]) w->mini_mask|=1u<<i;
            if(!writable[i]) w->mini_pending[i]=false;
            if(!w->mini_pending[i]) {
                char text[3];snprintf(text,sizeof(text),"%02X",bytes[i]);
                const char *shown=valid[i]?text:"--";
                if(strcmp(gtk_editable_get_text(GTK_EDITABLE(w->mini_bytes[i])),shown))
                    gtk_editable_set_text(GTK_EDITABLE(w->mini_bytes[i]),shown);
            }
            uint32_t shown=bytes[i];
            if(w->mini_pending[i] && !mini_memory_parse_hex(gtk_editable_get_text(GTK_EDITABLE(w->mini_bytes[i])),255,&shown)) shown=0;
            ascii[c]=valid[i]?(shown>=32 && shown<=126?(char)shown:'.'):' ';
            gtk_widget_set_sensitive(w->mini_bytes[i],editable && writable[i]);
        }
        ascii[4]=0;gtk_label_set_text(GTK_LABEL(w->mini_ascii[r]),ascii);
    }
    w->mini_sync=false;
    gtk_widget_set_sensitive(w->mini_address,editable);
    gtk_widget_set_sensitive(w->mini_go,editable);
    gtk_widget_set_sensitive(w->mini_prev,editable && w->mini_base>0);
    gtk_widget_set_sensitive(w->mini_next,editable && (uint64_t)w->mini_base+128<=limit);
    gtk_widget_set_sensitive(w->mini_write,editable && w->mini_dirty);
    gtk_label_set_text(GTK_LABEL(w->mini_status),!editable?"Running — editing locked":
        w->mini_message[0]?w->mini_message:w->mini_dirty?"Changes pending — click Write":"Paused/stopped — edits enabled");
}
static void mini_memory_changed(GtkEditable *entry,gpointer ud) {
    sim_win_t *w=ud;if(w->mini_sync) return;
    for(unsigned i=0;i<128;i++) if(GTK_EDITABLE(w->mini_bytes[i])==entry) w->mini_pending[i]=true;
    w->mini_dirty=true;w->mini_message[0]=0;mini_memory_refresh(w);
}
static void mini_memory_go(GtkWidget *button,gpointer ud) {
    (void)button;sim_win_t *w=ud;uint32_t addr;
    pthread_mutex_lock(&w->sim.state_lock);
    bool editable=!w->sim.instruction_active && (!w->sim.running || w->sim.paused);
    uint32_t limit=mini_memory_limit(&w->sim);
    pthread_mutex_unlock(&w->sim.state_lock);
    if(!editable) snprintf(w->mini_message,sizeof(w->mini_message),"Pause/stop to change the address.");
    else if(!mini_memory_parse_hex(gtk_editable_get_text(GTK_EDITABLE(w->mini_address)),limit,&addr))
        snprintf(w->mini_message,sizeof(w->mini_message),"Enter an address within $000000-$%06X.",limit);
    else {w->mini_base=addr;w->mini_dirty=false;w->mini_message[0]=0;}
    mini_memory_refresh(w);
}
static void mini_memory_page(GtkButton *button,gpointer ud) {
    sim_win_t *w=ud;
    pthread_mutex_lock(&w->sim.state_lock);
    bool editable=!w->sim.instruction_active && (!w->sim.running || w->sim.paused);
    uint32_t limit=mini_memory_limit(&w->sim);
    pthread_mutex_unlock(&w->sim.state_lock);
    if(!editable) return;
    uint64_t addr=GTK_WIDGET(button)==w->mini_prev?(w->mini_base>=128?w->mini_base-128:0):(uint64_t)w->mini_base+128;
    if(addr>limit) return;
    char text[16];snprintf(text,sizeof(text),"%04X",(unsigned)addr);
    gtk_editable_set_text(GTK_EDITABLE(w->mini_address),text);mini_memory_go(NULL,w);
}
static void mini_memory_commit(GtkButton *button,gpointer ud) {
    (void)button;sim_win_t *w=ud;uint8_t bytes[128]={0},*targets[128]={0};
    for(unsigned i=0;i<128;i++) if(w->mini_pending[i]) {
        uint32_t v;
        if(!mini_memory_parse_hex(gtk_editable_get_text(GTK_EDITABLE(w->mini_bytes[i])),255,&v)) {
            snprintf(w->mini_message,sizeof(w->mini_message),"Each edited byte must be 00-FF.");mini_memory_refresh(w);return;
        }
        bytes[i]=(uint8_t)v;
    }
    pthread_mutex_lock(&w->sim.state_lock);
    bool ok=!w->sim.instruction_active && (!w->sim.running || w->sim.paused);
    for(unsigned i=0;ok && i<128;i++) if(w->mini_pending[i])
        ok=w->mini_base<=UINT32_MAX-i && (targets[i]=mini_memory_pointer(&w->sim,&w->profile,w->mini_base+i))!=NULL;
    if(ok) for(unsigned block=0;block<16;block++) {
        unsigned offset=block*8,mask=0;
        for(unsigned i=0;i<8;i++) if(targets[offset+i]) mask|=1u<<i;
        if(mask) (void)mini_memory_write(&w->sim,&w->profile,w->mini_base+offset,mask,bytes+offset);
    }
    pthread_mutex_unlock(&w->sim.state_lock);
    if(ok) {w->mini_dirty=false;snprintf(w->mini_message,sizeof(w->mini_message),"Changes written.");}
    else snprintf(w->mini_message,sizeof(w->mini_message),"Write blocked: running or mapping changed.");
    mini_memory_refresh(w);
}
static GtkWidget *build_mini_memory(sim_win_t *w) {
    GtkWidget *frame=gtk_frame_new("Memory");
    GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
    gtk_widget_set_margin_start(box,6);gtk_widget_set_margin_end(box,6);
    gtk_widget_set_margin_top(box,6);gtk_widget_set_margin_bottom(box,6);
    gtk_frame_set_child(GTK_FRAME(frame),box);
    GtkWidget *row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
    w->mini_address=gtk_entry_new();
    gtk_editable_set_width_chars(GTK_EDITABLE(w->mini_address),6);
    gtk_editable_set_max_width_chars(GTK_EDITABLE(w->mini_address),6);
    gtk_entry_set_max_length(GTK_ENTRY(w->mini_address),8);
    gtk_editable_set_text(GTK_EDITABLE(w->mini_address),"0000");
    gtk_widget_set_tooltip_text(w->mini_address,"Goto hexadecimal address; pending edits are discarded when navigating.");
    gtk_box_append(GTK_BOX(row),w->mini_address);
    w->mini_go=gtk_button_new_with_label("Go");
    g_signal_connect(w->mini_go,"clicked",G_CALLBACK(mini_memory_go),w);
    g_signal_connect(w->mini_address,"activate",G_CALLBACK(mini_memory_go),w);
    gtk_box_append(GTK_BOX(row),w->mini_go);gtk_box_append(GTK_BOX(box),row);
    GtkWidget *scroll=gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll,TRUE);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll),160);
    GtkWidget *grid=gtk_grid_new();
    gtk_widget_add_css_class(grid,"monospace");
    gtk_grid_set_column_spacing(GTK_GRID(grid),4);gtk_grid_set_row_spacing(GTK_GRID(grid),0);
    gtk_grid_attach(GTK_GRID(grid),gtk_label_new("Addr"),0,0,1,1);
    for(unsigned c=0;c<4;c++) {char t[4];snprintf(t,sizeof(t),"+%u",c);gtk_grid_attach(GTK_GRID(grid),gtk_label_new(t),c+1,0,1,1);}
    gtk_grid_attach(GTK_GRID(grid),gtk_label_new("ASCII"),5,0,1,1);
    for(unsigned r=0;r<32;r++) {
        w->mini_rows[r]=gtk_label_new("");gtk_grid_attach(GTK_GRID(grid),w->mini_rows[r],0,r+1,1,1);
        for(unsigned c=0;c<4;c++) {
            unsigned i=r*4+c;w->mini_bytes[i]=gtk_entry_new();
            gtk_editable_set_width_chars(GTK_EDITABLE(w->mini_bytes[i]),2);
            gtk_editable_set_max_width_chars(GTK_EDITABLE(w->mini_bytes[i]),2);
            gtk_entry_set_max_length(GTK_ENTRY(w->mini_bytes[i]),2);
            gtk_entry_set_has_frame(GTK_ENTRY(w->mini_bytes[i]),FALSE);
            gtk_widget_add_css_class(w->mini_bytes[i],"flat");
            gtk_grid_attach(GTK_GRID(grid),w->mini_bytes[i],c+1,r+1,1,1);
            g_signal_connect(w->mini_bytes[i],"changed",G_CALLBACK(mini_memory_changed),w);
        }
        w->mini_ascii[r]=gtk_label_new("");gtk_label_set_width_chars(GTK_LABEL(w->mini_ascii[r]),4);
        gtk_grid_attach(GTK_GRID(grid),w->mini_ascii[r],5,r+1,1,1);
    }
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),grid);gtk_box_append(GTK_BOX(box),scroll);
    row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
    w->mini_prev=gtk_button_new_with_label("Prev");w->mini_next=gtk_button_new_with_label("Next");
    g_signal_connect(w->mini_prev,"clicked",G_CALLBACK(mini_memory_page),w);
    g_signal_connect(w->mini_next,"clicked",G_CALLBACK(mini_memory_page),w);
    gtk_box_append(GTK_BOX(row),w->mini_prev);gtk_box_append(GTK_BOX(row),w->mini_next);
    w->mini_write=gtk_button_new_with_label("Write");g_signal_connect(w->mini_write,"clicked",G_CALLBACK(mini_memory_commit),w);
    gtk_box_append(GTK_BOX(row),w->mini_write);gtk_box_append(GTK_BOX(box),row);
    w->mini_status=gtk_label_new("");gtk_label_set_wrap(GTK_LABEL(w->mini_status),TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(w->mini_status),28);gtk_label_set_xalign(GTK_LABEL(w->mini_status),0.0f);
    gtk_box_append(GTK_BOX(box),w->mini_status);
    gtk_widget_set_tooltip_text(frame,"4 bytes per row, 128 bytes per page. Scroll within a page; Prev/Next changes page. Readable I/O is displayed read-only using safe peeks; unreadable/unmapped bytes show --. Hex editing unlocks when paused/stopped. Write commits pending edits; navigation discards them.");
    mini_memory_refresh(w);return frame;
}
