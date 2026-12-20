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
#ifdef __linux__
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

// ---------------------------------------------------------------------------
// estado de la app
// ---------------------------------------------------------------------------

// botones + los ejes X de los dos joysticks (se aprenden al final)
#define NLEARN (NBT + 2)
#define AX_L NBT
#define AX_R (NBT + 1)
static const char *BT_NAME[NLEARN] = {"ARRIBA", "ABAJO", "IZQUIERDA", "DERECHA", "A", "B", "X", "Y",
                                      "L1", "R1", "L2", "R2", "SELECT", "START", "MENU",
                                      "pulsar JOYSTICK IZQUIERDO", "pulsar JOYSTICK DERECHO",
                                      "botón amarillo IZQUIERDO", "botón amarillo DERECHO",
                                      "JOYSTICK IZQUIERDO hacia la derecha",
                                      "JOYSTICK DERECHO hacia la derecha"};
static const char *BT_KEY[NLEARN] = {"up", "down", "left", "right", "a", "b", "x", "y",
                                     "l1", "r1", "l2", "r2", "select", "start", "menu",
                                     "l3", "r3", "f1", "f2", "lx", "rx"};

static int held[NBT];
static double held_since[NBT];
static double next_repeat[NBT];

static int focus = 0;
// opciones de control (pestaña CONTROLES)
static int jog_src = 0;      // tornamesa: 0 joysticks, 1 L2/R2, 2 ambos
static int jog_swap = 0;     // 1 = joystick izquierdo para el deck B
static int jog_sens = 3;     // 1..5
static int deck_sel = 2;     // elegir deck: 0 botones amarillos, 1 L1/R1, 2 ambos
static int param_sel[2] = {P_HIGH, P_HIGH};
static int view_mode = 2;     // 0 dos decks, 1 un deck grande, 2 vertical
static const float BPMR[4] = {70, 78, 88, 98};  // rango del detector: lo .. 2*lo
static const char *VIEW_NAME[3] = {"dos decks", "un deck grande", "vertical"};
static int running = 1;
static double now_s;

static char base_dir[1024];
static char cfg_path[1100];
static char ctl_path[1100];
char music_dir[1024];

static char toast_msg[200];
static double toast_until;

#define toast app_toast
void app_toast(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(toast_msg, sizeof toast_msg, fmt, ap);
  va_end(ap);
  toast_until = now_s + 2.5;
}

// ---------------------------------------------------------------------------
// controles: teclado, mando (GameController) o botones aprendidos
// ---------------------------------------------------------------------------

// un control físico: 'K' tecla, 'B' botón, 'H' cruz (hat), 'A' eje usado como botón, 'X' eje analógico
typedef struct { char type; int idx; int val; } Bind;
static Bind learned[NLEARN];
static int have_learned = 0;

static SDL_GameController *pad;
static SDL_Joystick *joy;
// todos los mandos que ve SDL: el 0 es el principal (joy/pad); los otros solo aportan botones y cruces
#define MAXJOY 6
static SDL_Joystick *joys[MAXJOY];
static SDL_JoystickID joy_ids[MAXJOY];
static int n_joys;

static int joy_slot(SDL_JoystickID id) {
  for (int i = 0; i < n_joys; i++)
    if (joys[i] && joy_ids[i] == id) return i;
  return -1;
}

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
  case SDL_SCANCODE_3: return BT_F1;
  case SDL_SCANCODE_4: return BT_F2;
  case SDL_SCANCODE_K: return BT_L3;
  case SDL_SCANCODE_G: return BT_R3;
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
  case SDL_CONTROLLER_BUTTON_LEFTSTICK: return BT_L3;
  case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return BT_R3;
#if SDL_VERSION_ATLEAST(2, 0, 14)
  case SDL_CONTROLLER_BUTTON_PADDLE1: case SDL_CONTROLLER_BUTTON_MISC1: return BT_F1;
  case SDL_CONTROLLER_BUTTON_PADDLE2: return BT_F2;
#endif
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
    for (int b = 0; b < NLEARN; b++)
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
  for (int b = 0; b < NLEARN; b++)
    if (learned[b].type) fprintf(f, "%s=%c:%d:%d\n", BT_KEY[b], learned[b].type, learned[b].idx, learned[b].val);
  fclose(f);
}

static int find_learned(char type, int idx, int val) {
  for (int b = 0; b < NBT; b++)
    if (learned[b].type == type && learned[b].idx == idx && (type == 'K' || learned[b].val == val) &&
        type != 'X')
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
  fprintf(f, "jog_src=%d\njog_swap=%d\njog_sens=%d\ndeck_sel=%d\n", jog_src, jog_swap, jog_sens, deck_sel);
  fprintf(f, "pitch_range=%g\nbuffer=%d\nmaster=%g\nvista=%d\nbpm_min=%g\nmusic_dir=%s\n", E.pitch_range, E.buffer, E.master,
          view_mode, bpm_range_lo, music_dir);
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
    else if (!strcmp(k, "bpm_min")) { float f = (float)atof(v); if (f >= 60 && f <= 120) bpm_range_lo = f; }
    else if (!strcmp(k, "vista")) view_mode = (atoi(v) % 3 + 3) % 3;
    else if (!strcmp(k, "jog_src")) jog_src = atoi(v) % 3;
    else if (!strcmp(k, "jog_swap")) jog_swap = atoi(v) ? 1 : 0;
    else if (!strcmp(k, "jog_sens")) jog_sens = atoi(v) < 1 ? 1 : atoi(v) > 5 ? 5 : atoi(v);
    else if (!strcmp(k, "deck_sel")) deck_sel = atoi(v) % 3;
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

enum { TAB_LIB, TAB_OUT, TAB_CTL, TAB_SET, NTABS };
static const char *TAB_NAME[NTABS] = {"BIBLIOTECA", "SALIDAS", "CONTROLES", "AJUSTES"};
static int menu_open = 0, menu_tab = TAB_LIB;

void app_close_menu(void) { menu_open = 0; }
void app_cfg_save(void) { cfg_save(); }
static int out_sel = 0, set_sel = 0, quit_armed = 0;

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
enum { S_PITCH, S_BUFFER, S_MASTER, S_VIEW, S_BPMR, S_LEARN, S_QUIT, NSET };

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

// filas de la pestaña CONTROLES: 4 opciones, una por control asignable, asistente y fábrica
enum { C_JOG, C_SWAP, C_SENS, C_DECKSEL, C_DECKA, C_DECKB, C_FIRST };
#define C_WIZARD (C_FIRST + NLEARN)
#define C_RESET (C_WIZARD + 1)
#define NCTL (C_RESET + 1)
static int ctl_sel = 0, ctl_top = 0;
static const char *FN_DESC[NLEARN] = {
  "ARRIBA (perilla +)", "ABAJO (perilla -)", "IZQUIERDA (perilla <)", "DERECHA (perilla >)",
  "A (play / pausa)", "B (cue)", "X (sync)", "Y (loop / tap)", "L1 (deck A)", "R1 (deck B)",
  "L2 (frenar)", "R2 (empujar)", "SELECT (shift)", "START (menú)", "MENU (menú)",
  "joystick izq. apretado", "joystick der. apretado", "elegir DECK A", "elegir DECK B",
  "joystick izq. (eje X)", "joystick der. (eje X)"};
static const char *JOG_NAME[3] = {"joysticks", "L2 / R2", "joysticks + L2/R2"};
static const char *DSEL_NAME[3] = {"botones DECK A / B", "L1 / R1", "botones DECK A/B + L1/R1"};

static int assign_target;
static double assign_t0;
static void release_all(void);

static void ctl_change(int dir, int activate) {
  if (ctl_sel == C_JOG) jog_src = (jog_src + dir + 3) % 3;
  else if (ctl_sel == C_SWAP) jog_swap = !jog_swap;
  else if (ctl_sel == C_SENS) jog_sens = jog_sens + dir < 1 ? 1 : jog_sens + dir > 5 ? 5 : jog_sens + dir;
  else if (ctl_sel == C_DECKSEL) deck_sel = (deck_sel + dir + 3) % 3;
  else if ((ctl_sel >= C_FIRST && ctl_sel < C_WIZARD) || ctl_sel == C_DECKA || ctl_sel == C_DECKB) {
    int t = ctl_sel == C_DECKA ? BT_F1 : ctl_sel == C_DECKB ? BT_F2 : ctl_sel - C_FIRST;
    // si se asigna un botón para elegir deck, que funcione aunque estuviera en "L1 / R1"
    if ((t == BT_F1 || t == BT_F2) && dir > 0 && deck_sel == 1) deck_sel = 2;
    if (dir < 0 && !activate) {
      learned[t].type = 0;
      save_controls();
      toast("%s: de fábrica", BT_NAME[t]);
    } else {
      assign_target = t;
      assign_t0 = now_s;
      release_all();
    }
  } else if (ctl_sel == C_WIZARD) {
    if (activate || dir > 0) learn_start();
  } else if (ctl_sel == C_RESET) {
    if (activate || dir > 0) {
      memset(learned, 0, sizeof learned);
      have_learned = 0;
      remove(ctl_path);
      toast("controles de fábrica");
    }
  }
  cfg_save();
}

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
  case S_VIEW: view_mode = (view_mode + dir + 3) % 3; break;
  case S_BPMR: {
    int i = 0;
    for (int k = 0; k < 4; k++)
      if (BPMR[k] == bpm_range_lo) i = k;
    bpm_range_lo = BPMR[(i + dir + 4) % 4];
    toast("se aplica a los temas que cargues desde ahora");
    break;
  }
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
static Bind learn_new[NLEARN];
static int assign_target = -1;      // asignando un solo control desde CONTROLES
static double assign_t0;
static char monitor[160];           // último control físico detectado
static double monitor_t;

static void release_all(void) {
  // al entrar o salir de los modos de captura nada queda "apretado"
  for (int b = 0; b < NBT; b++) held[b] = 0;
  E.deck[0].bend = E.deck[1].bend = 0;
}

static void learn_start(void) {
  learning = 1;
  learn_step = 0;
  learn_t0 = now_s;
  memset(learn_new, 0, sizeof learn_new);
  menu_open = 0;
  release_all();
}

static void learn_finish(void) {
  memcpy(learned, learn_new, sizeof learned);
  have_learned = 1;
  save_controls();
  learning = 0;
  release_all();
  toast("controles guardados");
}

static int same_bind(Bind a, Bind b) { return a.type == b.type && a.idx == b.idx && a.val == b.val; }

static void learn_take(Bind b) {
  // no repetir un control ya usado
  for (int i = 0; i < learn_step; i++)
    if (same_bind(learn_new[i], b)) return;
  learn_new[learn_step++] = b;
  learn_t0 = now_s;
  if (learn_step >= NLEARN) learn_finish();
}

static void assign_take(Bind b) {
  int t = assign_target;
  // un control físico solo puede hacer una cosa
  for (int i = 0; i < NLEARN; i++)
    if (i != t && same_bind(learned[i], b)) learned[i].type = 0;
  learned[t] = b;
  have_learned = 1;
  save_controls();
  assign_target = -1;
  release_all();
  toast("asignado: %s", FN_DESC[t]);
}

static void learn_tick(void) {
  if (now_s - learn_t0 > 8) {
    // este control no existe en el mando: se salta
    learn_new[learn_step++] = (Bind){0, 0, 0};
    learn_t0 = now_s;
    if (learn_step >= NLEARN) learn_finish();
  }
}

// ---------------------------------------------------------------------------
// lectura directa de /dev/input: botones que SDL no entrega (p.ej. los amarillos
// de la Brick, que pueden venir de otro dispositivo). Solo se usan si SDL no vio
// nada al mismo tiempo, para no duplicar.
// ---------------------------------------------------------------------------

#define MAXEV 24
static int ev_fd[MAXEV], ev_hash[MAXEV], n_ev;
static char ev_nm[MAXEV][48];
static double last_sdl_down = -10;   // último botón que llegó por SDL
static Bind ev_pend;                 // tecla solo-evdev esperando confirmación
static double ev_pend_t = -1;

static const char *evdev_name(int hash) {
  for (int i = 0; i < n_ev; i++)
    if (ev_hash[i] == hash) return ev_nm[i];
  return NULL;
}

static void evdev_open(void) {
#ifdef __linux__
  const char *dir = getenv("TORNA_INPUT_DIR");
  if (!dir) dir = "/dev/input";
  for (int i = 0; i < 32 && n_ev < MAXEV; i++) {
    char p[300];
    snprintf(p, sizeof p, "%s/event%d", dir, i);
    int fd = open(p, O_RDONLY | O_NONBLOCK);
    if (fd < 0) continue;
    char nm[48] = "";
    if (ioctl(fd, EVIOCGNAME(sizeof nm - 1), nm) < 0 || !nm[0]) snprintf(nm, sizeof nm, "event%d", i);
    unsigned h = 5381;
    for (const char *c = nm; *c; c++) h = h * 33 + (unsigned char)*c;
    ev_fd[n_ev] = fd;
    ev_hash[n_ev] = (int)(h & 0xFFFFFF) | 1;
    snprintf(ev_nm[n_ev], sizeof ev_nm[n_ev], "%s", nm);
    n_ev++;
  }
#endif
}

static void raw_input(Bind r, int down);

static void evdev_key(Bind b, int down) {
  if (!learning && assign_target < 0 && find_learned('E', b.idx, b.val) >= 0) {
    raw_input(b, down);  // ya asignada: SDL no la ve, va directo
    return;
  }
  if (!down) return;
  if (now_s - last_sdl_down < 0.15) return;  // SDL ya la entregó
  ev_pend = b;
  ev_pend_t = now_s;
}

static void evdev_poll(void) {
#ifdef __linux__
  for (int i = 0; i < n_ev; i++) {
    struct input_event ev[32];
    for (;;) {
      ssize_t n = read(ev_fd[i], ev, sizeof ev);
      if (n < (ssize_t)sizeof ev[0]) break;
      for (int k = 0; k < n / (ssize_t)sizeof ev[0]; k++)
        if (ev[k].type == EV_KEY && ev[k].value != 2) evdev_key((Bind){'E', ev[k].code, ev_hash[i]}, ev[k].value != 0);
    }
  }
#endif
  // una tecla que solo vio /dev/input: tras 0.15 s sin noticias de SDL, cuenta
  if (ev_pend_t >= 0 && now_s - ev_pend_t > 0.15) {
    if (last_sdl_down < ev_pend_t - 0.15) raw_input(ev_pend, 1);
    ev_pend_t = -1;
  }
}

static void describe_bind(Bind b, char *o, size_t n) {
  switch (b.type) {
  case 'K': snprintf(o, n, "tecla %s", SDL_GetScancodeName((SDL_Scancode)b.idx)); break;
  case 'B':
    if (b.val) snprintf(o, n, "mando %d botón %d", b.val + 1, b.idx);
    else snprintf(o, n, "botón %d", b.idx);
    break;
  case 'E': {
    const char *dn = evdev_name(b.val);
    snprintf(o, n, "tecla %d de %s", b.idx, dn ? dn : "otro dispositivo");
    break;
  }
  case 'H':
    snprintf(o, n, "%scruz %d %s", b.idx >= 100 ? "mando 2+ " : "", b.idx % 100,
             b.val == SDL_HAT_UP ? "arriba" : b.val == SDL_HAT_DOWN ? "abajo" : b.val == SDL_HAT_LEFT ? "izq." : "der.");
    break;
  case 'A': snprintf(o, n, "eje %d %s", b.idx, b.val > 0 ? "+" : "-"); break;
  case 'X': snprintf(o, n, "joystick eje %d", b.idx); break;
  default: snprintf(o, n, "-"); break;
  }
}

// ---------------------------------------------------------------------------
// acciones en la pantalla principal// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// joysticks: el izquierdo es el deck A, el derecho el deck B
// ---------------------------------------------------------------------------

static float kb_stick[2];   // emulación con teclado en el PC (J/L y F/H)

static float stick_x(int s) {
  float v = 0;
  const Bind *bx = &learned[s ? AX_R : AX_L];
  if (have_learned && bx->type == 'X' && joy) v = SDL_JoystickGetAxis(joy, bx->idx) / 32767.0f;
  else if (pad) v = SDL_GameControllerGetAxis(pad, s ? SDL_CONTROLLER_AXIS_RIGHTX : SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
  if (kb_stick[s] != 0) v = kb_stick[s];
  // zona muerta y curva: poco recorrido = ajuste fino
  float a = fabsf(v);
  if (a < 0.18f) return 0;
  a = (a - 0.18f) / 0.82f;
  if (a > 1) a = 1;
  return v < 0 ? -a * a : a * a;
}

// ---------------------------------------------------------------------------
// modo GRID: tap tempo y ajuste fino de la rejilla
// ---------------------------------------------------------------------------

GridUi GRID = {-1, 0, 0};
static double tap_pos[32];
static int tap_idx[32], n_taps, tap_count;
static double last_tap;
static int grid_dirty;

static void grid_enter(int d) {
  GRID.deck = d;
  GRID.taps = 0;
  GRID.tap_bpm = 0;
  n_taps = tap_count = 0;
  grid_dirty = 0;
  E.deck[0].click = E.deck[1].click = 0;
  E.deck[d].click = 1;
  E.deck[d].click_last = INT64_MIN / 2;
}

static void grid_exit(void) {
  if (GRID.deck < 0) return;
  Deck *dk = &E.deck[GRID.deck];
  dk->click = 0;
  if (grid_dirty && dk->track) {
    grid_save(dk->track);
    dk->track->grid_rb = 2;
    toast("rejilla guardada para este tema");
  }
  GRID.deck = -1;
}

// cambia el BPM manteniendo en su sitio el golpe más cercano a lo que suena
static void grid_set_bpm(Deck *dk, double bpm) {
  Track *t = dk->track;
  if (!t || bpm < 40 || bpm > 400) return;
  double pos = deck_heard_pos(dk);
  if (t->bpm > 0) {
    double bl = deck_beat_len(dk);
    double k = floor((pos - t->first_beat) / bl + 0.5);
    double anchor = t->first_beat + k * bl;
    long kk = (long)k;
    t->bpm = (float)bpm;
    double nbl = deck_beat_len(dk);
    // mantener la numeración del compás: el golpe k sigue siendo el mismo dentro del compás
    t->first_beat = anchor - (double)(((kk % 4) + 4) % 4) * nbl;
    t->first_beat = fmod(t->first_beat, 4 * nbl);
    if (t->first_beat < 0) t->first_beat += 4 * nbl;
  } else {
    t->bpm = (float)bpm;
    t->first_beat = pos;
  }
  grid_dirty = 1;
}

static void grid_tap(void) {
  Deck *dk = &E.deck[GRID.deck];
  Track *t = dk->track;
  if (!t) return;
  if (!dk->playing) { toast("dale play (A) y toca Y con el bombo"); return; }
  if (now_s - last_tap > 2.0) { n_taps = 0; tap_count = 0; }
  last_tap = now_s;
  if (n_taps == 32) {
    memmove(tap_pos, tap_pos + 1, 31 * sizeof *tap_pos);
    memmove(tap_idx, tap_idx + 1, 31 * sizeof *tap_idx);
    n_taps--;
  }
  tap_pos[n_taps] = deck_heard_pos(dk);
  if (getenv("TORNA_DEBUG")) fprintf(stderr, "tap %.4f %.1f\n", now_s, tap_pos[n_taps]);
  tap_idx[n_taps] = tap_count++;
  n_taps++;
  GRID.taps = tap_count;
  if (n_taps < 2) return;
  // recta por mínimos cuadrados: posición = inicio + golpe * largo
  double mi = 0, mp = 0;
  for (int i = 0; i < n_taps; i++) { mi += tap_idx[i]; mp += tap_pos[i]; }
  mi /= n_taps;
  mp /= n_taps;
  double sip = 0, sii = 0;
  for (int i = 0; i < n_taps; i++) {
    sip += (tap_idx[i] - mi) * (tap_pos[i] - mp);
    sii += (tap_idx[i] - mi) * (tap_idx[i] - mi);
  }
  if (sii <= 0 || sip <= 0) return;
  double bl = sip / sii;
  double bpm = 60.0 * t->srate / bl;
  GRID.tap_bpm = (float)bpm;
  if (tap_count < 4) return;
  // casi entero: casi siempre el tempo real es entero
  double r = floor(bpm + 0.5);
  if (fabs(bpm - r) < (tap_count >= 12 ? 0.3 : 0.15)) bpm = r;
  bl = 60.0 * t->srate / bpm;
  // el primer tap es el golpe 1 del compás
  double start = 0;
  for (int i = 0; i < n_taps; i++) start += tap_pos[i] - tap_idx[i] * bl;
  start /= n_taps;
  start = fmod(start, 4 * bl);
  if (start < 0) start += 4 * bl;
  t->bpm = (float)bpm;
  t->first_beat = start;
  grid_dirty = 1;
}

static void grid_shift_ms(Deck *dk, double ms) {
  Track *t = dk->track;
  if (!t || t->bpm <= 0) return;
  double bl = deck_beat_len(dk);
  t->first_beat += ms / 1000.0 * t->srate;
  t->first_beat = fmod(t->first_beat, 4 * bl);
  if (t->first_beat < 0) t->first_beat += 4 * bl;
  grid_dirty = 1;
}

static void toggle_play(int d) {
  Deck *dk = &E.deck[d];
  if (!dk->track) { toast("deck %c vacío: START para cargar", 'A' + d); return; }
  if (dk->preview) { dk->preview = 0; return; }
  if (!dk->playing && dk->sync) deck_sync_to(d);
  if (!dk->playing && dk->pos >= dk->track->frames) dk->pos = dk->cue;
  dk->playing = !dk->playing;
}

static void press_grid(int b) {
  int d = GRID.deck;
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  switch (b) {
  case BT_A: toggle_play(d); break;
  case BT_Y: grid_tap(); break;
  case BT_B:
    if (!t) break;
    if (t->bpm <= 0) t->bpm = 120;
    t->first_beat = deck_heard_pos(dk);
    grid_dirty = 1;
    toast("golpe 1 aquí");
    break;
  case BT_X: dk->click = !dk->click; break;
  case BT_L1: if (t && t->bpm > 0) { grid_set_bpm(dk, t->bpm / 2); } break;
  case BT_R1: if (t && t->bpm > 0) { grid_set_bpm(dk, t->bpm * 2); } break;
  case BT_LEFT: grid_shift_ms(dk, -1); break;
  case BT_RIGHT: grid_shift_ms(dk, 1); break;
  case BT_UP: if (t) grid_set_bpm(dk, (t->bpm > 0 ? t->bpm : 120) + 0.01); break;
  case BT_DOWN: if (t) grid_set_bpm(dk, (t->bpm > 0 ? t->bpm : 120) - 0.01); break;
  case BT_F1: case BT_F2: {
    int nd = b == BT_F1 ? 0 : 1;
    if (nd != d) { grid_exit(); focus = nd; grid_enter(nd); }
    break;
  }
  case BT_START: case BT_MENU: grid_exit(); break;
  }
  if (b == BT_R1 && held[BT_SELECT]) grid_exit();
}

static void hold_grid(void) {
  Deck *dk = &E.deck[GRID.deck];
  for (int b = BT_UP; b <= BT_RIGHT; b++) {
    if (!held[b] || now_s < next_repeat[b]) continue;
    double t = now_s - held_since[b];
    double fast = t > 1.2 ? 10 : 1;
    if (b == BT_LEFT || b == BT_RIGHT) grid_shift_ms(dk, (b == BT_RIGHT ? 1 : -1) * fast);
    else if (dk->track) grid_set_bpm(dk, dk->track->bpm + (b == BT_UP ? 0.01 : -0.01) * fast);
    next_repeat[b] = now_s + 0.05;
  }
}

static void press_main(int b) {
  int shift = held[BT_SELECT];
  Deck *dk = &E.deck[focus];
  if (GRID.deck >= 0) {
    press_grid(b);
    return;
  }
  switch (b) {
  case BT_F1: if (deck_sel != 1) focus = 0; break;
  case BT_F2: if (deck_sel != 1) focus = 1; break;
  case BT_L1: if (!shift && deck_sel != 0) focus = 0; break;
  case BT_R1:
    if (shift) {
      if (dk->track) grid_enter(focus);
      else toast("carga un tema en el deck %c primero", 'A' + focus);
    } else if (deck_sel != 0) {
      focus = 1;
    }
    break;
  case BT_A:
    if (shift) { view_mode = (view_mode + 1) % 3; toast("vista: %s", VIEW_NAME[view_mode]); cfg_save(); break; }
    toggle_play(focus);
    break;
  case BT_B:
    if (!dk->track) break;
    if (shift) {
      if (dk->track->bpm <= 0) dk->track->bpm = 120;
      dk->track->first_beat = deck_heard_pos(dk);
      dk->track->grid_rb = 2;
      grid_save(dk->track);
      toast("rejilla: golpe 1 aquí");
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
      if (dk->track->bpm > 0 && dk->track->bpm / 2 >= 40) {
        dk->track->bpm /= 2;
        grid_save(dk->track);
      }
      break;
    }
    if (!E.deck[1 - focus].track || dk->track->bpm <= 0 || E.deck[1 - focus].track->bpm <= 0) {
      toast("SYNC necesita los dos decks cargados con BPM");
      break;
    }
    dk->sync = !dk->sync;
    if (dk->sync) {
      E.deck[1 - focus].sync = 0;  // el otro deck pasa a ser el maestro
      dk->sync_offset = 0;
      deck_sync_to(focus);
    }
    break;
  case BT_Y:
    if (!dk->track) break;
    if (shift) {
      if (dk->track->bpm > 0 && dk->track->bpm * 2 <= 400) {
        dk->track->bpm *= 2;
        grid_save(dk->track);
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
    if (menu_tab == TAB_LIB) lib_open();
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
  // crossfader con SELECT + izquierda/derecha
  if (shift && GRID.deck < 0 && (held[BT_LEFT] || held[BT_RIGHT])) {
    float dir = held[BT_RIGHT] ? 1.0f : -1.0f;
    E.xfader = clampf(E.xfader + dir * (float)dt * 2.2f, -1, 1);
    if (fabsf(E.xfader) < 0.03f && fabsf(E.xfader - dir * (float)dt * 2.2f) > 0.03f) E.xfader = 0;
  }
  // empujón / búsqueda: L2/R2 en el deck elegido, y un joystick por deck
  static int searching[2];
  for (int d = 0; d < 2; d++) {
    Deck *k = &E.deck[d];
    float bend = 0;
    int search = 0;
    if (k->track) {
      double sr = k->track->srate, mv = 0;  // segundos de audio a mover en este cuadro
      if (jog_src != 0 && d == focus && !shift && (held[BT_L2] || held[BT_R2])) {
        int dir = held[BT_R2] ? 1 : -1;
        double t = now_s - held_since[dir > 0 ? BT_R2 : BT_L2];
        if (k->playing) bend += (float)(dir * (1.5 + 4.0 * fmin(1.0, t / 1.5)));
        else mv += dir * (0.25 + 6.0 * fmin(1.0, t / 2.0) * fmin(1.0, t / 2.0)) * dt;
      }
      int st = jog_swap ? 1 - d : d;  // qué joystick maneja este deck
      float x = jog_src != 1 ? stick_x(st) : 0;
      if (x != 0) {
        if (held[st ? BT_R3 : BT_L3]) {
          // joystick apretado: búsqueda rápida (sensibilidad 3: hasta 30 s de audio por segundo)
          mv += x * 10.0 * jog_sens * dt;
          search = 1;
        } else if (k->playing) {
          // joystick solo: empujón o freno, como tocar el plato (sensibilidad 3: hasta ±12 %)
          bend += x * 4.0f * jog_sens;
        } else {
          // en pausa: mover despacio para buscar el golpe exacto
          mv += x * 0.2 * jog_sens * dt;
        }
      }
      if (mv != 0) {
        k->pos += mv * sr;
        if (k->pos < 0) k->pos = 0;
        if (k->pos > k->track->frames - 1) k->pos = (double)k->track->frames - 1;
      }
    }
    k->bend = bend;
    // al soltar la búsqueda con SYNC, volver a la fase
    if (searching[d] && !search && k->sync && k->playing) deck_sync_to(d);
    searching[d] = search;
  }
  if (GRID.deck >= 0) {
    hold_grid();
    return;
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
  if (b == BT_L1 || b == BT_R1) {
    menu_tab = (menu_tab + (b == BT_L1 ? NTABS - 1 : 1)) % NTABS;
    if (menu_tab == TAB_OUT) scan_devices();
    if (menu_tab == TAB_LIB) lib_open();
    return;
  }
  if (menu_tab == TAB_LIB) {
    lib_press(b, focus);
  } else if (menu_tab == TAB_CTL) {
    switch (b) {
    case BT_UP: ctl_sel = (ctl_sel + NCTL - 1) % NCTL; break;
    case BT_DOWN: ctl_sel = (ctl_sel + 1) % NCTL; break;
    case BT_LEFT: ctl_change(-1, 0); break;
    case BT_RIGHT: ctl_change(1, 0); break;
    case BT_A: ctl_change(1, 1); break;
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
  if (menu_tab == TAB_CTL) {
    for (int b = BT_UP; b <= BT_DOWN; b++) {
      if (!held[b] || now_s < next_repeat[b] || now_s - held_since[b] < 0.35) continue;
      ctl_sel = (ctl_sel + (b == BT_UP ? NCTL - 1 : 1)) % NCTL;
      next_repeat[b] = now_s + 0.08;
    }
    return;
  }
  if (menu_tab != TAB_LIB) return;
  for (int b = BT_UP; b <= BT_DOWN; b++) {
    if (!held[b] || now_s < next_repeat[b]) continue;
    if (now_s - held_since[b] < 0.35) continue;
    lib_hold_scroll(b == BT_UP ? -1 : 1);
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
    lib_draw(focus);
  } else if (menu_tab == TAB_CTL) {
    const int rows = 21, y0 = 70, rh = 28;
    if (ctl_sel < ctl_top) ctl_top = ctl_sel;
    if (ctl_sel >= ctl_top + rows) ctl_top = ctl_sel - rows + 1;
    for (int i = ctl_top; i < NCTL && i < ctl_top + rows; i++) {
      int y = y0 + (i - ctl_top) * rh;
      char lab[80], val[120];
      SDL_Color vc = M_TEXT;
      if (i == C_JOG) { snprintf(lab, sizeof lab, "TORNAMESA"); snprintf(val, sizeof val, "%s", JOG_NAME[jog_src]); }
      else if (i == C_SWAP) { snprintf(lab, sizeof lab, "JOYSTICKS"); snprintf(val, sizeof val, jog_swap ? "izq = deck B, der = deck A" : "izq = deck A, der = deck B"); }
      else if (i == C_SENS) { snprintf(lab, sizeof lab, "SENSIBILIDAD"); snprintf(val, sizeof val, "%d  (empujón hasta %d %%)", jog_sens, 4 * jog_sens); }
      else if (i == C_DECKSEL) { snprintf(lab, sizeof lab, "ELEGIR DECK CON"); snprintf(val, sizeof val, "%s", DSEL_NAME[deck_sel]); }
      else if (i == C_DECKA || i == C_DECKB) {
        int t = i == C_DECKA ? BT_F1 : BT_F2;
        snprintf(lab, sizeof lab, "BOTON DECK %c", i == C_DECKA ? 'A' : 'B');
        if (learned[t].type) describe_bind(learned[t], val, sizeof val);
        else { snprintf(val, sizeof val, "amarillo %s (pulsa > para cambiar)", i == C_DECKA ? "izq." : "der."); vc = M_DIM; }
        if (deck_sel == 1) vc = M_DIM;
      }
      else if (i < C_WIZARD) {
        int t = i - C_FIRST;
        snprintf(lab, sizeof lab, "%s", FN_DESC[t]);
        if (learned[t].type) describe_bind(learned[t], val, sizeof val);
        else { snprintf(val, sizeof val, pad ? "de fábrica (mando)" : "de fábrica"); vc = M_DIM; }
      } else if (i == C_WIZARD) { snprintf(lab, sizeof lab, "ASISTENTE: TODOS"); snprintf(val, sizeof val, "pulsa >"); }
      else { snprintf(lab, sizeof lab, "VOLVER A FÁBRICA"); snprintf(val, sizeof val, "pulsa >"); }
      if (i == C_FIRST) ui_line(24, y - 6, SCREEN_W - 24, y - 6, M_SEL);
      if (i == ctl_sel) ui_fill(24, y - 4, SCREEN_W - 48, rh - 2, M_SEL);
      ui_text(40, y, 2, i == ctl_sel ? M_ACC : M_DIM, lab);
      ui_text_clip(440, y, 2, vc, val, SCREEN_W - 480);
    }
    ui_fill(0, SCREEN_H - 82, SCREEN_W, 82, M_PANEL);
    snprintf(b, sizeof b, "detectado: %s", monitor[0] && now_s - monitor_t < 6 ? monitor : "(toca cualquier control)");
    ui_text_clip(24, SCREEN_H - 74, 2, M_ACC2, b, SCREEN_W - 48);
    ui_text(24, SCREEN_H - 48, 2, M_TEXT, "^v elegir   <> cambiar   en un control: > asignar  < de fábrica");
    ui_text(24, SCREEN_H - 24, 2, M_DIM, "START cerrar   L1/R1 pestaña");
    if (assign_target >= 0) {
      int w = 760, x0 = (SCREEN_W - w) / 2, yb = 300;
      ui_fill(x0, yb, w, 140, M_PANEL);
      ui_rect(x0, yb, w, 140, M_ACC);
      ui_text(x0 + 24, yb + 20, 2, M_DIM, assign_target >= NBT ? "mueve a la derecha:" : "pulsa el control para:");
      ui_text_clip(x0 + 24, yb + 52, 3, M_TEXT, FN_DESC[assign_target], w - 48);
      snprintf(b, sizeof b, "(%d s para cancelar)  si no pasa nada, ese botón no llega a TORNA",
               (int)(8 - (now_s - assign_t0)) + 1);
      ui_text_clip(x0 + 24, yb + 100, 2, M_DIM, b, w - 48);
    }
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
    row(y, set_sel == S_VIEW, "VISTA", VIEW_NAME[view_mode], M_TEXT); y += rh;
    snprintf(b, sizeof b, "%d - %d", (int)bpm_range_lo, (int)(2 * bpm_range_lo));
    row(y, set_sel == S_BPMR, "RANGO DE BPM", b, M_TEXT); y += rh;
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
  snprintf(b, sizeof b, "%s", learn_step >= NBT ? "mueve:" : "pulsa:");
  ui_text(40, 150, 3, M_DIM, b);
  ui_text(40, 200, 3, M_TEXT, learn_step < NLEARN ? BT_NAME[learn_step] : "");
  snprintf(b, sizeof b, "(%d de %d)  si no tienes ese control, espera %d s", learn_step + 1, NLEARN,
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

static int axis_state[16], axis_seen[16], axis_base[16];

static void open_joy(int i) {
  SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
  if (joy_slot(id) >= 0) return;
  if (joy) {
    // mando adicional: solo botones y cruces
    if (n_joys >= MAXJOY) return;
    SDL_Joystick *j = SDL_JoystickOpen(i);
    if (!j) return;
    joys[n_joys] = j;
    joy_ids[n_joys++] = SDL_JoystickInstanceID(j);
    return;
  }
  if (SDL_IsGameController(i)) {
    pad = SDL_GameControllerOpen(i);
    joy = pad ? SDL_GameControllerGetJoystick(pad) : NULL;
  } else {
    joy = SDL_JoystickOpen(i);
    if (joy && !have_learned) learn_start();
  }
  if (!joy) return;
  joys[0] = joy;
  joy_ids[0] = SDL_JoystickInstanceID(joy);
  if (n_joys < 1) n_joys = 1;
  // valores de reposo de los ejes (los gatillos descansan en un extremo)
  int n = SDL_JoystickNumAxes(joy);
  for (int a = 0; a < n && a < 16; a++) {
    int v = SDL_JoystickGetAxis(joy, a);
    if (v != 0) {
      axis_seen[a] = 1;
      axis_base[a] = abs(v) > 25000 ? v : 0;
    }
  }
}

static int bind_is_learned(SDL_GameControllerButtonBind gb) {
  if (gb.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) return find_learned('B', gb.value.button, 0) >= 0;
  if (gb.bindType == SDL_CONTROLLER_BINDTYPE_HAT) return find_learned('H', gb.value.hat.hat, gb.value.hat.hat_mask) >= 0;
  return 0;
}

// todo control físico pasa por aquí
static void raw_input(Bind r, int down) {
  if (down && r.type != 'E') last_sdl_down = now_s;
  if (down) {
    char d[64];
    describe_bind(r, d, sizeof d);
    snprintf(monitor, sizeof monitor, "%s", d);
    monitor_t = now_s;
  }
  if (learning) {
    // lo que llega justo al abrir el asistente es el mismo botón que lo abrió
    if (down && learn_step < NBT && now_s - learn_t0 > 0.3) learn_take(r);
    return;
  }
  if (assign_target >= 0) {
    if (down && assign_target < NBT && now_s - assign_t0 > 0.3) assign_take(r);
    return;
  }
  int b = find_learned(r.type, r.idx, r.val);
  if (b < 0) {
    if (r.type == 'K') b = default_key((SDL_Scancode)r.idx);
    else if (r.type == 'H' && !pad) b = r.val == SDL_HAT_UP ? BT_UP : r.val == SDL_HAT_DOWN ? BT_DOWN
                                      : r.val == SDL_HAT_LEFT ? BT_LEFT : BT_RIGHT;
    if (b >= 0 && b < NBT && learned[b].type && r.type != 'K') b = -1;
  }
  if (b >= 0) {
    size_t l = strlen(monitor);
    if (down && l + 16 < sizeof monitor) snprintf(monitor + l, sizeof monitor - l, "  ->  %s", BT_NAME[b]);
    on_button(b, down);
  }
}
static char *pending_shot;
static void save_shot(const char *path);

static void handle_event(SDL_Event *ev) {
  switch (ev->type) {
  case SDL_QUIT: running = 0; break;
  case SDL_KEYDOWN: case SDL_KEYUP: {
    if (ev->key.repeat) break;
    int sc = ev->key.keysym.scancode;
    if (sc == SDL_SCANCODE_F12 && ev->type == SDL_KEYDOWN) {
      // captura de pantalla (para documentar en el PC)
      static int nshot = 0;
      char p[1200];
      snprintf(p, sizeof p, "%scaptura_%02d.bmp", base_dir, nshot++);
      pending_shot = strdup(p);
      break;
    }
    {
      int dn = ev->type == SDL_KEYDOWN;
      if (!learning && assign_target < 0) {
        if (sc == SDL_SCANCODE_J) { kb_stick[0] = dn ? -0.6f : 0; break; }
        if (sc == SDL_SCANCODE_L) { kb_stick[0] = dn ? 0.6f : 0; break; }
        if (sc == SDL_SCANCODE_F) { kb_stick[1] = dn ? -0.6f : 0; break; }
        if (sc == SDL_SCANCODE_H) { kb_stick[1] = dn ? 0.6f : 0; break; }
      }
      raw_input((Bind){'K', sc, 0}, dn);
    }
    break;
  }
  case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: {
    int sl = joy_slot(ev->jbutton.which);
    if (sl < 0) break;
    raw_input((Bind){'B', ev->jbutton.button, sl}, ev->type == SDL_JOYBUTTONDOWN);
    break;
  }
  case SDL_JOYHATMOTION: {
    static int hat_prev[MAXJOY][8];
    int sl = joy_slot(ev->jhat.which);
    if (sl < 0) break;
    int h = ev->jhat.hat & 7, v = ev->jhat.value;
    static const int dirs[4] = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};
    for (int i = 0; i < 4; i++) {
      int was = (hat_prev[sl][h] & dirs[i]) != 0, now = (v & dirs[i]) != 0;
      if (was != now) raw_input((Bind){'H', ev->jhat.hat + 100 * sl, dirs[i]}, now);
    }
    hat_prev[sl][h] = v;
    break;
  }
  case SDL_JOYAXISMOTION: {
    int a = ev->jaxis.axis, v = ev->jaxis.value;
    if (a >= 16 || joy_slot(ev->jaxis.which) != 0) break;
    if (!axis_seen[a]) {
      // primer valor del eje: si está en un extremo es un gatillo en reposo
      axis_seen[a] = 1;
      if (abs(v) > 25000) axis_base[a] = v;
    }
    int d = v - axis_base[a];
    if (learning && learn_step >= NBT) {
      if (abs(d) > 20000 && now_s - learn_t0 > 0.3) learn_take((Bind){'X', a, 0});
      break;
    }
    if (assign_target >= NBT) {
      if (abs(d) > 20000 && now_s - assign_t0 > 0.3) assign_take((Bind){'X', a, 0});
      break;
    }
    // un eje usado como joystick no es botón
    if ((learned[AX_L].type == 'X' && learned[AX_L].idx == a) || (learned[AX_R].type == 'X' && learned[AX_R].idx == a))
      break;
    int prev = axis_state[a];
    int st = prev;
    if (d > 20000) st = 1;
    else if (d < -20000) st = -1;
    else if (abs(d) < 10000) st = 0;  // histéresis
    if (st == prev) break;
    axis_state[a] = st;
    if (prev) raw_input((Bind){'A', a, prev}, 0);
    if (st) raw_input((Bind){'A', a, st}, 1);
    break;
  }
  case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: {
    if (learning || assign_target >= 0 || joy_slot(ev->cbutton.which) != 0) break;
    int b = pad_button(ev->cbutton.button);
    if (b < 0 || learned[b].type) break;  // esa función tiene otro control asignado
    // si el control físico de este botón está asignado a otra función, manda la asignación
    SDL_GameControllerButtonBind gb = SDL_GameControllerGetBindForButton(pad, (SDL_GameControllerButton)ev->cbutton.button);
    if (bind_is_learned(gb)) break;
    on_button(b, ev->type == SDL_CONTROLLERBUTTONDOWN);
    break;
  }
  case SDL_CONTROLLERAXISMOTION: {
    if (learning || assign_target >= 0 || joy_slot(ev->caxis.which) != 0) break;
    int ax = ev->caxis.axis;
    int b = ax == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? BT_L2 : ax == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? BT_R2 : -1;
    if (b < 0 || learned[b].type) break;
    SDL_GameControllerButtonBind gb = SDL_GameControllerGetBindForAxis(pad, (SDL_GameControllerAxis)ax);
    if (gb.bindType == SDL_CONTROLLER_BINDTYPE_AXIS) {
      int ra = gb.value.axis;
      if ((ra < 16 && axis_state[ra] && find_learned('A', ra, axis_state[ra]) >= 0)) break;
    } else if (bind_is_learned(gb)) {
      break;
    }
    on_button(b, ev->caxis.value > 12000);
    break;
  }
  case SDL_JOYDEVICEADDED:
    open_joy(ev->jdevice.which);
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
    else if (!strcmp(argv[i], "--single")) view_mode = 1;
    else if (!strcmp(argv[i], "--view") && i + 1 < argc) view_mode = atoi(argv[++i]) % 3;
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
    char gp[1100];
    snprintf(gp, sizeof gp, "%srejillas.txt", base_dir);
    grids_init(gp);
  }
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

  // primero los mandos reconocidos (el principal), luego el resto
  for (int i = 0; i < SDL_NumJoysticks(); i++)
    if (SDL_IsGameController(i)) open_joy(i);
  for (int i = 0; i < SDL_NumJoysticks(); i++) open_joy(i);
  evdev_open();

  if (load_a) deck_load_async(0, load_a, NULL);
  if (load_b) deck_load_async(1, load_b, NULL);
  if (open_menu >= 0) {
    menu_open = 1;
    menu_tab = open_menu % NTABS;
    lib_open();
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
    evdev_poll();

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
    if (learning || menu_open) E.deck[0].bend = E.deck[1].bend = 0;
    if (assign_target >= 0 && now_s - assign_t0 > 8) {
      assign_target = -1;
      toast("asignación cancelada");
    }
    if (learning) learn_tick();
    else if (menu_open) menu_hold();
    else hold_main(dt);
    for (int d = 0; d < 2; d++) deck_update_sync(d);
    engine_unlock();

    if (learning) draw_learn();
    else if (menu_open) draw_menu();
    else ui_draw_main(focus, param_sel, held[BT_SELECT], view_mode, now_s);
    draw_toast();

    if (pending_shot) {
      save_shot(pending_shot);
      free(pending_shot);
      pending_shot = NULL;
    }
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
