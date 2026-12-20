// TORNA - pestaña BIBLIOTECA
//
// fuentes:
//   - carpetas de la tarjeta (WAV / MP3 / FLAC)
//   - memorias USB o SD exportadas desde rekordbox (PIONEER/rekordbox/export.pdb)
//   - colecciones de rekordbox exportadas como XML

#include "torna.h"

#include <dirent.h>
#include <glob.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

enum { V_SOURCES, V_FILES, V_RB };
enum { K_SRC_FILES, K_SRC_RB, K_SRC_RESCAN, K_DIR, K_FILE, K_RB_ALL, K_RB_FOLDER, K_RB_LIST, K_RB_TRACK };

typedef struct {
  int kind;
  char label[300];
  char right[40];
  int ref;          // índice de fuente o de pista
  uint32_t id;      // id de playlist
  int missing;
} Item;

typedef struct { char path[1024]; int xml; } Source;

static int view = V_SOURCES;
static Item *items;
static int n_items, cap_items, sel, top;
static char cur_dir[1024];
static Source srcs[24];
static int n_srcs, scanned;
static RbLib rb;
static int rb_src = -1;
static uint32_t rb_node;     // playlist o carpeta actual (0 = raíz)
static int rb_all;           // viendo "todas las pistas"
static char crumb[400];

static const SDL_Color L_TEXT = {236, 233, 226, 255}, L_DIM = {128, 134, 145, 255},
                       L_ACC = {255, 159, 28, 255}, L_ACC2 = {46, 196, 182, 255}, L_SEL = {48, 52, 62, 255},
                       L_PANEL = {28, 31, 38, 255}, L_RED = {255, 110, 110, 255};

static int dir_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int file_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static Item *add_item(int kind, const char *label) {
  if (n_items == cap_items) {
    int nc = cap_items ? cap_items * 2 : 128;
    Item *n = realloc(items, (size_t)nc * sizeof *n);
    if (!n) return NULL;
    items = n;
    cap_items = nc;
  }
  Item *it = &items[n_items++];
  memset(it, 0, sizeof *it);
  it->kind = kind;
  snprintf(it->label, sizeof it->label, "%s", label);
  return it;
}

static void clear_items(void) {
  n_items = 0;
  sel = top = 0;
}

// ---------------------------------------------------------------------------
// fuentes
// ---------------------------------------------------------------------------

static void add_source(const char *path, int xml) {
  char rp[PATH_MAX];
  if (!realpath(path, rp)) snprintf(rp, sizeof rp, "%s", path);
  for (int i = 0; i < n_srcs; i++)
    if (!strcmp(srcs[i].path, rp)) return;
  if (n_srcs >= 24) return;
  snprintf(srcs[n_srcs].path, sizeof srcs[n_srcs].path, "%s", rp);
  srcs[n_srcs].xml = xml;
  n_srcs++;
}

static int is_rekordbox_xml(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  char b[4097];
  size_t n = fread(b, 1, 4096, f);
  fclose(f);
  b[n] = 0;
  return strstr(b, "<DJ_PLAYLISTS") != NULL;
}

static void check_root(const char *root) {
  char p[1200];
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox/export.pdb", root);
  if (file_exists(p)) add_source(root, 0);
  DIR *dp = opendir(root);
  if (!dp) return;
  struct dirent *de;
  while ((de = readdir(dp))) {
    size_t l = strlen(de->d_name);
    if (l < 5 || strcasecmp(de->d_name + l - 4, ".xml")) continue;
    snprintf(p, sizeof p, "%s/%s", root, de->d_name);
    if (is_rekordbox_xml(p)) add_source(p, 1);
  }
  closedir(dp);
}

static void scan_sources(void) {
  n_srcs = 0;
  static const char *pats[] = {"/media/*", "/run/media/*/*", "/mnt/*", "/userdata", "/userdata/music",
                               "/userdata/roms/music", "/mnt/SDCARD/Music"};
  for (size_t i = 0; i < sizeof pats / sizeof *pats; i++) {
    glob_t g;
    if (glob(pats[i], GLOB_ONLYDIR | GLOB_NOSORT, NULL, &g) == 0) {
      for (size_t k = 0; k < g.gl_pathc; k++) check_root(g.gl_pathv[k]);
      globfree(&g);
    }
  }
  // la carpeta de música y las que están por encima (p. ej. la raíz de un USB)
  char d[1024];
  snprintf(d, sizeof d, "%s", music_dir);
  for (int up = 0; up < 4 && d[0]; up++) {
    check_root(d);
    char *s = strrchr(d, '/');
    if (!s || s == d) break;
    *s = 0;
  }
  scanned = 1;
}

static void show_sources(void) {
  view = V_SOURCES;
  clear_items();
  Item *it = add_item(K_SRC_FILES, "Carpetas");
  if (it) snprintf(it->right, sizeof it->right, "WAV / MP3 / FLAC");
  for (int i = 0; i < n_srcs; i++) {
    char l[300];
    if (srcs[i].xml) snprintf(l, sizeof l, "rekordbox XML  %.200s", srcs[i].path);
    else snprintf(l, sizeof l, "rekordbox USB  %.200s", srcs[i].path);
    it = add_item(K_SRC_RB, l);
    if (it) it->ref = i;
  }
  it = add_item(K_SRC_RESCAN, "buscar memorias y XML de nuevo");
  snprintf(crumb, sizeof crumb, "FUENTES");
}

// ---------------------------------------------------------------------------
// carpetas
// ---------------------------------------------------------------------------

static int item_cmp(const void *a, const void *b) {
  const Item *x = a, *y = b;
  if (x->kind != y->kind) return x->kind - y->kind;
  return strcasecmp(x->label, y->label);
}

static void show_dir(const char *dir, const char *select_name) {
  view = V_FILES;
  clear_items();
  snprintf(cur_dir, sizeof cur_dir, "%s", dir);
  snprintf(crumb, sizeof crumb, "CARPETAS  %.360s", dir);
  char p[1200];
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox/export.pdb", dir);
  int has_rb = file_exists(p);
  DIR *dp = opendir(dir);
  if (dp) {
    struct dirent *de;
    while ((de = readdir(dp))) {
      if (de->d_name[0] == '.') continue;
      char full[1400];
      snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
      struct stat st;
      if (stat(full, &st) != 0) continue;
      if (S_ISDIR(st.st_mode)) {
        add_item(K_DIR, de->d_name);
      } else {
        size_t l = strlen(de->d_name);
        if ((l > 4 && (!strcasecmp(de->d_name + l - 4, ".wav") || !strcasecmp(de->d_name + l - 4, ".mp3"))) ||
            (l > 5 && !strcasecmp(de->d_name + l - 5, ".flac"))) {
          Item *it = add_item(K_FILE, de->d_name);
          if (it) snprintf(it->right, sizeof it->right, "%.1f MB", st.st_size / 1048576.0);
        }
      }
    }
    closedir(dp);
  }
  if (n_items) qsort(items, n_items, sizeof *items, item_cmp);
  if (has_rb) {
    // atajo a la biblioteca de rekordbox de esta memoria, arriba de todo
    add_source(dir, 0);
    Item *it = add_item(K_SRC_RB, "> abrir como biblioteca de rekordbox");
    if (it) {
      for (int i = 0; i < n_srcs; i++) {
        char rp[PATH_MAX];
        if (realpath(dir, rp) && !strcmp(rp, srcs[i].path)) it->ref = i;
      }
      Item rbi = *it;
      memmove(items + 1, items, (size_t)(n_items - 1) * sizeof *items);
      items[0] = rbi;
    }
  }
  if (select_name)
    for (int i = 0; i < n_items; i++)
      if (!strcmp(items[i].label, select_name)) sel = i;
}

static void dir_up(void) {
  if (!strcmp(cur_dir, "/")) { show_sources(); return; }
  char d[1024], prev[256];
  snprintf(d, sizeof d, "%s", cur_dir);
  char *s = strrchr(d, '/');
  if (!s) { show_sources(); return; }
  snprintf(prev, sizeof prev, "%s", s + 1);
  if (s == d) d[1] = 0;
  else *s = 0;
  show_dir(d, prev);
}

// ---------------------------------------------------------------------------
// rekordbox
// ---------------------------------------------------------------------------

static RbList *rb_list(uint32_t id) {
  for (int i = 0; i < rb.nl; i++)
    if (rb.l[i].id == id) return &rb.l[i];
  return NULL;
}

static int list_cmp(const void *a, const void *b) {
  const RbList *x = a, *y = b;
  return x->sort < y->sort ? -1 : x->sort > y->sort;
}

static void track_item(RbTrack *t, int ti) {
  char l[300];
  if (t->artist[0]) snprintf(l, sizeof l, "%.90s - %.150s", t->artist, t->title);
  else snprintf(l, sizeof l, "%.200s", t->title);
  Item *it = add_item(K_RB_TRACK, l);
  if (!it) return;
  it->ref = ti;
  it->missing = !t->path[0];
  if (it->missing) snprintf(it->right, sizeof it->right, "no está");
  else if (t->bpm > 0) snprintf(it->right, sizeof it->right, "%5.1f %-3s", t->bpm, t->key);
  else snprintf(it->right, sizeof it->right, "%s", t->key);
}

static int all_cmp(const void *a, const void *b) {
  const Item *x = a, *y = b;
  return strcasecmp(x->label, y->label);
}

static void show_rb(uint32_t node, int all, uint32_t select_id) {
  view = V_RB;
  clear_items();
  rb_node = node;
  rb_all = all;
  const char *src = srcs[rb_src].xml ? "rekordbox XML" : "rekordbox USB";
  if (all) {
    for (int i = 0; i < rb.nt; i++) track_item(&rb.t[i], i);
    if (n_items) qsort(items, n_items, sizeof *items, all_cmp);
    snprintf(crumb, sizeof crumb, "%s > todas las pistas (%d)", src, rb.nt);
    return;
  }
  RbList *cur = node ? rb_list(node) : NULL;
  if (cur && !cur->folder) {
    // playlist: sus pistas en orden
    for (int i = 0; i < rb.ne; i++) {
      if (rb.e[i].pl != node) continue;
      RbTrack *t = rb_track(&rb, rb.e[i].tr);
      if (t) track_item(t, (int)(t - rb.t));
    }
    snprintf(crumb, sizeof crumb, "%s > %.300s", src, cur->name);
    return;
  }
  if (!node) {
    Item *it = add_item(K_RB_ALL, "todas las pistas");
    if (it) snprintf(it->right, sizeof it->right, "%d", rb.nt);
  }
  // hijos de esta carpeta, en el orden de rekordbox
  RbList *kids = malloc((size_t)(rb.nl ? rb.nl : 1) * sizeof *kids);
  int nk = 0;
  if (kids) {
    for (int i = 0; i < rb.nl; i++)
      if (rb.l[i].parent == node) kids[nk++] = rb.l[i];
    qsort(kids, nk, sizeof *kids, list_cmp);
    for (int i = 0; i < nk; i++) {
      Item *it = add_item(kids[i].folder ? K_RB_FOLDER : K_RB_LIST, kids[i].name);
      if (!it) break;
      it->id = kids[i].id;
      if (!kids[i].folder) {
        int c = 0;
        for (int k = 0; k < rb.ne; k++) c += rb.e[k].pl == kids[i].id;
        snprintf(it->right, sizeof it->right, "%d", c);
      }
      if (kids[i].id == select_id) sel = n_items - 1;
    }
    free(kids);
  }
  if (cur) snprintf(crumb, sizeof crumb, "%s > %.300s", src, cur->name);
  else snprintf(crumb, sizeof crumb, "%s  %.300s", src, srcs[rb_src].path);
}

static void open_rb(int s) {
  rb_free(&rb);
  rb_src = -1;
  int ok = srcs[s].xml ? rb_open_xml(&rb, srcs[s].path, music_dir) : rb_open_pdb(&rb, srcs[s].path);
  if (!ok) {
    app_toast("no pude leer esa biblioteca de rekordbox");
    return;
  }
  rb_src = s;
  int missing = 0;
  for (int i = 0; i < rb.nt; i++) missing += !rb.t[i].path[0];
  if (missing) app_toast("%d pistas, %d sin archivo en la Brick", rb.nt, missing);
  else app_toast("%d pistas, %d playlists", rb.nt, rb.nl);
  show_rb(0, 0, 0);
}

static void rb_up(void) {
  if (rb_all || !rb_node) {
    if (rb_all) show_rb(0, 0, 0);
    else show_sources();
    return;
  }
  RbList *cur = rb_list(rb_node);
  uint32_t parent = cur ? cur->parent : 0;
  show_rb(parent, 0, rb_node);
}

// ---------------------------------------------------------------------------
// cargar
// ---------------------------------------------------------------------------

static int deck_free_to_load(int d) {
  if (E.deck[d].playing) {
    app_toast("el deck %c está sonando: páusalo para cargar", 'A' + d);
    return 0;
  }
  if (E.deck[d].load_state == TRACK_LOADING) {
    app_toast("el deck %c todavía está cargando", 'A' + d);
    return 0;
  }
  return 1;
}

static void activate(int d, int enter_only) {
  if (!n_items) return;
  Item *it = &items[sel];
  char full[1400];
  switch (it->kind) {
  case K_SRC_FILES:
    show_dir(dir_exists(music_dir) ? music_dir : "/", NULL);
    break;
  case K_SRC_RB:
    open_rb(it->ref);
    break;
  case K_SRC_RESCAN:
    scan_sources();
    show_sources();
    app_toast("%d bibliotecas de rekordbox", n_srcs);
    break;
  case K_DIR:
    snprintf(full, sizeof full, "%s%s%s", cur_dir, strcmp(cur_dir, "/") ? "/" : "", it->label);
    show_dir(full, NULL);
    break;
  case K_FILE:
    if (enter_only || !deck_free_to_load(d)) break;
    snprintf(full, sizeof full, "%s%s%s", cur_dir, strcmp(cur_dir, "/") ? "/" : "", it->label);
    deck_load_async(d, full, NULL);
    app_toast("cargando en deck %c", 'A' + d);
    app_close_menu();
    break;
  case K_RB_ALL:
    show_rb(0, 1, 0);
    break;
  case K_RB_FOLDER: case K_RB_LIST:
    show_rb(it->id, 0, 0);
    break;
  case K_RB_TRACK: {
    if (enter_only || !deck_free_to_load(d)) break;
    RbTrack *t = &rb.t[it->ref];
    if (!t->path[0] || !file_exists(t->path)) {
      app_toast("no encuentro el archivo de esta pista");
      break;
    }
    TrackMeta m;
    memset(&m, 0, sizeof m);
    snprintf(m.title, sizeof m.title, "%s", it->label);
    snprintf(m.anlz, sizeof m.anlz, "%s", t->anlz);
    m.grid_bpm = t->grid_bpm;
    m.grid_first = t->grid_first;
    m.cue = t->cue;
    deck_load_async(d, t->path, &m);
    app_toast("cargando en deck %c", 'A' + d);
    app_close_menu();
    break;
  }
  }
}

// ---------------------------------------------------------------------------
// interfaz pública
// ---------------------------------------------------------------------------

void lib_open(void) {
  if (!scanned) {
    scan_sources();
    show_sources();
  }
}

void lib_hold_scroll(int dir) {
  sel += dir;
  if (sel < 0) sel = 0;
  if (sel >= n_items) sel = n_items ? n_items - 1 : 0;
}

void lib_press(int b, int focus) {
  switch (b) {
  case BT_UP: if (sel > 0) sel--; break;
  case BT_DOWN: if (sel < n_items - 1) sel++; break;
  case BT_L2: lib_hold_scroll(-12); break;
  case BT_R2: lib_hold_scroll(12); break;
  case BT_A: activate(focus, 0); break;
  case BT_RIGHT: activate(focus, 1); break;
  case BT_X: activate(0, 0); break;
  case BT_Y: activate(1, 0); break;
  case BT_LEFT: case BT_B:
    if (view == V_FILES) {
      if (b == BT_B) show_sources();
      else dir_up();
    } else if (view == V_RB) {
      rb_up();
    }
    break;
  case BT_SELECT:
    if (view == V_FILES) {
      snprintf(music_dir, sizeof music_dir, "%s", cur_dir);
      app_cfg_save();
      app_toast("carpeta de música: %.60s", cur_dir);
    }
    break;
  }
}

void lib_draw(int focus) {
  ui_text_clip(24, 66, 2, view == V_RB ? L_ACC2 : L_DIM, crumb, SCREEN_W - 48);
  const int rows = 25, y0 = 98, rh = 24;
  if (sel < top) top = sel;
  if (sel >= top + rows) top = sel - rows + 1;
  if (!n_items) ui_text(40, y0, 2, L_DIM, "(vacío: B para volver)");
  for (int i = top; i < n_items && i < top + rows; i++) {
    Item *it = &items[i];
    int y = y0 + (i - top) * rh;
    if (i == sel) ui_fill(24, y - 3, SCREEN_W - 48, rh, L_SEL);
    SDL_Color c = L_DIM;
    const char *pre = "  ";
    switch (it->kind) {
    case K_DIR: case K_RB_FOLDER: c = L_ACC2; pre = "/ "; break;
    case K_RB_LIST: case K_RB_ALL: c = L_ACC2; pre = "= "; break;
    case K_SRC_RB: c = L_ACC; pre = "* "; break;
    case K_SRC_FILES: c = L_ACC2; pre = "/ "; break;
    default: c = i == sel ? L_TEXT : L_DIM; break;
    }
    if (it->missing) c = L_RED;
    char l[320];
    snprintf(l, sizeof l, "%s%s", pre, it->label);
    int rw = it->right[0] ? ui_text_w(2, it->right) + 16 : 0;
    ui_text_clip(36, y + 1, 2, c, l, SCREEN_W - 72 - rw);
    if (rw) ui_text(SCREEN_W - 36 - rw + 16, y + 1, 2, it->missing ? L_RED : L_DIM, it->right);
  }
  if (n_items > rows) {
    // barra de desplazamiento
    int h = rows * rh, bh = h * rows / n_items;
    if (bh < 12) bh = 12;
    int by = y0 + (h - bh) * top / (n_items - rows);
    ui_fill(SCREEN_W - 20, by, 4, bh, L_DIM);
  }
  ui_fill(0, SCREEN_H - 56, SCREEN_W, 56, L_PANEL);
  char b[200];
  snprintf(b, sizeof b, "A cargar en %c   X en A   Y en B   B atrás   L2/R2 página", 'A' + focus);
  ui_text(24, SCREEN_H - 48, 2, L_TEXT, b);
  ui_text(24, SCREEN_H - 24, 2, L_DIM,
          view == V_FILES ? "< carpeta superior   SELECT = carpeta de música   START cerrar"
                          : "START cerrar   L1/R1 pestaña");
}
