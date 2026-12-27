/* rh_cheats.c - rh_cheats.h. Part of the recomp host; GPL-3.0-or-later. */
#include "rh_cheats.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define rh_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define rh_mkdir(p) mkdir(p, 0755)
#endif

enum { MAX_ENTRIES = 256, MAX_WRITES = 16 };
enum { FROM_DB, FROM_CUSTOM };

typedef struct {
    uint32_t address, value;
    int bytes; /* 1, 2, 4; 0 for LOCK; PATCH for a program patch (the port's) */
    int last;  /* LOCK: the value seen last frame (-1: none yet); PATCH: the compare byte (-1: none) */
} Write;
enum { PATCH = -1 };

typedef struct {
    char name[128], code[256];
    int on, valid, from, index; /* index: its N in cheatN_ of its file */
    int nwrites;
    Write w[MAX_WRITES];
} Entry;

static Entry entries[MAX_ENTRIES];
static int count, dirty;
static uint64_t patch_key = 1; /* the patches given last (1: none given yet, so the first frame gives them) */
static char paths[2][1100];
static RhCheatBus bus;

static int hexval(int c) { return isdigit(c) ? c - '0' : isxdigit(c) ? tolower(c) - 'a' + 10 : -1; }

/* "AAAA:VV+AAAA:LOCK ..." (and the port's own codes) into writes; 0 when any part is not understood */
static int parse(Entry *e) {
    const char *s = e->code;
    e->nwrites = 0;
    while (*s) {
        while (*s && strchr("+,; \t", *s)) s++;
        if (!*s) break;
        char token[64];
        size_t n = strcspn(s, "+,; \t");
        if (n >= sizeof token || e->nwrites == MAX_WRITES) return 0;
        memcpy(token, s, n);
        token[n] = 0;
        s += n;
        Write w = {0, 0, 0, -1};
        uint32_t pa;
        int pv, pc;
        if (bus.patch_parse && bus.patch_parse(token, &pa, &pv, &pc)) {
            w = (Write){pa, (uint32_t)pv, PATCH, pc};
            e->w[e->nwrites++] = w;
            continue;
        }
        const char *t = token;
        uint32_t a = 0, v = 0;
        int ad = 0, vd = 0, h;
        while ((h = hexval((unsigned char)*t)) >= 0 && ad < 9) a = a << 4 | (uint32_t)h, t++, ad++;
        if (!ad || ad > 8 || *t != ':') return 0;
        t++;
        w.address = a;
        if (!strcmp(t, "LOCK") || !strcmp(t, "lock")) {
            t += 4;
        } else {
            while ((h = hexval((unsigned char)*t)) >= 0 && vd < 9) v = v << 4 | (uint32_t)h, t++, vd++;
            if (vd != 2 && vd != 4 && vd != 8) return 0;
            w.value = v;
            w.bytes = vd / 2;
        }
        if (*t) return 0;
        e->w[e->nwrites++] = w;
    }
    return e->nwrites > 0;
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        s[n - 1] = 0;
        s++;
    }
    return s;
}

static void read_file(int from) {
    FILE *f = paths[from][0] ? fopen(paths[from], "rb") : NULL;
    if (!f) return;
    const int first = count;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        int n;
        char field[16];
        if (strncmp(s, "cheat", 5) || sscanf(s + 5, "%d%15[^ =]", &n, field) != 2 || n < 0 || n >= MAX_ENTRIES) continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        char *v = trim(eq + 1);
        Entry *e = NULL;
        for (int i = first; i < count; i++)
            if (entries[i].index == n) e = &entries[i];
        if (!e) {
            if (count == MAX_ENTRIES) continue;
            e = &entries[count++];
            memset(e, 0, sizeof *e);
            e->index = n;
            e->from = from;
        }
        if (!strcmp(field, "_desc")) snprintf(e->name, sizeof e->name, "%s", v);
        else if (!strcmp(field, "_code")) snprintf(e->code, sizeof e->code, "%s", v);
        else if (!strcmp(field, "_enable")) e->on = !strcmp(v, "true") || !strcmp(v, "1");
    }
    fclose(f);
    for (int i = first; i < count; i++) {
        entries[i].valid = parse(&entries[i]);
        if (!entries[i].name[0]) snprintf(entries[i].name, sizeof entries[i].name, "Cheat %d", entries[i].index + 1);
    }
}

int rh_cheats_reload(void) {
    count = dirty = 0;
    patch_key = 1;
    read_file(FROM_DB);
    read_file(FROM_CUSTOM);
    return count;
}

static int exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (f) fclose(f);
    return f != NULL;
}

int rh_cheats_load(const char *dir, const char *id, const char *title, const RhCheatBus *b) {
    if (b) bus = *b;
    char cdir[1000];
    snprintf(cdir, sizeof cdir, "%scheats", dir ? dir : "");
    rh_mkdir(cdir);
    const char *names[3] = {id && *id ? id : NULL, title && *title ? title : NULL, "game"};
    const char *base = NULL;
    paths[FROM_DB][0] = 0;
    for (int i = 0; i < 3 && !base; i++) {
        if (!names[i]) continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s.cht", cdir, names[i]);
        if (exists(p)) {
            snprintf(paths[FROM_DB], sizeof paths[FROM_DB], "%s", p);
            base = names[i];
        }
    }
    if (!base) base = names[0] ? names[0] : "game";
    snprintf(paths[FROM_CUSTOM], sizeof paths[FROM_CUSTOM], "%s/%s.custom.cht", cdir, base);
    if (!exists(paths[FROM_CUSTOM])) {
        FILE *f = fopen(paths[FROM_CUSTOM], "wb");
        if (f) {
            fprintf(f,
                    "# Your own cheats for %s, listed in the menu (CHEATS) after any from %s.cht.\n"
                    "# Number entries cheat0, cheat1 ... and keep `cheats =` at their count. A code is ADDRESS:VALUE\n"
                    "# (hex; 2 value digits write a byte, 4 a 16-bit value, 8 a 32-bit one, every frame), or ADDRESS:LOCK\n"
                    "# to keep a byte counter from dropping by one. Join several with '+'. The menu writes the\n"
                    "# cheatN_enable lines back when it closes. Example:\n"
                    "#   cheat0_desc = \"Infinite lives\"\n#   cheat0_code = \"%s\"\n#   cheat0_enable = false\n%s\n"
                    "cheats = 0\n",
                    title && *title ? title : base, base, bus.example ? bus.example : "0074A2C4:09",
                    bus.help ? bus.help : "");
            fclose(f);
        }
    }
    return rh_cheats_reload();
}

const char *rh_cheats_custom_path(void) { return paths[FROM_CUSTOM]; }
const char *rh_cheats_db_path(void) { return paths[FROM_DB]; }
int rh_cheats_count(void) { return count; }
static Entry *at(int i) { return i >= 0 && i < count ? &entries[i] : NULL; }
const char *rh_cheats_name(int i) { return at(i) ? at(i)->name : ""; }
const char *rh_cheats_code(int i) { return at(i) ? at(i)->code : ""; }
int rh_cheats_valid(int i) { return at(i) && at(i)->valid; }
int rh_cheats_custom(int i) { return at(i) && at(i)->from == FROM_CUSTOM; }
int rh_cheats_enabled(int i) { return at(i) && at(i)->on; }
void rh_cheats_set_enabled(int i, int on) {
    Entry *e = at(i);
    if (!e || e->on == (on != 0)) return;
    e->on = on != 0;
    for (int k = 0; k < e->nwrites; k++)
        if (e->w[k].bytes != PATCH) e->w[k].last = -1;
    dirty = 1;
}

typedef struct { char *p; size_t len, cap; int failed; } Buf;
static void append(Buf *b, const char *s) {
    size_t n = strlen(s);
    if (b->failed) return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = (b->len + n + 1) * 2;
        char *p = realloc(b->p, cap);
        if (!p) { b->failed = 1; return; }
        b->p = p, b->cap = cap;
    }
    memcpy(b->p + b->len, s, n + 1);
    b->len += n;
}

/* One file with its cheatN_enable lines rewritten from the entries; a missing line added at the end. */
static int save_file(int from) {
    FILE *f = fopen(paths[from], "rb");
    if (!f) return 1;
    Buf out = {0};
    char line[600];
    unsigned char written[MAX_ENTRIES] = {0};
    while (fgets(line, sizeof line, f)) {
        int n;
        char field[16];
        const char *s = line;
        while (isspace((unsigned char)*s)) s++;
        if (!strncmp(s, "cheat", 5) && sscanf(s + 5, "%d%15[^ =]", &n, field) == 2 && !strcmp(field, "_enable"))
            for (int i = 0; i < count; i++)
                if (entries[i].from == from && entries[i].index == n) {
                    snprintf(line, sizeof line, "cheat%d_enable = %s\n", n, entries[i].on ? "true" : "false");
                    written[n] = 1;
                }
        append(&out, line);
    }
    fclose(f);
    for (int i = 0; i < count; i++)
        if (entries[i].from == from && !written[entries[i].index]) {
            if (out.len && out.p[out.len - 1] != '\n') append(&out, "\n");
            snprintf(line, sizeof line, "cheat%d_enable = %s\n", entries[i].index, entries[i].on ? "true" : "false");
            append(&out, line);
        }
    int ok = !out.failed;
    if (ok) {
        f = fopen(paths[from], "wb");
        ok = f && (!out.len || fwrite(out.p, 1, out.len, f) == out.len);
        if (f) ok = fclose(f) == 0 && ok;
    }
    free(out.p);
    return ok;
}

int rh_cheats_save(void) {
    if (!dirty) return 1;
    int ok = save_file(FROM_DB) & save_file(FROM_CUSTOM);
    if (ok) dirty = 0;
    return ok;
}

/* The program patches of the cheats switched on, given to the port when they are not the ones it has */
static void patches(int active) {
    if (!bus.patch_set) return;
    uint64_t key = 14695981039346656037ull;
    for (int i = 0; active && i < count; i++) {
        const Entry *e = &entries[i];
        for (int k = 0; e->on && e->valid && k < e->nwrites; k++)
            if (e->w[k].bytes == PATCH)
                key = (key ^ (e->w[k].address << 16 ^ e->w[k].value << 8 ^ (uint32_t)(e->w[k].last & 0x1FF))) *
                      1099511628211ull;
    }
    if (key == patch_key) return;
    patch_key = key;
    if (bus.patch_clear) bus.patch_clear();
    for (int i = 0; active && i < count; i++) {
        const Entry *e = &entries[i];
        for (int k = 0; e->on && e->valid && k < e->nwrites; k++)
            if (e->w[k].bytes == PATCH) bus.patch_set(e->w[k].address, (int)e->w[k].value, e->w[k].last);
    }
    if (bus.patch_apply) bus.patch_apply();
}

void rh_cheats_frame(int active) {
    patches(active);
    if (!active || !bus.read || !bus.write) return;
    for (int i = 0; i < count; i++) {
        Entry *e = &entries[i];
        if (!e->on || !e->valid) continue;
        for (int k = 0; k < e->nwrites; k++) {
            Write *w = &e->w[k];
            if (w->bytes == PATCH) continue;
            if (!w->bytes) { /* LOCK */
                int now = bus.read(w->address);
                if (now < 0) continue;
                if (w->last >= 0 && now == ((w->last - 1) & 0xFF)) bus.write(w->address, (uint8_t)w->last);
                else w->last = now;
                continue;
            }
            int skip = 0;
            for (int b = 0; b < w->bytes && !skip; b++) skip = bus.read(w->address + (uint32_t)b) < 0;
            if (skip) continue;
            for (int b = 0; b < w->bytes; b++) {
                const int shift = bus.big_endian ? (w->bytes - 1 - b) * 8 : b * 8;
                bus.write(w->address + (uint32_t)b, (uint8_t)(w->value >> shift));
            }
        }
    }
}
