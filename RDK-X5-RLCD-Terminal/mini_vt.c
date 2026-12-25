// Single PTY per process. All libvterm types stay on the C side of the bridge.
#include <vterm.h>
#include <stdint.h>
#include <string.h>

static VTerm *vt;
static VTermScreen *screen;
static int cursor_visible;

static int prop(VTermProp p,VTermValue *val,void *unused) {
    (void)unused;
    if(p==VTERM_PROP_CURSORVISIBLE) cursor_visible=val->boolean;
    return 1;
}
static const VTermScreenCallbacks callbacks={.settermprop=prop};

void mini_init(void) {
    if(vt) vterm_free(vt);
    vt=vterm_new(18,50);
    cursor_visible=1;
    vterm_set_utf8(vt,1);
    screen=vterm_obtain_screen(vt);
    vterm_screen_set_callbacks(screen,&callbacks,NULL);
    vterm_screen_enable_altscreen(screen,1);
    vterm_screen_reset(screen,1);
}

int mini_feed(const char *buf,int n,char *reply) {
    vterm_input_write(vt,buf,n);
    vterm_screen_flush_damage(screen);
    return (int)vterm_output_read(vt,reply,4096);
}

int mini_grid(uint32_t *out) {
    for(int i=0;i<900;i++) {
        VTermScreenCell cell={0};
        vterm_screen_get_cell(screen,(VTermPos){i/50,i%50},&cell);
        uint32_t cp=cell.chars[0];
        out[i]=cp==UINT32_MAX?0:((cp?cp:32) | ((cell.width==2)<<21)
                   | (cell.attrs.reverse<<22) | ((!!cell.attrs.underline)<<23));
    }
    VTermPos p;
    vterm_state_get_cursorpos(vterm_obtain_state(vt),&p);
    return cursor_visible?p.row*50+p.col:-1;
}
