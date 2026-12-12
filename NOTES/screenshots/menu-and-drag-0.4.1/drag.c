#include <gtk/gtk.h>
#include <gdk/x11/gdkx.h>
#include <X11/extensions/XTest.h>
static GtkWidget *fixed; static double psx, psy; static int old_started, new_started; static Display *dpy;
static void begin(GtkGestureDrag *g, double x, double y, gpointer u){ GdkEvent *e=gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(g)); gdk_event_get_position(e,&psx,&psy); printf("press at widget (%.0f,%.0f)\n",x,y);}
static void update(GtkGestureDrag *g, double ox, double oy, gpointer u){ double sx,sy; GdkEvent *e=gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(g)); gdk_event_get_position(e,&sx,&sy);
  printf("motion: widget offset (%.0f,%.0f)  physical offset (%.0f,%.0f)\n",ox,oy,sx-psx,sy-psy);
  if (gtk_drag_check_threshold(fixed,0,0,(int)ox,(int)oy)) old_started=1;
  if (gtk_drag_check_threshold(fixed,0,0,(int)(sx-psx),(int)(sy-psy))) new_started=1; }
static gboolean fin(gpointer d){ printf("RESULT old-threshold(started drag)=%d  new-threshold(started drag)=%d\n",old_started,new_started); exit(0);}
static void fake(int type,int arg){ if(type==0) XTestFakeMotionEvent(dpy,-1,200,150,0); else XTestFakeButtonEvent(dpy,arg,type==1,0); XFlush(dpy);} 
static int stepn=0;
static gboolean step(gpointer d){
  switch(stepn++){
   case 0: fake(0,0); break; case 1: fake(1,1); break;           /* move to 200,150; press button 1 */
   case 2: case 4: case 6: fake(1,5); break; case 3: case 5: case 7: fake(2,5); break; /* 3 wheel-down ticks, no motion */
   case 8: XTestFakeMotionEvent(dpy,-1,201,150,0); XFlush(dpy); break; /* 1px jiggle */
   case 9: fake(2,1); break; default: g_timeout_add(200,fin,NULL); return G_SOURCE_REMOVE; }
  return G_SOURCE_CONTINUE; }
static void act(GtkApplication *app){
  GtkWidget *w=gtk_application_window_new(app); gtk_window_set_default_size(GTK_WINDOW(w),600,400); gtk_window_set_decorated(GTK_WINDOW(w),FALSE);
  GtkWidget *sw=gtk_scrolled_window_new(); fixed=gtk_fixed_new(); gtk_widget_set_size_request(fixed,600,4000);
  GtkGesture *g=gtk_gesture_drag_new(); gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(g),GTK_PHASE_CAPTURE);
  g_signal_connect(g,"drag-begin",G_CALLBACK(begin),NULL); g_signal_connect(g,"drag-update",G_CALLBACK(update),NULL); gtk_widget_add_controller(fixed,GTK_EVENT_CONTROLLER(g));
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw),fixed); gtk_window_set_child(GTK_WINDOW(w),sw); gtk_window_present(GTK_WINDOW(w));
  dpy=gdk_x11_display_get_xdisplay(gdk_display_get_default()); g_timeout_add(150,step,NULL); }
int main(int c,char**v){ GtkApplication *a=gtk_application_new(NULL,G_APPLICATION_NON_UNIQUE); g_signal_connect(a,"activate",G_CALLBACK(act),NULL); return g_application_run(G_APPLICATION(a),1,v);}

