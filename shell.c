/* Claude Desktop: gestor de ventanas y shell estilo GNOME, solo Xlib. */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/cursorfont.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define BAR 28
#define TITLE 30
#define MAXW 64
#define TW 190
#define TH 56

typedef struct { Window win, frame; char name[128]; int x, y, w, h, max, hidden, ox, oy, ow, oh, skip; } Client;

static const struct { const char *name, *cmd; } apps[] = {
    {"Terminal", "xterm -fa Monospace -fs 11 || xterm || st"},
    {"Archivos", "pcmanfm"},
    {"Navegador", "netsurf-gtk3 || netsurf || dillo"},
    {"Editor", "mousepad || leafpad || xterm -e vi"},
    {"Monitor", "xterm -e top"},
    {"Apagar", "poweroff"},
};
#define NAPPS ((int)(sizeof apps / sizeof *apps))

static Display *d;
static Window root, bar, over;
static GC gc;
static XFontSet font;
static Client c[MAXW];
static int n, sw, sh, overview;
static Atom wm_del, wm_proto, net_name, utf8;

static unsigned long color(const char *s) {
    XColor a, b;
    XAllocNamedColor(d, DefaultColormap(d, DefaultScreen(d)), s, &a, &b);
    return a.pixel;
}
static void rect(Window w, const char *col, int x, int y, int wd, int ht) {
    XSetForeground(d, gc, color(col));
    XFillRectangle(d, w, gc, x, y, wd, ht);
}
static void text(Window w, const char *col, int x, int y, const char *s) {
    XSetForeground(d, gc, color(col));
    Xutf8DrawString(d, w, font, gc, x, y, s, strlen(s));
}
static int width(const char *s) { return Xutf8TextEscapement(font, s, strlen(s)); }

static Client *find(Window w) {
    for (int i = 0; i < n; i++)
        if (c[i].win == w || c[i].frame == w) return &c[i];
    return NULL;
}

static void draw_bar(void) {
    char t[64];
    time_t now = time(NULL);
    strftime(t, sizeof t, "%d/%m  %H:%M", localtime(&now));
    rect(bar, "#111111", 0, 0, sw, BAR);
    if (overview) rect(bar, "#3a3a3a", 4, 3, width("Actividades") + 16, BAR - 6);
    text(bar, "#ffffff", 12, 19, "Actividades");
    text(bar, "#ffffff", (sw - width(t)) / 2, 19, t);
}

static void draw_frame(Client *k) {
    rect(k->frame, "#303030", 0, 0, k->w, TITLE);
    text(k->frame, "#ffffff", (k->w - width(k->name)) / 2 > 8 ? (k->w - width(k->name)) / 2 : 8, 20, k->name);
    /* botones: minimizar, maximizar, cerrar */
    const char *lbl[] = {"_", "o", "x"};
    for (int i = 0; i < 3; i++) {
        int x = k->w - 84 + i * 27;
        XSetForeground(d, gc, color(i == 2 ? "#c01c28" : "#505050"));
        XFillArc(d, k->frame, gc, x, 4, 22, 22, 0, 360 * 64);
        text(k->frame, "#ffffff", x + 8, 19, lbl[i]);
    }
}

/* Posición de la tarjeta i en una cuadrícula centrada. */
static void cell(int i, int top, int *x, int *y) {
    int cols = (sw - 20) / (TW + 16);
    if (cols < 1) cols = 1;
    *x = (sw - cols * (TW + 16)) / 2 + 8 + (i % cols) * (TW + 16);
    *y = top + (i / cols) * (TH + 12);
}
static int apps_top(void) {
    int cols = (sw - 20) / (TW + 16);
    if (cols < 1) cols = 1;
    return 74 + ((n + cols - 1) / cols) * (TH + 12) + 40;
}

static void draw_overview(void) {
    int x, y;
    rect(over, "#242424", 0, 0, sw, sh);
    if (n) text(over, "#aaaaaa", 20, 48, "Ventanas abiertas");
    for (int i = 0; i < n; i++) {
        cell(i, 58, &x, &y);
        rect(over, "#3d3d3d", x, y, TW, TH);
        char s[24];
        snprintf(s, sizeof s, "%.20s", c[i].name);
        text(over, "#ffffff", x + 12, y + 33, s);
    }
    text(over, "#aaaaaa", 20, apps_top() - 14, "Aplicaciones");
    for (int i = 0; i < NAPPS; i++) {
        cell(i, apps_top(), &x, &y);
        rect(over, "#1c71d8", x, y, TW, TH);
        text(over, "#ffffff", x + (TW - width(apps[i].name)) / 2, y + 33, apps[i].name);
    }
}

static void toggle_overview(void) {
    overview = !overview;
    if (overview) { XMapRaised(d, over); XRaiseWindow(d, bar); draw_overview(); }
    else XUnmapWindow(d, over);
    draw_bar();
}

static void focus(Client *k) {
    k->hidden = 0;
    XMapWindow(d, k->frame);
    XRaiseWindow(d, k->frame);
    XSetInputFocus(d, k->win, RevertToPointerRoot, CurrentTime);
}

static void place(Client *k) {
    XMoveResizeWindow(d, k->frame, k->x, k->y, k->w, k->h + TITLE);
    XMoveResizeWindow(d, k->win, 0, TITLE, k->w, k->h);
    draw_frame(k);
}

static void get_name(Client *k) {
    Atom type; int fmt; unsigned long items, left; unsigned char *p = NULL;
    char *old = NULL;
    if (XGetWindowProperty(d, k->win, net_name, 0, 64, False, utf8, &type, &fmt, &items, &left, &p) == Success && p && items)
        snprintf(k->name, sizeof k->name, "%s", p);
    else if (XFetchName(d, k->win, &old) && old)
        snprintf(k->name, sizeof k->name, "%s", old);
    else
        snprintf(k->name, sizeof k->name, "Ventana");
    if (p) XFree(p);
    if (old) XFree(old);
}

static void manage(Window w) {
    XWindowAttributes a;
    if (find(w) || !XGetWindowAttributes(d, w, &a) || a.override_redirect) return;
    if (n == MAXW) { XMapWindow(d, w); return; }
    Client *k = &c[n];
    memset(k, 0, sizeof *k);
    k->win = w;
    k->w = a.width > sw ? sw : a.width < 120 ? 120 : a.width;
    k->h = a.height > sh - BAR - TITLE ? sh - BAR - TITLE : a.height;
    k->x = (sw - k->w) / 2 + (n % 5) * 24;
    k->y = BAR + (sh - BAR - TITLE - k->h) / 2 + (n % 5) * 24;
    if (k->x < 0 || k->x + k->w > sw) k->x = 0;
    if (k->y < BAR || k->y + TITLE + k->h > sh) k->y = BAR;
    k->frame = XCreateSimpleWindow(d, root, k->x, k->y, k->w, k->h + TITLE, 0, 0, color("#303030"));
    XSelectInput(d, k->frame, ExposureMask | ButtonPressMask | ButtonReleaseMask | ButtonMotionMask |
                 SubstructureRedirectMask | SubstructureNotifyMask);
    XSelectInput(d, w, PropertyChangeMask);
    XAddToSaveSet(d, w);
    XSetWindowBorderWidth(d, w, 0);
    if (a.map_state == IsViewable) k->skip++; /* reparent genera un Unmap */
    XReparentWindow(d, w, k->frame, 0, TITLE);
    n++;
    get_name(k);
    place(k);
    XMapWindow(d, w);
    focus(k);
    if (overview) toggle_overview();
    else XRaiseWindow(d, bar);
}

static void unmanage(Client *k, int alive) {
    if (alive) {
        XReparentWindow(d, k->win, root, k->x, k->y);
        XRemoveFromSaveSet(d, k->win);
    }
    XDestroyWindow(d, k->frame);
    *k = c[--n];
    if (overview) draw_overview();
}

static void close_client(Client *k) {
    Atom *p; int num, ok = 0;
    if (XGetWMProtocols(d, k->win, &p, &num)) {
        for (int i = 0; i < num; i++) if (p[i] == wm_del) ok = 1;
        XFree(p);
    }
    if (!ok) { XKillClient(d, k->win); return; }
    XEvent e = {0};
    e.xclient.type = ClientMessage;
    e.xclient.window = k->win;
    e.xclient.message_type = wm_proto;
    e.xclient.format = 32;
    e.xclient.data.l[0] = wm_del;
    e.xclient.data.l[1] = CurrentTime;
    XSendEvent(d, k->win, False, NoEventMask, &e);
}

static void maximize(Client *k) {
    if (!k->max) {
        k->ox = k->x; k->oy = k->y; k->ow = k->w; k->oh = k->h;
        k->x = 0; k->y = BAR; k->w = sw; k->h = sh - BAR - TITLE;
    } else { k->x = k->ox; k->y = k->oy; k->w = k->ow; k->h = k->oh; }
    k->max = !k->max;
    place(k);
}

static void launch(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(d));
        setsid();
        signal(SIGCHLD, SIG_DFL);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

static void overview_click(int px, int py) {
    int x, y;
    for (int i = 0; i < n; i++) {
        cell(i, 58, &x, &y);
        if (px >= x && px < x + TW && py >= y && py < y + TH) { toggle_overview(); focus(&c[i]); return; }
    }
    for (int i = 0; i < NAPPS; i++) {
        cell(i, apps_top(), &x, &y);
        if (px >= x && px < x + TW && py >= y && py < y + TH) { toggle_overview(); launch(apps[i].cmd); return; }
    }
    toggle_overview();
}

static int on_error(Display *dp, XErrorEvent *e) { (void)dp; (void)e; return 0; }

int main(void) {
    setlocale(LC_ALL, "");
    signal(SIGCHLD, SIG_IGN);
    if (!(d = XOpenDisplay(NULL))) { fputs("No hay servidor X\n", stderr); return 1; }
    XSetErrorHandler(on_error);
    int scr = DefaultScreen(d);
    root = RootWindow(d, scr); sw = DisplayWidth(d, scr); sh = DisplayHeight(d, scr);
    char **miss; int nmiss; char *def;
    font = XCreateFontSet(d, "-misc-fixed-medium-r-normal--13-*,-*-*-medium-r-*--13-*,fixed", &miss, &nmiss, &def);
    if (!font) { fputs("No hay fuentes X\n", stderr); return 1; }
    if (nmiss) XFreeStringList(miss);
    gc = XCreateGC(d, root, 0, NULL);
    wm_del = XInternAtom(d, "WM_DELETE_WINDOW", False);
    wm_proto = XInternAtom(d, "WM_PROTOCOLS", False);
    net_name = XInternAtom(d, "_NET_WM_NAME", False);
    utf8 = XInternAtom(d, "UTF8_STRING", False);
    XSelectInput(d, root, SubstructureRedirectMask | SubstructureNotifyMask);
    XSetWindowBackground(d, root, color("#2e3b55"));
    XClearWindow(d, root);
    XDefineCursor(d, root, XCreateFontCursor(d, XC_left_ptr));

    XSetWindowAttributes at = { .override_redirect = True, .event_mask = ExposureMask | ButtonPressMask };
    over = XCreateWindow(d, root, 0, 0, sw, sh, 0, CopyFromParent, InputOutput, CopyFromParent,
                         CWOverrideRedirect | CWEventMask, &at);
    bar = XCreateWindow(d, root, 0, 0, sw, BAR, 0, CopyFromParent, InputOutput, CopyFromParent,
                        CWOverrideRedirect | CWEventMask, &at);
    XMapRaised(d, bar);
    KeyCode super = XKeysymToKeycode(d, XK_Super_L), f1 = XKeysymToKeycode(d, XK_F1);
    if (super) XGrabKey(d, super, AnyModifier, root, True, GrabModeAsync, GrabModeAsync);
    if (f1) XGrabKey(d, f1, Mod1Mask, root, True, GrabModeAsync, GrabModeAsync);

    Window r, par, *kids; unsigned nk;
    if (XQueryTree(d, root, &r, &par, &kids, &nk)) {
        for (unsigned i = 0; i < nk; i++) {
            XWindowAttributes a;
            if (kids[i] != bar && kids[i] != over && XGetWindowAttributes(d, kids[i], &a) && a.map_state == IsViewable)
                manage(kids[i]);
        }
        if (kids) XFree(kids);
    }

    Client *drag = NULL; int dx = 0, dy = 0;
    for (;;) {
        while (XPending(d)) {
            XEvent e; Client *k;
            XNextEvent(d, &e);
            switch (e.type) {
            case MapRequest:
                if ((k = find(e.xmaprequest.window))) focus(k);
                else manage(e.xmaprequest.window);
                break;
            case ConfigureRequest: {
                XConfigureRequestEvent *q = &e.xconfigurerequest;
                if ((k = find(q->window))) {
                    if (q->value_mask & CWWidth) k->w = q->width < 120 ? 120 : q->width;
                    if (q->value_mask & CWHeight) k->h = q->height;
                    place(k);
                } else {
                    XWindowChanges ch = { q->x, q->y, q->width, q->height, q->border_width, q->above, q->detail };
                    XConfigureWindow(d, q->window, q->value_mask, &ch);
                }
                break;
            }
            case UnmapNotify:
                /* cada evento llega una sola vez: desde el marco */
                if (e.xunmap.event != e.xunmap.window && (k = find(e.xunmap.window)) && k->win == e.xunmap.window) {
                    if (k->skip && !e.xunmap.send_event) k->skip--;
                    else { drag = NULL; unmanage(k, 1); }
                }
                break;
            case DestroyNotify:
                if ((k = find(e.xdestroywindow.window)) && k->win == e.xdestroywindow.window) { drag = NULL; unmanage(k, 0); }
                break;
            case PropertyNotify:
                if ((k = find(e.xproperty.window)) && (e.xproperty.atom == XA_WM_NAME || e.xproperty.atom == net_name)) {
                    get_name(k); draw_frame(k);
                }
                break;
            case Expose:
                if (e.xexpose.window == bar) draw_bar();
                else if (e.xexpose.window == over) draw_overview();
                else if ((k = find(e.xexpose.window))) draw_frame(k);
                break;
            case KeyPress:
                toggle_overview();
                break;
            case ButtonPress:
                if (e.xbutton.window == bar) { if (e.xbutton.x < width("Actividades") + 30) toggle_overview(); }
                else if (e.xbutton.window == over) overview_click(e.xbutton.x, e.xbutton.y);
                else if ((k = find(e.xbutton.window)) && e.xbutton.button == 1) {
                    int bx = e.xbutton.x - (k->w - 84);
                    focus(k);
                    if (bx >= 0 && bx < 27) { k->hidden = 1; XUnmapWindow(d, k->frame); }
                    else if (bx >= 27 && bx < 54) maximize(k);
                    else if (bx >= 54) close_client(k);
                    else if (!k->max) { drag = k; dx = e.xbutton.x; dy = e.xbutton.y; }
                }
                break;
            case MotionNotify:
                if (drag) {
                    drag->x = e.xmotion.x_root - dx;
                    drag->y = e.xmotion.y_root - dy;
                    if (drag->y < BAR) drag->y = BAR;
                    XMoveWindow(d, drag->frame, drag->x, drag->y);
                }
                break;
            case ButtonRelease:
                drag = NULL;
                break;
            }
        }
        fd_set fs; FD_ZERO(&fs); FD_SET(ConnectionNumber(d), &fs);
        struct timeval tv = {5, 0};
        XFlush(d);
        if (select(ConnectionNumber(d) + 1, &fs, NULL, NULL, &tv) == 0) draw_bar();
    }
}
