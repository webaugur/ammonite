#include <gtk/gtk.h>
static GtkWidget *pop; static const char *out;
static GtkWidget *find_btn(GtkWidget *w, const char *label){
  if (g_str_equal(G_OBJECT_TYPE_NAME(w),"GtkModelButton")) { char *t=NULL; g_object_get(w,"text",&t,NULL); gboolean m = t && strstr(t,label); g_free(t); if (m) return w; }
  for (GtkWidget *c=gtk_widget_get_first_child(w); c; c=gtk_widget_get_next_sibling(c)){ GtkWidget *r=find_btn(c,label); if(r) return r; }
  return NULL; }
static gboolean shot(gpointer d){ char cmd[256]; snprintf(cmd,sizeof cmd,"import -window root %s", out); system(cmd); exit(0); }
static gboolean open_sub(gpointer d){ GtkWidget *b=find_btn(pop,"Clean Up By"); printf("button=%p\n",(void*)b); if(b) gtk_widget_activate(b); g_timeout_add(600,shot,NULL); return G_SOURCE_REMOVE; }
static void noop(GSimpleAction*a,GVariant*p,gpointer u){}
static void act(GtkApplication *app){
  GtkWidget *w=gtk_application_window_new(app); gtk_window_set_default_size(GTK_WINDOW(w),900,650); gtk_window_set_decorated(GTK_WINDOW(w),FALSE);
  static const GActionEntry e[]={{"a",noop},{"b",noop}}; g_action_map_add_action_entries(G_ACTION_MAP(app),e,2,NULL);
  GMenu *m=g_menu_new(), *s1=g_menu_new(), *s2=g_menu_new(), *sub=g_menu_new();
  g_menu_append(s1,"New Folder...","app.a"); g_menu_append(s1,"New Document","app.a"); g_menu_append(s1,"Open With...","app.a");
  g_menu_append(s1,"Paste","app.a"); g_menu_append(s1,"Select All","app.a"); g_menu_append(s1,"Captions...","app.a");
  g_menu_append(s2,"Clean Up","app.a"); const char *n[]={"Name","Size","Type","Date Modified"}; for(int i=0;i<4;i++) g_menu_append(sub,n[i],"app.b");
  g_menu_append_submenu(s2,"Clean Up By",G_MENU_MODEL(sub)); g_menu_append(s2,"Reset Icon Positions","app.a");
  g_menu_append_section(m,NULL,G_MENU_MODEL(s1)); g_menu_append_section(m,NULL,G_MENU_MODEL(s2));
  GtkWidget *area=gtk_label_new("desktop (Ammonite menu test)"); gtk_window_set_child(GTK_WINDOW(w),area); gtk_window_present(GTK_WINDOW(w));
  gboolean nested = g_str_has_suffix(out,"nested.png");
  pop = nested ? gtk_popover_menu_new_from_model_full(NULL,GTK_POPOVER_MENU_NESTED) : gtk_popover_menu_new_from_model(NULL);
  gtk_widget_set_parent(pop,area); gtk_popover_set_has_arrow(GTK_POPOVER(pop),FALSE); gtk_widget_set_halign(pop,GTK_ALIGN_START);
  gtk_popover_menu_set_menu_model(GTK_POPOVER_MENU(pop),G_MENU_MODEL(m));
  gtk_popover_set_pointing_to(GTK_POPOVER(pop),&(GdkRectangle){300,120,0,0}); gtk_popover_popup(GTK_POPOVER(pop));
  g_timeout_add(800,open_sub,NULL);
}
int main(int c,char**v){ out=v[1]; GtkApplication *a=gtk_application_new(NULL,G_APPLICATION_NON_UNIQUE); g_signal_connect(a,"activate",G_CALLBACK(act),NULL); return g_application_run(G_APPLICATION(a),1,v);}

