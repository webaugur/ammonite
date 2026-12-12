#include <gtk/gtk.h>
static GtkWidget *sw, *fixed, *entry; static int fix_it;
static gboolean step2(gpointer d){
  GtkAdjustment *va = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
  printf("after click-focus on canvas: vadj=%.0f (fix=%d)\n", gtk_adjustment_get_value(va), fix_it);
  exit(0);
}
static gboolean step1(gpointer d){
  GtkAdjustment *va = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
  GtkWidget *vp = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(sw));
  printf("viewport type=%s scroll-to-focus default=%d\n", G_OBJECT_TYPE_NAME(vp), gtk_viewport_get_scroll_to_focus(GTK_VIEWPORT(vp)));
  if (fix_it) gtk_viewport_set_scroll_to_focus(GTK_VIEWPORT(vp), FALSE);
  gtk_widget_grab_focus(entry);
  gtk_adjustment_set_value(va, 1500);
  printf("scrolled to vadj=%.0f, focus on entry\n", gtk_adjustment_get_value(va));
  gtk_widget_grab_focus(fixed); /* what canvas on_click_pressed does */
  g_timeout_add(300, step2, NULL); return G_SOURCE_REMOVE;
}
static void act(GtkApplication *app){
  GtkWidget *w = gtk_application_window_new(app); gtk_window_set_default_size(GTK_WINDOW(w), 600, 400);
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL,0); entry = gtk_entry_new(); gtk_box_append(GTK_BOX(box), entry);
  sw = gtk_scrolled_window_new(); gtk_widget_set_vexpand(sw, TRUE);
  fixed = gtk_fixed_new(); gtk_widget_set_focusable(fixed, TRUE); gtk_widget_set_size_request(fixed, 600, 4000);
  for (int i=0;i<40;i++){ GtkWidget *l=gtk_label_new("icon"); gtk_fixed_put(GTK_FIXED(fixed), l, 20, i*100);} 
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), fixed); gtk_box_append(GTK_BOX(box), sw);
  gtk_window_set_child(GTK_WINDOW(w), box); gtk_window_present(GTK_WINDOW(w));
  g_timeout_add(500, step1, NULL);
}
int main(int c, char**v){ fix_it = c>1; GtkApplication *a = gtk_application_new(NULL, G_APPLICATION_NON_UNIQUE); g_signal_connect(a,"activate",G_CALLBACK(act),NULL); return g_application_run(G_APPLICATION(a),1,v);}

