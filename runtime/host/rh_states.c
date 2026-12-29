/* rh_states.c - rh_states.h. Part of the recomp host; GPL-3.0-or-later. */
#include "rh_states.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "rh_ui.h"

static RhStatesHost host;

/* ---- pictures --------------------------------------------------------------------------------------------- */

typedef struct {
    uint32_t *px; /* 0xAABBGGRR */
    int w, h;
} Pic;

static void pic_free(Pic *p) {
    free(p->px);
    p->px = NULL;
    p->w = p->h = 0;
}

/* An 0xAARRGGBB picture shrunk to fit max_w x max_h (keeping its shape), as 0xAABBGGRR */
static Pic pic_from(const uint32_t *argb, int stride, int w, int h, int max_w, int max_h) {
    Pic p = {NULL, 0, 0};
    if (!argb || w <= 0 || h <= 0) return p;
    int pw = max_w, ph = (int)((long long)max_w * h / w);
    if (ph > max_h) ph = max_h, pw = (int)((long long)max_h * w / h);
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    p.px = malloc((size_t)pw * ph * 4);
    if (!p.px) return p;
    p.w = pw, p.h = ph;
    for (int y = 0; y < ph; y++) { /* (each pixel the mean of the 2x2 at its place: smoother than one sample) */
        const int sy0 = y * h / ph, sy1 = sy0 + 1 < h ? sy0 + 1 : sy0;
        for (int x = 0; x < pw; x++) {
            const int sx0 = x * w / pw, sx1 = sx0 + 1 < w ? sx0 + 1 : sx0;
            const uint32_t a = argb[(size_t)sy0 * stride + sx0], b = argb[(size_t)sy0 * stride + sx1],
                           c = argb[(size_t)sy1 * stride + sx0], d = argb[(size_t)sy1 * stride + sx1];
            const uint32_t r = (((a >> 16) & 255) + ((b >> 16) & 255) + ((c >> 16) & 255) + ((d >> 16) & 255)) / 4;
            const uint32_t g = (((a >> 8) & 255) + ((b >> 8) & 255) + ((c >> 8) & 255) + ((d >> 8) & 255)) / 4;
            const uint32_t bl = ((a & 255) + (b & 255) + (c & 255) + (d & 255)) / 4;
            p.px[(size_t)y * pw + x] = 0xFF000000u | bl << 16 | g << 8 | r;
        }
    }
    return p;
}

/* ---- slots ------------------------------------------------------------------------------------------------ */

enum { SLOTS = 9, THUMB_W = 160, THUMB_H = 120 };
static Pic slot_pic[SLOTS + 1];
static char slot_when[SLOTS + 1][24]; /* "" when nothing is saved there */
static Pic pending;                   /* the picture of the save being made */

static const char *thumb_path(int slot) {
    static char p[1300];
    snprintf(p, sizeof p, "%s.thumb", host.slot_path ? host.slot_path(slot) : "");
    return p;
}

static void slot_read(int slot) {
    pic_free(&slot_pic[slot]);
    slot_when[slot][0] = 0;
    struct stat st;
    if (!host.slot_path || stat(host.slot_path(slot), &st) != 0) return;
    const time_t t = st.st_mtime;
    const struct tm *tm = localtime(&t);
    if (tm) strftime(slot_when[slot], sizeof slot_when[slot], "%m-%d %H:%M", tm);
    else snprintf(slot_when[slot], sizeof slot_when[slot], "SAVED");
    FILE *f = fopen(thumb_path(slot), "rb");
    if (!f) return;
    unsigned char head[8];
    if (fread(head, 1, 8, f) == 8 && !memcmp(head, "RHT1", 4)) {
        const int w = head[4] | head[5] << 8, h = head[6] | head[7] << 8;
        if (w > 0 && h > 0 && w <= 1024 && h <= 1024) {
            Pic p = {malloc((size_t)w * h * 4), w, h};
            if (p.px && fread(p.px, 4, (size_t)w * h, f) == (size_t)w * h) slot_pic[slot] = p;
            else free(p.px);
        }
    }
    fclose(f);
}

void rh_states_picture(const uint32_t *argb, int stride, int w, int h) {
    pic_free(&pending);
    pending = pic_from(argb, stride, w, h, THUMB_W, THUMB_H);
}

void rh_states_saved(int slot) {
    if (slot < 1 || slot > SLOTS) return;
    if (pending.px) {
        FILE *f = fopen(thumb_path(slot), "wb");
        if (f) {
            const unsigned char head[8] = {'R', 'H', 'T', '1', (unsigned char)pending.w, (unsigned char)(pending.w >> 8),
                                           (unsigned char)pending.h, (unsigned char)(pending.h >> 8)};
            fwrite(head, 1, 8, f);
            fwrite(pending.px, 4, (size_t)pending.w * pending.h, f);
            fclose(f);
        }
    } else {
        remove(thumb_path(slot)); /* (not the old picture under a new save) */
    }
    pic_free(&pending);
    slot_read(slot);
}

/* ---- rewind ----------------------------------------------------------------------------------------------- */

typedef struct {
    void *data;
    size_t size;
    Pic pic;
    unsigned long long frame;
} Snap;

static Snap *snaps;
static int nsnaps, rw_on, rw_depth = 10, rw_interval = 60;
static unsigned long long frames_shown;
static int since_snap;

static void snap_free(Snap *s) {
    if (s->data) {
        if (host.release) host.release(s->data);
        else free(s->data);
    }
    pic_free(&s->pic);
    memset(s, 0, sizeof *s);
}

void rh_states_forget(void) {
    for (int i = 0; i < nsnaps; i++) snap_free(&snaps[i]);
    nsnaps = 0;
    since_snap = 0;
}

void rh_states_rewind(int on, int depth, int interval) {
    rw_on = on != 0;
    rw_interval = interval < 1 ? 1 : interval;
    depth = depth < 2 ? 2 : depth > 600 ? 600 : depth;
    if (!rw_on || depth != rw_depth) rh_states_forget();
    if (depth != rw_depth || !snaps) {
        free(snaps);
        snaps = calloc((size_t)depth, sizeof *snaps);
        rw_depth = snaps ? depth : 0;
    }
}

size_t rh_states_rewind_bytes(void) {
    size_t n = 0;
    for (int i = 0; i < nsnaps; i++) n += snaps[i].size + (size_t)snaps[i].pic.w * snaps[i].pic.h * 4;
    return n;
}

int rh_states_due(void) { return rw_on && rw_depth > 0 && host.capture && since_snap + 1 >= rw_interval; }

void rh_states_frame(const uint32_t *argb, int stride, int w, int h) {
    const int due = rh_states_due();
    frames_shown++;
    since_snap++;
    if (!due) return;
    since_snap = 0;
    Snap s = {0};
    s.data = host.capture(&s.size);
    if (!s.data) return;
    s.pic = pic_from(argb, stride, w, h, 320, 240);
    s.frame = frames_shown;
    if (nsnaps == rw_depth) { /* the oldest goes */
        snap_free(&snaps[0]);
        memmove(snaps, snaps + 1, (size_t)(nsnaps - 1) * sizeof *snaps);
        nsnaps--;
    }
    snaps[nsnaps++] = s;
}

/* ---- the panel -------------------------------------------------------------------------------------------- */

/* The family's look (as ajax-recomp's browser shows it): a navy panel under an orange strip, gold headings and
 * outlines, white text, the 8x8 capitals font. 0xAABBGGRR. */
#define NAVY 0xFF311A10u
#define NAVY_SEE 0xEC311A10u
#define ORANGE 0xFF3769B6u
#define GOLD 0xFF6BC6F6u
#define WHITE 0xFFEAF1F2u
#define CELL 0xFF4C3223u
#define CELL_EDGE 0xFF816455u
#define HOT 0xFF885A3Eu
#define BUTTON 0xFF5C3D2Cu
#define NO_PICTURE 0xFF3C2417u
#define DIM 0xFF967C6Fu
#define STRIP_EDGE 0xFFA08374u

static int view, chosen;  /* chosen: the slot (1-9), or the snapshot */
static int hover, hover_slot; /* what the mouse is over (HIT_*) and in which slot (0: none) */
static char status[64];   /* a line at the browser's foot: what the last press did */
static uint32_t panel[RH_PANEL_W * RH_PANEL_H];

enum { HIT_NONE, HIT_PICTURE, HIT_LOAD, HIT_SAVE, HIT_BACK, HIT_SNAP };

int rh_states_view(void) { return view; }
void rh_states_close(void) { view = RH_VIEW_NONE; }

int rh_states_open(int which) {
    hover = HIT_NONE, hover_slot = 0, status[0] = 0;
    if (which == RH_VIEW_REWIND) {
        if (!rw_on || nsnaps == 0) return 0;
        view = RH_VIEW_REWIND;
        chosen = nsnaps - 1;
        return 1;
    }
    if (which != RH_VIEW_SLOTS) return 0;
    for (int s = 1; s <= SLOTS; s++) slot_read(s);
    view = RH_VIEW_SLOTS;
    chosen = host.get_slot ? host.get_slot() : 1;
    if (chosen < 1 || chosen > SLOTS) chosen = 1;
    return 1;
}

static void choose_slot(int s) {
    s = ((s - 1) % SLOTS + SLOTS) % SLOTS + 1;
    if (s != chosen) status[0] = 0;
    chosen = s;
    if (host.set_slot) host.set_slot(chosen);
}

static int load_chosen(void) {
    if (!slot_when[chosen][0]) {
        snprintf(status, sizeof status, "NOTHING SAVED IN SLOT %d", chosen);
        return 0;
    }
    if (host.load_slot && host.load_slot(chosen)) {
        view = RH_VIEW_NONE;
        return 1;
    }
    snprintf(status, sizeof status, "SLOT %d COULD NOT LOAD HERE (SEE THE MESSAGE)", chosen);
    return 0;
}

static void save_chosen(void) {
    if (!host.save_slot) return;
    const int ok = host.save_slot(chosen); /* (the port reads the picture and calls rh_states_saved) */
    snprintf(status, sizeof status, ok ? "SLOT %d SAVED" : "SLOT %d NOT SAVED (SEE THE MESSAGE)", chosen);
}

static int restore_chosen(void) {
    if (chosen < 0 || chosen >= nsnaps || !host.restore || !host.restore(snaps[chosen].data, snaps[chosen].size))
        return 0;
    for (int i = chosen + 1; i < nsnaps; i++) snap_free(&snaps[i]); /* (the future it left) */
    nsnaps = chosen + 1;
    since_snap = 0;
    view = RH_VIEW_NONE;
    return 1;
}

int rh_states_input(int what) {
    if (view == RH_VIEW_NONE) return 0;
    if (what == RH_IN_BACK) {
        view = RH_VIEW_NONE;
        return 0;
    }
    if (view == RH_VIEW_SLOTS) {
        switch (what) {
        case RH_IN_OK: return load_chosen();
        case RH_IN_SAVE: save_chosen(); break;
        case RH_IN_LEFT: choose_slot(chosen - 1); break;
        case RH_IN_RIGHT: choose_slot(chosen + 1); break;
        case RH_IN_UP: choose_slot(chosen - 3); break;
        case RH_IN_DOWN: choose_slot(chosen + 3); break;
        }
        return 0;
    }
    if (what == RH_IN_OK) return restore_chosen();
    if (what == RH_IN_LEFT && chosen > 0) chosen--; /* (older) */
    if (what == RH_IN_RIGHT && chosen < nsnaps - 1) chosen++;
    return 0;
}

/* Where things are (the drawing and the mouse share it). The browser is a panel of BOX_W x BOX_H in the middle of the
 * picture, the width of the Esc menu's (recomp-common makes it 90 % of the picture it draws on, which is this one's
 * size) and its bar as tall, so the two match pixel for pixel; rewind is a band across the whole picture. */
enum { BOX_W = 576, BOX_H = 404, BOX_X = (RH_PANEL_W - BOX_W) / 2, BOX_Y = (RH_PANEL_H - BOX_H) / 2, BAR_H = 8,
       CELL_W = 177, CELL_H = 98, CELL_GAP_X = 185, CELL_GAP_Y = 104, PIC_X = 5, PIC_Y = 5, PIC_W = 108, PIC_H = 81,
       NAME_X = 120, NAME_Y = 9, BTN_X = 120, BTN_W = 50, BTN_H = 18, LOAD_Y = 28, SAVE_Y = 52, NOTE_Y = 88,
       BACK_W = 60, BACK_H = 20, BACK_X = BOX_X + BOX_W - 14 - BACK_W, BACK_Y = BOX_Y + 14, BAND_Y = 276, SNAP_Y = 334,
       SNAP_W = 141, SNAP_H = 99, SNAPS_SHOWN = 4 };
static int cell_x(int slot) { return BOX_X + 14 + (slot - 1) % 3 * CELL_GAP_X; }
static int cell_y(int slot) { return BOX_Y + 58 + (slot - 1) / 3 * CELL_GAP_Y; }
static int snap_x(int k) { return 20 + k * 153; }
static int in(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && y >= by && x < bx + bw && y < by + bh; }

/* the snapshots shown: the chosen one and those before it, the chosen one at the right once there are four */
static int first_snap(void) {
    int first = chosen - (SNAPS_SHOWN - 1);
    if (first > nsnaps - SNAPS_SHOWN) first = nsnaps - SNAPS_SHOWN;
    return first < 0 ? 0 : first;
}

static int hit(int x, int y, int *which) {
    *which = 0;
    if (view == RH_VIEW_SLOTS) {
        if (in(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) return HIT_BACK;
        for (int s = 1; s <= SLOTS; s++) {
            const int cx = cell_x(s), cy = cell_y(s);
            if (!in(x, y, cx, cy, CELL_W, CELL_H)) continue;
            *which = s;
            if (in(x, y, cx + BTN_X, cy + LOAD_Y, BTN_W, BTN_H)) return HIT_LOAD;
            if (in(x, y, cx + BTN_X, cy + SAVE_Y, BTN_W, BTN_H)) return HIT_SAVE;
            if (in(x, y, cx + PIC_X, cy + PIC_Y, PIC_W, PIC_H)) return HIT_PICTURE;
            return HIT_NONE;
        }
        return HIT_NONE;
    }
    for (int k = 0; k < SNAPS_SHOWN && first_snap() + k < nsnaps; k++)
        if (in(x, y, snap_x(k), SNAP_Y, SNAP_W, SNAP_H)) {
            *which = first_snap() + k;
            return HIT_SNAP;
        }
    return HIT_NONE;
}

int rh_states_mouse(int what, int x, int y) {
    if (view == RH_VIEW_NONE) return 0;
    if (what == RH_MOUSE_BACK) return rh_states_input(RH_IN_BACK);
    if (what == RH_MOUSE_WHEEL_UP) return rh_states_input(RH_IN_LEFT);
    if (what == RH_MOUSE_WHEEL_DOWN) return rh_states_input(RH_IN_RIGHT);
    int which;
    const int part = hit(x, y, &which);
    hover = part, hover_slot = view == RH_VIEW_SLOTS ? which : 0;
    if (view == RH_VIEW_SLOTS) {
        if (which) choose_slot(which); /* (pointing chooses, as the arrows do) */
        if (what != RH_MOUSE_CLICK) return 0;
        if (part == HIT_BACK) return rh_states_input(RH_IN_BACK);
        if (part == HIT_SAVE) save_chosen();
        if (part == HIT_LOAD || part == HIT_PICTURE) return load_chosen();
        return 0;
    }
    if (what != RH_MOUSE_CLICK || part != HIT_SNAP) return 0;
    if (which == chosen) return restore_chosen();
    chosen = which; /* (a first click chooses, a second goes back there) */
    return 0;
}

static void fill(int x, int y, int w, int h, uint32_t c) { rh_ui_fill(panel, RH_PANEL_W, RH_PANEL_H, x, y, w, h, c); }
static void edge(int x, int y, int w, int h, uint32_t c) { rh_ui_frame(panel, RH_PANEL_W, RH_PANEL_H, x, y, w, h, 1, c); }
static void text(int x, int y, int scale, uint32_t c, const char *s) {
    rh_ui_text8(panel, RH_PANEL_W, RH_PANEL_H, x, y, scale, c, s);
}
static void picture(int x, int y, int w, int h, const Pic *p) {
    fill(x, y, w, h, 0xFF000000u);
    if (p->px) rh_ui_picture(panel, RH_PANEL_W, RH_PANEL_H, x, y, w, h, p->px, p->w, p->h);
}
static void button(int x, int y, int w, int h, const char *label, int hot, int live) {
    fill(x, y, w, h, hot && live ? HOT : BUTTON);
    edge(x, y, w, h, hot && live ? GOLD : CELL_EDGE);
    text(x + (w - rh_ui_text8_width(label, 1)) / 2, y + (h - 8) / 2 + 1, 1, !live ? DIM : hot ? GOLD : WHITE, label);
}

const uint32_t *rh_states_draw(void) {
    memset(panel, 0, sizeof panel); /* (transparent: rewind shows the game above its band) */
    char line[96];
    if (view == RH_VIEW_SLOTS) {
        fill(BOX_X, BOX_Y, BOX_W, BOX_H, NAVY);
        fill(BOX_X, BOX_Y, BOX_W, BAR_H, ORANGE);
        text(BOX_X + 14, BOX_Y + 16, 2, GOLD, "STATE BROWSER");
        text(BOX_X + 14, BOX_Y + 38, 1, WHITE, "CHOOSE A SLOT | ENTER/A/CLICK LOADS | S/X SAVES | ESC/B BACK");
        fill(BACK_X, BACK_Y, BACK_W, BACK_H, hover == HIT_BACK ? HOT : CELL);
        edge(BACK_X, BACK_Y, BACK_W, BACK_H, hover == HIT_BACK ? GOLD : CELL_EDGE);
        text(BACK_X + (BACK_W - rh_ui_text8_width("BACK", 1)) / 2, BACK_Y + 6, 1, hover == HIT_BACK ? GOLD : WHITE,
             "BACK");
        for (int s = 1; s <= SLOTS; s++) {
            const int x = cell_x(s), y = cell_y(s), saved = slot_when[s][0] != 0;
            fill(x, y, CELL_W, CELL_H, CELL);
            edge(x, y, CELL_W, CELL_H, s == chosen ? GOLD : CELL_EDGE);
            if (saved && slot_pic[s].px) {
                picture(x + PIC_X, y + PIC_Y, PIC_W, PIC_H, &slot_pic[s]);
            } else {
                fill(x + PIC_X, y + PIC_Y, PIC_W, PIC_H, NO_PICTURE);
                const char *what = saved ? "SAVED" : "EMPTY";
                text(x + PIC_X + (PIC_W - rh_ui_text8_width(what, 1)) / 2, y + PIC_Y + PIC_H / 2 - 4, 1, WHITE, what);
            }
            snprintf(line, sizeof line, "SLOT %d", s);
            text(x + NAME_X, y + NAME_Y, 1, GOLD, line);
            button(x + BTN_X, y + LOAD_Y, BTN_W, BTN_H, "LOAD", hover_slot == s && hover == HIT_LOAD, saved);
            button(x + BTN_X, y + SAVE_Y, BTN_W, BTN_H, "SAVE", hover_slot == s && hover == HIT_SAVE, 1);
            if (s == chosen) text(x + PIC_X, y + NOTE_Y, 1, GOLD, "SELECTED");
            else if (saved) text(x + PIC_X, y + NOTE_Y, 1, DIM, slot_when[s]);
        }
        if (status[0]) text(BOX_X + 14, BOX_Y + BOX_H - 16, 1, GOLD, status);
    } else if (view == RH_VIEW_REWIND && nsnaps > 0) {
        fill(0, BAND_Y, RH_PANEL_W, RH_PANEL_H - BAND_Y, NAVY_SEE);
        fill(0, BAND_Y, RH_PANEL_W, 8, ORANGE); /* the pause menu's top bar (RUNNER_MENUS.md: one header everywhere) */
        text(20, 288, 2, GOLD, "REWIND");
        snprintf(line, sizeof line, "%.1f SECONDS BACK  |  LEFT OLDER  RIGHT NEWER",
                 (double)(frames_shown - snaps[chosen].frame) / 60.0);
        text(20, 313, 1, WHITE, line);
        const int first = first_snap();
        for (int k = 0; k < SNAPS_SHOWN && first + k < nsnaps; k++) {
            picture(snap_x(k), SNAP_Y, SNAP_W, SNAP_H, &snaps[first + k].pic);
            edge(snap_x(k), SNAP_Y, SNAP_W, SNAP_H, first + k == chosen ? GOLD : STRIP_EDGE);
        }
        text(20, 436, 1, WHITE, "ENTER/A/CLICK GOES BACK  |  WHEEL MOVES  |  ESC/B/RIGHT CLICK CANCELS");
    }
    return panel;
}

/* ---- setup ------------------------------------------------------------------------------------------------ */

void rh_states_init(const RhStatesHost *h) {
    if (h) host = *h;
}

void rh_states_shutdown(void) {
    rh_states_forget();
    free(snaps);
    snaps = NULL;
    rw_depth = 0;
    for (int s = 0; s <= SLOTS; s++) pic_free(&slot_pic[s]);
    pic_free(&pending);
}
