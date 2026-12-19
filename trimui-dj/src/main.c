// TORNA - reproductor de DJ de dos decks para la Trimui Brick (Knulli)
//
// main: ventana, controles, menú (biblioteca / salidas / ajustes),
// configuración y bucle principal.

#include "torna.h"

#include <dirent.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// estado de la app
// ---------------------------------------------------------------------------

enum { BT_UP, BT_DOWN, BT_LEFT, BT_RIGHT, BT_A, BT_B, BT_X, BT_Y, BT_L1, BT_R1,
       BT_L2, BT_R2, BT_SELECT, BT_START, BT_MENU, NBT };
static const char *BT_NAME[NBT] = {"ARRIBA", "ABAJO", "IZQUIERDA", "DERECHA", "A", "B", "X", "Y",
                                   "L1", "R1", "L2", "R2", "SELECT", "START", "MENU"};
static const char *BT_KEY[NBT] = {"up", "down", "left", "right", "a", "b", "x", "y",
                                  "l1", "r1", "l2", "r2", "select", "start", "menu"};

static int held[NBT];
static double held_since[NBT];
static double next_repeat[NBT];

static int focus = 0;
static int param_sel[2] = {P_HIGH, P_HIGH};
static int single_view = 0;
static int running = 1;
static double now_s;

static char base_dir[1024];
static char cfg_path[1100];
static char ctl_path[1100];
static char music_dir[1024];

static char toast_msg[200];
static double toast_until;

static void toast(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void toast(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(toast_msg, sizeof toast_msg, fmt, ap);
  va_end(ap);
  toast_until = now_s + 2.5;
}

// ---------------------------------------------------------------------------
// controles: teclado, mando (GameController) o botones aprendidos
// ---------------------------------------------------------------------------

// un control aprendido: tipo 'K' tecla, 'B' botón, 'H' hat, 'A' eje
typedef struct { char type; int idx; int val; } Bind;
static Bind learned[NBT];
static int have_learned = 0;

static SDL_GameController *pad;
static SDL_Joystick *joy;

static int default_key(SDL_Scancode sc) {
  switch (sc) {
  case SDL_SCANCODE_UP: return BT_UP;
  case SDL_SCANCODE_DOWN: return BT_DOWN;
  case SDL_SCANCODE_LEFT: return BT_LEFT;
  case SDL_SCANCODE_RIGHT: return BT_RIGHT;
  case SDL_SCANCODE_SPACE: case SDL_SCANCODE_A: return BT_A;
  case SDL_SCANCODE_B: case SDL_SCANCODE_Z: return BT_B;
  case SDL_SCANCODE_X: return BT_X;
  case SDL_SCANCODE_Y: return BT_Y;
  case SDL_SCANCODE_Q: return BT_L1;
  case SDL_SCANCODE_W: return BT_R1;
  case SDL_SCANCODE_1: return BT_L2;
  case SDL_SCANCODE_2: return BT_R2;
  case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: case SDL_SCANCODE_S: return BT_SELECT;
  case SDL_SCANCODE_RETURN: return BT_START;
  case SDL_SCANCODE_ESCAPE: return BT_MENU;
  default: return -1;
  }
}

static int pad_button(int b) {
  switch (b) {
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return BT_UP;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return BT_DOWN;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return BT_LEFT;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return BT_RIGHT;
  // la Brick tiene la disposición de Nintendo: A a la derecha, B abajo
  case SDL_CONTROLLER_BUTTON_A: return BT_B;
  case SDL_CONTROLLER_BUTTON_B: return BT_A;
  case SDL_CONTROLLER_BUTTON_X: return BT_Y;
  case SDL_CONTROLLER_BUTTON_Y: return BT_X;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return BT_L1;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return BT_R1;
  case SDL_CONTROLLER_BUTTON_BACK: return BT_SELECT;
  case SDL_CONTROLLER_BUTTON_START: return BT_START;
  case SDL_CONTROLLER_BUTTON_GUIDE: return BT_MENU;
  default: return -1;
  }
}

static void load_controls(void) {
  FILE *f = fopen(ctl_path, "r");
  have_learned = 0;
  memset(learned, 0, sizeof learned);
  if (!f) return;
  char line[128];
  while (fgets(line, sizeof line, f)) {
    char k[32], t;
    int idx, val;
    if (sscanf(line, "%31[^=]=%c:%d:%d", k, &t, &idx, &val) != 4) continue;
    for (int b = 0; b < NBT; b++)
      if (strcmp(k, BT_KEY[b]) == 0) {
        learned[b] = (Bind){t, idx, val};
        have_learned = 1;
      }
  }
  fclose(f);
}

static void save_controls(void) {
  FILE *f = fopen(ctl_path, "w");
  if (!f) return;
  fprintf(f, "# controles de TORNA (borra este archivo para volver a los de fábrica)\n");
  for (int b = 0; b < NBT; b++)
    if (learned[b].type) fprintf(f, "%s=%c:%d:%d\n", BT_KEY[b], learned[b].type, learned[b].idx, learned[b].val);
  fclose(f);
}

static int find_learned(char type, int idx, int val) {
  for (int b = 0; b < NBT; b++)
    if (learned[b].type == type && learned[b].idx == idx && (type == 'B' || type == 'K' || learned[b].val == val))
      return b;
  return -1;
}

// ---------------------------------------------------------------------------
// configuración
// ---------------------------------------------------------------------------

static void cfg_save(void) {
  FILE *f = fopen(cfg_path, "w");
  if (!f) return;
  fprintf(f, "s1_dev=%s\ns1_ch=%d\ns2_on=%d\ns2_dev=%s\ns2_ch=%d\n", E.out[0].name, E.out[0].want_ch,
          E.out[1].enabled, E.out[1].name, E.out[1].want_ch);
  fprintf(f, "a_out=%d\na_route=%d\nb_out=%d\nb_route=%d\n", E.deck[0].out, E.deck[0].route, E.deck[1].out,
          E.deck[1].route);
  fprintf(f, "pitch_range=%g\nbuffer=%d\nmaster=%g\nview=%d\nmusic_dir=%s\n", E.pitch_range, E.buffer, E.master,
          single_view, music_dir);
  fclose(f);
}

static void cfg_load(void) {
  FILE *f = fopen(cfg_path, "r");
  if (!f) return;
  char line[1200];
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    char *eq = strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    const char *k = line, *v = eq + 1;
    if (!strcmp(k, "s1_dev")) snprintf(E.out[0].name, sizeof E.out[0].name, "%s", v);
    else if (!strcmp(k, "s1_ch")) E.out[0].want_ch = atoi(v);
    else if (!strcmp(k, "s2_on")) E.out[1].enabled = atoi(v);
    else if (!strcmp(k, "s2_dev")) snprintf(E.out[1].name, sizeof E.out[1].name, "%s", v);
    else if (!strcmp(k, "s2_ch")) E.out[1].want_ch = atoi(v);
    else if (!strcmp(k, "a_out")) E.deck[0].out = atoi(v) & 1;
    else if (!strcmp(k, "a_route")) E.deck[0].route = atoi(v);
    else if (!strcmp(k, "b_out")) E.deck[1].out = atoi(v) & 1;
    else if (!strcmp(k, "b_route")) E.deck[1].route = atoi(v);
    else if (!strcmp(k, "pitch_range")) E.pitch_range = (float)atof(v);
    else if (!strcmp(k, "buffer")) E.buffer = atoi(v);
    else if (!strcmp(k, "master")) E.master = (float)atof(v);
    else if (!strcmp(k, "view")) single_view = atoi(v) ? 1 : 0;
    else if (!strcmp(k, "music_dir")) snprintf(music_dir, sizeof music_dir, "%s", v);
  }
  fclose(f);
  for (int d = 0; d < 2; d++)
    if (E.deck[d].route < 0 || E.deck[d].route >= ROUTES) E.deck[d].route = ROUTE_12;
  if (E.pitch_range != 8 && E.pitch_range != 16 && E.pitch_range != 50) E.pitch_range = 8;
  if (E.buffer < 128 || E.buffer > 4096) E.buffer = 1024;
  if (E.master < 0 || E.master > 1.5f) E.master = 1;
}

// ---------------------------------------------------------------------------
// menú
// ---------------------------------------------------------------------------

enum { TAB_LIB, TAB_OUT, TAB_SET, NTABS };
static const char *TAB_NAME[NTABS] = {"BIBLIOTECA", "SALIDAS", "AJUSTES"};
static int menu_open = 0, menu_tab = TAB_LIB;
static int out_sel = 0, set_sel = 0, quit_armed = 0;

typedef struct { char name[256]; int dir; } Entry;
static Entry *entries;
static int n_entries, lib_sel, lib_top;
static char lib_dir[1024];

static int has_audio_ext(const char *n) {
  size_t l = strlen(n);
  return (l > 4 && (!strcasecmp(n + l - 4, ".wav") || !strcasecmp(n + l - 4, ".mp3")));
}

static int entry_cmp(const void *a, const void *b) {
  const Entry *x = a, *y = b;
  if (x->dir != y->dir) return y->dir - x->dir;
  return strcasecmp(x->name, y->name);
}

static void lib_scan(const char *dir) {
  free(entries);
  entries = NULL;
  n_entries = 0;
  lib_sel = lib_top = 0;
  snprintf(lib_dir, sizeof lib_dir, "%s", dir);
  DIR *dp = opendir(dir);
  if (!dp) return;
  int cap = 0;
  struct dirent *de;
  while ((de = readdir(dp))) {
    if (de->d_name[0] == '.') continue;
    char full[1400];
    snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
    struct stat st;
    if (stat(full, &st) != 0) continue;
    int isdir = S_ISDIR(st.st_mode);
    if (!isdir && !has_audio_ext(de->d_name)) continue;
    if (n_entries == cap) {
      cap = cap ? cap * 2 : 64;
      Entry *ne = realloc(entries, cap * sizeof(Entry));
      if (!ne) break;
      entries = ne;
    }
    snprintf(entries[n_entries].name, sizeof entries[n_entries].name, "%s", de->d_name);
    entries[n_entries].dir = isdir;
    n_entries++;
  }
  closedir(dp);
  if (n_entries) qsort(entries, n_entries, sizeof(Entry), entry_cmp);
}

static void lib_parent(void) {
  char d[1024];
  snprintf(d, sizeof d, "%s", lib_dir);
  char *s = strrchr(d, '/');
  if (!s) return;
  char prev[256];
  snprintf(prev, sizeof prev, "%s", s + 1);
  if (s == d) d[1] = 0;
  else *s = 0;
  lib_scan(d);
  for (int i = 0; i < n_entries; i++)
    if (!strcmp(entries[i].name, prev)) lib_sel = i;
}

static void load_into(int d) {
  if (!n_entries) return;
  Entry *e = &entries[lib_sel];
  char full[1400];
  snprintf(full, sizeof full, "%s%s%s", lib_dir, strcmp(lib_dir, "/") ? "/" : "", e->name);
  if (e->dir) { lib_scan(full); return; }
  if (E.deck[d].playing) {
    toast("el deck %c está sonando: páusalo para cargar", 'A' + d);
    return;
  }
  if (E.deck[d].load_state == TRACK_LOADING) {
    toast("el deck %c todavía está cargando", 'A' + d);
    return;
  }
  deck_load_async(d, full);
  snprintf(music_dir, sizeof music_dir, "%s", lib_dir);
  cfg_save();
  toast("cargando en deck %c", 'A' + d);
  menu_open = 0;
}

// lista de dispositivos de salida (índice 0 = predeterminado)
static char dev_names[16][256];
static int n_devs;

static void scan_devices(void) {
  n_devs = 0;
  snprintf(dev_names[n_devs++], 256, "%s", "");
  int n = SDL_GetNumAudioDevices(0);
  for (int i = 0; i < n && n_devs < 16; i++) {
    const char *nm = SDL_GetAudioDeviceName(i, 0);
    if (nm) snprintf(dev_names[n_devs++], 256, "%s", nm);
  }
}

static int dev_index(const char *name) {
  for (int i = 0; i < n_devs; i++)
    if (!strcmp(dev_names[i], name)) return i;
  return 0;
}

static void reopen_audio(void) {
  engine_open_all();
  cfg_save();
}

static const int CH_CHOICES[5] = {0, 2, 4, 6, 8};

static int ch_index(int v) {
  for (int i = 0; i < 5; i++)
    if (CH_CHOICES[i] == v) return i;
  return 0;
}

// configuraciones típicas
enum { PRE_MIX, PRE_SPLIT, PRE_USB4, PRE_TWO, NPRE };
static const char *PRE_NAME[NPRE] = {"mezcla interna (crossfader)", "jack: A izq / B der (cable Y)",
                                     "USB 4 canales: A 1-2 / B 3-4", "dos salidas: A S1 / B S2"};
static int preset_sel = 0;

static void apply_preset(int p) {
  engine_lock();
  E.deck[0].out = E.deck[1].out = 0;
  switch (p) {
  case PRE_MIX: E.deck[0].route = E.deck[1].route = ROUTE_12; break;
  case PRE_SPLIT: E.deck[0].route = ROUTE_1; E.deck[1].route = ROUTE_2; break;
  case PRE_USB4: E.deck[0].route = ROUTE_12; E.deck[1].route = ROUTE_34; break;
  default:
    E.deck[0].route = E.deck[1].route = ROUTE_12;
    E.deck[1].out = 1;
    break;
  }
  engine_unlock();
  int reopen = 0;
  if (p == PRE_USB4 && E.out[0].want_ch != 4) { E.out[0].want_ch = 4; reopen = 1; }
  if (p == PRE_TWO && !E.out[1].enabled) { E.out[1].enabled = 1; reopen = 1; }
  if (reopen) reopen_audio();
  else cfg_save();
  if (p == PRE_TWO && !E.out[1].name[0]) toast("elige el dispositivo de S2 (abajo)");
  else toast("ruteo: %s", PRE_NAME[p]);
}

enum { O_S1DEV, O_S1CH, O_S2ON, O_S2DEV, O_S2CH, O_AOUT, O_AROUTE, O_BOUT, O_BROUTE, O_PRESET, NOUT };
enum { S_PITCH, S_BUFFER, S_MASTER, S_VIEW, S_LEARN, S_QUIT, NSET };

static void out_change(int dir) {
  switch (out_sel) {
  case O_S1DEV: case O_S2DEV: {
    Output *op = &E.out[out_sel == O_S1DEV ? 0 : 1];
    int i = (dev_index(op->name) + dir + n_devs) % n_devs;
    snprintf(op->name, sizeof op->name, "%s", dev_names[i]);
    if (out_sel == O_S2DEV) op->enabled = 1;
    reopen_audio();
    break;
  }
  case O_S1CH: case O_S2CH: {
    Output *op = &E.out[out_sel == O_S1CH ? 0 : 1];
    op->want_ch = CH_CHOICES[(ch_index(op->want_ch) + dir + 5) % 5];
    reopen_audio();
    break;
  }
  case O_S2ON:
    E.out[1].enabled = !E.out[1].enabled;
    reopen_audio();
    break;
  case O_AOUT: case O_BOUT: {
    int d = out_sel == O_AOUT ? 0 : 1;
    engine_lock();
    E.deck[d].out ^= 1;
    engine_unlock();
    if (E.deck[d].out == 1 && !E.out[1].enabled) toast("activa la salida 2 para usarla");
    cfg_save();
    break;
  }
  case O_AROUTE: case O_BROUTE: {
    int d = out_sel == O_AROUTE ? 0 : 1;
    engine_lock();
    E.deck[d].route = (E.deck[d].route + dir + ROUTES) % ROUTES;
    engine_unlock();
    cfg_save();
    break;
  }
  case O_PRESET:
    preset_sel = (preset_sel + dir + NPRE) % NPRE;
    break;
  }
}

static void learn_start(void);

static void set_change(int dir, int activate) {
  quit_armed = set_sel == S_QUIT ? quit_armed : 0;
  switch (set_sel) {
  case S_PITCH: {
    static const float pr[3] = {8, 16, 50};
    int i = E.pitch_range == 8 ? 0 : E.pitch_range == 16 ? 1 : 2;
    E.pitch_range = pr[(i + dir + 3) % 3];
    break;
  }
  case S_BUFFER: {
    static const int bs[4] = {256, 512, 1024, 2048};
    int i = 0;
    for (int k = 0; k < 4; k++)
      if (bs[k] == E.buffer) i = k;
    E.buffer = bs[(i + dir + 4) % 4];
    reopen_audio();
    break;
  }
  case S_MASTER:
    E.master += dir * 0.05f;
    if (E.master < 0) E.master = 0;
    if (E.master > 1.5f) E.master = 1.5f;
    break;
  case S_VIEW: single_view = !single_view; break;
  case S_LEARN: if (activate) learn_start(); break;
  case S_QUIT:
    if (activate) {
      if (quit_armed) running = 0;
      else { quit_armed = 1; toast("pulsa A otra vez para salir"); }
    }
    break;
  }
  cfg_save();
}

// ---------------------------------------------------------------------------
// aprender botones
// ---------------------------------------------------------------------------

static int learning = 0, learn_step = 0;
static double learn_t0;
static Bind learn_new[NBT];

static void learn_start(void) {
  learning = 1;
  learn_step = 0;
  learn_t0 = now_s;
  memset(learn_new, 0, sizeof learn_new);
  menu_open = 0;
}

static void learn_take(Bind b) {
  // no repetir un control ya usado
  for (int i = 0; i < learn_step; i++)
    if (learn_new[i].type == b.type && learn_new[i].idx == b.idx && learn_new[i].val == b.val) return;
  learn_new[learn_step++] = b;
  learn_t0 = now_s;
  if (learn_step >= NBT) {
    memcpy(learned, learn_new, sizeof learned);
    have_learned = 1;
    save_controls();
    learning = 0;
    toast("controles guardados");
  }
}

static void learn_tick(void) {
  if (now_s - learn_t0 > 6) {
    // este botón no existe en el mando: se salta
    learn_new[learn_step++] = (Bind){0, 0, 0};
    learn_t0 = now_s;
    if (learn_step >= NBT) learn_take((Bind){'-', -1, -1});
  }
}

// ---------------------------------------------------------------------------
// acciones en la pantalla principal
// ---------------------------------------------------------------------------

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

// paso con "tope" en el centro para volver fácil a 0
static float step_detent(float v, float st, float lo, float hi) {
  float nv = clampf(v + st, lo, hi);
  if ((v < 0 && nv > 0) || (v > 0 && nv < 0)) nv = 0;
  if (fabsf(nv) < 1e-4f) nv = 0;
  return nv;
}

static void adjust_param(int d, int dir, float accel) {
  Deck *dk = &E.deck[d];
  float st = 0.05f * dir * accel;
  switch (param_sel[d]) {
  case P_GAIN: dk->gain = step_detent(dk->gain, st, -1, 1); break;
  case P_HIGH: case P_MID: case P_LOW: {
    float *e = &dk->eq[param_sel[d] - P_HIGH];
    *e = step_detent(*e, st, -1, 1);
    break;
  }
  case P_FILTER: dk->filter = step_detent(dk->filter, 0.04f * dir * accel, -1, 1); break;
  case P_PITCH:
    if (dk->sync) {
      dk->sync = 0;
      toast("SYNC desactivado en el deck %c", 'A' + d);
    }
    dk->pitch = step_detent(dk->pitch, 0.05f * dir * accel, -E.pitch_range, E.pitch_range);
    break;
  case P_LOOP: {
    int i = dk->loop_idx + dir;
    if (i < 0) i = 0;
    if (i >= LOOP_LENS) i = LOOP_LENS - 1;
    dk->loop_idx = i;
    if (dk->loop_on && dk->track) {
      dk->loop_out = dk->loop_in + LOOP_BEATS[i] * deck_beat_len(dk);
      if (dk->pos >= dk->loop_out) dk->pos = dk->loop_in + fmod(dk->pos - dk->loop_in, dk->loop_out - dk->loop_in);
    }
    break;
  }
  }
}

static void press_main(int b) {
  int shift = held[BT_SELECT];
  Deck *dk = &E.deck[focus];
  switch (b) {
  case BT_L1: if (!shift) focus = 0; break;
  case BT_R1: if (!shift) focus = 1; break;
  case BT_A:
    if (shift) { single_view = !single_view; cfg_save(); break; }
    if (!dk->track) { toast("deck %c vacío: START para cargar", 'A' + focus); break; }
    if (dk->preview) { dk->preview = 0; break; }
    if (!dk->playing && dk->sync) deck_sync_to(focus);
    if (!dk->playing && dk->pos >= dk->track->frames) dk->pos = dk->cue;
    dk->playing = !dk->playing;
    break;
  case BT_B:
    if (!dk->track) break;
    if (shift) {
      if (dk->track->bpm > 0) {
        dk->track->first_beat = fmod(dk->pos, deck_beat_len(dk));
        toast("rejilla: golpe en la posición actual");
      }
      break;
    }
    if (dk->playing && !dk->preview) {
      dk->playing = 0;
      dk->pos = dk->cue;
    } else if (!dk->playing) {
      dk->cue = dk->pos;
      dk->preview = 1;
      dk->playing = 1;
    }
    break;
  case BT_X:
    if (!dk->track) break;
    if (shift) {
      if (dk->track->bpm > 0 && dk->track->bpm / 2 >= 40) dk->track->bpm /= 2;
      break;
    }
    if (!E.deck[1 - focus].track || dk->track->bpm <= 0 || E.deck[1 - focus].track->bpm <= 0) {
      toast("SYNC necesita los dos decks cargados con BPM");
      break;
    }
    dk->sync = !dk->sync;
    if (dk->sync) {
      E.deck[1 - focus].sync = 0;  // el otro deck pasa a ser el maestro
      deck_sync_to(focus);
    }
    break;
  case BT_Y:
    if (!dk->track) break;
    if (shift) {
      if (dk->track->bpm > 0 && dk->track->bpm * 2 <= 400) {
        double bl = deck_beat_len(dk);
        dk->track->bpm *= 2;
        (void)bl;
      }
      break;
    }
    deck_set_loop(focus, !dk->loop_on);
    break;
  case BT_L2: case BT_R2:
    if (shift) {
      float beats = LOOP_BEATS[dk->loop_idx] < 1 ? 1 : LOOP_BEATS[dk->loop_idx];
      deck_beat_jump(focus, b == BT_L2 ? -beats : beats);
    }
    break;
  case BT_LEFT: if (!shift) param_sel[focus] = (param_sel[focus] + NPARAMS - 1) % NPARAMS; break;
  case BT_RIGHT: if (!shift) param_sel[focus] = (param_sel[focus] + 1) % NPARAMS; break;
  case BT_UP: case BT_DOWN:
    if (shift) E.master = clampf(E.master + (b == BT_UP ? 0.05f : -0.05f), 0, 1.5f);
    else adjust_param(focus, b == BT_UP ? 1 : -1, 1);
    break;
  case BT_START: case BT_MENU:
    menu_open = 1;
    scan_devices();
    if (menu_tab == TAB_LIB && !n_entries) lib_scan(lib_dir[0] ? lib_dir : music_dir);
    break;
  }
}

static void release_main(int b) {
  Deck *dk = &E.deck[focus];
  if (b == BT_B && dk->preview) {
    dk->preview = 0;
    dk->playing = 0;
    dk->pos = dk->cue;
  }
  if (b == BT_L2 || b == BT_R2) {
    E.deck[0].bend = E.deck[1].bend = 0;
  }
  if (b == BT_SELECT) cfg_save();
}

// acciones continuas mientras se mantiene un botón
static void hold_main(double dt) {
  int shift = held[BT_SELECT];
  Deck *dk = &E.deck[focus];
  // crossfader con SELECT + izquierda/derecha
  if (shift && (held[BT_LEFT] || held[BT_RIGHT])) {
    float dir = held[BT_RIGHT] ? 1.0f : -1.0f;
    E.xfader = clampf(E.xfader + dir * (float)dt * 2.2f, -1, 1);
    if (fabsf(E.xfader) < 0.03f && fabsf(E.xfader - dir * (float)dt * 2.2f) > 0.03f) E.xfader = 0;
  }
  // nudge / scrub con L2 / R2
  if (!shift && (held[BT_L2] || held[BT_R2]) && dk->track) {
    int dir = held[BT_R2] ? 1 : -1;
    double t = now_s - held_since[dir > 0 ? BT_R2 : BT_L2];
    if (dk->playing) {
      dk->bend = (float)(dir * (1.5 + 4.0 * fmin(1.0, t / 1.5)));
    } else {
      double speed = 0.25 + 6.0 * fmin(1.0, t / 2.0) * fmin(1.0, t / 2.0);  // segundos de audio por segundo
      dk->pos += dir * speed * dt * dk->track->srate;
      if (dk->pos < 0) dk->pos = 0;
      if (dk->pos > dk->track->frames - 1) dk->pos = (double)dk->track->frames - 1;
    }
  }
  // repetición de arriba/abajo con aceleración
  for (int b = BT_UP; b <= BT_DOWN; b++) {
    if (!held[b] || shift) continue;
    if (now_s >= next_repeat[b]) {
      double t = now_s - held_since[b];
      float accel = t > 1.5 ? 4.0f : 1.0f;
      adjust_param(focus, b == BT_UP ? 1 : -1, accel);
      next_repeat[b] = now_s + 0.05;
    }
  }
}

// ---------------------------------------------------------------------------
// menú: entrada y dibujo
// ---------------------------------------------------------------------------

static void press_menu(int b) {
  if (b == BT_START || b == BT_MENU || (b == BT_B && menu_tab != TAB_LIB)) {
    menu_open = 0;
    cfg_save();
    return;
  }
  if (b == BT_L1) { menu_tab = (menu_tab + NTABS - 1) % NTABS; if (menu_tab == TAB_OUT) scan_devices(); return; }
  if (b == BT_R1) { menu_tab = (menu_tab + 1) % NTABS; if (menu_tab == TAB_OUT) scan_devices(); return; }
  if (menu_tab == TAB_LIB) {
    switch (b) {
    case BT_UP: if (lib_sel > 0) lib_sel--; break;
    case BT_DOWN: if (lib_sel < n_entries - 1) lib_sel++; break;
    case BT_L2: lib_sel = lib_sel > 10 ? lib_sel - 10 : 0; break;
    case BT_R2: lib_sel = lib_sel + 10 < n_entries ? lib_sel + 10 : (n_entries ? n_entries - 1 : 0); break;
    case BT_LEFT: case BT_B: lib_parent(); break;
    case BT_RIGHT:
      if (n_entries && entries[lib_sel].dir) load_into(focus);
      break;
    case BT_A: load_into(focus); break;
    case BT_X: load_into(0); break;
    case BT_Y: load_into(1); break;
    case BT_SELECT: lib_scan(music_dir); break;
    }
  } else if (menu_tab == TAB_OUT) {
    switch (b) {
    case BT_UP: out_sel = (out_sel + NOUT - 1) % NOUT; break;
    case BT_DOWN: out_sel = (out_sel + 1) % NOUT; break;
    case BT_LEFT: out_change(-1); break;
    case BT_RIGHT: out_change(1); break;
    case BT_A: if (out_sel == O_PRESET) apply_preset(preset_sel); else if (out_sel == O_S2ON) out_change(1); break;
    case BT_X: scan_devices(); reopen_audio(); toast("dispositivos actualizados"); break;
    }
  } else {
    switch (b) {
    case BT_UP: set_sel = (set_sel + NSET - 1) % NSET; quit_armed = 0; break;
    case BT_DOWN: set_sel = (set_sel + 1) % NSET; quit_armed = 0; break;
    case BT_LEFT: if (set_sel < S_LEARN) set_change(-1, 0); break;
    case BT_RIGHT: if (set_sel < S_LEARN) set_change(1, 0); break;
    case BT_A: set_change(1, 1); break;
    }
  }
}

static void menu_hold(void) {
  if (menu_tab != TAB_LIB) return;
  for (int b = BT_UP; b <= BT_DOWN; b++) {
    if (!held[b] || now_s < next_repeat[b]) continue;
    if (now_s - held_since[b] < 0.35) continue;
    if (b == BT_UP && lib_sel > 0) lib_sel--;
    if (b == BT_DOWN && lib_sel < n_entries - 1) lib_sel++;
    next_repeat[b] = now_s + 0.045;
  }
}

static const SDL_Color M_BG = {16, 17, 21, 245}, M_PANEL = {28, 31, 38, 255}, M_TEXT = {236, 233, 226, 255},
                       M_DIM = {128, 134, 145, 255}, M_ACC = {255, 159, 28, 255}, M_ACC2 = {46, 196, 182, 255},
                       M_RED = {255, 77, 77, 255}, M_SEL = {48, 52, 62, 255};

static void row(int y, int sel, const char *label, const char *value, SDL_Color vc) {
  if (sel) ui_fill(24, y - 4, SCREEN_W - 48, 30, M_SEL);
  ui_text(40, y, 2, sel ? M_ACC : M_DIM, label);
  char v[300];
  snprintf(v, sizeof v, sel ? "< %s >" : "%s", value);
  ui_text(420, y, 2, vc, v);
}

static void draw_menu(void) {
  ui_fill(0, 0, SCREEN_W, SCREEN_H, M_BG);
  // pestañas
  int x = 24;
  for (int t = 0; t < NTABS; t++) {
    int w = ui_text_w(2, TAB_NAME[t]) + 32;
    ui_fill(x, 16, w, 34, t == menu_tab ? M_ACC : M_PANEL);
    ui_text(x + 16, 25, 2, t == menu_tab ? M_BG : M_DIM, TAB_NAME[t]);
    x += w + 8;
  }
  ui_text(x + 8, 25, 2, M_DIM, "L1/R1 pestaña");
  char b[1400];

  if (menu_tab == TAB_LIB) {
    snprintf(b, sizeof b, "%s", lib_dir);
    ui_text(24, 66, 2, M_DIM, b);
    const int rows = 26, y0 = 96, rh = 24;
    if (lib_sel < lib_top) lib_top = lib_sel;
    if (lib_sel >= lib_top + rows) lib_top = lib_sel - rows + 1;
    if (!n_entries) ui_text(40, y0, 2, M_DIM, "(sin WAV/MP3 aquí. izquierda = carpeta superior)");
    for (int i = lib_top; i < n_entries && i < lib_top + rows; i++) {
      int y = y0 + (i - lib_top) * rh;
      if (i == lib_sel) ui_fill(24, y - 3, SCREEN_W - 48, rh, M_SEL);
      snprintf(b, sizeof b, "%s%.58s", entries[i].dir ? "/" : " ", entries[i].name);
      ui_text(36, y + 1, 2, entries[i].dir ? M_ACC2 : (i == lib_sel ? M_TEXT : M_DIM), b);
    }
    ui_fill(0, SCREEN_H - 56, SCREEN_W, 56, M_PANEL);
    snprintf(b, sizeof b, "A cargar en deck %c   X en A   Y en B   < atrás   L2/R2 página", 'A' + focus);
    ui_text(24, SCREEN_H - 48, 2, M_TEXT, b);
    ui_text(24, SCREEN_H - 24, 2, M_DIM, "SELECT carpeta de música   START cerrar");
  } else if (menu_tab == TAB_OUT) {
    const char *chn[5] = {"automático", "2", "4", "6", "8"};
    int y = 76, rh = 40;
    for (int o = 0; o < 2; o++) {
      Output *op = &E.out[o];
      if (o == 1) {
        row(y, out_sel == O_S2ON, "SALIDA 2", op->enabled ? "activada" : "apagada", M_TEXT);
        y += rh;
      }
      snprintf(b, sizeof b, "%.40s", op->name[0] ? op->name : "predeterminado");
      row(y, out_sel == (o ? O_S2DEV : O_S1DEV), o ? "S2 dispositivo" : "S1 dispositivo", b,
          o && !op->enabled ? M_DIM : M_TEXT);
      y += rh;
      row(y, out_sel == (o ? O_S2CH : O_S1CH), o ? "S2 canales" : "S1 canales", chn[ch_index(op->want_ch)],
          o && !op->enabled ? M_DIM : M_TEXT);
      y += rh - 8;
      if (op->id) snprintf(b, sizeof b, "abierto: %d canales, %d Hz %.12s", op->channels, op->srate, op->status);
      else if (o == 1 && !op->enabled) b[0] = 0;
      else snprintf(b, sizeof b, "cerrado: %.27s", op->status);
      ui_text(420, y, 2, op->id ? M_DIM : M_RED, b);
      y += rh - 4;
    }
    y += 6;
    for (int d = 0; d < 2; d++) {
      Deck *dk = &E.deck[d];
      snprintf(b, sizeof b, "S%d%s", dk->out + 1, dk->out == 1 && !E.out[1].enabled ? " (apagada: va a S1)" : "");
      row(y, out_sel == (d ? O_BOUT : O_AOUT), d ? "DECK B salida" : "DECK A salida", b, d ? M_ACC2 : M_ACC);
      y += rh;
      int o = deck_out(d);
      int ok = route_min_channels(dk->route) <= E.out[o].channels;
      snprintf(b, sizeof b, "%s%s", ROUTE_NAME[dk->route], ok ? "" : "  (no existe en el dispositivo)");
      row(y, out_sel == (d ? O_BROUTE : O_AROUTE), d ? "DECK B canales" : "DECK A canales", b,
          ok ? (d ? M_ACC2 : M_ACC) : M_RED);
      y += rh;
    }
    y += 6;
    row(y, out_sel == O_PRESET, "PRESET (A aplica)", PRE_NAME[preset_sel], M_TEXT);
    y += rh + 4;
    ui_text(40, y, 2, decks_share_bus() ? M_ACC : M_ACC2,
            decks_share_bus() ? "A y B comparten salida: el crossfader de TORNA mezcla."
                              : "A y B separados: mezcla en tu mixer.");
    ui_fill(0, SCREEN_H - 56, SCREEN_W, 56, M_PANEL);
    ui_text(24, SCREEN_H - 48, 2, M_TEXT, "^v elegir   <> cambiar   X buscar dispositivos de nuevo");
    ui_text(24, SCREEN_H - 24, 2, M_DIM, "USB: conecta la interfaz antes de abrir TORNA o pulsa X");
  } else {
    int y = 80, rh = 44;
    snprintf(b, sizeof b, "+/- %g %%", E.pitch_range);
    row(y, set_sel == S_PITCH, "RANGO DE PITCH", b, M_TEXT); y += rh;
    snprintf(b, sizeof b, "%d muestras", E.buffer);
    row(y, set_sel == S_BUFFER, "BUFFER DE AUDIO", b, M_TEXT); y += rh;
    snprintf(b, sizeof b, "%d", (int)(E.master * 100 + 0.5f));
    row(y, set_sel == S_MASTER, "VOLUMEN MASTER", b, M_TEXT); y += rh;
    row(y, set_sel == S_VIEW, "VISTA", single_view ? "un deck grande" : "dos decks", M_TEXT); y += rh;
    row(y, set_sel == S_LEARN, "APRENDER BOTONES", "pulsa A", M_TEXT); y += rh;
    row(y, set_sel == S_QUIT, "SALIR DE TORNA", quit_armed ? "pulsa A otra vez" : "pulsa A",
        quit_armed ? M_RED : M_TEXT);
    y += rh + 20;
    ui_text(40, y, 2, M_DIM, "TORNA " TORNA_VERSION " - reproductor de DJ de dos decks");
    snprintf(b, sizeof b, "config: %.70s", cfg_path);
    ui_text(40, y + 26, 2, M_DIM, b);
    ui_fill(0, SCREEN_H - 56, SCREEN_W, 56, M_PANEL);
    ui_text(24, SCREEN_H - 48, 2, M_TEXT, "^v elegir   <> cambiar   A activar   B/START cerrar");
  }
}

static void draw_learn(void) {
  ui_fill(0, 0, SCREEN_W, SCREEN_H, M_BG);
  ui_text(40, 60, 3, M_ACC, "APRENDER BOTONES");
  char b[128];
  snprintf(b, sizeof b, "pulsa:  %s", learn_step < NBT ? BT_NAME[learn_step] : "");
  ui_text(40, 200, 4, M_TEXT, b);
  snprintf(b, sizeof b, "(%d de %d)  si no tienes ese botón, espera %d s", learn_step + 1, NBT,
           (int)(6 - (now_s - learn_t0)) + 1);
  ui_text(40, 270, 2, M_DIM, b);
}

static void draw_toast(void) {
  if (now_s > toast_until || !toast_msg[0]) return;
  int w = ui_text_w(2, toast_msg) + 32;
  int x = (SCREEN_W - w) / 2, y = SCREEN_H - 90;
  SDL_Color bg = {255, 159, 28, 235}, fg = {12, 13, 16, 255};
  ui_fill(x, y, w, 34, bg);
  ui_text(x + 16, y + 9, 2, fg, toast_msg);
}

// ---------------------------------------------------------------------------
// eventos
// ---------------------------------------------------------------------------

static void on_button(int b, int down) {
  if (b < 0 || b >= NBT) return;
  if (down) {
    if (held[b]) return;
    held[b] = 1;
    held_since[b] = now_s;
    next_repeat[b] = now_s + 0.35;
    if (menu_open) {
      // sin candado: el menú puede cerrar y reabrir los dispositivos de audio
      press_menu(b);
    } else {
      engine_lock();
      press_main(b);
      engine_unlock();
    }
  } else {
    if (!held[b]) return;
    held[b] = 0;
    engine_lock();
    if (!menu_open) release_main(b);
    else if (b == BT_L2 || b == BT_R2) E.deck[0].bend = E.deck[1].bend = 0;
    engine_unlock();
  }
}

static int axis_state[16];

static void handle_event(SDL_Event *ev) {
  switch (ev->type) {
  case SDL_QUIT: running = 0; break;
  case SDL_KEYDOWN: case SDL_KEYUP: {
    if (ev->key.repeat) break;
    int sc = ev->key.keysym.scancode;
    if (learning) {
      if (ev->type == SDL_KEYDOWN) learn_take((Bind){'K', sc, 0});
      break;
    }
    int b = have_learned ? find_learned('K', sc, 0) : -1;
    if (b < 0) b = default_key(sc);
    on_button(b, ev->type == SDL_KEYDOWN);
    break;
  }
  case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
    if (learning) {
      if (ev->type == SDL_JOYBUTTONDOWN) learn_take((Bind){'B', ev->jbutton.button, 0});
      break;
    }
    if (have_learned) on_button(find_learned('B', ev->jbutton.button, 0), ev->type == SDL_JOYBUTTONDOWN);
    break;
  case SDL_JOYHATMOTION: {
    int v = ev->jhat.value;
    if (learning) {
      if (v) learn_take((Bind){'H', ev->jhat.hat, v});
      break;
    }
    if (!have_learned && pad) break;
    static const int dirs[4] = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};
    for (int i = 0; i < 4; i++) {
      int b = have_learned ? find_learned('H', ev->jhat.hat, dirs[i]) : BT_UP + i;
      on_button(b, (v & dirs[i]) != 0);
    }
    break;
  }
  case SDL_JOYAXISMOTION: {
    int a = ev->jaxis.axis, v = ev->jaxis.value;
    if (a >= 16) break;
    int st = v > 16000 ? 1 : v < -16000 ? -1 : 0;
    int prev = axis_state[a];
    axis_state[a] = st;
    if (learning) {
      if (st && st != prev) learn_take((Bind){'A', a, st});
      break;
    }
    if (!have_learned) break;
    if (prev && prev != st) on_button(find_learned('A', a, prev), 0);
    if (st && st != prev) on_button(find_learned('A', a, st), 1);
    break;
  }
  case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
    if (learning || have_learned) break;
    on_button(pad_button(ev->cbutton.button), ev->type == SDL_CONTROLLERBUTTONDOWN);
    break;
  case SDL_CONTROLLERAXISMOTION:
    if (learning || have_learned) break;
    if (ev->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) on_button(BT_L2, ev->caxis.value > 12000);
    if (ev->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) on_button(BT_R2, ev->caxis.value > 12000);
    break;
  case SDL_JOYDEVICEADDED:
    if (!joy) {
      int i = ev->jdevice.which;
      if (SDL_IsGameController(i)) {
        pad = SDL_GameControllerOpen(i);
        joy = pad ? SDL_GameControllerGetJoystick(pad) : NULL;
      } else {
        joy = SDL_JoystickOpen(i);
        if (joy && !have_learned) learn_start();
      }
    }
    break;
  case SDL_AUDIODEVICEADDED: case SDL_AUDIODEVICEREMOVED:
    if (!ev->adevice.iscapture) scan_devices();
    break;
  }
}

// ---------------------------------------------------------------------------
// arranque
// ---------------------------------------------------------------------------

static int dir_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static void pick_music_dir(void) {
  if (music_dir[0] && dir_exists(music_dir)) return;
  char cand[6][1024];
  int n = 0;
  snprintf(cand[n++], 1024, "/userdata/music");
  snprintf(cand[n++], 1024, "/userdata/roms/music");
  snprintf(cand[n++], 1024, "/mnt/SDCARD/Music");
  snprintf(cand[n++], 1024, "%smusic", base_dir);
  snprintf(cand[n++], 1024, "%s", getenv("HOME") ? getenv("HOME") : "/");
  snprintf(cand[n++], 1024, "/");
  for (int i = 0; i < n; i++)
    if (dir_exists(cand[i])) {
      snprintf(music_dir, sizeof music_dir, "%s", cand[i]);
      size_t l = strlen(music_dir);
      if (l > 1 && music_dir[l - 1] == '/') music_dir[l - 1] = 0;
      return;
    }
}

static void save_shot(const char *path) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
  if (!s) return;
  SDL_RenderReadPixels(R, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
  SDL_SaveBMP(s, path);
  SDL_FreeSurface(s);
}

int main(int argc, char **argv) {
  const char *load_a = NULL, *load_b = NULL, *shot = NULL;
  int windowed = getenv("TORNA_WINDOW") != NULL, frames_limit = 0, autoplay = 0, open_menu = -1, do_sync = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--window")) windowed = 1;
    else if (!strcmp(argv[i], "--load-a") && i + 1 < argc) load_a = argv[++i];
    else if (!strcmp(argv[i], "--load-b") && i + 1 < argc) load_b = argv[++i];
    else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
    else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames_limit = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--play")) autoplay = 1;
    else if (!strcmp(argv[i], "--sync")) do_sync = 1;
    else if (!strcmp(argv[i], "--single")) single_view = 1;
    else if (!strcmp(argv[i], "--menu") && i + 1 < argc) open_menu = atoi(argv[++i]);
  }

  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
    fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }

  char *bp = SDL_GetBasePath();
  const char *home = getenv("TORNA_HOME");
  if (home) snprintf(base_dir, sizeof base_dir, "%s/", home);
  else snprintf(base_dir, sizeof base_dir, "%s", bp ? bp : "./");
  SDL_free(bp);
  snprintf(cfg_path, sizeof cfg_path, "%storna.cfg", base_dir);
  snprintf(ctl_path, sizeof ctl_path, "%scontroles.cfg", base_dir);
  {
    char db[1100];
    snprintf(db, sizeof db, "%sgamecontrollerdb.txt", base_dir);
    SDL_GameControllerAddMappingsFromFile(db);
  }

  // valores por defecto
  E.master = 1;
  E.pitch_range = 8;
  E.buffer = 1024;
  E.out[0].want_ch = 0;
  E.out[1].want_ch = 0;
  for (int d = 0; d < 2; d++) {
    E.deck[d].loop_idx = 5;
    E.deck[d].route = ROUTE_12;
  }
  cfg_load();
  load_controls();
  pick_music_dir();
  snprintf(lib_dir, sizeof lib_dir, "%s", music_dir);

  SDL_Window *win = SDL_CreateWindow("TORNA", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_W, SCREEN_H,
                                     windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
  if (!win) {
    fprintf(stderr, "ventana: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Renderer *r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!r) r = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
  if (!r) {
    fprintf(stderr, "renderer: %s\n", SDL_GetError());
    return 1;
  }
  SDL_RenderSetLogicalSize(r, SCREEN_W, SCREEN_H);
  SDL_ShowCursor(SDL_DISABLE);
  ui_init(r);

  scan_devices();
  engine_open_all();

  for (int i = 0; i < SDL_NumJoysticks() && !joy; i++) {
    if (SDL_IsGameController(i)) {
      pad = SDL_GameControllerOpen(i);
      joy = pad ? SDL_GameControllerGetJoystick(pad) : NULL;
    } else {
      joy = SDL_JoystickOpen(i);
      if (joy && !have_learned) learn_start();
    }
  }

  if (load_a) deck_load_async(0, load_a);
  if (load_b) deck_load_async(1, load_b);
  if (open_menu >= 0) {
    menu_open = 1;
    menu_tab = open_menu % NTABS;
    lib_scan(lib_dir);
  }

  Uint64 t0 = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency(), last = t0;
  int frame = 0, started = 0;
  while (running) {
    Uint64 tn = SDL_GetPerformanceCounter();
    now_s = (double)(tn - t0) / freq;
    double dt = (double)(tn - last) / freq;
    last = tn;
    if (dt > 0.1) dt = 0.1;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) handle_event(&ev);

    for (int d = 0; d < 2; d++) deck_poll_loaded(d);
    if (autoplay && !started && (!load_a || E.deck[0].track) && (!load_b || E.deck[1].track)) {
      started = 1;
      engine_lock();
      for (int d = 0; d < 2; d++)
        if (E.deck[d].track) E.deck[d].playing = 1;
      if (do_sync && E.deck[1].track) {
        E.deck[1].sync = 1;
        deck_sync_to(1);
      }
      engine_unlock();
    }

    engine_lock();
    if (learning) learn_tick();
    else if (menu_open) menu_hold();
    else hold_main(dt);
    for (int d = 0; d < 2; d++) deck_update_sync(d);
    engine_unlock();

    if (learning) draw_learn();
    else if (menu_open) draw_menu();
    else ui_draw_main(focus, param_sel, held[BT_SELECT], single_view, now_s);
    draw_toast();

    frame++;
    if (shot && frames_limit && frame == frames_limit) {
      save_shot(shot);
      running = 0;
    }
    SDL_RenderPresent(r);
    if (frames_limit && frame > frames_limit) running = 0;
    // por si no hay vsync
    Uint64 spent = SDL_GetPerformanceCounter() - tn;
    double ms = spent * 1000.0 / freq;
    if (ms < 15) SDL_Delay((Uint32)(16 - ms));
  }

  cfg_save();
  engine_close_all();
  for (int d = 0; d < 2; d++) track_free(E.deck[d].track);
  SDL_DestroyRenderer(r);
  SDL_DestroyWindow(win);
  SDL_Quit();
  return 0;
}
