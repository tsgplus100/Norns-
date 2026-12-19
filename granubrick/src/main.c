/* GRANUBRICK: granulador / timestretch de entrada en vivo para TrimUI Brick (y cualquier Linux con SDL2).
 *
 *   granubrick [--wav archivo.wav] [--samples carpeta] [--buffer 256] [--window] [--list]
 *              [--screenshot salida.bmp]
 *
 * controles (mando):
 *   cruceta arriba/abajo   elegir parámetro       izquierda/derecha  cambiar valor (mantener = repetir)
 *   L2 / R2                página anterior / siguiente (o SELECT + arriba/abajo)
 *   L1 / R1                botones de modulación (fuentes BOTÓN L / R, momentáneas o HOLD)
 *   A  FREEZE   B  ATRAPAR (los últimos CAPTURA s -> STRETCH)   X  INFO (3 slots de modulación)
 *   Y  GRABAR bucle        SELECT + X  matriz de modulación   SELECT + A  LIVE <-> STRETCH
 *   SELECT + Y  grabar la salida a WAV      SELECT mantenido  ajuste fino     START  valor por defecto
 *   joysticks              fuentes de modulación. 2.ª capa: START mantenido + stick izq., SELECT
 *                          mantenido + stick der. (al soltar el botón, la 2.ª capa queda fija)
 *   L3 / R3                fuentes CLIC L3 / R3 (momentáneas o HOLD); SELECT + L3/R3 recentran
 *   SELECT + START o MENU  salir (guarda los ajustes en granubrick.cfg)
 * en SIST. > PÁGINAS CON se puede cambiar: páginas con L1/R1 y botones de modulación en L2/R2.
 * teclado (para probar en el ordenador): flechas, Q/W = L2/R2, A/S = L1/R1, Z X C V = A B X Y,
 *   mayúsculas = SELECT, Retroceso = START, M = matriz, Esc = salir; joystick izquierdo con I J K L. */
#include <SDL.h>
#include <dirent.h>
#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <stddef.h>
#include <unistd.h>

#include "engine.h"
#include "font.h"

#define W 512
#define H 384
#define CFG_FILE "granubrick.cfg"

static GbEngine E;

/* ------------------------------------------------------------------ fuentes */
enum { SRC_CAPTURE, SRC_WAV, SRC_NONE, SRC_ALSA };
typedef struct {
  int kind;
  char name[96];
  char path[512];
} Source;

#define MAX_SRC 64
static Source g_src[MAX_SRC];
static int g_nsrc, g_cur_src = -1;
static char g_samples_dir[256] = "samples";
static const char *g_extra_wav; /* --wav */

/* FIFO captura -> reproducción (un productor, un consumidor) */
#define FIFO_LEN 16384
static float g_fifo[FIFO_LEN * 2];
static atomic_uint g_fifo_w, g_fifo_r;
static atomic_int g_underruns;

/* WAV como entrada */
static float *g_wav;
static int g_wav_len, g_wav_pos;

static SDL_AudioDeviceID g_play, g_cap;
static int g_block = 256;
static char g_status[160] = "";
static float g_joy2[4];             /* 2.ª capa de los joysticks (ver update_joys) */
static int g_layer[2], g_start_used;
static char g_auto_drv[32];
/* botones asignables (página BOTONES y CAPAS). tipo: 0 = sin asignar (en las capas: START /
 * SELECT), 1 = botón crudo de mando (joy N), 2 = tecla, 3 = botón de mando SDL (A B X Y ...) */
enum { B_FREEZE, B_INFO, B_BACK, B_REC, B_GRAB, B_MODE, B_RECOUT, B_LAYER_L, B_LAYER_R, NBIND };
static const char *BIND_NAME[NBIND] = {"FREEZE", "INFO", "VOLVER", "GRABAR BUCLE", "ATRAPAR > STRETCH",
                                       "MODO LIVE/STRETCH", "GRABAR SALIDA", "CAPA 2 STICK IZQ", "CAPA 2 STICK DER"};
static const char *BIND_SHORT[NBIND] = {"freeze", "info", "volver", "grabar", "atrapar", "modo", "rec out", "", ""};
static const char *BIND_KEY[NBIND] = {"freeze", "info", "volver", "grabar", "atrapar", "modo", "grabar_salida",
                                      "capa_izq", "capa_der"};
static int g_bk[NBIND], g_bv[NBIND], g_learn = -1;
static Uint32 g_learn_eat;
/* Knulli: A B X Y según lo impreso en la consola (A derecha, B abajo, X arriba, Y izquierda);
 * SDL los numera por posición (A abajo, B derecha...). GB_SWAP_AB=0: nombres por posición */
static int g_swap_ab = 1, g_bver;
static int face_sdl(int lab) { /* 0 A, 1 B, 2 X, 3 Y impresos -> botón SDL */
  static const int sw[4] = {SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_X};
  return g_swap_ab ? sw[lab] : lab;
}
static void bind_default(int i, int *k, int *v) {
  static const int lab[NBIND] = {0, 2, 1, 3, -1, -1, -1, -1, -1}; /* FREEZE A, INFO X, VOLVER B, GRABAR Y */
  *k = lab[i] >= 0 ? 3 : 0;
  *v = lab[i] >= 0 ? face_sdl(lab[i]) : 0;
}
static void bind_reset_all(void) {
  for (int i = 0; i < NBIND; i++) bind_default(i, &g_bk[i], &g_bv[i]);
}
static int bind_match(int kind, int val) {
  if (!kind) return -1;
  for (int i = 0; i < NBIND; i++)
    if (g_bk[i] == kind && g_bv[i] == val) return i;
  return -1;
}
static const char *ctl_btn_name(int b) {
  static const char *face[4] = {"B", "A", "Y", "X"}; /* impreso, para SDL A B X Y */
  if (g_swap_ab && b >= 0 && b < 4) return face[b];
  static const char *n[] = {"A", "B", "X", "Y", "SELECT", "MENU", "START", "L3", "R3", "L1", "R1",
                            "ARRIBA", "ABAJO", "IZQ.", "DER.", "MISC", "P1", "P2", "P3", "P4", "TOUCH"};
  return b >= 0 && b < (int)(sizeof n / sizeof n[0]) ? n[b] : "?";
}
/* nombre del botón asignado; corto = para la línea de ayuda */
static void bind_str(int i, char *o, int on, int corto) {
  switch (g_bk[i]) {
  case 1: snprintf(o, on, corto ? "b%d" : "botón %d", g_bv[i]); break;
  case 2: snprintf(o, on, corto ? "%.10s" : "tecla %.20s", SDL_GetKeyName(g_bv[i])); break;
  case 3: snprintf(o, on, "%s", ctl_btn_name(g_bv[i])); break;
  default: snprintf(o, on, "%s", i == B_LAYER_L ? "START" : i == B_LAYER_R ? "SELECT" : "-");
  }
}
          /* el sistema de audio que SDL eligió solo al arrancar */

/* "ocupada": PipeWire suelta la tarjeta unos segundos después de dejar de usarla */
static int is_busy(const char *e) { return e && (strstr(e, "busy") || strstr(e, "Busy")); }

/* canales: entrada y salida pueden tener más de 2 (interfaces USB). se elige un par (L+R)
 * o un canal suelto (mono). l == r significa canal suelto. */
static int g_in_nch = 2, g_out_nch = 2;          /* canales abiertos de verdad */
static atomic_int g_in_l, g_in_r = 1, g_out_l, g_out_r = 1;
static int g_in_want_l = 0, g_in_want_r = 1, g_out_want_l = 0, g_out_want_r = 1; /* lo guardado */
static int g_force_in_ch, g_force_out_ch;        /* forzar_canales_entrada / _salida en el cfg */

static int ch_nopts(int n) { return n <= 1 ? 1 : n / 2 + n; }
static void ch_opt(int n, int k, int *l, int *r) {
  if (n <= 1) { *l = *r = 0; return; }
  if (k < n / 2) { *l = 2 * k; *r = 2 * k + 1; }
  else *l = *r = k - n / 2;
}
static int ch_find(int n, int l, int r) {
  for (int k = 0; k < ch_nopts(n); k++) {
    int a, b;
    ch_opt(n, k, &a, &b);
    if (a == l && b == r) return k;
  }
  return -1;
}
static void ch_label(int l, int r, int n, char *b, size_t sz) {
  if (l == r) snprintf(b, sz, "%d mono  (de %d)", l + 1, n);
  else snprintf(b, sz, "%d+%d  (de %d)", l + 1, r + 1, n);
}

/* SDL_GetAudioDeviceSpec / SDL_GetDefaultAudioInfo solo existen en SDL >= 2.0.16 / 2.24:
 * se buscan al vuelo para que el programa arranque también con una SDL más vieja */
typedef int (*SpecFn)(int, int, SDL_AudioSpec *);
typedef int (*DefFn)(char **, SDL_AudioSpec *, int);
static SpecFn g_spec_fn;
static DefFn g_def_fn;
static void load_sdl_extras(void) {
  void *h = SDL_LoadObject("libSDL2-2.0.so.0");
  if (!h) return;
  g_spec_fn = (SpecFn)SDL_LoadFunction(h, "SDL_GetAudioDeviceSpec");
  g_def_fn = (DefFn)SDL_LoadFunction(h, "SDL_GetDefaultAudioInfo");
}
/* canales de una tarjeta USB según el propio Linux (/proc/asound/cardN/streamM): con ALSA,
 * SDL no informa de los canales. se busca la tarjeta cuyo nombre aparece en el del dispositivo */
static int proc_channels(const char *devname, int iscapture) {
  FILE *f = fopen("/proc/asound/cards", "r");
  if (!f || !devname) { if (f) fclose(f); return 0; }
  char line[256];
  int best = 0;
  while (fgets(line, sizeof line, f)) {
    int card;
    char id[64], drv[64], shortname[128];
    if (sscanf(line, " %d [%63[^] ] ]: %63s - %127[^\n]", &card, id, drv, shortname) != 4) continue;
    if (!strstr(devname, shortname) && !strstr(devname, id)) continue;
    for (int st = 0; st < 8; st++) {
      char path[64];
      snprintf(path, sizeof path, "/proc/asound/card%d/stream%d", card, st);
      FILE *g = fopen(path, "r");
      if (!g) break;
      int sec = -1; /* 0 = reproducción, 1 = grabación */
      while (fgets(line, sizeof line, g)) {
        if (!strncmp(line, "Playback:", 9)) sec = 0;
        else if (!strncmp(line, "Capture:", 8)) sec = 1;
        int ch;
        char *c = strstr(line, "Channels:");
        if (c && sec == iscapture && sscanf(c + 9, "%d", &ch) == 1 && ch > best) best = ch;
      }
      fclose(g);
    }
  }
  fclose(f);
  return best;
}

/* canales nativos de un dispositivo (0 = no se sabe). name NULL = el de por defecto */
static int dev_channels(const char *name, int iscapture) {
  const char *drv = SDL_GetCurrentAudioDriver();
  if (name && drv && !strcmp(drv, "alsa")) {
    int pc = proc_channels(name, iscapture);
    if (pc > 0) return pc;
  }
  SDL_AudioSpec sp;
  if (!name) {
    char *dn = NULL;
    if (g_def_fn && g_def_fn(&dn, &sp, iscapture) == 0) { SDL_free(dn); return sp.channels; }
    return 0;
  }
  if (!g_spec_fn) return 0;
  int n = SDL_GetNumAudioDevices(iscapture);
  for (int i = 0; i < n; i++) {
    const char *nm = SDL_GetAudioDeviceName(i, iscapture);
    if (nm && !strcmp(nm, name) && g_spec_fn(i, iscapture, &sp) == 0) return sp.channels;
  }
  return 0;
}

static void push_capture(const float *x, int n, int nch) {
  int cl = atomic_load_explicit(&g_in_l, memory_order_relaxed),
      cr = atomic_load_explicit(&g_in_r, memory_order_relaxed);
  if (cl >= nch) cl = 0;
  if (cr >= nch) cr = cl;
  unsigned w = atomic_load_explicit(&g_fifo_w, memory_order_relaxed);
  unsigned r = atomic_load_explicit(&g_fifo_r, memory_order_acquire);
  for (int i = 0; i < n; i++) {
    if (w - r >= FIFO_LEN) break; /* lleno: se descarta */
    unsigned k = w % FIFO_LEN;
    g_fifo[2 * k] = x[nch * i + cl];
    g_fifo[2 * k + 1] = x[nch * i + cr];
    w++;
  }
  atomic_store_explicit(&g_fifo_w, w, memory_order_release);
}

static void cap_cb(void *u, Uint8 *stream, int bytes) {
  (void)u;
  push_capture((const float *)stream, bytes / (int)(g_in_nch * sizeof(float)), g_in_nch);
}

/* ---- entrada ALSA directa: la tarjeta USB con todos sus canales, mientras la salida sigue
 * por PipeWire/Pulse (SDL solo puede usar un sistema a la vez). libasound se carga al vuelo. */
typedef struct _snd_pcm snd_pcm_t;
static struct {
  int ok;
  int (*open)(snd_pcm_t **, const char *, int, int);
  int (*set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
  long (*readi)(snd_pcm_t *, void *, unsigned long);
  long (*writei)(snd_pcm_t *, const void *, unsigned long);
  int (*recover)(snd_pcm_t *, int, int);
  int (*close)(snd_pcm_t *);
  const char *(*strerror)(int);
} A;
static snd_pcm_t *g_apcm;
static atomic_int g_ain_fail, g_aout_fail; /* error que detuvo el hilo ALSA (0 = ninguno) */
static atomic_int g_tone;                  /* tono de prueba en la salida */
static atomic_uint g_out_blocks;           /* bloques de salida procesados (¿avanza?) */
static SDL_Thread *g_athr;
static atomic_int g_arun;
#define SND_CAPTURE 1
#define SND_FLOAT_LE 14
#define SND_RW_INTERLEAVED 3

static int alsa_load(void) {
  if (A.ok) return A.ok > 0;
  void *h = dlopen("libasound.so.2", RTLD_NOW);
  A.ok = -1;
  if (!h) return 0;
  A.open = (int (*)(snd_pcm_t **, const char *, int, int))dlsym(h, "snd_pcm_open");
  A.set_params = (int (*)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned))dlsym(h, "snd_pcm_set_params");
  A.readi = (long (*)(snd_pcm_t *, void *, unsigned long))dlsym(h, "snd_pcm_readi");
  A.recover = (int (*)(snd_pcm_t *, int, int))dlsym(h, "snd_pcm_recover");
  A.writei = (long (*)(snd_pcm_t *, const void *, unsigned long))dlsym(h, "snd_pcm_writei");
  A.close = (int (*)(snd_pcm_t *))dlsym(h, "snd_pcm_close");
  A.strerror = (const char *(*)(int))dlsym(h, "snd_strerror");
  if (A.open && A.set_params && A.readi && A.writei && A.recover && A.close && A.strerror) A.ok = 1;
  return A.ok > 0;
}

/* ---- tarjeta tomada directo: (1) PipeWire la suelta (perfil "off") y se le devuelve al salir;
 * (2) el mixer interno de las interfaces USB: hay interfaces que tras reconectarse o dormir dejan
 * la captura en -127 dB o apagada (la entrada se ve conectada pero no suena): se ponen los
 * interruptores en ON y los volúmenes en 0 dB, y se revisa cada 2 s; (3) en el códec de la Brick
 * el DAC puede estar en 0 sin PipeWire: se sube a 0 dB y se restaura al salir. */
static char g_in_card[32], g_out_card[32]; /* tarjetas abiertas directo por ALSA */
typedef struct _snd_mixer snd_mixer_t;
typedef struct _snd_mixer_elem snd_mixer_elem_t;
static struct {
  int ok;
  int (*open)(snd_mixer_t **, int);
  int (*attach)(snd_mixer_t *, const char *);
  int (*reg)(snd_mixer_t *, void *, void *);
  int (*load)(snd_mixer_t *);
  int (*close)(snd_mixer_t *);
  int (*handle_events)(snd_mixer_t *);
  snd_mixer_elem_t *(*first)(snd_mixer_t *);
  snd_mixer_elem_t *(*next)(snd_mixer_elem_t *);
  const char *(*name)(snd_mixer_elem_t *);
  int (*active)(snd_mixer_elem_t *);
  int (*has_csw)(snd_mixer_elem_t *), (*has_cvol)(snd_mixer_elem_t *);
  int (*has_psw)(snd_mixer_elem_t *), (*has_pvol)(snd_mixer_elem_t *);
  int (*set_csw)(snd_mixer_elem_t *, int), (*set_psw)(snd_mixer_elem_t *, int);
  int (*get_csw)(snd_mixer_elem_t *, int, int *), (*get_psw)(snd_mixer_elem_t *, int, int *);
  int (*c_dbr)(snd_mixer_elem_t *, long *, long *), (*p_dbr)(snd_mixer_elem_t *, long *, long *);
  int (*c_vr)(snd_mixer_elem_t *, long *, long *), (*p_vr)(snd_mixer_elem_t *, long *, long *);
  int (*c_getdb)(snd_mixer_elem_t *, int, long *), (*p_getdb)(snd_mixer_elem_t *, int, long *);
  int (*c_setdb)(snd_mixer_elem_t *, long, int), (*p_setdb)(snd_mixer_elem_t *, long, int);
  int (*c_getv)(snd_mixer_elem_t *, int, long *), (*p_getv)(snd_mixer_elem_t *, int, long *);
  int (*c_setv)(snd_mixer_elem_t *, long), (*p_setv)(snd_mixer_elem_t *, long);
} M;

static int mixer_load(void) {
  if (M.ok) return M.ok > 0;
  void *h = dlopen("libasound.so.2", RTLD_NOW);
  M.ok = -1;
  if (!h) return 0;
#define MS(f, n) *(void **)(&M.f) = dlsym(h, n)
  MS(open, "snd_mixer_open"); MS(attach, "snd_mixer_attach"); MS(reg, "snd_mixer_selem_register");
  MS(load, "snd_mixer_load"); MS(close, "snd_mixer_close"); MS(handle_events, "snd_mixer_handle_events");
  MS(first, "snd_mixer_first_elem"); MS(next, "snd_mixer_elem_next");
  MS(name, "snd_mixer_selem_get_name"); MS(active, "snd_mixer_selem_is_active");
  MS(has_csw, "snd_mixer_selem_has_capture_switch"); MS(has_cvol, "snd_mixer_selem_has_capture_volume");
  MS(has_psw, "snd_mixer_selem_has_playback_switch"); MS(has_pvol, "snd_mixer_selem_has_playback_volume");
  MS(set_csw, "snd_mixer_selem_set_capture_switch_all"); MS(set_psw, "snd_mixer_selem_set_playback_switch_all");
  MS(get_csw, "snd_mixer_selem_get_capture_switch"); MS(get_psw, "snd_mixer_selem_get_playback_switch");
  MS(c_dbr, "snd_mixer_selem_get_capture_dB_range"); MS(p_dbr, "snd_mixer_selem_get_playback_dB_range");
  MS(c_vr, "snd_mixer_selem_get_capture_volume_range"); MS(p_vr, "snd_mixer_selem_get_playback_volume_range");
  MS(c_getdb, "snd_mixer_selem_get_capture_dB"); MS(p_getdb, "snd_mixer_selem_get_playback_dB");
  MS(c_setdb, "snd_mixer_selem_set_capture_dB_all"); MS(p_setdb, "snd_mixer_selem_set_playback_dB_all");
  MS(c_getv, "snd_mixer_selem_get_capture_volume"); MS(p_getv, "snd_mixer_selem_get_playback_volume");
  MS(c_setv, "snd_mixer_selem_set_capture_volume_all"); MS(p_setv, "snd_mixer_selem_set_playback_volume_all");
#undef MS
  void **f = (void **)&M.open;
  for (size_t i = 0; i < (sizeof M - offsetof(__typeof__(M), open)) / sizeof(void *); i++)
    if (!f[i]) return 0;
  M.ok = 1;
  return 1;
}

/* id de tarjeta de "plughw:CARD=id,DEV=0" (o "" si no es una tarjeta) */
static void dev_card(const char *dev, char *id, size_t n) {
  const char *c = dev ? strstr(dev, "CARD=") : NULL;
  id[0] = 0;
  if (!c) return;
  snprintf(id, n, "%s", c + 5);
  char *e = strchr(id, ',');
  if (e) *e = 0;
}
static int card_index(const char *id) {
  char p[96], l[32];
  snprintf(p, sizeof p, "/proc/asound/%s", id);
  ssize_t k = readlink(p, l, sizeof l - 1);
  if (k <= 0) return -1;
  l[k] = 0;
  return strncmp(l, "card", 4) ? -1 : atoi(l + 4);
}
static int is_codec(const char *id) { return strstr(id, "codec") || strstr(id, "Codec"); }

/* volumen original del DAC del códec, para devolverlo */
#define MAX_SAVED 16
static struct { char card[32], elem[48]; long db, raw; int usedb; } g_msave[MAX_SAVED];
static int g_nmsave;

/* ajusta el mixer de la tarjeta. capture/playback: qué se va a usar */
static void mixer_fix(const char *id, int capture, int playback, int verbose) {
  if (!id[0] || !mixer_load()) return;
  snd_mixer_t *mx;
  char hw[64];
  snprintf(hw, sizeof hw, "hw:CARD=%s", id);
  if (M.open(&mx, 0) < 0) return;
  if (M.attach(mx, hw) < 0 || M.reg(mx, NULL, NULL) < 0 || M.load(mx) < 0) { M.close(mx); return; }
  int codec = is_codec(id);
  for (snd_mixer_elem_t *e = M.first(mx); e; e = M.next(e)) {
    if (!M.active(e)) continue;
    const char *nm = M.name(e);
    long mn, mxv, v;
    if (capture) {
      int sw = 1;
      if (M.has_csw(e) && M.get_csw(e, 0, &sw) == 0 && !sw) {
        M.set_csw(e, 1);
        if (verbose) printf("mixer %s: \"%s\" captura ON\n", id, nm);
      }
      /* volumen de captura de interfaces USB: a 0 dB si está más bajo de -20 dB (el -127 de las UMC) */
      if (!codec && M.has_cvol(e) && M.c_dbr(e, &mn, &mxv) == 0 && M.c_getdb(e, 0, &v) == 0 && v < -2000) {
        M.c_setdb(e, mxv < 0 ? mxv : 0, 0);
        if (verbose) printf("mixer %s: \"%s\" captura %.1f dB -> %.1f dB\n", id, nm, v / 100.0, (mxv < 0 ? mxv : 0) / 100.0);
      } else if (!codec && M.has_cvol(e) && M.c_dbr(e, &mn, &mxv) != 0 && M.c_vr(e, &mn, &mxv) == 0 &&
                 mxv > mn && M.c_getv(e, 0, &v) == 0 && v == mn) { /* sin dB: en el mínimo -> 3/4 */
        M.c_setv(e, mn + (mxv - mn) * 3 / 4);
        if (verbose) printf("mixer %s: \"%s\" captura %ld -> %ld\n", id, nm, v, mn + (mxv - mn) * 3 / 4);
      }
    }
    if (playback) {
      int sw = 1;
      if (M.has_psw(e) && M.get_psw(e, 0, &sw) == 0 && !sw && (!codec || strstr(nm, "DAC"))) {
        M.set_psw(e, 1);
        if (verbose) printf("mixer %s: \"%s\" salida ON\n", id, nm);
      }
      int dac = codec ? strstr(nm, "DAC") != NULL : 1;
      if (dac && M.has_pvol(e)) {
        int hasdb = M.p_dbr(e, &mn, &mxv) == 0 && mxv > mn;
        long target = mxv < 0 ? mxv : 0;
        if (hasdb && M.p_getdb(e, 0, &v) == 0 && v < (codec ? target - 50 : -2000)) {
          if (codec && g_nmsave < MAX_SAVED) {
            int dup = 0;
            for (int i = 0; i < g_nmsave; i++) dup |= !strcmp(g_msave[i].card, id) && !strcmp(g_msave[i].elem, nm);
            if (!dup) {
              snprintf(g_msave[g_nmsave].card, sizeof g_msave[0].card, "%s", id);
              snprintf(g_msave[g_nmsave].elem, sizeof g_msave[0].elem, "%s", nm);
              g_msave[g_nmsave].db = v;
              g_msave[g_nmsave].usedb = 1;
              g_nmsave++;
            }
          }
          M.p_setdb(e, target, 0);
          if (verbose) printf("mixer %s: \"%s\" salida %.1f dB -> %.1f dB\n", id, nm, v / 100.0, target / 100.0);
        } else if (!hasdb && codec && M.p_vr(e, &mn, &mxv) == 0 && M.p_getv(e, 0, &v) == 0 && v == mn && g_nmsave < MAX_SAVED) {
          snprintf(g_msave[g_nmsave].card, sizeof g_msave[0].card, "%s", id);
          snprintf(g_msave[g_nmsave].elem, sizeof g_msave[0].elem, "%s", nm);
          g_msave[g_nmsave].raw = v;
          g_msave[g_nmsave].usedb = 0;
          g_nmsave++;
          M.p_setv(e, mn + (mxv - mn) * 3 / 4);
          if (verbose) printf("mixer %s: \"%s\" salida %ld -> %ld\n", id, nm, v, mn + (mxv - mn) * 3 / 4);
        }
      }
    }
  }
  M.close(mx);
}

/* todas las tarjetas USB (sea cual sea el sistema de audio): captura y salida audibles */
static void mixer_fix_usb(int verbose) {
  DIR *d = opendir("/proc/asound");
  if (!d) return;
  struct dirent *de;
  while ((de = readdir(d))) {
    if (strncmp(de->d_name, "card", 4)) continue;
    char p[300], id[64] = "";
    snprintf(p, sizeof p, "/proc/asound/%s/usbid", de->d_name);
    if (access(p, F_OK) != 0) continue;
    snprintf(p, sizeof p, "/proc/asound/%s/id", de->d_name);
    FILE *f = fopen(p, "r");
    if (!f) continue;
    if (fgets(id, sizeof id, f)) id[strcspn(id, "\r\n")] = 0;
    fclose(f);
    if (id[0]) mixer_fix(id, 1, 1, verbose);
  }
  closedir(d);
}

static void mixer_restore(void) {
  if (!g_nmsave || !mixer_load()) return;
  for (int i = 0; i < g_nmsave; i++) {
    snd_mixer_t *mx;
    char hw[64];
    snprintf(hw, sizeof hw, "hw:CARD=%s", g_msave[i].card);
    if (M.open(&mx, 0) < 0) continue;
    if (M.attach(mx, hw) == 0 && M.reg(mx, NULL, NULL) == 0 && M.load(mx) == 0)
      for (snd_mixer_elem_t *e = M.first(mx); e; e = M.next(e))
        if (!strcmp(M.name(e), g_msave[i].elem)) {
          if (g_msave[i].usedb) M.p_setdb(e, g_msave[i].db, 0);
          else M.p_setv(e, g_msave[i].raw);
        }
    M.close(mx);
  }
  g_nmsave = 0;
}

/* PipeWire / Pulse: se apaga el perfil de la tarjeta para que la suelte */
#define PW_FILE "/tmp/granubrick_pw_released"
static struct { char card[32], name[160], prof[96]; } g_pw[4];
static int g_npw;

static void pactl_env(void) {
  if (!getenv("XDG_RUNTIME_DIR")) setenv("XDG_RUNTIME_DIR", "/var/run", 0);
  if (!getenv("PULSE_SERVER") && access("/var/run/pulse/native", F_OK) == 0)
    setenv("PULSE_SERVER", "unix:/var/run/pulse/native", 0);
}
static int sh_ok(const char *cmd) {
  int r = system(cmd);
  return r == 0;
}

static void pw_save_file(void) {
  FILE *f = fopen(PW_FILE, "w");
  if (!f) return;
  for (int i = 0; i < g_npw; i++) fprintf(f, "%s %s\n", g_pw[i].name, g_pw[i].prof);
  fclose(f);
  if (!g_npw) remove(PW_FILE);
}

/* busca en "pactl list cards" la tarjeta con alsa.card = idx: nombre y perfil activo */
static int pw_find(int idx, char *found, size_t fn, char *fprof, size_t fpn) {
  pactl_env();
  FILE *p = popen("LC_ALL=C pactl list cards 2>/dev/null", "r");
  if (!p) return 0;
  char line[512], name[160] = "", prof[96] = "";
  int cur = -1;
  found[0] = fprof[0] = 0;
  for (int more = 1; more;) {
    more = fgets(line, sizeof line, p) != NULL;
    if (!more) strcpy(line, "Card #fin");
    char *t = line;
    while (*t == ' ' || *t == '\t') t++;
    t[strcspn(t, "\r\n")] = 0;
    if (!strncmp(t, "Card #", 6)) {
      if (cur == idx && !found[0]) { snprintf(found, fn, "%s", name); snprintf(fprof, fpn, "%s", prof); }
      cur = -1, name[0] = prof[0] = 0;
    } else if (!strncmp(t, "Name: ", 6)) snprintf(name, sizeof name, "%s", t + 6);
    else if (!strncmp(t, "alsa.card = \"", 13)) cur = atoi(t + 13);
    else if (!strncmp(t, "Active Profile: ", 16)) snprintf(prof, sizeof prof, "%s", t + 16);
  }
  pclose(p);
  return found[0] != 0;
}

static void pw_release(const char *id) {
  if (!id[0] || g_npw >= 4) return;
  for (int i = 0; i < g_npw; i++)
    if (!strcmp(g_pw[i].card, id)) return;
  int idx = card_index(id);
  if (idx < 0) return;
  char found[160], fprof[96];
  if (!pw_find(idx, found, sizeof found, fprof, sizeof fprof)) return;
  if (!found[0] || !fprof[0] || !strcmp(fprof, "off") || strchr(found, '\'')) return;
  char cmd[320];
  snprintf(cmd, sizeof cmd, "LC_ALL=C pactl set-card-profile '%s' off 2>/dev/null", found);
  if (!sh_ok(cmd)) return;
  snprintf(g_pw[g_npw].card, sizeof g_pw[0].card, "%s", id);
  snprintf(g_pw[g_npw].name, sizeof g_pw[0].name, "%s", found);
  snprintf(g_pw[g_npw].prof, sizeof g_pw[0].prof, "%s", fprof);
  g_npw++;
  pw_save_file();
  printf("PipeWire soltó %s (perfil %s)\n", found, fprof);
  SDL_Delay(300);
}

/* devuelve a PipeWire las tarjetas que ya no se usan (keep_a / keep_b: en uso) */
static void pw_restore_except(const char *keep_a, const char *keep_b) {
  for (int i = 0; i < g_npw;) {
    if ((keep_a && !strcmp(g_pw[i].card, keep_a)) || (keep_b && !strcmp(g_pw[i].card, keep_b))) { i++; continue; }
    char cmd[320];
    snprintf(cmd, sizeof cmd, "LC_ALL=C pactl set-card-profile '%s' '%s' 2>/dev/null", g_pw[i].name, g_pw[i].prof);
    sh_ok(cmd);
    printf("PipeWire recupera %s (%s)\n", g_pw[i].name, g_pw[i].prof);
    g_pw[i] = g_pw[--g_npw];
  }
  pw_save_file();
}

static int alsa_thread(void *u) {
  (void)u;
  static float buf[256 * 32];
  int nch = g_in_nch;
  while (atomic_load(&g_arun)) {
    long n = A.readi(g_apcm, buf, 256);
    if (n < 0) {
      if (A.recover(g_apcm, (int)n, 1) < 0) {
        printf("entrada ALSA detenida: %s\n", A.strerror((int)n));
        atomic_store(&g_ain_fail, (int)n);
        break;
      }
      continue;
    }
    push_capture(buf, (int)n, nch);
  }
  return 0;
}

static void alsa_close(void) {
  if (g_athr) { atomic_store(&g_arun, 0); SDL_WaitThread(g_athr, NULL); g_athr = NULL; }
  if (g_apcm) { A.close(g_apcm); g_apcm = NULL; }
  g_in_card[0] = 0;
}

/* abre "plughw:CARD=id,DEV=0" con nch canales (plug convierte formato y frecuencia) */
static int alsa_open(const char *dev, int nch, char *err, size_t esz) {
  if (!alsa_load()) { snprintf(err, esz, "no hay libasound"); return -1; }
  char cid[32];
  dev_card(dev, cid, sizeof cid);
  snprintf(g_in_card, sizeof g_in_card, "%s", cid);
  pw_release(cid);
  int r = -1;
  for (int tr = 0; tr < 10; tr++) { /* ocupada: se reintenta ~5 s */
    if (tr) SDL_Delay(500);
    r = A.open(&g_apcm, dev, SND_CAPTURE, 0);
    if (r != -16) break; /* -EBUSY */
  }
  if (r < 0) { snprintf(err, esz, "%s", A.strerror(r)); g_apcm = NULL; return -1; }
  r = A.set_params(g_apcm, SND_FLOAT_LE, SND_RW_INTERLEAVED, (unsigned)nch, GB_SR, 1, 20000);
  if (r < 0) { snprintf(err, esz, "%s", A.strerror(r)); A.close(g_apcm); g_apcm = NULL; return -1; }
  g_in_nch = nch;
  mixer_fix(cid, 1, 0, 1);
  atomic_store(&g_arun, 1);
  g_athr = SDL_CreateThread(alsa_thread, "alsa-in", NULL);
  return 0;
}

static void fill_input(float *in, int n) {
  const Source *s = g_cur_src >= 0 ? &g_src[g_cur_src] : NULL;
  if (s && s->kind == SRC_WAV && g_wav) {
    for (int i = 0; i < n; i++) {
      in[2 * i] = g_wav[2 * g_wav_pos];
      in[2 * i + 1] = g_wav[2 * g_wav_pos + 1];
      if (++g_wav_pos >= g_wav_len) g_wav_pos = 0;
    }
    return;
  }
  if (s && ((s->kind == SRC_CAPTURE && g_cap) || (s->kind == SRC_ALSA && g_apcm))) {
    unsigned w = atomic_load_explicit(&g_fifo_w, memory_order_acquire);
    unsigned r = atomic_load_explicit(&g_fifo_r, memory_order_relaxed);
    unsigned avail = w - r;
    /* si la captura va adelantada (relojes distintos), se recorta la latencia */
    unsigned target = (unsigned)(2 * n + g_block);
    if (avail > target + 2048) r = w - target, avail = target;
    int got = (int)(avail < (unsigned)n ? avail : (unsigned)n);
    for (int i = 0; i < got; i++) {
      unsigned k = (r + i) % FIFO_LEN;
      in[2 * i] = g_fifo[2 * k];
      in[2 * i + 1] = g_fifo[2 * k + 1];
    }
    if (got < n) {
      memset(in + 2 * got, 0, sizeof(float) * 2 * (n - got));
      atomic_fetch_add(&g_underruns, 1);
    }
    atomic_store_explicit(&g_fifo_r, r + got, memory_order_release);
    return;
  }
  memset(in, 0, sizeof(float) * 2 * n);
}

/* grabación de la salida: el audio deja las muestras aquí y la interfaz las escribe en el WAV */
#define OREC_LEN (GB_SR * 2)
static float g_orec[OREC_LEN * 2];
static atomic_uint g_orec_w, g_orec_r;
static atomic_int g_orec_on;

static void play_cb(void *u, Uint8 *stream, int bytes) {
  (void)u;
  static float in[2 * 1024], out[2 * 1024];
  float *dst = (float *)stream;
  int nch = g_out_nch, cl = atomic_load_explicit(&g_out_l, memory_order_relaxed),
      cr = atomic_load_explicit(&g_out_r, memory_order_relaxed);
  if (cl >= nch) cl = 0;
  if (cr >= nch) cr = cl;
  memset(stream, 0, (size_t)bytes);
  int n = bytes / (int)(nch * sizeof(float));
  while (n > 0) {
    int c = n > 1024 ? 1024 : n;
    fill_input(in, c);
    gb_process(&E, in, out, c);
    if (atomic_load_explicit(&g_tone, memory_order_relaxed)) { /* 440 Hz que se enciende y apaga */
      static unsigned ph;
      for (int i = 0; i < c; i++, ph++) {
        float t = (ph % GB_SR) < GB_SR * 6 / 10 ? 0.25f * sinf(6.2831853f * 440.f * (ph % GB_SR) / GB_SR) : 0.f;
        out[2 * i] += t, out[2 * i + 1] += t;
      }
    }
    if (cl == cr)
      for (int i = 0; i < c; i++) dst[nch * i + cl] = 0.5f * (out[2 * i] + out[2 * i + 1]);
    else
      for (int i = 0; i < c; i++) { dst[nch * i + cl] = out[2 * i]; dst[nch * i + cr] = out[2 * i + 1]; }
    if (atomic_load_explicit(&g_orec_on, memory_order_relaxed)) {
      unsigned w = atomic_load_explicit(&g_orec_w, memory_order_relaxed);
      unsigned r = atomic_load_explicit(&g_orec_r, memory_order_acquire);
      for (int i = 0; i < c && w - r < OREC_LEN; i++, w++) {
        g_orec[2 * (w % OREC_LEN)] = out[2 * i];
        g_orec[2 * (w % OREC_LEN) + 1] = out[2 * i + 1];
      }
      atomic_store_explicit(&g_orec_w, w, memory_order_release);
    }
    dst += nch * c;
    n -= c;
  }
  atomic_fetch_add_explicit(&g_out_blocks, 1, memory_order_relaxed);
}

/* ---- salida ALSA directa: escribe en la tarjeta (por ejemplo la interfaz USB) sin pasar por
 * SDL. un hilo pide audio a play_cb y lo escribe; g_amx hace de "lock" del audio */
static snd_pcm_t *g_aout;
static SDL_Thread *g_aothr;
static atomic_int g_aorun;
static SDL_mutex *g_amx;

static int alsa_out_thread(void *u) {
  (void)u;
  static float buf[256 * 32];
  int nch = g_out_nch;
  while (atomic_load(&g_aorun)) {
    SDL_LockMutex(g_amx);
    play_cb(NULL, (Uint8 *)buf, (int)(256 * nch * sizeof(float)));
    SDL_UnlockMutex(g_amx);
    long n = A.writei(g_aout, buf, 256);
    if (n < 0 && A.recover(g_aout, (int)n, 1) < 0) {
      printf("salida ALSA detenida: %s\n", A.strerror((int)n));
      atomic_store(&g_aout_fail, (int)n);
      break;
    }
  }
  return 0;
}

static void alsa_out_close(void) {
  if (g_aothr) { atomic_store(&g_aorun, 0); SDL_WaitThread(g_aothr, NULL); g_aothr = NULL; }
  if (g_aout) { A.close(g_aout); g_aout = NULL; }
  g_out_card[0] = 0;
}

static int alsa_out_open(const char *dev, int nch, char *err, size_t esz) {
  if (!alsa_load()) { snprintf(err, esz, "no hay libasound"); return -1; }
  char cid[32];
  dev_card(dev, cid, sizeof cid);
  snprintf(g_out_card, sizeof g_out_card, "%s", cid);
  pw_release(cid);
  int r = -1;
  for (int tr = 0; tr < 10; tr++) {
    if (tr) SDL_Delay(500);
    r = A.open(&g_aout, dev, 0 /* reproducción */, 0);
    if (r != -16) break;
  }
  if (r < 0) { snprintf(err, esz, "%s", A.strerror(r)); g_aout = NULL; return -1; }
  unsigned lat = (unsigned)(4.0 * g_block / GB_SR * 1e6);
  if (lat < 20000) lat = 20000;
  r = A.set_params(g_aout, SND_FLOAT_LE, SND_RW_INTERLEAVED, (unsigned)nch, GB_SR, 1, lat);
  if (r < 0) { snprintf(err, esz, "%s", A.strerror(r)); A.close(g_aout); g_aout = NULL; return -1; }
  if (!g_amx) g_amx = SDL_CreateMutex();
  mixer_fix(cid, 0, 1, 1);
  g_out_nch = nch;
  atomic_store(&g_aorun, 1);
  g_aothr = SDL_CreateThread(alsa_out_thread, "alsa-out", NULL);
  return 0;
}

/* "lock" del audio, sea SDL o la salida ALSA directa */
static void audio_lock(void) {
  if (g_aout) SDL_LockMutex(g_amx);
  else if (g_play) SDL_LockAudioDevice(g_play);
}
static void audio_unlock(void) {
  if (g_aout) SDL_UnlockMutex(g_amx);
  else if (g_play) SDL_UnlockAudioDevice(g_play);
}

static float *load_wav_f32(const char *path, int *frames) {
  SDL_AudioSpec spec;
  Uint8 *buf;
  Uint32 len;
  if (!SDL_LoadWAV(path, &spec, &buf, &len)) return NULL;
  SDL_AudioCVT cvt;
  if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, 2, GB_SR) < 0) {
    SDL_FreeWAV(buf);
    return NULL;
  }
  cvt.len = (int)len;
  cvt.buf = SDL_malloc((size_t)cvt.len * cvt.len_mult);
  memcpy(cvt.buf, buf, len);
  SDL_FreeWAV(buf);
  SDL_ConvertAudio(&cvt);
  int n = cvt.len_cvt / (int)(2 * sizeof(float));
  float *x = malloc(sizeof(float) * 2 * (n > 0 ? n : 1));
  memcpy(x, cvt.buf, sizeof(float) * 2 * n);
  SDL_free(cvt.buf);
  *frames = n;
  return n > 0 ? x : (free(x), NULL);
}

static int cmp_src(const void *a, const void *b) {
  return strcasecmp(((const Source *)a)->name, ((const Source *)b)->name);
}

static void scan_sources(const char *extra_wav) {
  g_nsrc = 0;
  int nc = SDL_GetNumAudioDevices(1);
  for (int i = 0; i < nc && g_nsrc < MAX_SRC; i++) {
    const char *nm = SDL_GetAudioDeviceName(i, 1);
    if (!nm) continue;
    Source *s = &g_src[g_nsrc++];
    s->kind = SRC_CAPTURE;
    snprintf(s->name, sizeof s->name, "%s", nm);
    snprintf(s->path, sizeof s->path, "%s", nm);
  }
  /* tarjetas con grabación, directas por ALSA */
  FILE *cf = alsa_load() ? fopen("/proc/asound/cards", "r") : NULL;
  char line[256];
  while (cf && fgets(line, sizeof line, cf) && g_nsrc < MAX_SRC) {
    int card;
    char id[64], drv[64], shortname[128], pth[64];
    if (sscanf(line, " %d [%63[^] ] ]: %63s - %127[^\n]", &card, id, drv, shortname) != 4) continue;
    snprintf(pth, sizeof pth, "/proc/asound/card%d/pcm0c", card);
    struct stat st;
    if (stat(pth, &st)) continue;
    int nch = proc_channels(shortname, 1);
    Source *s = &g_src[g_nsrc++];
    s->kind = SRC_ALSA;
    if (nch > 0) snprintf(s->name, sizeof s->name, "%.60s (ALSA, %d can.)", shortname, nch);
    else snprintf(s->name, sizeof s->name, "%.60s (ALSA)", shortname);
    snprintf(s->path, sizeof s->path, "plughw:CARD=%s,DEV=0", id);
  }
  if (cf) fclose(cf);
  int first_wav = g_nsrc;
  if (extra_wav && g_nsrc < MAX_SRC) {
    Source *s = &g_src[g_nsrc++];
    s->kind = SRC_WAV;
    const char *b = strrchr(extra_wav, '/');
    snprintf(s->name, sizeof s->name, "%s", b ? b + 1 : extra_wav);
    snprintf(s->path, sizeof s->path, "%s", extra_wav);
  }
  DIR *d = opendir(g_samples_dir);
  if (d) {
    struct dirent *de;
    while ((de = readdir(d)) && g_nsrc < MAX_SRC) {
      size_t l = strlen(de->d_name);
      if (l < 5 || strcasecmp(de->d_name + l - 4, ".wav")) continue;
      if (extra_wav && !strcmp(de->d_name, g_src[first_wav].name)) continue; /* ya está por --wav */
      Source *s = &g_src[g_nsrc++];
      s->kind = SRC_WAV;
      snprintf(s->name, sizeof s->name, "%s", de->d_name);
      snprintf(s->path, sizeof s->path, "%s/%s", g_samples_dir, de->d_name);
    }
    closedir(d);
    qsort(g_src + first_wav + (extra_wav ? 1 : 0), g_nsrc - first_wav - (extra_wav ? 1 : 0), sizeof(Source), cmp_src);
  }
  if (g_nsrc < MAX_SRC) {
    Source *s = &g_src[g_nsrc++];
    s->kind = SRC_NONE;
    snprintf(s->name, sizeof s->name, "SILENCIO");
  }
}

/* error de SDL en palabras: "ocupada" es lo normal con ALSA si PipeWire tiene la tarjeta */
static const char *audio_err(void) {
  const char *e = SDL_GetError();
  if (strstr(e, "busy")) return "ocupada (la usa otro programa: PipeWire/Pulse)";
  if (strstr(e, "No such") || strstr(e, "not found")) return "no existe";
  return e;
}

static void set_source(int idx) {
  if (idx < 0 || idx >= g_nsrc) return;
  Source *s = &g_src[idx];
  if (g_cap) {
    SDL_CloseAudioDevice(g_cap);
    g_cap = 0;
  }
  alsa_close();
  float *nw = NULL;
  int nl = 0;
  if (s->kind == SRC_WAV) {
    nw = load_wav_f32(s->path, &nl);
    if (!nw) snprintf(g_status, sizeof g_status, "no se pudo leer %s", s->name);
  }
  if (s->kind == SRC_ALSA) {
    atomic_store(&g_fifo_w, 0);
    atomic_store(&g_fifo_r, 0);
    /* los canales: los que dice Linux (/proc) o los forzados en el cfg; si no se sabe, 2
     * (plughw aceptaría cualquier número, inventando los que faltan) */
    char tmp[96], err[128] = "";
    snprintf(tmp, sizeof tmp, "%s", s->name);
    char *par = strstr(tmp, " (ALSA");
    if (par) *par = 0;
    int pc = g_force_in_ch > 0 ? g_force_in_ch : proc_channels(tmp, 1);
    if (pc > 32) pc = 32;
    int ok = alsa_open(s->path, pc > 0 ? pc : 2, err, sizeof err);
    if (ok < 0 && pc > 2) ok = alsa_open(s->path, 2, err, sizeof err);
    if (ok < 0) {
      snprintf(g_status, sizeof g_status, "entrada %.40s [ALSA directa]: %s", tmp, is_busy(err) ? "ocupada por PipeWire" : err);
      printf("%s\n", g_status);
    }
    else {
      if (ch_find(g_in_nch, g_in_want_l, g_in_want_r) < 0) { g_in_want_l = 0; g_in_want_r = g_in_nch > 1; }
      atomic_store(&g_in_l, g_in_want_l);
      atomic_store(&g_in_r, g_in_want_r);
      printf("entrada %s (%s): %d canales\n", s->name, s->path, g_in_nch);
      g_status[0] = 0;
    }
  }
  if (s->kind == SRC_CAPTURE) {
    SDL_AudioSpec want = {0}, have;
    want.freq = GB_SR;
    want.format = AUDIO_F32SYS;
    int dc = g_force_in_ch > 0 ? g_force_in_ch : dev_channels(s->path, 1);
    want.channels = (Uint8)(dc > 0 ? (dc > 32 ? 32 : dc) : 2);
    want.samples = (Uint16)g_block;
    want.callback = cap_cb;
    atomic_store(&g_fifo_w, 0);
    atomic_store(&g_fifo_r, 0);
    g_cap = SDL_OpenAudioDevice(s->path, 1, &want, &have, SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
    if (!g_cap && want.channels != 2) { /* no aceptó sus propios canales: estéreo */
      want.channels = 2;
      g_cap = SDL_OpenAudioDevice(s->path, 1, &want, &have, 0);
    }
    if (!g_cap) {
      const char *drv = SDL_GetCurrentAudioDriver();
      snprintf(g_status, sizeof g_status, "entrada %.40s [%s]: %s", s->name, drv ? drv : "-", audio_err());
      printf("%s\n", g_status);
    }
    else {
      g_in_nch = have.channels > 0 ? have.channels : 2;
      if (ch_find(g_in_nch, g_in_want_l, g_in_want_r) < 0) { g_in_want_l = 0; g_in_want_r = g_in_nch > 1; }
      atomic_store(&g_in_l, g_in_want_l);
      atomic_store(&g_in_r, g_in_want_r);
      printf("entrada %s: %d canales (usa %d+%d)\n", s->name, g_in_nch, g_in_want_l + 1, g_in_want_r + 1);
      SDL_PauseAudioDevice(g_cap, 0);
      g_status[0] = 0;
    }
  }
  audio_lock();
  float *old = g_wav;
  g_wav = nw;
  g_wav_len = nl;
  g_wav_pos = 0;
  g_cur_src = idx;
  audio_unlock();
  free(old);
}

/* ------------------------------------------------------------------ salida y sistema de audio */
#define MAX_OUT 32
static char g_outs[MAX_OUT][96] = {"POR DEFECTO"}; /* 0 = la de por defecto del sistema */
static char g_out_alsa[MAX_OUT][64];  /* no vacío: salida ALSA directa (plughw:...) */
static int g_nout = 1, g_cur_out;
static char g_saved_out[96], g_saved_drv[32];
#define MAX_DRV 12
static const char *g_drvs[MAX_DRV];
static int g_ndrv, g_cur_drv = -1;

static void scan_outputs(void) {
  snprintf(g_outs[0], sizeof g_outs[0], "POR DEFECTO");
  g_nout = 1;
  g_out_alsa[0][0] = 0;
  int n = SDL_GetNumAudioDevices(0);
  for (int i = 0; i < n && g_nout < MAX_OUT; i++) {
    const char *nm = SDL_GetAudioDeviceName(i, 0);
    if (nm) { g_out_alsa[g_nout][0] = 0; snprintf(g_outs[g_nout++], sizeof g_outs[0], "%s", nm); }
  }
  /* tarjetas con reproducción, directas por ALSA */
  FILE *cf = alsa_load() ? fopen("/proc/asound/cards", "r") : NULL;
  char line[256];
  while (cf && fgets(line, sizeof line, cf) && g_nout < MAX_OUT) {
    int card;
    char id[64], drv[64], shortname[128], pth[64];
    if (sscanf(line, " %d [%63[^] ] ]: %63s - %127[^\n]", &card, id, drv, shortname) != 4) continue;
    snprintf(pth, sizeof pth, "/proc/asound/card%d/pcm0p", card);
    struct stat st;
    if (stat(pth, &st)) continue;
    int nch = proc_channels(shortname, 0);
    if (nch > 0) snprintf(g_outs[g_nout], sizeof g_outs[0], "%.60s (ALSA, %d can.)", shortname, nch);
    else snprintf(g_outs[g_nout], sizeof g_outs[0], "%.60s (ALSA)", shortname);
    snprintf(g_out_alsa[g_nout], sizeof g_out_alsa[0], "plughw:CARD=%s,DEV=0", id);
    g_nout++;
  }
  if (cf) fclose(cf);
}

static void scan_drivers(void) {
  g_ndrv = 0;
  for (int i = 0; i < SDL_GetNumAudioDrivers() && g_ndrv < MAX_DRV; i++) {
    const char *d = SDL_GetAudioDriver(i);
    if (!strcmp(d, "disk") || !strcmp(d, "dummy")) continue;
    g_drvs[g_ndrv++] = d;
  }
  const char *cur = SDL_GetCurrentAudioDriver();
  g_cur_drv = -1;
  for (int i = 0; cur && i < g_ndrv; i++) if (!strcmp(g_drvs[i], cur)) g_cur_drv = i;
}

static void play_cb(void *u, Uint8 *stream, int bytes);

/* abre la salida idx (0 = por defecto). devuelve 0 si va bien */
static int open_output(int idx) {
  if (idx < 0 || idx >= g_nout) idx = 0;
  if (g_play) { SDL_CloseAudioDevice(g_play); g_play = 0; }
  alsa_out_close();
  if (g_out_alsa[idx][0]) {
    char tmp[96], err[128] = "";
    snprintf(tmp, sizeof tmp, "%s", g_outs[idx]);
    char *par = strstr(tmp, " (ALSA");
    if (par) *par = 0;
    int pc = g_force_out_ch > 0 ? g_force_out_ch : proc_channels(tmp, 0);
    if (pc > 32) pc = 32;
    int ok = alsa_out_open(g_out_alsa[idx], pc > 0 ? pc : 2, err, sizeof err);
    if (ok < 0 && pc > 2) ok = alsa_out_open(g_out_alsa[idx], 2, err, sizeof err);
    if (ok < 0) {
      snprintf(g_status, sizeof g_status, "salida %.40s [ALSA directa]: %s", tmp, is_busy(err) ? "ocupada por PipeWire" : err);
      printf("%s\n", g_status);
      return -1;
    }
    g_cur_out = idx;
    if (ch_find(g_out_nch, g_out_want_l, g_out_want_r) < 0) { g_out_want_l = 0; g_out_want_r = g_out_nch > 1; }
    atomic_store(&g_out_l, g_out_want_l);
    atomic_store(&g_out_r, g_out_want_r);
    printf("salida %s (%s): %d canales\n", g_outs[idx], g_out_alsa[idx], g_out_nch);
    return 0;
  }
  const char *name = idx ? g_outs[idx] : NULL;
  SDL_AudioSpec want = {0}, have;
  want.freq = GB_SR;
  want.format = AUDIO_F32SYS;
  int dc = g_force_out_ch > 0 ? g_force_out_ch : dev_channels(name, 0);
  want.channels = (Uint8)(dc > 0 ? (dc > 32 ? 32 : dc) : 2);
  want.samples = (Uint16)g_block;
  want.callback = play_cb;
  Uint8 ch0 = want.channels;
  for (int tr = 0; tr < 10 && !g_play; tr++) { /* si está ocupada, se reintenta ~5 s */
    if (tr) SDL_Delay(500);
    want.channels = ch0;
    g_play = SDL_OpenAudioDevice(name, 0, &want, &have, SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
    if (!g_play && want.channels != 2) {
      want.channels = 2;
      g_play = SDL_OpenAudioDevice(name, 0, &want, &have, 0);
    }
    if (!g_play && !is_busy(SDL_GetError())) break;
  }
  if (!g_play) {
    const char *drv = SDL_GetCurrentAudioDriver();
    snprintf(g_status, sizeof g_status, "salida %.40s [%s]: %s", g_outs[idx], drv ? drv : "-", audio_err());
    printf("%s\n", g_status);
    return -1;
  }
  g_cur_out = idx;
  g_out_nch = have.channels > 0 ? have.channels : 2;
  if (ch_find(g_out_nch, g_out_want_l, g_out_want_r) < 0) { g_out_want_l = 0; g_out_want_r = g_out_nch > 1; }
  atomic_store(&g_out_l, g_out_want_l);
  atomic_store(&g_out_r, g_out_want_r);
  printf("salida %s: %d canales, %d Hz, %d muestras por bloque (usa %d+%d)\n", g_outs[idx], g_out_nch, have.freq,
         have.samples, g_out_want_l + 1, g_out_want_r + 1);
  SDL_PauseAudioDevice(g_play, 0);
  return 0;
}

static int find_output(const char *name) {
  for (int i = 1; i < g_nout; i++) if (!strcmp(g_outs[i], name)) return i;
  return 0;
}

/* abre idx; si no puede, la de por defecto y luego cualquier otra que esté libre */
static int open_output_any(int idx) {
  if (open_output(idx) == 0) return 0;
  char why[160];
  snprintf(why, sizeof why, "%s", g_status);
  for (int i = -1; i < g_nout; i++) {
    int k = i < 0 ? 0 : i;
    if (k == idx || (i >= 0 && k == 0)) continue;
    if (open_output(k) == 0) {
      snprintf(g_status, sizeof g_status, "%.90s -> uso %.60s", why, g_outs[k]);
      return 0;
    }
  }
  snprintf(g_status, sizeof g_status, "%s", why);
  return -1;
}

static void scan_sources(const char *extra_wav);

/* cambia el sistema de audio (pulseaudio, pipewire, alsa...): con ALSA se ven las
 * tarjetas directamente, con todos sus canales */
static int set_driver_keep(const char *drv, const char *src_keep, const char *out_keep) {
  char src[96], out[96], oldn[32], why[200] = "";
  snprintf(src, sizeof src, "%s", src_keep);
  snprintf(out, sizeof out, "%s", out_keep);
  const char *old = SDL_GetCurrentAudioDriver();
  snprintf(oldn, sizeof oldn, "%s", old ? old : "");
  g_status[0] = 0;
  if (g_cap) { SDL_CloseAudioDevice(g_cap); g_cap = 0; }
  if (g_play) { SDL_CloseAudioDevice(g_play); g_play = 0; }
  /* se prueba el pedido, luego el de antes y luego el que eligió SDL al arrancar */
  const char *order[3] = {drv, oldn, g_auto_drv};
  int got = -1;
  for (int k = 0; k < 3 && got < 0; k++) {
    const char *d = order[k];
    if (!d || !d[0] || (k > 0 && !strcmp(d, drv)) || (k == 2 && !strcmp(d, oldn))) continue;
    SDL_AudioQuit();
    if (SDL_AudioInit(d) < 0) {
      if (!why[0]) snprintf(why, sizeof why, "%s no arranca: %.120s", d, SDL_GetError());
      printf("audio %s no arranca: %s\n", d, SDL_GetError());
      continue;
    }
    scan_drivers();
    scan_sources(g_extra_wav);
    scan_outputs();
    if (open_output_any(find_output(out)) == 0) { got = k; break; }
    if (!why[0]) snprintf(why, sizeof why, "%.180s", g_status);
  }
  if (got < 0) { /* nada: lo que SDL quiera */
    SDL_AudioQuit();
    SDL_AudioInit(NULL);
    scan_drivers();
    scan_sources(g_extra_wav);
    scan_outputs();
    open_output_any(0);
  }
  int pick = g_nsrc - 1; /* SILENCIO si la entrada ya no existe */
  for (int i = 0; i < g_nsrc; i++) if (!strcmp(g_src[i].name, src)) pick = i;
  if (!src[0]) pick = 0;
  g_cur_src = -1;
  char st[160];
  snprintf(st, sizeof st, "%s", g_status);
  set_source(pick);
  const char *now = SDL_GetCurrentAudioDriver();
  if (got != 0) {
    snprintf(g_status, sizeof g_status, "%.150s -> uso %s", why[0] ? why : st, now ? now : "-");
    printf("%s\n", g_status);
  } else if (!g_status[0] && st[0]) snprintf(g_status, sizeof g_status, "%s", st);
  return got == 0 ? 0 : -1;
}

/* vuelve a listar entradas y salidas (se enchufó o desenchufó algo, o el sistema las
 * anunció tarde), sin cortar lo que está sonando si sigue existiendo */
static void rescan_devices(void) {
  char src[96] = "", out[96] = "";
  if (g_cur_src >= 0) snprintf(src, sizeof src, "%s", g_src[g_cur_src].name);
  if (g_cur_out > 0) snprintf(out, sizeof out, "%s", g_outs[g_cur_out]);
  int srckind = g_cur_src >= 0 ? g_src[g_cur_src].kind : SRC_NONE;
  audio_lock();
  scan_sources(g_extra_wav);
  int pick = -1;
  for (int i = 0; i < g_nsrc; i++) if (!strcmp(g_src[i].name, src) && g_src[i].kind == srckind) pick = i;
  if (pick >= 0) g_cur_src = pick;
  audio_unlock();
  scan_outputs();
  int o = out[0] ? find_output(out) : 0;
  if (out[0] && o == 0) open_output_any(0); /* la salida que se usaba ya no está */
  else g_cur_out = o;
  if (pick < 0 && src[0]) { /* la entrada que se usaba ya no está */
    g_cur_src = -1;
    set_source(g_nsrc - 1); /* SILENCIO */
  }
}

static int set_driver(const char *drv) {
  return set_driver_keep(drv, g_cur_src >= 0 ? g_src[g_cur_src].name : "", g_cur_out ? g_outs[g_cur_out] : "");
}

/* ------------------------------------------------------------------ ajustes */
static char g_saved_src[96];

/* botones crudos de joystick, para firmwares sin mapeo de mando: joy_a 1, joy_up 13, ... */
static const char *JOYKEYS[] = {"up", "down", "left", "right", "l1", "r1", "l2", "r2", "a", "b", "x", "y",
                                "select", "start", "menu", "l3", "r3"};
#define NJOY ((int)(sizeof JOYKEYS / sizeof JOYKEYS[0]))
static int g_joymap[NJOY] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
/* ejes crudos de los joysticks (si el firmware no tiene mapeo): axis_lx 0 ... */
static const char *AXISKEYS[4] = {"lx", "ly", "rx", "ry"};
static int g_axismap[4] = {0, 1, 2, 3};

/* escala propia: "escala 0 3 7 10" */
static void parse_scale(const char *v) {
  float t[12];
  int n = 0;
  const char *p = v;
  while (*p && n < 12) {
    char *end;
    float x = strtof(p, &end);
    if (end == p) break;
    if (x >= 0.f && x < 12.f) t[n++] = x;
    p = end;
  }
  if (n) { memcpy(E.custom_scale, t, sizeof(float) * n); E.custom_n = n; }
}

/* lee un archivo de ajustes. sys = 1 también lee lo del sistema (no las memorias) */
static int read_settings(const char *path, float *p, float (*mod)[P_COUNT], int sys) {
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    char k[32], v[96];
    if (sscanf(line, "%31s %95[^\n]", k, v) != 2) continue;
    if (!strcmp(k, "mod")) {
      char sk[16], pk[32];
      float amt;
      if (mod && sscanf(v, "%15s %31s %f", sk, pk, &amt) == 3) {
        int s = gb_src_by_key(sk), id = gb_param_by_key(pk);
        if (s >= 0 && id >= 0 && !(GB_PARAMS[id].flags & F_NOMOD)) mod[s][id] = amt < -1 ? -1 : amt > 1 ? 1 : amt;
      }
      continue;
    }
    if (sys) {
      if (!strcmp(k, "source")) { snprintf(g_saved_src, sizeof g_saved_src, "%s", v); continue; }
      {
        int bi = -1;
        for (int i = 0; i < NBIND; i++)
          if (!strcmp(k, BIND_KEY[i]) || (!strncmp(k, "boton_", 6) && !strcmp(k + 6, BIND_KEY[i]))) bi = i;
        if (!strcmp(k, "botones_v")) { g_bver = atoi(v); continue; }
        if (bi >= 0 && bi < B_LAYER_L && g_bver < 2) continue; /* versión vieja: nombres por posición */
        if (bi >= 0) {
          char kind[16];
          int val = 0;
          if (sscanf(v, "%15s %d", kind, &val) >= 1) {
            g_bk[bi] = !strcmp(kind, "joy") ? 1 : !strcmp(kind, "tecla") ? 2 : !strcmp(kind, "ctl") ? 3 : 0;
            g_bv[bi] = val;
          }
          continue;
        }
      }
      if (!strcmp(k, "salida")) { snprintf(g_saved_out, sizeof g_saved_out, "%s", v); continue; }
      if (!strcmp(k, "audio")) { snprintf(g_saved_drv, sizeof g_saved_drv, "%s", v); continue; }
      if (!strcmp(k, "canales_entrada")) { sscanf(v, "%d %d", &g_in_want_l, &g_in_want_r); continue; }
      if (!strcmp(k, "canales_salida")) { sscanf(v, "%d %d", &g_out_want_l, &g_out_want_r); continue; }
      if (!strcmp(k, "forzar_canales_entrada")) { g_force_in_ch = atoi(v); continue; }
      if (!strcmp(k, "forzar_canales_salida")) { g_force_out_ch = atoi(v); continue; }
      if (!strcmp(k, "escala")) { parse_scale(v); continue; }
      if (!strncmp(k, "joy_", 4)) {
        for (int j = 0; j < NJOY; j++)
          if (!strcmp(k + 4, JOYKEYS[j])) g_joymap[j] = atoi(v);
        continue;
      }
      if (!strncmp(k, "axis_", 5)) {
        for (int j = 0; j < 4; j++)
          if (!strcmp(k + 5, AXISKEYS[j])) g_axismap[j] = atoi(v);
        continue;
      }
    }
    int id = gb_param_by_key(k);
    if (id >= 0 && (sys || !(GB_PARAMS[id].flags & F_SYS))) {
      float x = (float)atof(v);
      if (x < GB_PARAMS[id].min) x = GB_PARAMS[id].min;
      if (x > GB_PARAMS[id].max) x = GB_PARAMS[id].max;
      p[id] = x;
    }
  }
  fclose(f);
  return 0;
}

static void write_settings(FILE *f, int sys) {
  for (int i = 0; i < P_COUNT; i++)
    if (sys || !(GB_PARAMS[i].flags & F_SYS)) fprintf(f, "%s %g\n", GB_PARAMS[i].key, E.p[i]);
  for (int s = 0; s < GB_NSRC; s++)
    for (int i = 0; i < P_COUNT; i++)
      if (E.mod[s][i] != 0.f) fprintf(f, "mod %s %s %g\n", GB_SRC_KEYS[s], GB_PARAMS[i].key, E.mod[s][i]);
}

static void load_cfg(void) { read_settings(CFG_FILE, E.p, E.mod, 1); }

static void save_cfg(void) {
  FILE *f = fopen(CFG_FILE, "w");
  if (!f) return;
  write_settings(f, 1);
  if (g_cur_src >= 0) fprintf(f, "source %s\n", g_src[g_cur_src].name);
  if (g_cur_drv >= 0) fprintf(f, "audio %s\n", g_drvs[g_cur_drv]);
  if (g_cur_out > 0) fprintf(f, "salida %s\n", g_outs[g_cur_out]);
  fprintf(f, "botones_v 2\n");
  for (int i = 0; i < NBIND; i++) {
    static const char *kn[4] = {"nada", "joy", "tecla", "ctl"};
    if (i >= B_LAYER_L) { if (g_bk[i]) fprintf(f, "%s %s %d\n", BIND_KEY[i], kn[g_bk[i]], g_bv[i]); }
    else fprintf(f, "boton_%s %s %d\n", BIND_KEY[i], kn[g_bk[i]], g_bv[i]);
  }
  fprintf(f, "canales_entrada %d %d\n", g_in_want_l, g_in_want_r);
  fprintf(f, "canales_salida %d %d\n", g_out_want_l, g_out_want_r);
  if (g_force_in_ch > 0) fprintf(f, "forzar_canales_entrada %d\n", g_force_in_ch);
  if (g_force_out_ch > 0) fprintf(f, "forzar_canales_salida %d\n", g_force_out_ch);
  fprintf(f, "escala");
  for (int i = 0; i < E.custom_n; i++) fprintf(f, " %g", E.custom_scale[i]);
  fprintf(f, "\n");
  for (int j = 0; j < NJOY; j++)
    if (g_joymap[j] >= 0) fprintf(f, "joy_%s %d\n", JOYKEYS[j], g_joymap[j]);
  for (int j = 0; j < 4; j++)
    if (g_axismap[j] != j) fprintf(f, "axis_%s %d\n", AXISKEYS[j], g_axismap[j]);
  fclose(f);
}

/* ------------------------------------------------------------------ memorias */
#define MEM_DIR "memorias"
static int g_mem_slot = 1;
static Uint32 g_save_armed; /* GUARDAR pide confirmación: hay que pulsar dos veces */

static void mem_path(int n, char *buf, int len) { snprintf(buf, len, MEM_DIR "/%d.cfg", n); }
static int mem_exists(int n) {
  char p[64];
  mem_path(n, p, sizeof p);
  FILE *f = fopen(p, "r");
  if (f) fclose(f);
  return f != NULL;
}

static void lock(void);
static void unlock(void);
static void toast(const char *msg);

static void mem_save(int n) {
  char p[64], b[64];
  mkdir(MEM_DIR, 0755);
  mem_path(n, p, sizeof p);
  FILE *f = fopen(p, "w");
  if (!f) { toast("no se pudo guardar"); return; }
  lock();
  write_settings(f, 0);
  unlock();
  fclose(f);
  snprintf(b, sizeof b, "GUARDADA en memoria %d", n);
  toast(b);
}

static void mem_load(int n) {
  char p[64], b[64];
  static float np[P_COUNT], nm[GB_NSRC][P_COUNT];
  mem_path(n, p, sizeof p);
  memcpy(np, E.p, sizeof np);
  memset(nm, 0, sizeof nm);
  if (read_settings(p, np, nm, 0)) { snprintf(b, sizeof b, "memoria %d vacía", n); toast(b); return; }
  lock();
  memcpy(E.p, np, sizeof np);
  memcpy(E.mod, nm, sizeof nm);
  unlock();
  snprintf(b, sizeof b, "MEMORIA %d cargada", n);
  toast(b);
}

/* morph: interpola entre dos memorias según MORPH A>B (que se puede modular) */
static float g_morph_a[P_COUNT], g_morph_b[P_COUNT];
static int g_morph_ab = -1;
static float g_morph_last = -1.f;

static void morph_update(void) {
  int a = (int)E.p[P_MORPH_A], b = (int)E.p[P_MORPH_B];
  if (!a || !b) { g_morph_ab = -1; return; }
  if (a * 16 + b != g_morph_ab) {
    char p[64];
    memcpy(g_morph_a, E.p, sizeof g_morph_a);
    memcpy(g_morph_b, E.p, sizeof g_morph_b);
    mem_path(a, p, sizeof p);
    int ea = read_settings(p, g_morph_a, NULL, 0);
    mem_path(b, p, sizeof p);
    int eb = read_settings(p, g_morph_b, NULL, 0);
    if (ea || eb) { toast("MORPH: guarda antes esas memorias"); E.p[P_MORPH_A] = E.p[P_MORPH_B] = 0; return; }
    g_morph_ab = a * 16 + b;
    g_morph_last = -1.f;
  }
  float t = E.m[P_MORPH] / 100.f;
  if (fabsf(t - g_morph_last) < 0.002f) return;
  g_morph_last = t;
  lock();
  for (int i = 0; i < P_COUNT; i++) {
    const GbParamInfo *pi = &GB_PARAMS[i];
    if (pi->flags & F_SYS) continue;
    if (pi->curve == CURVE_ENUM) E.p[i] = t < 0.5f ? g_morph_a[i] : g_morph_b[i];
    else if (pi->curve == CURVE_EXP) E.p[i] = g_morph_a[i] * powf(g_morph_b[i] / g_morph_a[i], t);
    else E.p[i] = g_morph_a[i] + (g_morph_b[i] - g_morph_a[i]) * t;
  }
  unlock();
}

/* ------------------------------------------------------------------ grabar la salida */
static FILE *g_orec_f;
static unsigned g_orec_frames;
static char g_orec_name[96];

static void put32(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc(v >> 24, f); }
static void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void wav_header(FILE *f, unsigned frames) {
  fseek(f, 0, SEEK_SET);
  fwrite("RIFF", 1, 4, f); put32(f, 36 + frames * 4); fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16); put16(f, 1); put16(f, 2); put32(f, GB_SR); put32(f, GB_SR * 4); put16(f, 4); put16(f, 16);
  fwrite("data", 1, 4, f); put32(f, frames * 4);
}

static void orec_drain(void) {
  if (!g_orec_f) return;
  unsigned w = atomic_load_explicit(&g_orec_w, memory_order_acquire);
  unsigned r = atomic_load_explicit(&g_orec_r, memory_order_relaxed);
  static short buf[4096 * 2];
  while (r != w) {
    int n = 0;
    while (r != w && n < 4096) {
      for (int c = 0; c < 2; c++) {
        float v = g_orec[2 * (r % OREC_LEN) + c];
        buf[2 * n + c] = (short)lrintf((v < -1 ? -1 : v > 1 ? 1 : v) * 32767.f);
      }
      r++, n++;
    }
    fwrite(buf, 4, n, g_orec_f);
    g_orec_frames += n;
  }
  atomic_store_explicit(&g_orec_r, r, memory_order_release);
}

static void orec_toggle(void) {
  char b[128];
  if (!g_orec_f) {
    mkdir("grabaciones", 0755);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(g_orec_name, sizeof g_orec_name, "grabaciones/granubrick-%04d%02d%02d-%02d%02d%02d.wav", tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    g_orec_f = fopen(g_orec_name, "wb");
    if (!g_orec_f) { toast("no se pudo crear el WAV"); return; }
    wav_header(g_orec_f, 0);
    g_orec_frames = 0;
    atomic_store(&g_orec_r, atomic_load(&g_orec_w));
    atomic_store(&g_orec_on, 1);
    toast("GRABANDO la salida");
  } else {
    atomic_store(&g_orec_on, 0);
    orec_drain();
    wav_header(g_orec_f, g_orec_frames);
    fclose(g_orec_f);
    g_orec_f = NULL;
    snprintf(b, sizeof b, "guardado: %s", g_orec_name + 12);
    toast(b);
  }
}

/* ------------------------------------------------------------------ dibujo */
static SDL_Renderer *R;
static SDL_Texture *g_font;

typedef struct { Uint8 r, g, b; } Col;
static const Col C_BG = {12, 12, 16}, C_PANEL = {24, 24, 32}, C_DIM = {90, 90, 105}, C_TXT = {225, 225, 230},
                 C_LIVE = {80, 220, 140}, C_STR = {255, 160, 60}, C_FRZ = {90, 200, 255}, C_REC = {255, 70, 70},
                 C_SEL = {255, 220, 90}, C_WAVE = {120, 130, 160}, C_MOD = {200, 120, 255};

static void color(Col c, Uint8 a) { SDL_SetRenderDrawColor(R, c.r, c.g, c.b, a); }
static void fill(int x, int y, int w, int h, Col c, Uint8 a) {
  SDL_Rect rc = {x, y, w, h};
  color(c, a);
  SDL_RenderFillRect(R, &rc);
}
static void frame(int x, int y, int w, int h, Col c) {
  SDL_Rect rc = {x, y, w, h};
  color(c, 255);
  SDL_RenderDrawRect(R, &rc);
}

static int make_font(void) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 16 * 8, 14 * 16, 32, SDL_PIXELFORMAT_RGBA32);
  if (!s) return -1;
  SDL_LockSurface(s);
  for (int c = 0; c < 224; c++) {
    int gx = (c % 16) * 8, gy = (c / 16) * 16;
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 8; x++) {
        Uint32 *px = (Uint32 *)((Uint8 *)s->pixels + (gy + y) * s->pitch) + gx + x;
        *px = (FONT8x16[c][y] & (0x80 >> x)) ? SDL_MapRGBA(s->format, 255, 255, 255, 255)
                                              : SDL_MapRGBA(s->format, 0, 0, 0, 0);
      }
  }
  SDL_UnlockSurface(s);
  g_font = SDL_CreateTextureFromSurface(R, s);
  SDL_FreeSurface(s);
  if (!g_font) return -1;
  SDL_SetTextureBlendMode(g_font, SDL_BLENDMODE_BLEND);
  return 0;
}

/* texto UTF-8 (solo Latin-1); devuelve el ancho en píxeles */
static int text(int x, int y, const char *s, Col c) {
  SDL_SetTextureColorMod(g_font, c.r, c.g, c.b);
  int x0 = x;
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    unsigned cp = *p++;
    if (cp >= 0xC0 && (*p & 0xC0) == 0x80) {
      cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
      while ((*p & 0xC0) == 0x80) p++, cp = '?';
    }
    if (cp < 32 || cp > 255) cp = '?';
    int i = (int)cp - 32;
    SDL_Rect src = {(i % 16) * 8, (i / 16) * 16, 8, 16}, dst = {x, y, 8, 16};
    SDL_RenderCopy(R, g_font, &src, &dst);
    x += 8;
  }
  return x - x0;
}
static int text_w(const char *s) {
  int n = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    if ((*p & 0xC0) != 0x80) n++;
  return n * 8;
}
static void text_r(int xr, int y, const char *s, Col c) { text(xr - text_w(s), y, s, c); }
static void badge(int *x, int y, const char *s, Col c) {
  int w = text_w(s) + 8;
  fill(*x, y, w, 16, c, 255);
  text(*x + 4, y, s, C_BG);
  *x += w + 4;
}
/* barra bipolar: del centro hacia v (-1..1) */
static void bibar(int x, int y, int w, int h, float v, Col c) {
  int cx = x + w / 2, e = cx + (int)(v * (w / 2));
  fill(x, y, w, h, C_BG, 255);
  fill(e < cx ? e : cx, y, abs(e - cx) + 1, h, c, 255);
  fill(cx, y - 1, 1, h + 2, C_DIM, 255);
}

/* ------------------------------------------------------------------ páginas */
#define ROW_SOURCE (-1)
#define ROW_RECOUT (-2)
#define ROW_SLOT (-3)
#define ROW_LOAD (-4)
#define ROW_SAVE (-5)
#define ROW_DRIVER (-6)
#define ROW_INCH (-7)
#define ROW_OUTDEV (-8)
#define ROW_OUTCH (-9)
#define ROW_TONE (-12)
#define ROW_BIND(i) (-20 - (i))
#define IS_ROW_BIND(id) ((id) <= -20 && (id) > -20 - NBIND)
#define NROWS 10
/* lfo: qué LFO (bits) se dibujan bajo la pestaña */
typedef struct { const char *name; int rows[NROWS]; int n; int lfo; } Page;
static const Page PAGES[] = {
  {"GRANO", {P_SIZE, P_SIZE_RND, P_DENS, P_JITTER, P_GRAIN_PROB, P_ATTACK, P_RELEASE, P_CURVE, P_REV}, 9, 0},
  {"SCAN", {P_SCAN, P_WINDOW, P_SPRAY, P_ONSET, P_DELAY, P_MODE, P_SPEED, P_FREEZE, P_INERTIA, P_GRAB}, 10, 0},
  {"TONO", {P_PITCH, P_SCALE, P_PITCH_PROB, P_RANGE, P_GLISS, P_DRIFT, P_PITCH_DIST, P_DETUNE, P_PRND}, 9, 0},
  {"COLOR", {P_GFILT, P_GFILT_RES, P_CRUSH, P_CRUSH_AMT, P_DRIVE, P_MIX, P_FEEDBACK, P_CUTOFF, P_RESO}, 9, 0},
  {"ROBOT", {P_ROB_MIX, P_ROB_HZ, P_ROB_CHAOS, P_ROB_FORM, P_RING_MIX, P_RING_HZ, P_DECIM, P_FX_POS}, 8, 0},
  {"ESPECTRAL", {P_SP_MIX, P_SP_FREEZE, P_SP_BLUR, P_SP_SHIFT, P_SP_STRETCH, P_SP_GATE, P_SP_TILT}, 7, 0},
  {"RESONADOR", {P_RES_MIX, P_RES_HZ, P_RES_CHORD, P_RES_FB, P_RES_DAMP, P_RES_SPREAD, P_RES_DRIVE}, 7, 0},
  {"ESTÉREO", {P_PAN, P_PAN_ALT, P_WIDTH, P_ROTATE, P_BASS_MONO, P_MOT_PATH, P_MOT_RATE, P_MOT_DEPTH, P_MOT_SPACE}, 9, 0},
  {"DLY+REV", {P_DLY_TIME, P_DLY_FB, P_DLY_TONE, P_DLY_PP, P_DLY_MIX, P_REV_MIX, P_REV_DECAY, P_REV_DAMP, P_REV_FREEZE, P_REV_MOD}, 10, 0},
  {"LFO 1+2", {P_L1_SHAPE, P_L1_RATE, P_L1_LEVEL, P_L1_SYM, P_L1_RETRIG, P_L2_SHAPE, P_L2_RATE, P_L2_LEVEL, P_L2_SYM, P_L2_RETRIG}, 10, 3},
  {"LFO3+MRF", {P_L3_SHAPE, P_L3_RATE, P_L3_LEVEL, P_L3_SYM, P_L3_RETRIG, P_MORPH_A, P_MORPH_B, P_MORPH}, 8, 4},
  {"MEMORIA", {ROW_SLOT, ROW_LOAD, ROW_SAVE}, 3, 0},
  {"ENTRADA", {ROW_SOURCE, P_INGAIN, P_GATE, P_VOL, ROW_RECOUT}, 5, 0},
  {"AUDIO", {ROW_DRIVER, ROW_SOURCE, ROW_INCH, ROW_OUTDEV, ROW_OUTCH, ROW_TONE}, 6, 0},
  {"BOTONES", {ROW_BIND(B_FREEZE), ROW_BIND(B_INFO), ROW_BIND(B_BACK), ROW_BIND(B_REC), ROW_BIND(B_GRAB),
               ROW_BIND(B_MODE), ROW_BIND(B_RECOUT)}, 7, 0},
  {"CAPAS", {ROW_BIND(B_LAYER_L), ROW_BIND(B_LAYER_R)}, 2, 0},
  {"SIST.", {P_JOYL_MODE, P_JOYR_MODE, P_JOY_SMOOTH, P_BTN_RAMP, P_PAGE_BTNS}, 5, 0},
};
#define NPAGES ((int)(sizeof PAGES / sizeof PAGES[0]))
/* páginas de perillas: todas las filas son parámetros del motor */
static int page_knobs(int p) {
  for (int r = 0; r < PAGES[p].n; r++)
    if (PAGES[p].rows[r] < 0) return 0;
  return 1;
}
static int g_page, g_row;

enum { V_LIST, V_SLOTS, V_MATRIX };
static int g_view;
/* INFO: 3 slots de modulación del parámetro elegido */
static int g_slot_dest, g_slot_src[3], g_slot_row, g_slot_extra;
/* matriz */
static int g_mx_row, g_mx_top;

static char g_toast[96];
static Uint32 g_toast_until;

static void toast(const char *msg) {
  snprintf(g_toast, sizeof g_toast, "%s", msg);
  g_toast_until = SDL_GetTicks() + 1600;
}

static float g_cols[W];
static GbGrainView g_gv[GB_MAX_GRAINS];

static int dimmed(int id, int mode) {
  return ((id == P_DELAY || id == P_FEEDBACK) && mode == GB_MODE_STRETCH) ||
         ((id == P_SPEED || id == P_WINDOW || id == P_INERTIA) && mode == GB_MODE_LIVE);
}

/* fila de parámetro normal */
static void draw_param_row(int y, int id, int sel, int mode) {
  char val[96];
  const char *nm;
  float nv = 0, mv = -1;
  int dim = 0, modded = 0, bar = 1, bip = 0;
  if (sel) fill(4, y - 2, W - 8, IS_ROW_BIND(id) ? 20 : 26, C_PANEL, 255);
  if (IS_ROW_BIND(id)) {
    int i = -20 - id;
    char b[48];
    nm = BIND_NAME[i];
    bind_str(i, b, sizeof b, 0);
    if (g_learn == i) snprintf(val, sizeof val, "pulsa el botón...");
    else snprintf(val, sizeof val, "%s%s", b, sel ? "  (> asignar)" : "");
    id = ROW_BIND(0); /* para el switch */
    bar = 0;
  }
  switch (id) {
  case ROW_BIND(0): break;
  case ROW_SOURCE:
    nm = "ENTRADA";
    snprintf(val, sizeof val, "%s", g_cur_src >= 0 ? g_src[g_cur_src].name : "-");
    if ((int)strlen(val) > 36) strcpy(val + 33, "...");
    nv = g_nsrc > 1 ? (float)g_cur_src / (g_nsrc - 1) : 0;
    break;
  case ROW_DRIVER:
    nm = "SISTEMA";
    snprintf(val, sizeof val, "%s%s", g_cur_drv >= 0 ? g_drvs[g_cur_drv] : "-",
             g_cur_drv >= 0 && !strcmp(g_drvs[g_cur_drv], g_auto_drv) ? "  (auto)" : "");
    nv = g_ndrv > 1 && g_cur_drv >= 0 ? (float)g_cur_drv / (g_ndrv - 1) : 0;
    break;
  case ROW_INCH:
    nm = "CANALES ENTRADA";
    if (g_cur_src >= 0 && ((g_src[g_cur_src].kind == SRC_CAPTURE && g_cap) || (g_src[g_cur_src].kind == SRC_ALSA && g_apcm))) {
      ch_label(atomic_load(&g_in_l), atomic_load(&g_in_r), g_in_nch, val, sizeof val);
      int k = ch_find(g_in_nch, atomic_load(&g_in_l), atomic_load(&g_in_r));
      nv = ch_nopts(g_in_nch) > 1 ? (float)k / (ch_nopts(g_in_nch) - 1) : 0;
    } else { snprintf(val, sizeof val, "-"); dim = 1; bar = 0; }
    break;
  case ROW_OUTDEV:
    nm = "SALIDA";
    snprintf(val, sizeof val, "%.28s  %d/%d", g_outs[g_cur_out], g_cur_out + 1, g_nout);
    nv = g_nout > 1 ? (float)g_cur_out / (g_nout - 1) : 0;
    break;
  case ROW_TONE: {
    static unsigned last_b;
    static Uint32 last_t;
    static int alive = 1;
    Uint32 now = SDL_GetTicks();
    if (SDL_TICKS_PASSED(now, last_t + 1000)) {
      unsigned b = atomic_load(&g_out_blocks);
      alive = b != last_b;
      last_b = b, last_t = now;
    }
    nm = "TONO DE PRUEBA";
    bar = 0;
    snprintf(val, sizeof val, "%s · %s", atomic_load(&g_tone) ? "440 Hz" : "apagado",
             alive ? "salida funcionando" : "SALIDA DETENIDA");
    break;
  }
  case ROW_OUTCH: {
    nm = "CANALES SALIDA";
    ch_label(atomic_load(&g_out_l), atomic_load(&g_out_r), g_out_nch, val, sizeof val);
    int k = ch_find(g_out_nch, atomic_load(&g_out_l), atomic_load(&g_out_r));
    nv = ch_nopts(g_out_nch) > 1 ? (float)k / (ch_nopts(g_out_nch) - 1) : 0;
    break;
  }
  case ROW_RECOUT:
    nm = "GRABAR SALIDA";
    if (g_orec_f) snprintf(val, sizeof val, "REC %u:%02u", g_orec_frames / GB_SR / 60, g_orec_frames / GB_SR % 60);
    else snprintf(val, sizeof val, "OFF  (> graba)");
    bar = 0;
    break;
  case ROW_SLOT:
    nm = "MEMORIA";
    snprintf(val, sizeof val, "%d  %s", g_mem_slot, mem_exists(g_mem_slot) ? "(guardada)" : "(vacía)");
    nv = (g_mem_slot - 1) / 7.f;
    break;
  case ROW_LOAD:
    nm = "CARGAR";
    snprintf(val, sizeof val, "> carga la %d", g_mem_slot);
    bar = 0;
    break;
  case ROW_SAVE:
    nm = "GUARDAR";
    if (g_save_armed && !SDL_TICKS_PASSED(SDL_GetTicks(), g_save_armed)) snprintf(val, sizeof val, "> otra vez: confirma");
    else snprintf(val, sizeof val, "> guarda en la %d", g_mem_slot);
    bar = 0;
    break;
  default:
    nm = GB_PARAMS[id].name;
    gb_format(&E, id, val, sizeof val);
    dim = dimmed(id, mode);
    modded = gb_is_modulated(&E, id);
    if (GB_PARAMS[id].curve == CURVE_ENUM) {
      bar = 0;
      if (modded && E.m[id] != E.p[id]) {
        char now[48];
        gb_format_value(id, E.m[id], now, sizeof now);
        snprintf(val + strlen(val), sizeof val - strlen(val), " > %s", now);
      }
    } else {
      nv = gb_norm(id, E.p[id]);
      if (modded) mv = gb_norm(id, E.m[id]);
      bip = !strcmp(GB_PARAMS[id].unit, "bi") || !strcmp(GB_PARAMS[id].unit, "deg") || id == P_PITCH;
    }
  }
  Col tc = dim ? C_DIM : (sel ? C_SEL : C_TXT);
  if (sel) text(8, y, ">", C_SEL);
  int nw = text(20, y, nm, tc);
  if (modded) text(24 + nw, y, "~", C_MOD);
  text_r(W - 12, y, val, modded && !bar ? C_MOD : tc);
  if (!bar) return;
  int bw = W - 32;
  Col bc = dim ? C_DIM : (sel ? C_SEL : C_WAVE);
  if (bip) bibar(20, y + 18, bw, 4, nv * 2.f - 1.f, bc);
  else {
    fill(20, y + 18, bw, 4, C_BG, 255);
    fill(20, y + 18, (int)(nv * bw), 4, bc, 255);
  }
  if (mv >= 0) fill(20 + (int)(mv * bw) - 1, y + 15, 3, 10, C_MOD, 255); /* valor modulado ahora */
}

/* línea de ayuda con los botones asignados */
static const char *help_line(void) {
  static char b[80];
  static const int order[] = {B_FREEZE, B_INFO, B_REC, B_GRAB, B_MODE, B_RECOUT, B_BACK};
  int n = 0;
  b[0] = 0;
  for (int k = 0; k < 7; k++) {
    int i = order[k];
    if (!g_bk[i]) continue;
    char nb[16], it[40];
    bind_str(i, nb, sizeof nb, 1);
    snprintf(it, sizeof it, "%s%s %s", n ? " " : "", nb, BIND_SHORT[i]);
    if (text_w(b) + text_w(it) > W - 64) break;
    strcat(b, it);
    n++;
  }
  return b;
}

/* perilla tipo Blackbox: arco de 270°, de abajo-izq. a abajo-der. */
static void knob_arc(int cx, int cy, int r, float t0, float t1, Col c) {
  if (t1 < t0) { float t = t0; t0 = t1; t1 = t; }
  color(c, 255);
  const float A0 = 2.35619449f, SW = 4.71238898f;
  int steps = (int)((t1 - t0) * 48) + 1;
  for (int k = 0; k < 3; k++) {
    float rr = r - k * 0.9f;
    float px = 0, py = 0;
    for (int i = 0; i <= steps; i++) {
      float a = A0 + SW * (t0 + (t1 - t0) * i / steps);
      float x = cx + cosf(a) * rr, y = cy + sinf(a) * rr;
      if (i) SDL_RenderDrawLine(R, (int)lroundf(px), (int)lroundf(py), (int)lroundf(x), (int)lroundf(y));
      px = x, py = y;
    }
  }
}
static void draw_knob(int x, int y, int w, int id, int sel, int mode) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  int dim = dimmed(id, mode), modded = gb_is_modulated(&E, id);
  int bip = !strcmp(pi->unit, "bi") || !strcmp(pi->unit, "deg") || id == P_PITCH || id == P_SP_SHIFT ||
            id == P_SP_TILT || id == P_ROB_FORM;
  float nv = gb_norm(id, E.p[id]), mv = gb_norm(id, E.m[id]);
  if (sel) fill(x + 1, y, w - 2, 78, C_PANEL, 255);
  int cx = x + w / 2, cy = y + 20, r = 15;
  Col kc = dim ? C_DIM : (sel ? C_SEL : C_WAVE);
  knob_arc(cx, cy, r, 0.f, 1.f, sel ? C_DIM : (Col){50, 50, 62});
  knob_arc(cx, cy, r, bip ? 0.5f : 0.f, nv, kc);
  float a = 2.35619449f + 4.71238898f * nv;
  color(dim ? C_DIM : C_TXT, 255);
  SDL_RenderDrawLine(R, cx, cy, cx + (int)lroundf(cosf(a) * (r - 4)), cy + (int)lroundf(sinf(a) * (r - 4)));
  if (modded) {
    float am = 2.35619449f + 4.71238898f * mv;
    fill(cx + (int)lroundf(cosf(am) * (r + 4)) - 2, cy + (int)lroundf(sinf(am) * (r + 4)) - 2, 4, 4, C_MOD, 255);
  }
  /* nombre y valor, recortados al ancho de la celda */
  char nm[24], val[48];
  int maxc = (w - 4) / 8;
  snprintf(nm, sizeof nm, "%s", pi->name);
  gb_format_value(id, modded ? E.m[id] : E.p[id], val, sizeof val);
  char *cut[2] = {nm, val};
  for (int k = 0; k < 2; k++) {
    int n = 0;
    for (unsigned char *t = (unsigned char *)cut[k]; *t; t++)
      if ((*t & 0xC0) != 0x80 && ++n > maxc) { *t = 0; break; }
  }
  Col tc = dim ? C_DIM : (sel ? C_SEL : C_TXT);
  text(cx - text_w(nm) / 2, y + 38, nm, tc);
  text(cx - text_w(val) / 2, y + 56, val, modded ? C_MOD : (dim ? C_DIM : C_TXT));
}

/* rejilla de perillas: 4 columnas hasta 8, si no 5 */
static void draw_knob_page(int y0, int mode) {
  const Page *pg = &PAGES[g_page];
  int cols = pg->n <= 8 ? 4 : 5, cw = (W - 16) / cols;
  for (int r = 0; r < pg->n; r++) draw_knob(8 + (r % cols) * cw, y0 + (r / cols) * 80, cw, pg->rows[r], r == g_row, mode);
}

static void slots_open(int id) {
  if (id < 0 || (GB_PARAMS[id].flags & F_NOMOD)) { toast("este parámetro no se modula"); return; }
  g_slot_dest = id;
  int n = 0;
  g_slot_extra = 0;
  for (int i = 0; i < 3; i++) g_slot_src[i] = -1;
  for (int s = 0; s < GB_NSRC; s++)
    if (E.mod[s][id] != 0.f) {
      if (n < 3) g_slot_src[n++] = s;
      else g_slot_extra++;
    }
  g_slot_row = 0;
  g_view = V_SLOTS;
}

static void title_bar(int ty, const char *left, const char *right) {
  fill(8, ty, W - 16, 18, C_MOD, 255);
  text(12, ty + 1, left, C_BG);
  if (right) text_r(W - 12, ty + 1, right, C_BG);
}

static void draw_slots(int ty, const float *srcv) {
  char b[128], v0[32], v1[32];
  int id = g_slot_dest;
  gb_format_value(id, E.p[id], v0, sizeof v0);
  gb_format_value(id, E.m[id], v1, sizeof v1);
  snprintf(b, sizeof b, "INFO > %s", GB_PARAMS[id].name);
  char r[80];
  snprintf(r, sizeof r, "%s > %s", v0, v1);
  title_bar(ty, b, r);
  for (int i = 0; i < 3; i++) {
    int s = g_slot_src[i];
    for (int k = 0; k < 2; k++) {
      int row = 2 * i + k, y = ty + 24 + row * 22, sel = row == g_slot_row;
      if (sel) fill(4, y - 2, W - 8, 21, C_PANEL, 255);
      Col tc = sel ? C_SEL : (s >= 0 ? C_TXT : C_DIM);
      if (sel) text(8, y, ">", C_SEL);
      if (k == 0) {
        snprintf(b, sizeof b, "SLOT %d", i + 1);
        text(20, y, b, tc);
        text(100, y, "FUENTE", C_DIM);
        text_r(W - 12, y, s >= 0 ? GB_SRC_NAMES[s] : "-", tc);
        if (s >= 0) bibar(260, y + 6, 80, 4, srcv[s], C_FRZ); /* la fuente, en vivo */
      } else {
        text(100, y, "CANTIDAD", C_DIM);
        float amt = s >= 0 ? E.mod[s][id] : 0.f;
        bibar(200, y + 6, 220, 4, amt, amt != 0.f ? C_MOD : C_DIM);
        snprintf(b, sizeof b, "%+.0f %%", amt * 100.f);
        text_r(W - 12, y, b, tc);
      }
    }
  }
  if (g_slot_extra) {
    snprintf(b, sizeof b, "+%d más en la matriz (SELECT + X)", g_slot_extra);
    text(20, ty + 24 + 6 * 22, b, C_DIM);
  }
}

/* lista de ruteos activos, en el orden de las páginas */
static int mx_list(int *src, int *dst, int max) {
  int n = 0;
  for (int p = 0; p < NPAGES; p++)
    for (int r = 0; r < PAGES[p].n; r++) {
      int d = PAGES[p].rows[r];
      if (d < 0) continue;
      for (int s = 0; s < GB_NSRC && n < max; s++)
        if (E.mod[s][d] != 0.f) { src[n] = s; dst[n] = d; n++; }
    }
  return n;
}

#define MX_VIS 7
static void draw_matrix(int ty, const float *srcv) {
  int src[256], dst[256], n = mx_list(src, dst, 256);
  char b[96];
  snprintf(b, sizeof b, "MATRIZ · %d ruteo%s", n, n == 1 ? "" : "s");
  title_bar(ty, b, NULL);
  if (!n) {
    text(20, ty + 30, "Sin modulaciones.", C_DIM);
    text(20, ty + 50, "Ve a un parámetro y pulsa X (INFO).", C_DIM);
    return;
  }
  if (g_mx_row >= n) g_mx_row = n - 1;
  if (g_mx_row < g_mx_top) g_mx_top = g_mx_row;
  if (g_mx_row >= g_mx_top + MX_VIS) g_mx_top = g_mx_row - MX_VIS + 1;
  for (int i = g_mx_top; i < n && i < g_mx_top + MX_VIS; i++) {
    int y = ty + 24 + (i - g_mx_top) * 20, sel = i == g_mx_row;
    if (sel) fill(4, y - 2, W - 8, 19, C_PANEL, 255);
    Col tc = sel ? C_SEL : C_TXT;
    if (sel) text(8, y, ">", C_SEL);
    text(20, y, GB_SRC_NAMES[src[i]], tc);
    text(132, y, ">", C_DIM);
    text(148, y, GB_PARAMS[dst[i]].name, tc);
    bibar(276, y + 6, 40, 4, srcv[src[i]], C_FRZ);
    float amt = E.mod[src[i]][dst[i]];
    bibar(324, y + 6, 120, 4, amt, C_MOD);
    snprintf(b, sizeof b, "%+.0f%%", amt * 100.f);
    text_r(W - 8, y, b, tc);
  }
  if (g_mx_top > 0) text_r(W - 8, ty + 1, "^", C_BG);
  if (g_mx_top + MX_VIS < n) text_r(W - 8, ty + 24 + MX_VIS * 20 - 4, "v", C_DIM);
}

static void draw(void) {
  /* copia del estado del motor */
  audio_lock();
  int mode = E.mode, frz = E.freeze, rec = E.recording, rec_len = E.rec_len, loop_len = E.loop_len;
  float inpk = E.in_peak, outpk = E.out_peak;
  float rp = gb_read_pos(&E);
  int ngv = gb_grain_view(&E, g_gv, GB_MAX_GRAINS), act = E.active_grains;
  uint32_t wpos = E.wpos;
  float srcv[GB_NSRC];
  memcpy(srcv, E.src, sizeof srcv);
  audio_unlock();

  color(C_BG, 255);
  SDL_RenderClear(R);

  /* cabecera */
  text(8, 2, "GRANUBRICK", C_TXT);
  int bx = 96;
  badge(&bx, 2, mode == GB_MODE_LIVE ? "LIVE" : "STRETCH", mode == GB_MODE_LIVE ? C_LIVE : C_STR);
  if (frz) badge(&bx, 2, "FREEZE", C_FRZ);
  else if (E.m[P_FREEZE] >= 0.5f) {
    char b[24];
    snprintf(b, sizeof b, "FREEZE %.0f%%", E.m[P_FREEZE]);
    badge(&bx, 2, b, C_FRZ);
  }
  int blink = (SDL_GetTicks() / 400) % 2 == 0;
  if (rec) {
    char b[24];
    snprintf(b, sizeof b, "REC %.1fs", rec_len / (float)GB_SR);
    if (blink) badge(&bx, 2, b, C_REC);
    else { int w = text_w(b) + 8; frame(bx, 2, w, 16, C_REC); text(bx + 4, 2, b, C_REC); bx += w + 4; }
  }
  if (g_orec_f) badge(&bx, 2, blink ? "OUT" : "out", C_REC);
  /* derecha: botones L R, joysticks y granos */
  char gb[16];
  snprintf(gb, sizeof gb, "%2dg", act);
  text_r(W - 8, 2, gb, C_DIM);
  for (int j = 0; j < 2; j++) {
    int x = W - 8 - 32 - 40 + j * 20, y = 2;
    fill(x, y, 16, 16, C_PANEL, 255);
    frame(x, y, 16, 16, g_layer[j] ? C_MOD : E.p[P_JOYL_MODE + j] >= 0.5f ? C_SEL : C_DIM);
    int qx = x + 7 + (int)(srcv[S_J2LX + 2 * j] * 6), qy = y + 7 - (int)(srcv[S_J2LY + 2 * j] * 6);
    if (g_layer[j] || srcv[S_J2LX + 2 * j] != 0.f || srcv[S_J2LY + 2 * j] != 0.f) fill(qx, qy, 3, 3, C_MOD, 255);
    int px = x + 7 + (int)(srcv[S_JLX + 2 * j] * 6), py = y + 7 - (int)(srcv[S_JLY + 2 * j] * 6);
    fill(px, py, 3, 3, C_FRZ, 255);
  }
  for (int b = 0; b < 2; b++) {
    int x = W - 8 - 32 - 40 - 36 + b * 17;
    float mo = srcv[b ? S_BTNR : S_BTNL], ho = srcv[b ? S_BTNR_HOLD : S_BTNL_HOLD];
    float v = mo > ho ? mo : ho;
    fill(x, 2, 15, 16, v > 0.05f ? C_MOD : C_PANEL, (Uint8)(v > 0.05f ? 80 + 175 * v : 255));
    text(x + 4, 2, b ? "R" : "L", v > 0.5f ? C_BG : C_DIM);
  }

  /* onda */
  const int WX = 8, WY = 22, WW = W - 16, WH = 96;
  fill(WX, WY, WW, WH, C_PANEL, 255);
  int mid = WY + WH / 2;
  if (mode == GB_MODE_LIVE) {
    for (int x = 0; x < WW; x++) {
      uint32_t b0 = (uint32_t)((1.f - (float)x / WW) * GB_RING_LEN), b1 = (uint32_t)((1.f - (float)(x + 1) / WW) * GB_RING_LEN);
      float pk = 0;
      for (uint32_t b = b1; b < b0; b += 8) {
        float v = fabsf(E.ring_l[(wpos - b) & GB_RING_MASK]);
        if (v > pk) pk = v;
      }
      g_cols[x] = pk;
    }
    float sp = E.m[P_SPRAY] * GB_SR / 1000.f / GB_RING_LEN;
    int x1 = WX + (int)(rp * WW), x0 = WX + (int)((rp - sp) * WW);
    if (x1 - x0 < 2) x0 = x1 - 2;
    fill(x0, WY, x1 - x0, WH, C_LIVE, 40);
    if (E.m[P_ONSET] > 0)
      for (int i = 0; i < GB_LIVE_ONSETS; i++)
        if (E.live_on[i]) {
          int x = WX + (int)((1.f - (float)((wpos - E.live_on[i]) & GB_RING_MASK) / GB_RING_LEN) * WW);
          fill(x, WY + 1, 1, 6, C_SEL, 255);
        }
  } else if (loop_len > 0) {
    for (int x = 0; x < WW; x++) {
      int a = (int)((float)x / WW * loop_len), b = (int)((float)(x + 1) / WW * loop_len);
      float pk = 0;
      for (int i = a; i < b; i += 4) {
        float v = fabsf(E.loop_l[i]);
        if (v > pk) pk = v;
      }
      g_cols[x] = pk;
    }
    /* ventana del cabezal */
    float w0 = E.m[P_SCAN] / 100.f, ww = E.m[P_WINDOW] / 100.f;
    if (ww < 0.999f) {
      int xa = WX + (int)(w0 * WW), xb = WX + (int)((w0 + ww) * WW);
      fill(xa, WY + WH - 4, (xb > WX + WW ? WX + WW : xb) - xa, 4, C_STR, 120);
      if (xb > WX + WW) fill(WX, WY + WH - 4, xb - WX - WW, 4, C_STR, 120);
    }
    float sp = E.m[P_SPRAY] * GB_SR / 1000.f / loop_len;
    int x0 = WX + (int)((rp - sp) * WW), x1 = WX + (int)((rp + sp) * WW);
    fill(x0, WY, x1 - x0 + 1, WH, C_STR, 40);
    if (E.m[P_ONSET] > 0)
      for (int i = 0; i < E.loop_on_n; i++) fill(WX + (int)((float)E.loop_on[i] / loop_len * WW), WY + 1, 1, 6, C_SEL, 255);
  } else {
    memset(g_cols, 0, sizeof g_cols);
  }
  color(frz ? C_FRZ : C_WAVE, 255);
  for (int x = 0; x < WW; x++) {
    int h = (int)(sqrtf(g_cols[x] > 1 ? 1 : g_cols[x]) * (WH / 2 - 2));
    SDL_RenderDrawLine(R, WX + x, mid - h, WX + x, mid + h);
  }
  for (int i = 0; i < ngv; i++) {
    if ((g_gv[i].src == 1) != (mode == GB_MODE_STRETCH)) continue;
    int x = WX + (int)(g_gv[i].pos * WW);
    int h = (int)(g_gv[i].env * (WH / 2 - 4));
    color(mode == GB_MODE_LIVE ? C_LIVE : C_STR, (Uint8)(80 + 175 * g_gv[i].env));
    SDL_RenderDrawLine(R, x, mid - h, x, mid + h);
    SDL_RenderDrawLine(R, x + 1, mid - h / 2, x + 1, mid + h / 2);
  }
  if (mode == GB_MODE_LIVE || loop_len > 0) {
    int x = WX + (int)(rp * WW);
    color(C_TXT, 255);
    SDL_RenderDrawLine(R, x, WY, x, WY + WH - 1);
  }
  if (mode == GB_MODE_LIVE) {
    text(WX + 4, WY + 2, "ENTRADA · 10,9 s", C_DIM);
    text_r(WX + WW - 4, WY + 2, "ahora", C_DIM);
  } else {
    char b[48];
    if (loop_len) snprintf(b, sizeof b, "BUCLE · %.1f s", loop_len / (float)GB_SR);
    else snprintf(b, sizeof b, "BUCLE vacío · ATRAPAR o GRABAR BUCLE");
    text(WX + 4, WY + 2, b, C_DIM);
  }
  if (g_toast[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), g_toast_until)) {
    int w = text_w(g_toast) + 16;
    fill(W / 2 - w / 2, mid - 12, w, 24, C_BG, 230);
    frame(W / 2 - w / 2, mid - 12, w, 24, C_SEL);
    text(W / 2 - w / 2 + 8, mid - 8, g_toast, C_SEL);
  }
  frame(WX, WY, WW, WH, C_DIM);

  /* medidores */
  int my = WY + WH + 4;
  float meters[2] = {inpk, outpk};
  const char *ml[2] = {"IN", "OUT"};
  for (int m = 0; m < 2; m++) {
    int x = 8 + m * 252;
    text(x, my, ml[m], C_DIM);
    int bw = 210, fw = (int)(sqrtf(meters[m] > 1 ? 1 : meters[m]) * bw);
    fill(x + 32, my + 4, bw, 8, C_PANEL, 255);
    fill(x + 32, my + 4, fw, 8, meters[m] > 0.95f ? C_REC : C_LIVE, 255);
  }

  int ty = my + 20;
  int pages_lr = E.p[P_PAGE_BTNS] >= 0.5f;
  if (g_view == V_SLOTS) {
    draw_slots(ty, srcv);
    text(8, H - 36, "^v fila  <> cambia  START = quitar/0", C_DIM);
    {
      char b[96], bi[16], bb[16];
      bind_str(B_INFO, bi, sizeof bi, 1);
      bind_str(B_BACK, bb, sizeof bb, 1);
      snprintf(b, sizeof b, "%s otro destino  %s o %s volver", pages_lr ? "L1/R1" : "L2/R2", bi, bb);
      text(8, H - 18, b, C_DIM);
    }
    return;
  }
  if (g_view == V_MATRIX) {
    draw_matrix(ty, srcv);
    text(8, H - 36, "^v ruteo  <> cantidad  START quitar", C_DIM);
    {
      char b[96], bi[16], bb[16];
      bind_str(B_INFO, bi, sizeof bi, 1);
      bind_str(B_BACK, bb, sizeof bb, 1);
      snprintf(b, sizeof b, "%s abre INFO del destino   %s volver", bi, bb);
      text(8, H - 18, b, C_DIM);
    }
    return;
  }

  /* pestañas: 6 visibles alrededor de la actual (las de LFO muestran su salida) */
  const int NT = 6, tw = (W - 16) / NT;
  int first = g_page - 2;
  if (first > NPAGES - NT) first = NPAGES - NT;
  if (first < 0) first = 0;
  for (int k = 0; k < NT; k++) {
    int i = first + k, x = 8 + k * tw;
    fill(x, ty, tw - 3, 18, i == g_page ? C_SEL : C_PANEL, 255);
    int w = text_w(PAGES[i].name);
    text(x + (tw - 3 - w) / 2, ty + 1, PAGES[i].name, i == g_page ? C_BG : C_DIM);
    { /* salida de los LFO de la página: uno por cada mitad de la pestaña si hay dos */
      int nl = 0, ls[3];
      for (int l = 0; l < 3; l++)
        if (PAGES[i].lfo & (1 << l)) ls[nl++] = l;
      for (int k2 = 0; k2 < nl; k2++) {
        int sw = (tw - 3) / nl, cx = x + k2 * sw + sw / 2, e = cx + (int)(srcv[S_LFO1 + ls[k2]] * (sw / 2 - 2));
        fill(e < cx ? e : cx, ty + 16, abs(e - cx) + 1, 2, C_MOD, 255);
      }
    }
  }
  if (first > 0) fill(4, ty, 2, 18, C_DIM, 255);
  if (first + NT < NPAGES) fill(W - 6, ty, 2, 18, C_DIM, 255);
  char pn[16];
  snprintf(pn, sizeof pn, "%d/%d", g_page + 1, NPAGES);

  /* filas */
  const Page *pg = &PAGES[g_page];
  int ry = ty + 24;
  if (page_knobs(g_page)) {
    draw_knob_page(ry, mode);
    if (!g_status[0]) { /* nombre completo y valor de la perilla elegida */
      int id = pg->rows[g_row];
      char v[48], b[112];
      gb_format_value(id, E.p[id], v, sizeof v);
      const char *pre = "";
      if (PAGES[g_page].lfo == 3) pre = g_row < 5 ? "LFO 1 · " : "LFO 2 · ";
      else if (PAGES[g_page].lfo == 4 && g_row < 5) pre = "LFO 3 · ";
      snprintf(b, sizeof b, "%s%s: %s", pre, GB_PARAMS[id].name, v);
      if (gb_is_modulated(&E, id)) {
        gb_format_value(id, E.m[id], v, sizeof v);
        snprintf(b + strlen(b), sizeof b - strlen(b), " > %s", v);
      }
      text(8, H - 54, b, C_SEL);
    }
  } else
    for (int r = 0; r < pg->n; r++) draw_param_row(ry + r * (pg->n <= 5 ? 28 : pg->n == 6 ? 25 : 22), pg->rows[r], r == g_row, mode);

  /* ayuda */
  if (g_status[0]) text(8, H - 54, g_status, C_REC);
  text_r(W - 8, H - 36, pn, C_DIM);
  text(8, H - 36, help_line(), C_DIM);
  text(8, H - 18, pages_lr ? "L1/R1 pág. L2/R2 mod SEL+X matriz" : "L2/R2 pág. L1/R1 mod SEL+X matriz", C_DIM);
}

/* ------------------------------------------------------------------ acciones */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PPREV, A_PNEXT, A_FREEZE, A_GRAB, A_INFO, A_REC, A_FINE, A_RESET,
       A_EXIT, A_MATRIX, A_CENTER_L, A_CENTER_R, A_L1, A_R1, A_L2, A_R2, A_BACK, A_MODE, A_RECOUT,
       A_FACE_A, A_FACE_B, A_FACE_X, A_FACE_Y /* botones de cara: hacen lo que diga BOTONES */ };

static int g_fine, g_quit;

static void lock(void) { audio_lock(); }
static void unlock(void) { audio_unlock(); }

static void change_value(int dir) {
  int id = PAGES[g_page].rows[g_row];
  if (IS_ROW_BIND(id)) {
    int i = -20 - id, k, v;
    char b[64];
    if (dir > 0) { g_learn = i; toast("pulsa el botón a asignar"); return; }
    g_learn = -1;
    bind_default(i, &k, &v);
    if (g_bk[i] == k && g_bv[i] == v && i < B_LAYER_L) k = 0; /* ya estaba por defecto: sin asignar */
    for (int j = 0; j < NBIND; j++) /* el botón por defecto deja de hacer otra cosa */
      if (j != i && k && g_bk[j] == k && g_bv[j] == v) g_bk[j] = 0;
    g_bk[i] = k;
    g_bv[i] = v;
    bind_str(i, b + 32, 32, 0);
    snprintf(b, 32, "%.14s: ", BIND_NAME[i]);
    memmove(b + strlen(b), b + 32, strlen(b + 32) + 1);
    toast(b);
    save_cfg();
    return;
  }
  switch (id) {
  case ROW_SOURCE: {
    rescan_devices();
    int n = g_cur_src + dir;
    if (n < 0) n = 0;
    if (n >= g_nsrc) n = g_nsrc - 1;
    if (n != g_cur_src) set_source(n);
    return;
  }
  case ROW_DRIVER: {
    if (g_ndrv < 2) return;
    int n = g_cur_drv + dir;
    if (n < 0 || n >= g_ndrv) return;
    set_driver(g_drvs[n]);
    char t[96];
    snprintf(t, sizeof t, "audio: %s", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "-");
    toast(t);
    return;
  }
  case ROW_INCH: {
    if (!g_cap && !g_apcm) return;
    int k = ch_find(g_in_nch, atomic_load(&g_in_l), atomic_load(&g_in_r)) + dir, l, r;
    if (k < 0 || k >= ch_nopts(g_in_nch)) return;
    ch_opt(g_in_nch, k, &l, &r);
    g_in_want_l = l, g_in_want_r = r;
    atomic_store(&g_in_l, l);
    atomic_store(&g_in_r, r);
    return;
  }
  case ROW_OUTDEV: {
    rescan_devices();
    int n = g_cur_out + dir;
    if (n < 0 || n >= g_nout) return;
    int prev = g_cur_out;
    if (open_output(n) < 0) { /* esa no abre: se queda en la que había y se ve por qué */
      char why[160];
      snprintf(why, sizeof why, "%s", g_status);
      open_output_any(prev);
      snprintf(g_status, sizeof g_status, "%s", why);
      toast("esa salida no abre");
    } else g_status[0] = 0;
    return;
  }
  case ROW_TONE: atomic_store(&g_tone, dir > 0); toast(dir > 0 ? "tono de prueba: 440 Hz" : "tono apagado"); return;
  case ROW_OUTCH: {
    int k = ch_find(g_out_nch, atomic_load(&g_out_l), atomic_load(&g_out_r)) + dir, l, r;
    if (k < 0 || k >= ch_nopts(g_out_nch)) return;
    ch_opt(g_out_nch, k, &l, &r);
    g_out_want_l = l, g_out_want_r = r;
    atomic_store(&g_out_l, l);
    atomic_store(&g_out_r, r);
    return;
  }
  case ROW_RECOUT: if (dir > 0 || g_orec_f) orec_toggle(); return;
  case ROW_SLOT: g_mem_slot = (g_mem_slot + dir + 7) % 8 + 1; return;
  case ROW_LOAD: if (dir > 0) mem_load(g_mem_slot); return;
  case ROW_SAVE:
    if (dir <= 0) return;
    if (g_save_armed && !SDL_TICKS_PASSED(SDL_GetTicks(), g_save_armed)) { g_save_armed = 0; mem_save(g_mem_slot); }
    else { g_save_armed = SDL_GetTicks() + 2000; toast("pulsa > otra vez para guardar"); }
    return;
  }
  lock();
  gb_nudge(&E, id, dir, g_fine);
  unlock();
}

/* destinos modulables, en el orden de las páginas */
static int mod_dest_step(int id, int dir) {
  int list[P_COUNT], n = 0, at = 0;
  for (int p = 0; p < NPAGES; p++)
    for (int r = 0; r < PAGES[p].n; r++) {
      int d = PAGES[p].rows[r];
      if (d >= 0 && !(GB_PARAMS[d].flags & F_NOMOD)) {
        if (d == id) at = n;
        list[n++] = d;
      }
    }
  return list[(at + dir + n) % n];
}

static void act_slots(int a) {
  int i = g_slot_row / 2, s = g_slot_src[i], id = g_slot_dest;
  switch (a) {
  case A_UP: g_slot_row = (g_slot_row + 5) % 6; break;
  case A_DOWN: g_slot_row = (g_slot_row + 1) % 6; break;
  case A_LEFT:
  case A_RIGHT: {
    int dir = a == A_RIGHT ? 1 : -1;
    if (g_slot_row % 2 == 0) {
      /* cambiar la fuente: la cantidad pasa a la nueva (saltando las de los otros slots) */
      int ns = s;
      for (int k = 0; k < GB_NSRC + 1; k++) {
        ns += dir;
        if (ns >= GB_NSRC) ns = -1;
        if (ns < -1) ns = GB_NSRC - 1;
        if (ns < 0) break;
        if (ns != g_slot_src[(i + 1) % 3] && ns != g_slot_src[(i + 2) % 3] && E.mod[ns][id] == 0.f) break;
      }
      lock();
      float amt = s >= 0 ? E.mod[s][id] : 0.f;
      if (s >= 0) E.mod[s][id] = 0.f;
      if (ns >= 0) E.mod[ns][id] = amt;
      unlock();
      g_slot_src[i] = ns;
    } else if (s >= 0) {
      float *v = &E.mod[s][id];
      float x = *v + dir * (g_fine ? 0.01f : 0.05f);
      x = roundf(x * 100.f) / 100.f;
      if (x > 1.f) x = 1.f;
      if (x < -1.f) x = -1.f;
      lock(); *v = x; unlock();
    } else {
      toast("elige antes la FUENTE");
    }
    break;
  }
  case A_RESET:
    if (s >= 0) {
      lock(); E.mod[s][id] = 0.f; unlock();
      if (g_slot_row % 2 == 0) g_slot_src[i] = -1;
    }
    break;
  case A_PPREV: slots_open(mod_dest_step(id, -1)); break;
  case A_PNEXT: slots_open(mod_dest_step(id, 1)); break;
  case A_INFO:
  case A_BACK: g_view = V_LIST; break;
  case A_MATRIX: g_view = V_MATRIX; break;
  }
}

static void act_matrix(int a) {
  int src[256], dst[256], n = mx_list(src, dst, 256);
  switch (a) {
  case A_UP: if (n) g_mx_row = (g_mx_row + n - 1) % n; break;
  case A_DOWN: if (n) g_mx_row = (g_mx_row + 1) % n; break;
  case A_LEFT:
  case A_RIGHT:
    if (n) {
      float *v = &E.mod[src[g_mx_row]][dst[g_mx_row]];
      float x = *v + (a == A_RIGHT ? 1 : -1) * (g_fine ? 0.01f : 0.05f);
      x = roundf(x * 100.f) / 100.f;
      if (x > 1.f) x = 1.f;
      if (x < -1.f) x = -1.f;
      if (x == 0.f) x = a == A_RIGHT ? 0.01f : -0.01f; /* en la matriz no desaparece al pasar por 0 */
      lock(); *v = x; unlock();
    }
    break;
  case A_RESET: if (n) { lock(); E.mod[src[g_mx_row]][dst[g_mx_row]] = 0.f; unlock(); } break;
  case A_INFO: if (n) slots_open(dst[g_mx_row]); break;
  case A_BACK:
  case A_MATRIX: g_view = V_LIST; break;
  }
}

/* joysticks */
static float g_axis[4];          /* posición cruda -1..1 (arriba = +) */
static float g_joy[4];           /* lo que se manda al motor */
/* 2.ª capa: mientras se mantiene START (stick izquierdo) o SELECT (stick derecho), el stick
 * mueve otras 2 fuentes (JOY IZQ/DER X 2, Y 2); la capa normal se queda donde estaba.
 * al soltar el botón, la 2.ª capa se queda fija en la última posición */

static void update_joys(void) {
  const float dead = 0.15f;
  for (int s = 0; s < 2; s++) {
    float x = g_axis[2 * s], y = g_axis[2 * s + 1], mag = sqrtf(x * x + y * y);
    int hold = E.p[P_JOYL_MODE + s] >= 0.5f;
    float *out = g_layer[s] ? g_joy2 : g_joy;
    if (mag < dead) {
      if (!hold) out[2 * s] = out[2 * s + 1] = 0.f;
    } else {
      float k = (mag > 1.f ? 1.f : (mag - dead) / (1.f - dead)) / mag;
      out[2 * s] = x * k;
      out[2 * s + 1] = y * k;
      if (g_layer[s] && s == 0) g_start_used = 1;
    }
  }
  for (int j = 0; j < 4; j++) { E.joy_in[j] = g_joy[j]; E.joy_in[4 + j] = g_joy2[j]; }
}

static void act(int a) {
  char b[64];
  if (a == A_CENTER_L || a == A_CENTER_R) {
    int s = a == A_CENTER_R;
    g_joy[2 * s] = g_joy[2 * s + 1] = 0.f;
    g_joy2[2 * s] = g_joy2[2 * s + 1] = 0.f;
    toast(s ? "JOY DER al centro (y su 2.ª capa)" : "JOY IZQ al centro (y su 2.ª capa)");
    return;
  }
  if (a == A_FREEZE) {
    lock(); gb_toggle_freeze(&E); unlock();
    snprintf(b, sizeof b, "FREEZE %.0f %%", E.p[P_FREEZE]);
    toast(b);
    return;
  }
  if (a == A_REC) {
    lock(); gb_toggle_rec(&E); unlock();
    if (E.recording) toast("GRABANDO bucle...");
    else { snprintf(b, sizeof b, "BUCLE %.1f s", E.loop_len / (float)GB_SR); toast(b); }
    return;
  }
  if (a == A_GRAB) {
    lock(); gb_grab(&E); gb_set_mode(&E, GB_MODE_STRETCH); unlock();
    snprintf(b, sizeof b, "ATRAPADOS %.1f s", E.loop_len / (float)GB_SR);
    toast(b);
    return;
  }
  if (a == A_MODE) {
    lock(); gb_set_mode(&E, E.mode == GB_MODE_LIVE ? GB_MODE_STRETCH : GB_MODE_LIVE); unlock();
    toast(E.mode == GB_MODE_LIVE ? "modo LIVE" : "modo STRETCH");
    return;
  }
  if (a == A_RECOUT) { orec_toggle(); return; }
  if (a == A_EXIT) { g_quit = 1; return; }
  if (g_view == V_LIST && a == A_BACK) { if (g_learn >= 0) { g_learn = -1; toast("cancelado"); } return; }
  if (g_view == V_SLOTS) { act_slots(a); return; }
  if (g_view == V_MATRIX) { act_matrix(a); return; }
  switch (a) {
  case A_UP: g_row = (g_row + PAGES[g_page].n - 1) % PAGES[g_page].n; break;
  case A_DOWN: g_row = (g_row + 1) % PAGES[g_page].n; break;
  case A_LEFT: change_value(-1); break;
  case A_RIGHT: change_value(1); break;
  case A_PPREV: g_page = (g_page + NPAGES - 1) % NPAGES; if (g_row >= PAGES[g_page].n) g_row = PAGES[g_page].n - 1; break;
  case A_PNEXT: g_page = (g_page + 1) % NPAGES; if (g_row >= PAGES[g_page].n) g_row = PAGES[g_page].n - 1; break;
  case A_RESET: {
    int id = PAGES[g_page].rows[g_row];
    if (id >= 0) { lock(); E.p[id] = GB_PARAMS[id].def; unlock(); }
    break;
  }
  case A_INFO: slots_open(PAGES[g_page].rows[g_row]); break;
  case A_MATRIX: g_view = V_MATRIX; break;
  }
}

/* botones físicos -> acción. L1/R1/L2/R2 dependen de SIST. > PÁGINAS CON */
static int map_button(int b) {
  switch (b) {
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return A_UP;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return A_DOWN;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return A_LEFT;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return A_RIGHT;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return A_L1;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return A_R1;
  case SDL_CONTROLLER_BUTTON_A: return A_FACE_A;
  case SDL_CONTROLLER_BUTTON_B: return A_FACE_B;
  case SDL_CONTROLLER_BUTTON_X: return A_FACE_X;
  case SDL_CONTROLLER_BUTTON_Y: return A_FACE_Y;
  case SDL_CONTROLLER_BUTTON_BACK: return A_FINE;
  case SDL_CONTROLLER_BUTTON_START: return A_RESET;
  case SDL_CONTROLLER_BUTTON_GUIDE: return A_EXIT;
  case SDL_CONTROLLER_BUTTON_LEFTSTICK: return A_CENTER_L;
  case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return A_CENTER_R;
  }
  return A_NONE;
}

static int map_key(SDL_Keycode k) {
  switch (k) {
  case SDLK_UP: return A_UP;
  case SDLK_DOWN: return A_DOWN;
  case SDLK_LEFT: return A_LEFT;
  case SDLK_RIGHT: return A_RIGHT;
  case SDLK_q: return A_L2;
  case SDLK_w: return A_R2;
  case SDLK_a: return A_L1;
  case SDLK_s: return A_R1;
  case SDLK_z: return A_FACE_A;
  case SDLK_x: return A_FACE_B;
  case SDLK_c: return A_FACE_X;
  case SDLK_v: return A_FACE_Y;
  case SDLK_m: return A_MATRIX;
  case SDLK_o: return A_CENTER_L;
  case SDLK_p: return A_CENTER_R;
  case SDLK_LSHIFT: case SDLK_RSHIFT: return A_FINE;
  case SDLK_BACKSPACE: case SDLK_RETURN: return A_RESET;
  case SDLK_ESCAPE: return A_EXIT;
  }
  return A_NONE;
}

static const int JOYACT[NJOY] = {A_UP, A_DOWN, A_LEFT, A_RIGHT, A_L1, A_R1, A_L2, A_R2, A_FACE_A, A_FACE_B, A_FACE_X,
                                 A_FACE_Y, A_FINE, A_RESET, A_EXIT, A_CENTER_L, A_CENTER_R};
static int map_joy(int b) {
  for (int j = 0; j < NJOY; j++)
    if (g_joymap[j] == b) return JOYACT[j];
  return A_NONE;
}

/* L1/R1/L2/R2: unos cambian de página y los otros son los botones de modulación */
static int shoulder_role(int a, int *btn) {
  int pages_l1 = E.p[P_PAGE_BTNS] >= 0.5f;
  int is_l1 = a == A_L1 || a == A_R1;
  int right = a == A_R1 || a == A_R2;
  if (is_l1 == pages_l1) return right ? A_PNEXT : A_PPREV;
  *btn = right;
  return -1;
}

static int g_held = A_NONE;
static Uint32 g_held_next;

static void press(int a) {
  if (a == A_NONE) return;
  if (a == A_FINE) { g_fine = 1; if (!g_bk[B_LAYER_R]) g_layer[1] = 1; g_start_used = 1; return; }
  /* L3/R3: fuentes de modulación (CLIC L3/R3); con SELECT, recentran el stick */
  if ((a == A_CENTER_L || a == A_CENTER_R) && !g_fine) { E.btn_in[a == A_CENTER_L ? 2 : 3] = 1; return; }
  /* START solo: 2.ª capa del stick izquierdo; el valor por defecto se pone al soltarlo, si no se movió */
  if (a == A_RESET && !g_fine && !g_bk[B_LAYER_L]) { g_layer[0] = 1; g_start_used = 0; return; }
  if (a >= A_L1 && a <= A_R2) {
    int btn, r = shoulder_role(a, &btn);
    if (r < 0) { E.btn_in[btn] = 1; return; }
    a = r;
  }
  if (g_fine) { /* combinaciones con SELECT */
    if (a == A_RESET) a = A_EXIT;
    else if (a == A_INFO) a = A_MATRIX;
    else if (a == A_REC) { orec_toggle(); return; }
    else if (g_view == V_LIST && (a == A_UP || a == A_DOWN)) a = a == A_UP ? A_PPREV : A_PNEXT;
  }
  act(a);
  if (a == A_UP || a == A_DOWN || a == A_LEFT || a == A_RIGHT) {
    g_held = a;
    g_held_next = SDL_GetTicks() + 300;
  }
}
static void release(int a) {
  if (a == A_FINE) { g_fine = 0; if (!g_bk[B_LAYER_R]) g_layer[1] = 0; }
  if (a == A_CENTER_L || a == A_CENTER_R) { E.btn_in[a == A_CENTER_L ? 2 : 3] = 0; return; }
  if (a == A_RESET && g_layer[0] && !g_bk[B_LAYER_L]) {
    g_layer[0] = 0;
    if (!g_start_used) act(A_RESET);
    return;
  }
  if (a >= A_L1 && a <= A_R2) {
    int btn;
    if (shoulder_role(a, &btn) < 0) E.btn_in[btn] = 0;
    return;
  }
  if (a == g_held) g_held = A_NONE;
}

/* botón crudo del mando que corresponde a un botón con mapeo (para los aprendidos) */
static int ctl_raw_button(SDL_JoystickID which, int cbutton) {
  SDL_GameController *gc = SDL_GameControllerFromInstanceID(which);
  if (!gc) return -1;
  SDL_GameControllerButtonBind bd = SDL_GameControllerGetBindForButton(gc, (SDL_GameControllerButton)cbutton);
  return bd.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON ? bd.value.button : -1;
}

/* ¿este botón crudo es parte del mapeo de mando? (entonces llega también como botón de mando) */
static int ctl_maps_raw(SDL_JoystickID which, int raw) {
  if (!SDL_GameControllerFromInstanceID(which)) return 0;
  for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++)
    if (ctl_raw_button(which, b) == raw) return 1;
  return 0;
}

static const int BIND_ACT[NBIND] = {A_FREEZE, A_INFO, A_BACK, A_REC, A_GRAB, A_MODE, A_RECOUT, A_NONE, A_NONE};
static void bind_fire(int i, int down) {
  if (i >= B_LAYER_L) {
    int sd = i == B_LAYER_R;
    g_layer[sd] = down;
    if (down && sd == 0) g_start_used = 1;
    return;
  }
  if (down) press(BIND_ACT[i]);
  else release(BIND_ACT[i]);
}

/* asignar el botón que se acaba de pulsar a la acción g_learn */
static void bind_learn(int kind, int val) {
  int i = g_learn;
  char b[80], nb[40];
  g_learn = -1;
  g_learn_eat = SDL_GetTicks() + 300;
  if (kind == 3 && (val == SDL_CONTROLLER_BUTTON_START || val == SDL_CONTROLLER_BUTTON_BACK)) {
    if (i >= B_LAYER_L) { g_bk[i] = 0; toast(i == B_LAYER_R ? "capa der.: SELECT" : "capa izq.: START"); save_cfg(); }
    else toast("START y SELECT no se pueden asignar");
    return;
  }
  if (kind == 3 && (val == SDL_CONTROLLER_BUTTON_GUIDE || (val >= SDL_CONTROLLER_BUTTON_DPAD_UP && val <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT))) {
    toast("ese botón no se puede asignar");
    return;
  }
  for (int j = 0; j < NBIND; j++) /* un botón hace una sola cosa */
    if (j != i && g_bk[j] == kind && g_bv[j] == val) g_bk[j] = 0;
  g_bk[i] = kind;
  g_bv[i] = val;
  bind_str(i, nb, sizeof nb, 0);
  snprintf(b, sizeof b, "%s: %s", BIND_NAME[i], nb);
  toast(b);
  save_cfg();
}

static int face_cb(int a) { return a == A_FACE_A ? 0 : a == A_FACE_B ? 1 : a == A_FACE_X ? 2 : a == A_FACE_Y ? 3 : -1; }
static int learn_eaten(void) { return !SDL_TICKS_PASSED(SDL_GetTicks(), g_learn_eat); }

/* botón de mando (SDL GameController) o tecla z x c v (= A B X Y) */
static void on_ctl_button(SDL_JoystickID which, int cb, int down, int virt) {
  if (down && g_learn >= 0) { bind_learn(3, cb); return; }
  if (down && learn_eaten()) return;
  int i = bind_match(3, cb);
  if (i < 0 && !virt) i = bind_match(1, ctl_raw_button(which, cb));
  if (i >= 0) { bind_fire(i, down); return; }
  int a = map_button(cb);
  if (face_cb(a) >= 0) return; /* botón de cara sin asignar */
  if (down) press(a);
  else release(a);
}

/* botón crudo de joystick */
static void on_joy_button(SDL_JoystickID which, int raw, int down) {
  if (ctl_maps_raw(which, raw)) return; /* llega como botón de mando */
  int gc = SDL_GameControllerFromInstanceID(which) != NULL;
  if (down && g_learn >= 0) { bind_learn(1, raw); return; }
  if (down && learn_eaten()) return;
  int i = bind_match(1, raw);
  if (i >= 0) { bind_fire(i, down); return; }
  if (gc) return;
  int a = map_joy(raw);
  if (face_cb(a) >= 0) {
    i = bind_match(3, face_sdl(face_cb(a)));
    if (i >= 0) bind_fire(i, down);
    return;
  }
  if (a != A_NONE) { if (down) press(a); else release(a); }
  else if (down) {
    char b[48];
    snprintf(b, sizeof b, "botón sin mapear: %d", raw);
    toast(b);
  }
}

static void on_key(SDL_Keycode k, int down) {
  if (down && g_learn >= 0 && k != SDLK_ESCAPE) { bind_learn(2, k); return; }
  if (down && g_learn >= 0) { g_learn = -1; toast("cancelado"); return; }
  int i = bind_match(2, k);
  if (i >= 0) { bind_fire(i, down); return; }
  int a = map_key(k);
  if (face_cb(a) >= 0) { on_ctl_button(0, face_sdl(face_cb(a)), down, 1); return; }
  if (down) press(a);
  else release(a);
}

/* --probar-salida: cada tarjeta con reproducción suena unos pitidos (canales 1+2, 3+4...) y se
 * escribe qué pasó. para el diagnóstico */
static void cat_file(const char *path) {
  FILE *f = fopen(path, "r");
  char l[256];
  if (!f) { printf("    (%s: no se puede leer)\n", path); return; }
  while (fgets(l, sizeof l, f)) printf("    %s", l);
  fclose(f);
}
static int probe_outputs(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (!alsa_load()) { printf("no hay libasound.so.2\n"); return 1; }
  FILE *cf = fopen("/proc/asound/cards", "r");
  char line[256];
  if (!cf) { printf("no hay /proc/asound/cards\n"); return 1; }
  static float buf[1024 * 32];
  while (fgets(line, sizeof line, cf)) {
    int card;
    char id[64], drv[64], sn[128], pth[96];
    if (sscanf(line, " %d [%63[^] ] ]: %63s - %127[^\n]", &card, id, drv, sn) != 4) continue;
    snprintf(pth, sizeof pth, "/proc/asound/card%d/pcm0p", card);
    struct stat st;
    if (stat(pth, &st)) continue;
    int nch = proc_channels(sn, 0);
    printf("\n=== tarjeta %d [%s] %s: %d canales de salida según /proc\n", card, id, sn, nch);
    pw_release(id);
    mixer_fix(id, 0, 1, 1);
    char dev[96];
    snd_pcm_t *pcm;
    snprintf(dev, sizeof dev, "hw:CARD=%s,DEV=0", id);
    int r = A.open(&pcm, dev, 0, 0);
    printf("  abrir %s: %s\n", dev, r < 0 ? A.strerror(r) : "OK");
    if (r >= 0) A.close(pcm);
    snprintf(dev, sizeof dev, "plughw:CARD=%s,DEV=0", id);
    int tries[2] = {nch > 0 ? (nch > 32 ? 32 : nch) : 2, 2};
    for (int t = 0; t < 2; t++) {
      if (t && tries[1] == tries[0]) break;
      int ch = tries[t];
      r = A.open(&pcm, dev, 0, 0);
      if (r < 0) { printf("  abrir %s: %s\n", dev, A.strerror(r)); break; }
      r = A.set_params(pcm, SND_FLOAT_LE, SND_RW_INTERLEAVED, (unsigned)ch, GB_SR, 1, 100000);
      printf("  %s con %d canales, 48000 Hz, float: %s\n", dev, ch, r < 0 ? A.strerror(r) : "OK");
      if (r < 0) { A.close(pcm); continue; }
      snprintf(pth, sizeof pth, "/proc/asound/card%d/pcm0p/sub0/hw_params", card);
      int npairs = (ch + 1) / 2;
      if (npairs > 4) npairs = 4;
      for (int pr = 0; pr < npairs; pr++) {
        int c0 = 2 * pr, c1 = 2 * pr + 1 < ch ? 2 * pr + 1 : c0;
        long total = 0, err = 0;
        unsigned ph = 0;
        for (int blk = 0; blk < GB_SR * 7 / 10 / 1024; blk++) { /* 0,7 s */
          memset(buf, 0, sizeof(float) * 1024 * ch);
          for (int i = 0; i < 1024; i++, ph++) {
            float v = 0.3f * sinf(6.2831853f * (440.f * (pr + 1)) * ph / GB_SR);
            buf[ch * i + c0] = v;
            buf[ch * i + c1] = v;
          }
          long n = A.writei(pcm, buf, 1024);
          if (n < 0) { err = n; if (A.recover(pcm, (int)n, 1) < 0) break; }
          else total += n;
        }
        if (pr == 0) { printf("  hw_params mientras suena:\n"); cat_file(pth); }
        printf("  pitido %d Hz en canales %d+%d: %ld muestras escritas%s%s\n", 440 * (pr + 1), c0 + 1, c1 + 1, total,
               err ? ", error: " : "", err ? A.strerror((int)err) : "");
        SDL_Delay(300);
      }
      A.close(pcm);
      break;
    }
  }
  fclose(cf);
  mixer_restore();
  pw_restore_except(NULL, NULL);
  return 0;
}

/* ------------------------------------------------------------------ main */
static void open_controllers(void) {
  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
    else SDL_JoystickOpen(i);
  }
}

int main(int argc, char **argv) {
  const char *wav = NULL, *shot = NULL;
  int windowed = 0, list = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
    else if (!strcmp(argv[i], "--samples") && i + 1 < argc) snprintf(g_samples_dir, sizeof g_samples_dir, "%s", argv[++i]);
    else if (!strcmp(argv[i], "--buffer") && i + 1 < argc) g_block = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
    else if (!strcmp(argv[i], "--window")) windowed = 1;
    else if (!strcmp(argv[i], "--list")) list = 1;
    else if (!strcmp(argv[i], "--probar-salida")) return probe_outputs();
  }
  if (g_block < 64) g_block = 64;
  if (g_block > 2048) g_block = 2048;

  if (gb_init(&E)) { fprintf(stderr, "sin memoria\n"); return 1; }
  if (getenv("GB_SWAP_AB") && !strcmp(getenv("GB_SWAP_AB"), "0")) g_swap_ab = 0;
  bind_reset_all();
  load_cfg();
  if (!shot && !list) mixer_fix_usb(1);

  Uint32 sub = SDL_INIT_VIDEO | (shot ? 0 : SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
  if (SDL_Init(sub) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }

  if (!shot) {
    load_sdl_extras();
    setvbuf(stdout, NULL, _IOLBF, 0); /* granubrick.log al momento */
    snprintf(g_auto_drv, sizeof g_auto_drv, "%s", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "");
    printf("sistema de audio automático: %s\n", g_auto_drv);
    /* sistema de audio guardado (si no se eligió uno con SDL_AUDIODRIVER) */
    if (g_saved_drv[0] && !getenv("SDL_AUDIODRIVER")) {
      const char *cur = SDL_GetCurrentAudioDriver();
      if (!cur || strcmp(cur, g_saved_drv)) {
        SDL_AudioQuit();
        if (SDL_AudioInit(g_saved_drv) < 0) {
          fprintf(stderr, "audio %s: %s\n", g_saved_drv, SDL_GetError());
          SDL_AudioInit(NULL);
        }
      }
    }
    scan_drivers();
    printf("sistemas de audio:");
    for (int i = 0; i < g_ndrv; i++) printf(" %s", g_drvs[i]);
    printf("\nsistema de audio en uso: %s\n", SDL_GetCurrentAudioDriver());
    if (list) {
      /* todos los sistemas, con sus dispositivos y canales */
      const char *cur = SDL_GetCurrentAudioDriver();
      char curn[32];
      snprintf(curn, sizeof curn, "%s", cur ? cur : "");
      for (int d = 0; d < g_ndrv; d++) {
        const char *dn = g_drvs[d];
        SDL_AudioQuit();
        if (SDL_AudioInit(dn) < 0) { printf("[%s] no disponible: %s\n", dn, SDL_GetError()); continue; }
        printf("[%s]\n", dn);
        for (int c = 1; c >= 0; c--)
          for (int i = 0; i < SDL_GetNumAudioDevices(c); i++) {
            const char *nm = SDL_GetAudioDeviceName(i, c);
            printf("  %s: %s  (%d canales)\n", c ? "entrada" : "salida", nm, dev_channels(nm, c));
          }
        printf("  salida por defecto: %d canales\n", dev_channels(NULL, 0));
      }
      SDL_AudioQuit();
      SDL_AudioInit(curn[0] ? curn : NULL);
    }
    g_extra_wav = wav;
    scan_sources(wav);
    for (int i = 0; i < g_nsrc; i++)
      printf("  fuente %d: %s %s  %s\n", i, g_src[i].kind == SRC_CAPTURE ? "[entrada]" : g_src[i].kind == SRC_ALSA ? "[alsa]" : g_src[i].kind == SRC_WAV ? "[wav]" : "", g_src[i].name, g_src[i].kind == SRC_ALSA ? g_src[i].path : "");
    scan_outputs();
    for (int i = 1; i < g_nout; i++) printf("  salida %d: %s\n", i, g_outs[i]);
    for (int i = 0; i < SDL_NumJoysticks(); i++)
      printf("  mando %d: %s (%s)\n", i, SDL_JoystickNameForIndex(i), SDL_IsGameController(i) ? "con mapeo" : "sin mapeo");
    if (list) { SDL_Quit(); return 0; }

    if (open_output_any(g_saved_out[0] ? find_output(g_saved_out) : 0) < 0 && g_saved_drv[0]) {
      /* el sistema guardado no tiene salida libre: el de por defecto */
      SDL_AudioQuit();
      SDL_AudioInit(NULL);
      scan_drivers();
      scan_sources(wav);
      scan_outputs();
      open_output_any(0);
      g_saved_out[0] = 0;
    }
    if (!g_play && !g_aout) {
      fprintf(stderr, "salida de audio: %s\n", g_status);
      return 1;
    }

    /* fuente inicial: --wav, la guardada, la primera entrada, o silencio */
    int pick = -1;
    for (int i = 0; i < g_nsrc && wav; i++) if (g_src[i].kind == SRC_WAV && !strcmp(g_src[i].path, wav)) pick = i;
    for (int i = 0; i < g_nsrc && pick < 0 && g_saved_src[0]; i++) if (!strcmp(g_src[i].name, g_saved_src)) pick = i;
    if (pick < 0) pick = 0;
    set_source(pick);
    if (g_play) SDL_PauseAudioDevice(g_play, 0);
  }

  SDL_Window *win = NULL;
  SDL_Surface *shot_surf = NULL;
  if (shot) {
    shot_surf = SDL_CreateRGBSurfaceWithFormat(0, W * 2, H * 2, 32, SDL_PIXELFORMAT_RGBA32);
    R = SDL_CreateSoftwareRenderer(shot_surf);
  } else {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    win = SDL_CreateWindow("GRANUBRICK", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W * 2, H * 2,
                           windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) { fprintf(stderr, "ventana: %s\n", SDL_GetError()); return 1; }
    R = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!R) R = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_ShowCursor(SDL_DISABLE);
    open_controllers();
  }
  if (!R) { fprintf(stderr, "render: %s\n", SDL_GetError()); return 1; }
  SDL_RenderSetLogicalSize(R, W, H);
  SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
  if (make_font()) { fprintf(stderr, "fuente: %s\n", SDL_GetError()); return 1; }

  if (shot) {
    /* captura de pantalla para pruebas: pasa 6 s de --wav por el motor.
     * GB_SHOT_MODE=stretch|freeze|rec  GB_SHOT_PAGE=n  GB_SHOT_ROW=n  GB_SHOT_VIEW=slots|matrix
     * GB_SHOT_JOY=lx,ly,rx,ry  GB_SHOT_BTN=l,r */
    int n = 0;
    float *x = wav ? load_wav_f32(wav, &n) : NULL;
    static float out[2 * 256], in[2 * 256];
    int p = 0;
    const char *m = getenv("GB_SHOT_MODE"), *v = getenv("GB_SHOT_VIEW");
    if (getenv("GB_SHOT_PAGE")) g_page = atoi(getenv("GB_SHOT_PAGE")) % NPAGES;
    if (getenv("GB_SHOT_ROW")) g_row = atoi(getenv("GB_SHOT_ROW")) % PAGES[g_page].n;
    if (getenv("GB_SHOT_JOY")) sscanf(getenv("GB_SHOT_JOY"), "%f,%f,%f,%f", &E.joy_in[0], &E.joy_in[1], &E.joy_in[2], &E.joy_in[3]);
    if (getenv("GB_SHOT_BTN")) sscanf(getenv("GB_SHOT_BTN"), "%d,%d", &E.btn_in[0], &E.btn_in[1]);
    for (int t = 0; t < GB_SR * 6; t += 256) {
      if (m && t >= GB_SR * 5 && t < GB_SR * 5 + 256) {
        if (!strcmp(m, "stretch")) { gb_grab(&E); gb_set_mode(&E, GB_MODE_STRETCH); }
        if (!strcmp(m, "freeze")) E.p[P_FREEZE] = 100;
        if (!strcmp(m, "rec")) gb_toggle_rec(&E);
      }
      for (int i = 0; i < 256; i++) {
        in[2 * i] = x ? x[2 * p] : 0; in[2 * i + 1] = x ? x[2 * p + 1] : 0;
        if (x && ++p >= n) p = 0;
      }
      gb_process(&E, in, out, 256);
    }
    if (v && !strcmp(v, "slots")) slots_open(PAGES[g_page].rows[g_row]);
    if (v && !strcmp(v, "matrix")) g_view = V_MATRIX;
    if (getenv("GB_SHOT_SLOTROW")) g_slot_row = atoi(getenv("GB_SHOT_SLOTROW"));
    g_cur_src = -1;
    draw();
    SDL_RenderPresent(R);
    SDL_SaveBMP(shot_surf, shot);
    printf("captura en %s\n", shot);
    SDL_Quit();
    return 0;
  }

  SDL_RendererInfo ri;
  int vsync = SDL_GetRendererInfo(R, &ri) == 0 && (ri.flags & SDL_RENDERER_PRESENTVSYNC);
  int trig_down[2] = {0, 0}, kb_joy = 0;
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  while (!g_quit) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      switch (ev.type) {
      case SDL_QUIT: g_quit = 1; break;
      case SDL_CONTROLLERDEVICEADDED: SDL_GameControllerOpen(ev.cdevice.which); break;
      case SDL_AUDIODEVICEADDED:
      case SDL_AUDIODEVICEREMOVED:
        if (ev.type == SDL_AUDIODEVICEREMOVED && !ev.adevice.iscapture && ev.adevice.which == g_play) {
          open_output_any(0); /* se desenchufó la salida en uso */
          toast("salida desconectada: POR DEFECTO");
        }
        if (ev.type == SDL_AUDIODEVICEREMOVED && ev.adevice.iscapture && ev.adevice.which == g_cap) {
          SDL_CloseAudioDevice(g_cap);
          g_cap = 0;
          toast("entrada desconectada");
        }
        rescan_devices();
        break;
      case SDL_CONTROLLERBUTTONDOWN:
      case SDL_CONTROLLERBUTTONUP:
        on_ctl_button(ev.cbutton.which, ev.cbutton.button, ev.type == SDL_CONTROLLERBUTTONDOWN, 0);
        break;
      case SDL_CONTROLLERAXISMOTION: {
        float v = ev.caxis.value / 32767.f;
        switch (ev.caxis.axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: g_axis[0] = v; break;
        case SDL_CONTROLLER_AXIS_LEFTY: g_axis[1] = -v; break;
        case SDL_CONTROLLER_AXIS_RIGHTX: g_axis[2] = v; break;
        case SDL_CONTROLLER_AXIS_RIGHTY: g_axis[3] = -v; break;
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: { /* L2 / R2 son ejes: se tratan como botones */
          int t = ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
          if (v > 0.5f && !trig_down[t]) { trig_down[t] = 1; press(t ? A_R2 : A_L2); }
          if (v < 0.3f && trig_down[t]) { trig_down[t] = 0; release(t ? A_R2 : A_L2); }
          break;
        }
        }
        break;
      }
      case SDL_JOYAXISMOTION:
        if (!SDL_IsGameController(ev.jaxis.which))
          for (int j = 0; j < 4; j++)
            if (g_axismap[j] == ev.jaxis.axis) g_axis[j] = (j & 1 ? -1.f : 1.f) * ev.jaxis.value / 32767.f;
        break;
      case SDL_JOYBUTTONDOWN:
      case SDL_JOYBUTTONUP:
        on_joy_button(ev.jbutton.which, ev.jbutton.button, ev.type == SDL_JOYBUTTONDOWN);
        break;
      case SDL_JOYHATMOTION:
        if (!SDL_IsGameController(ev.jhat.which)) { /* cruceta como hat */
          static Uint8 last;
          Uint8 v = ev.jhat.value;
          const Uint8 bits[4] = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};
          const int acts[4] = {A_UP, A_DOWN, A_LEFT, A_RIGHT};
          for (int i = 0; i < 4; i++) {
            if ((v & bits[i]) && !(last & bits[i])) press(acts[i]);
            if (!(v & bits[i]) && (last & bits[i])) release(acts[i]);
          }
          last = v;
        }
        break;
      case SDL_KEYDOWN:
      case SDL_KEYUP:
        if (ev.key.repeat) break;
        on_key(ev.key.keysym.sym, ev.type == SDL_KEYDOWN);
        break;
      }
    }
    /* teclado: I J K L hacen de joystick izquierdo (para probar sin mando) */
    if (keys[SDL_SCANCODE_I] || keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_K] || keys[SDL_SCANCODE_L]) {
      g_axis[0] = (float)(keys[SDL_SCANCODE_L] - keys[SDL_SCANCODE_J]);
      g_axis[1] = (float)(keys[SDL_SCANCODE_I] - keys[SDL_SCANCODE_K]);
      kb_joy = 1;
    } else if (kb_joy) {
      g_axis[0] = g_axis[1] = 0.f;
      kb_joy = 0;
    }
    update_joys();
    morph_update();
    orec_drain();
    Uint32 now = SDL_GetTicks();
    { /* un hilo ALSA se detuvo por un error: se avisa y se reabre (como mucho cada 3 s) */
      static Uint32 next_re;
      int fo = atomic_load(&g_aout_fail), fi = atomic_load(&g_ain_fail);
      if ((fo || fi) && SDL_TICKS_PASSED(now, next_re)) {
        next_re = now + 3000;
        if (fo) {
          atomic_store(&g_aout_fail, 0);
          char e[96];
          snprintf(e, sizeof e, "%s", A.strerror(fo));
          int ok = open_output(g_cur_out);
          snprintf(g_status, sizeof g_status, "salida ALSA se detuvo (%s): %s", e, ok == 0 ? "reabierta" : "no se pudo reabrir");
          printf("%s\n", g_status);
        }
        if (fi) {
          atomic_store(&g_ain_fail, 0);
          char e[96];
          snprintf(e, sizeof e, "%s", A.strerror(fi));
          set_source(g_cur_src);
          snprintf(g_status, sizeof g_status, "entrada ALSA se detuvo (%s): reabierta", e);
          printf("%s\n", g_status);
        }
      }
    }
    { /* cada 2 s: mixer de la interfaz (vuelve a -127 dB tras dormir) y tarjetas que ya no se usan */
      static Uint32 next_mx;
      if (SDL_TICKS_PASSED(now, next_mx)) {
        next_mx = now + 2000;
        mixer_fix_usb(1);
        if (g_npw) pw_restore_except(g_in_card[0] ? g_in_card : NULL, g_out_card[0] ? g_out_card : NULL);
      }
    }
    if (g_held != A_NONE && SDL_TICKS_PASSED(now, g_held_next)) {
      act(g_held);
      g_held_next = now + 45;
    }
    draw();
    SDL_RenderPresent(R);
    if (!vsync) SDL_Delay(16); /* sin vsync: unos 60 fps sin gastar toda la CPU */
  }

  if (g_orec_f) orec_toggle();
  save_cfg();
  if (g_play) SDL_CloseAudioDevice(g_play);
  alsa_out_close();
  if (g_cap) SDL_CloseAudioDevice(g_cap);
  alsa_close();
  mixer_restore();
  pw_restore_except(NULL, NULL);
  SDL_Quit();
  gb_free(&E);
  return 0;
}
