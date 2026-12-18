/* GRANUBRICK: granulador / timestretch de entrada en vivo para TrimUI Brick (y cualquier Linux con SDL2).
 *
 *   granubrick [--wav archivo.wav] [--samples carpeta] [--buffer 256] [--window] [--list]
 *              [--screenshot salida.bmp]
 *
 * controles (mando):
 *   cruceta arriba/abajo   elegir parámetro       izquierda/derecha  cambiar valor (mantener = repetir)
 *   L1 / R1                página anterior / siguiente
 *   A  FREEZE   B  ATRAPAR (los últimos CAPTURA s -> STRETCH)   X  LIVE <-> STRETCH   Y  GRABAR bucle
 *   SELECT mantenido       ajuste fino            START  valor por defecto
 *   R2 o SELECT + A        MOD: qué fuentes (3 LFO, 2 joysticks) modulan el parámetro elegido
 *   joysticks              fuentes de modulación; L3 / R3 los recentran (en modo RETENER)
 *   SELECT + START o MENU  salir (guarda los ajustes en granubrick.cfg)
 * teclado (para probar en el ordenador): flechas, Q/W páginas, Z=A X=B C=X V=Y, M=MOD, mayúsculas=fino,
 *   Retroceso=defecto, Esc=salir; joystick izquierdo con I J K L. */
#include <SDL.h>
#include <dirent.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "engine.h"
#include "font.h"

#define W 512
#define H 384
#define CFG_FILE "granubrick.cfg"

static GbEngine E;

/* ------------------------------------------------------------------ fuentes */
enum { SRC_CAPTURE, SRC_WAV, SRC_NONE };
typedef struct {
  int kind;
  char name[96];
  char path[512];
} Source;

#define MAX_SRC 64
static Source g_src[MAX_SRC];
static int g_nsrc, g_cur_src = -1;
static char g_samples_dir[256] = "samples";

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

static void cap_cb(void *u, Uint8 *stream, int bytes) {
  (void)u;
  const float *x = (const float *)stream;
  int n = bytes / (int)(2 * sizeof(float));
  unsigned w = atomic_load_explicit(&g_fifo_w, memory_order_relaxed);
  unsigned r = atomic_load_explicit(&g_fifo_r, memory_order_acquire);
  for (int i = 0; i < n; i++) {
    if (w - r >= FIFO_LEN) break; /* lleno: se descarta */
    unsigned k = w % FIFO_LEN;
    g_fifo[2 * k] = x[2 * i];
    g_fifo[2 * k + 1] = x[2 * i + 1];
    w++;
  }
  atomic_store_explicit(&g_fifo_w, w, memory_order_release);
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
  if (s && s->kind == SRC_CAPTURE && g_cap) {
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

static void play_cb(void *u, Uint8 *stream, int bytes) {
  (void)u;
  static float in[2 * 1024];
  float *out = (float *)stream;
  int n = bytes / (int)(2 * sizeof(float));
  while (n > 0) {
    int c = n > 1024 ? 1024 : n;
    fill_input(in, c);
    gb_process(&E, in, out, c);
    out += 2 * c;
    n -= c;
  }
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

static void set_source(int idx) {
  if (idx < 0 || idx >= g_nsrc) return;
  Source *s = &g_src[idx];
  if (g_cap) {
    SDL_CloseAudioDevice(g_cap);
    g_cap = 0;
  }
  float *nw = NULL;
  int nl = 0;
  if (s->kind == SRC_WAV) {
    nw = load_wav_f32(s->path, &nl);
    if (!nw) snprintf(g_status, sizeof g_status, "no se pudo leer %s", s->name);
  }
  if (s->kind == SRC_CAPTURE) {
    SDL_AudioSpec want = {0}, have;
    want.freq = GB_SR;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = (Uint16)g_block;
    want.callback = cap_cb;
    atomic_store(&g_fifo_w, 0);
    atomic_store(&g_fifo_r, 0);
    g_cap = SDL_OpenAudioDevice(s->path, 1, &want, &have, 0);
    if (!g_cap) snprintf(g_status, sizeof g_status, "entrada: %s", SDL_GetError());
    else {
      SDL_PauseAudioDevice(g_cap, 0);
      g_status[0] = 0;
    }
  }
  if (g_play) SDL_LockAudioDevice(g_play);
  float *old = g_wav;
  g_wav = nw;
  g_wav_len = nl;
  g_wav_pos = 0;
  g_cur_src = idx;
  if (g_play) SDL_UnlockAudioDevice(g_play);
  free(old);
}

/* ------------------------------------------------------------------ ajustes */
static char g_saved_src[96];

/* botones crudos de joystick, para firmwares sin mapeo de mando: joy_a 1, joy_up 13, ... */
static const char *JOYKEYS[] = {"up", "down", "left", "right", "l1", "r1", "a", "b", "x", "y",
                                "select", "start", "menu", "r2", "l3", "r3"};
#define NJOY ((int)(sizeof JOYKEYS / sizeof JOYKEYS[0]))
static int g_joymap[NJOY] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
/* ejes crudos de los joysticks (si el firmware no tiene mapeo): axis_lx 0 ... */
static const char *AXISKEYS[4] = {"lx", "ly", "rx", "ry"};
static int g_axismap[4] = {0, 1, 2, 3};

static void load_cfg(void) {
  FILE *f = fopen(CFG_FILE, "r");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    char k[32], v[96];
    if (sscanf(line, "%31s %95[^\n]", k, v) != 2) continue;
    if (!strcmp(k, "source")) { snprintf(g_saved_src, sizeof g_saved_src, "%s", v); continue; }
    if (!strcmp(k, "mod")) {
      char sk[16], pk[32];
      float amt;
      if (sscanf(v, "%15s %31s %f", sk, pk, &amt) == 3) {
        int s = gb_src_by_key(sk), id = gb_param_by_key(pk);
        if (s >= 0 && id >= 0 && !(GB_PARAMS[id].flags & F_NOMOD))
          E.mod[s][id] = amt < -1 ? -1 : amt > 1 ? 1 : amt;
      }
      continue;
    }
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
    int id = gb_param_by_key(k);
    if (id >= 0) {
      float x = (float)atof(v);
      if (x < GB_PARAMS[id].min) x = GB_PARAMS[id].min;
      if (x > GB_PARAMS[id].max) x = GB_PARAMS[id].max;
      E.p[id] = x;
    }
  }
  fclose(f);
}

static void save_cfg(void) {
  FILE *f = fopen(CFG_FILE, "w");
  if (!f) return;
  for (int i = 0; i < P_COUNT; i++) fprintf(f, "%s %g\n", GB_PARAMS[i].key, E.p[i]);
  for (int s = 0; s < GB_NSRC; s++)
    for (int i = 0; i < P_COUNT; i++)
      if (E.mod[s][i] != 0.f) fprintf(f, "mod %s %s %g\n", GB_SRC_KEYS[s], GB_PARAMS[i].key, E.mod[s][i]);
  if (g_cur_src >= 0) fprintf(f, "source %s\n", g_src[g_cur_src].name);
  for (int j = 0; j < NJOY; j++)
    if (g_joymap[j] >= 0) fprintf(f, "joy_%s %d\n", JOYKEYS[j], g_joymap[j]);
  for (int j = 0; j < 4; j++)
    if (g_axismap[j] != j) fprintf(f, "axis_%s %d\n", AXISKEYS[j], g_axismap[j]);
  fclose(f);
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

/* ------------------------------------------------------------------ interfaz */
#define ROW_SOURCE (-1)
typedef struct { const char *name; int rows[4]; int n; } Page;
static const Page PAGES[] = {
  {"GRANO", {P_SIZE, P_DENS, P_JITTER, P_SPRAY}, 4},
  {"FORMA", {P_ATTACK, P_RELEASE, P_PAN, P_REV}, 4},
  {"SCAN", {P_SCAN, P_SPEED, P_DELAY, P_GRAB}, 4},
  {"TONO", {P_PITCH, P_PRND, P_CUTOFF, P_RESO}, 4},
  {"MEZCLA", {P_FEEDBACK, P_MIX, P_INGAIN, P_VOL}, 4},
  {"LFO 1", {P_L1_SHAPE, P_L1_RATE, P_L1_LEVEL, P_L1_SYM}, 4},
  {"LFO 2", {P_L2_SHAPE, P_L2_RATE, P_L2_LEVEL, P_L2_SYM}, 4},
  {"LFO 3", {P_L3_SHAPE, P_L3_RATE, P_L3_LEVEL, P_L3_SYM}, 4},
  {"SIST.", {ROW_SOURCE, P_JOYL_MODE, P_JOYR_MODE, P_JOY_SMOOTH}, 4},
};
#define NPAGES ((int)(sizeof PAGES / sizeof PAGES[0]))
static int g_page, g_row;
static int g_modview, g_mod_dest, g_mod_row; /* vista MOD: destino y fuente elegidos */
static char g_toast[96];
static Uint32 g_toast_until;

static void toast(const char *msg) {
  snprintf(g_toast, sizeof g_toast, "%s", msg);
  g_toast_until = SDL_GetTicks() + 1600;
}

static float g_cols[W];
static GbGrainView g_gv[GB_MAX_GRAINS];

/* fila de parámetro normal */
static void draw_param_row(int y, int id, int sel, int mode) {
  char val[96];
  const char *nm;
  float nv = 0, mv = -1;
  int dim = 0, modded = 0;
  if (sel) fill(4, y - 2, W - 8, 28, C_PANEL, 255);
  if (id == ROW_SOURCE) {
    nm = "ENTRADA";
    snprintf(val, sizeof val, "%s", g_cur_src >= 0 ? g_src[g_cur_src].name : "-");
    if ((int)strlen(val) > 36) strcpy(val + 33, "...");
    nv = g_nsrc > 1 ? (float)g_cur_src / (g_nsrc - 1) : 0;
  } else {
    nm = GB_PARAMS[id].name;
    gb_format(&E, id, val, sizeof val);
    nv = GB_PARAMS[id].curve == CURVE_ENUM ? 0 : gb_norm(id, E.p[id]);
    dim = (id == P_DELAY && mode == GB_MODE_STRETCH) || (id == P_SPEED && mode == GB_MODE_LIVE) ||
          (id == P_FEEDBACK && mode == GB_MODE_STRETCH);
    modded = gb_is_modulated(&E, id);
    if (modded) mv = gb_norm(id, E.m[id]);
  }
  Col tc = dim ? C_DIM : (sel ? C_SEL : C_TXT);
  if (sel) text(8, y, ">", C_SEL);
  int nw = text(20, y, nm, tc);
  if (modded) text(24 + nw, y, "~", C_MOD);
  text_r(W - 12, y, val, tc);
  if (id != ROW_SOURCE && GB_PARAMS[id].curve == CURVE_ENUM) return;
  int bw = W - 32;
  if (id == P_PITCH || id == P_SPEED) {
    bibar(20, y + 18, bw, 4, nv * 2.f - 1.f, dim ? C_DIM : (sel ? C_SEL : C_WAVE));
  } else {
    fill(20, y + 18, bw, 4, C_BG, 255);
    fill(20, y + 18, (int)(nv * bw), 4, dim ? C_DIM : (sel ? C_SEL : C_WAVE), 255);
  }
  if (mv >= 0) fill(20 + (int)(mv * bw) - 1, y + 15, 3, 10, C_MOD, 255); /* valor modulado ahora */
}

static void draw_modview(int ty, const float *srcv) {
  char b[128], v0[32], v1[32];
  int id = g_mod_dest;
  gb_format_value(id, E.p[id], v0, sizeof v0);
  gb_format_value(id, E.m[id], v1, sizeof v1);
  fill(8, ty, W - 16, 18, C_MOD, 255);
  snprintf(b, sizeof b, "MOD > %s", GB_PARAMS[id].name);
  text(12, ty + 1, b, C_BG);
  snprintf(b, sizeof b, "%s > %s", v0, v1);
  text_r(W - 12, ty + 1, b, C_BG);
  for (int s = 0; s < GB_NSRC; s++) {
    int y = ty + 24 + s * 18, sel = s == g_mod_row;
    if (sel) fill(4, y - 1, W - 8, 18, C_PANEL, 255);
    float amt = E.mod[s][id];
    Col tc = sel ? C_SEL : (amt != 0.f ? C_TXT : C_DIM);
    if (sel) text(8, y, ">", C_SEL);
    text(20, y, GB_SRC_NAMES[s], tc);
    bibar(116, y + 6, 60, 4, srcv[s], C_FRZ); /* la fuente, en vivo */
    bibar(190, y + 6, 220, 4, amt, amt != 0.f ? C_MOD : C_DIM);
    snprintf(b, sizeof b, "%+.0f %%", amt * 100.f);
    text_r(W - 12, y, b, tc);
  }
}

static void draw(void) {
  /* copia del estado del motor */
  if (g_play) SDL_LockAudioDevice(g_play);
  int mode = E.mode, frz = E.freeze, rec = E.recording, rec_len = E.rec_len, loop_len = E.loop_len;
  float inpk = E.in_peak, outpk = E.out_peak;
  float rp = gb_read_pos(&E);
  int ngv = gb_grain_view(&E, g_gv, GB_MAX_GRAINS), act = E.active_grains;
  uint32_t wpos = E.wpos;
  float srcv[GB_NSRC];
  memcpy(srcv, E.src, sizeof srcv);
  if (g_play) SDL_UnlockAudioDevice(g_play);

  color(C_BG, 255);
  SDL_RenderClear(R);

  /* cabecera */
  text(8, 2, "GRANUBRICK", C_TXT);
  int bx = 104;
  badge(&bx, 2, mode == GB_MODE_LIVE ? "LIVE" : "STRETCH", mode == GB_MODE_LIVE ? C_LIVE : C_STR);
  if (frz) badge(&bx, 2, "FREEZE", C_FRZ);
  if (rec) {
    char b[24];
    snprintf(b, sizeof b, "REC %.1f s", rec_len / (float)GB_SR);
    if ((SDL_GetTicks() / 400) % 2 == 0) badge(&bx, 2, b, C_REC);
    else {
      int w = text_w(b) + 8;
      frame(bx, 2, w, 16, C_REC);
      text(bx + 4, 2, b, C_REC);
      bx += w + 4;
    }
  }
  char gb[24];
  snprintf(gb, sizeof gb, "%2d granos", act);
  text_r(W - 8, 2, gb, C_DIM);
  /* los dos joysticks */
  for (int j = 0; j < 2; j++) {
    int x = W - 8 - 80 - 40 + j * 20, y = 2;
    fill(x, y, 16, 16, C_PANEL, 255);
    frame(x, y, 16, 16, E.p[P_JOYL_MODE + j] >= 0.5f ? C_SEL : C_DIM);
    int px = x + 7 + (int)(srcv[S_JLX + 2 * j] * 6), py = y + 7 - (int)(srcv[S_JLY + 2 * j] * 6);
    fill(px, py, 3, 3, C_FRZ, 255);
  }

  /* onda */
  const int WX = 8, WY = 22, WW = W - 16, WH = 128;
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
    /* zona de lectura: RETARDO + SCAN, y la dispersión hacia el pasado */
    float sp = E.m[P_SPRAY] * GB_SR / 1000.f / GB_RING_LEN;
    int x1 = WX + (int)(rp * WW), x0 = WX + (int)((rp - sp) * WW);
    if (x1 - x0 < 2) x0 = x1 - 2;
    fill(x0, WY, x1 - x0, WH, C_LIVE, 40);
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
    float sp = E.m[P_SPRAY] * GB_SR / 1000.f / loop_len;
    int x0 = WX + (int)((rp - sp) * WW), x1 = WX + (int)((rp + sp) * WW);
    fill(x0, WY, x1 - x0 + 1, WH, C_STR, 40);
  } else {
    memset(g_cols, 0, sizeof g_cols);
  }
  color(frz ? C_FRZ : C_WAVE, 255);
  for (int x = 0; x < WW; x++) {
    int h = (int)(sqrtf(g_cols[x] > 1 ? 1 : g_cols[x]) * (WH / 2 - 2));
    SDL_RenderDrawLine(R, WX + x, mid - h, WX + x, mid + h);
  }
  /* granos */
  for (int i = 0; i < ngv; i++) {
    if ((g_gv[i].src == 1) != (mode == GB_MODE_STRETCH)) continue;
    int x = WX + (int)(g_gv[i].pos * WW);
    int h = (int)(g_gv[i].env * (WH / 2 - 4));
    color(mode == GB_MODE_LIVE ? C_LIVE : C_STR, (Uint8)(80 + 175 * g_gv[i].env));
    SDL_RenderDrawLine(R, x, mid - h, x, mid + h);
    SDL_RenderDrawLine(R, x + 1, mid - h / 2, x + 1, mid + h / 2);
  }
  /* cabezal de lectura (con SCAN) */
  if (mode == GB_MODE_STRETCH ? loop_len > 0 : 1) {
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
    else snprintf(b, sizeof b, "BUCLE vacío · B para atrapar");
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
  int my = WY + WH + 6;
  float meters[2] = {inpk, outpk};
  const char *ml[2] = {"IN", "OUT"};
  for (int m = 0; m < 2; m++) {
    int x = 8 + m * 252;
    text(x, my, ml[m], C_DIM);
    int bw = 210, fw = (int)(sqrtf(meters[m] > 1 ? 1 : meters[m]) * bw);
    fill(x + 32, my + 4, bw, 8, C_PANEL, 255);
    fill(x + 32, my + 4, fw, 8, meters[m] > 0.95f ? C_REC : C_LIVE, 255);
  }

  int ty = my + 22;
  if (g_modview) {
    draw_modview(ty, srcv);
    text(8, H - 36, "^v fuente  <> cantidad  START = 0", C_DIM);
    text(8, H - 18, "L1/R1 otro destino  R2 o B volver", C_DIM);
    return;
  }

  /* pestañas (las de LFO muestran su salida) */
  int tw = (W - 16) / NPAGES;
  for (int i = 0; i < NPAGES; i++) {
    int x = 8 + i * tw;
    fill(x, ty, tw - 3, 18, i == g_page ? C_SEL : C_PANEL, 255);
    int w = text_w(PAGES[i].name);
    text(x + (tw - 3 - w) / 2, ty + 1, PAGES[i].name, i == g_page ? C_BG : C_DIM);
    if (i >= 5 && i <= 7) {
      int cx = x + (tw - 3) / 2, e = cx + (int)(srcv[S_LFO1 + i - 5] * ((tw - 3) / 2 - 1));
      fill(e < cx ? e : cx, ty + 16, abs(e - cx) + 1, 2, C_MOD, 255);
    }
  }

  /* filas */
  const Page *pg = &PAGES[g_page];
  int ry = ty + 26;
  for (int r = 0; r < pg->n; r++) draw_param_row(ry + r * 30, pg->rows[r], r == g_row, mode);

  /* ayuda */
  if (g_status[0]) text(8, H - 52, g_status, C_REC);
  text(8, H - 36, "A freeze  B atrapar  X live/stretch  Y grabar", C_DIM);
  text(8, H - 18, "L1/R1 pág.  R2/SEL+A mod  SEL fino  START def.", C_DIM);
}

/* ------------------------------------------------------------------ acciones */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PPREV, A_PNEXT, A_FREEZE, A_GRAB, A_MODE, A_REC, A_FINE, A_RESET,
       A_EXIT, A_MOD, A_CENTER_L, A_CENTER_R };

static int g_fine, g_quit;

static void lock(void) { if (g_play) SDL_LockAudioDevice(g_play); }
static void unlock(void) { if (g_play) SDL_UnlockAudioDevice(g_play); }

static void change_value(int dir) {
  int id = PAGES[g_page].rows[g_row];
  if (id == ROW_SOURCE) {
    int n = g_cur_src + dir;
    if (n < 0) n = 0;
    if (n >= g_nsrc) n = g_nsrc - 1;
    if (n != g_cur_src) set_source(n);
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

static void open_modview(void) {
  int id = PAGES[g_page].rows[g_row];
  if (id < 0 || (GB_PARAMS[id].flags & F_NOMOD)) { toast("este parámetro no se modula"); return; }
  g_mod_dest = id;
  g_modview = 1;
}

static void act_modview(int a) {
  switch (a) {
  case A_UP: g_mod_row = (g_mod_row + GB_NSRC - 1) % GB_NSRC; break;
  case A_DOWN: g_mod_row = (g_mod_row + 1) % GB_NSRC; break;
  case A_LEFT:
  case A_RIGHT: {
    float *v = &E.mod[g_mod_row][g_mod_dest];
    float x = *v + (a == A_RIGHT ? 1 : -1) * (g_fine ? 0.01f : 0.05f);
    x = roundf(x * 100.f) / 100.f;
    if (x > 1.f) x = 1.f;
    if (x < -1.f) x = -1.f;
    lock(); *v = x; unlock();
    break;
  }
  case A_PPREV: g_mod_dest = mod_dest_step(g_mod_dest, -1); break;
  case A_PNEXT: g_mod_dest = mod_dest_step(g_mod_dest, 1); break;
  case A_RESET: lock(); E.mod[g_mod_row][g_mod_dest] = 0.f; unlock(); break;
  case A_GRAB:
  case A_MOD: g_modview = 0; break;
  }
}

/* joysticks */
static float g_axis[4];          /* posición cruda -1..1 (arriba = +) */
static float g_joy[4];           /* lo que se manda al motor */

static void update_joys(void) {
  const float dead = 0.15f;
  for (int s = 0; s < 2; s++) {
    float x = g_axis[2 * s], y = g_axis[2 * s + 1], mag = sqrtf(x * x + y * y);
    int hold = E.p[P_JOYL_MODE + s] >= 0.5f;
    if (mag < dead) {
      if (!hold) g_joy[2 * s] = g_joy[2 * s + 1] = 0.f;
    } else {
      float k = (mag > 1.f ? 1.f : (mag - dead) / (1.f - dead)) / mag;
      g_joy[2 * s] = x * k;
      g_joy[2 * s + 1] = y * k;
    }
  }
  for (int j = 0; j < 4; j++) E.joy_in[j] = g_joy[j];
}

static void act(int a) {
  char b[64];
  if (a == A_CENTER_L || a == A_CENTER_R) {
    int s = a == A_CENTER_R;
    g_joy[2 * s] = g_joy[2 * s + 1] = 0.f;
    toast(s ? "JOY DER al centro" : "JOY IZQ al centro");
    return;
  }
  if (g_modview && a != A_FREEZE && a != A_MODE && a != A_REC && a != A_EXIT) { act_modview(a); return; }
  switch (a) {
  case A_UP: g_row = (g_row + PAGES[g_page].n - 1) % PAGES[g_page].n; break;
  case A_DOWN: g_row = (g_row + 1) % PAGES[g_page].n; break;
  case A_LEFT: change_value(-1); break;
  case A_RIGHT: change_value(1); break;
  case A_PPREV: g_page = (g_page + NPAGES - 1) % NPAGES; if (g_row >= PAGES[g_page].n) g_row = PAGES[g_page].n - 1; break;
  case A_PNEXT: g_page = (g_page + 1) % NPAGES; if (g_row >= PAGES[g_page].n) g_row = PAGES[g_page].n - 1; break;
  case A_FREEZE: lock(); gb_toggle_freeze(&E); unlock(); toast(E.freeze ? "FREEZE" : "FREEZE off"); break;
  case A_GRAB:
    lock(); gb_grab(&E); E.mode = GB_MODE_STRETCH; unlock();
    snprintf(b, sizeof b, "ATRAPADOS %.1f s", E.loop_len / (float)GB_SR);
    toast(b);
    break;
  case A_MODE:
    lock(); gb_set_mode(&E, E.mode == GB_MODE_LIVE ? GB_MODE_STRETCH : GB_MODE_LIVE); unlock();
    toast(E.mode == GB_MODE_LIVE ? "LIVE" : "STRETCH");
    break;
  case A_REC:
    lock(); gb_toggle_rec(&E); unlock();
    if (E.recording) toast("GRABANDO bucle...");
    else { snprintf(b, sizeof b, "BUCLE %.1f s", E.loop_len / (float)GB_SR); toast(b); }
    break;
  case A_RESET: {
    int id = PAGES[g_page].rows[g_row];
    if (id != ROW_SOURCE) { lock(); E.p[id] = GB_PARAMS[id].def; unlock(); }
    break;
  }
  case A_MOD: open_modview(); break;
  case A_EXIT: g_quit = 1; break;
  }
}

static int map_button(int b) {
  switch (b) {
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return A_UP;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return A_DOWN;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return A_LEFT;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return A_RIGHT;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return A_PPREV;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return A_PNEXT;
  case SDL_CONTROLLER_BUTTON_A: return A_FREEZE;
  case SDL_CONTROLLER_BUTTON_B: return A_GRAB;
  case SDL_CONTROLLER_BUTTON_X: return A_MODE;
  case SDL_CONTROLLER_BUTTON_Y: return A_REC;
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
  case SDLK_q: return A_PPREV;
  case SDLK_w: return A_PNEXT;
  case SDLK_z: return A_FREEZE;
  case SDLK_x: return A_GRAB;
  case SDLK_c: return A_MODE;
  case SDLK_v: return A_REC;
  case SDLK_m: return A_MOD;
  case SDLK_o: return A_CENTER_L;
  case SDLK_LSHIFT: case SDLK_RSHIFT: return A_FINE;
  case SDLK_BACKSPACE: case SDLK_RETURN: return A_RESET;
  case SDLK_ESCAPE: return A_EXIT;
  }
  return A_NONE;
}

static const int JOYACT[NJOY] = {A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PPREV, A_PNEXT, A_FREEZE, A_GRAB, A_MODE,
                                 A_REC, A_FINE, A_RESET, A_EXIT, A_MOD, A_CENTER_L, A_CENTER_R};
static int map_joy(int b) {
  for (int j = 0; j < NJOY; j++)
    if (g_joymap[j] == b) return JOYACT[j];
  return -1;
}

static int g_held = A_NONE;
static Uint32 g_held_next;

static void press(int a) {
  if (a == A_NONE) return;
  if (a == A_FINE) { g_fine = 1; return; }
  if (a == A_RESET && g_fine) a = A_EXIT;  /* SELECT + START */
  if (a == A_FREEZE && g_fine) a = A_MOD;  /* SELECT + A */
  act(a);
  if (a == A_UP || a == A_DOWN || a == A_LEFT || a == A_RIGHT) {
    g_held = a;
    g_held_next = SDL_GetTicks() + 300;
  }
}
static void release(int a) {
  if (a == A_FINE) g_fine = 0;
  if (a == g_held) g_held = A_NONE;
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
  }
  if (g_block < 64) g_block = 64;
  if (g_block > 2048) g_block = 2048;

  if (gb_init(&E)) { fprintf(stderr, "sin memoria\n"); return 1; }
  load_cfg();

  Uint32 sub = SDL_INIT_VIDEO | (shot ? 0 : SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
  if (SDL_Init(sub) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }

  if (!shot) {
    printf("driver de audio: %s\n", SDL_GetCurrentAudioDriver());
    scan_sources(wav);
    for (int i = 0; i < g_nsrc; i++)
      printf("  fuente %d: %s %s\n", i, g_src[i].kind == SRC_CAPTURE ? "[entrada]" : g_src[i].kind == SRC_WAV ? "[wav]" : "", g_src[i].name);
    for (int i = 0; i < SDL_GetNumAudioDevices(0); i++) printf("  salida %d: %s\n", i, SDL_GetAudioDeviceName(i, 0));
    for (int i = 0; i < SDL_NumJoysticks(); i++)
      printf("  mando %d: %s (%s)\n", i, SDL_JoystickNameForIndex(i), SDL_IsGameController(i) ? "con mapeo" : "sin mapeo");
    if (list) { SDL_Quit(); return 0; }

    SDL_AudioSpec want = {0}, have;
    want.freq = GB_SR;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = (Uint16)g_block;
    want.callback = play_cb;
    g_play = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_play) { fprintf(stderr, "salida de audio: %s\n", SDL_GetError()); return 1; }
    printf("salida: %d Hz, %d muestras por bloque\n", have.freq, have.samples);

    /* fuente inicial: --wav, la guardada, la primera entrada, o silencio */
    int pick = -1;
    for (int i = 0; i < g_nsrc && wav; i++) if (g_src[i].kind == SRC_WAV && !strcmp(g_src[i].path, wav)) pick = i;
    for (int i = 0; i < g_nsrc && pick < 0 && g_saved_src[0]; i++) if (!strcmp(g_src[i].name, g_saved_src)) pick = i;
    if (pick < 0) pick = 0;
    set_source(pick);
    SDL_PauseAudioDevice(g_play, 0);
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
     * GB_SHOT_MODE=stretch|freeze|rec  GB_SHOT_PAGE=n  GB_SHOT_ROW=n  GB_SHOT_MOD=1  GB_SHOT_JOY=lx,ly,rx,ry */
    int n = 0;
    float *x = wav ? load_wav_f32(wav, &n) : NULL;
    static float out[2 * 256], in[2 * 256];
    int p = 0;
    const char *m = getenv("GB_SHOT_MODE");
    if (getenv("GB_SHOT_PAGE")) g_page = atoi(getenv("GB_SHOT_PAGE")) % NPAGES;
    if (getenv("GB_SHOT_ROW")) g_row = atoi(getenv("GB_SHOT_ROW")) % PAGES[g_page].n;
    if (getenv("GB_SHOT_JOY")) sscanf(getenv("GB_SHOT_JOY"), "%f,%f,%f,%f", &E.joy_in[0], &E.joy_in[1], &E.joy_in[2], &E.joy_in[3]);
    if (getenv("GB_SHOT_MOD")) open_modview();
    for (int t = 0; t < GB_SR * 6; t += 256) {
      if (m && t >= GB_SR * 5 && t < GB_SR * 5 + 256) {
        if (!strcmp(m, "stretch")) { gb_grab(&E); E.mode = GB_MODE_STRETCH; }
        if (!strcmp(m, "freeze")) E.freeze = 1;
        if (!strcmp(m, "rec")) gb_toggle_rec(&E);
      }
      for (int i = 0; i < 256; i++) {
        in[2 * i] = x ? x[2 * p] : 0; in[2 * i + 1] = x ? x[2 * p + 1] : 0;
        if (x && ++p >= n) p = 0;
      }
      gb_process(&E, in, out, 256);
    }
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
  int r2_down = 0, kb_joy = 0;
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  while (!g_quit) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      switch (ev.type) {
      case SDL_QUIT: g_quit = 1; break;
      case SDL_CONTROLLERDEVICEADDED: SDL_GameControllerOpen(ev.cdevice.which); break;
      case SDL_CONTROLLERBUTTONDOWN: press(map_button(ev.cbutton.button)); break;
      case SDL_CONTROLLERBUTTONUP: release(map_button(ev.cbutton.button)); break;
      case SDL_CONTROLLERAXISMOTION: {
        float v = ev.caxis.value / 32767.f;
        switch (ev.caxis.axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: g_axis[0] = v; break;
        case SDL_CONTROLLER_AXIS_LEFTY: g_axis[1] = -v; break;
        case SDL_CONTROLLER_AXIS_RIGHTX: g_axis[2] = v; break;
        case SDL_CONTROLLER_AXIS_RIGHTY: g_axis[3] = -v; break;
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: /* R2 = MOD */
          if (v > 0.5f && !r2_down) { r2_down = 1; press(A_MOD); }
          if (v < 0.3f) r2_down = 0;
          break;
        }
        break;
      }
      case SDL_JOYAXISMOTION:
        if (!SDL_IsGameController(ev.jaxis.which))
          for (int j = 0; j < 4; j++)
            if (g_axismap[j] == ev.jaxis.axis) g_axis[j] = (j & 1 ? -1.f : 1.f) * ev.jaxis.value / 32767.f;
        break;
      case SDL_JOYBUTTONDOWN:
        if (!SDL_IsGameController(ev.jbutton.which)) {
          int a = map_joy(ev.jbutton.button);
          if (a >= 0) press(a);
          else {
            char b[48];
            snprintf(b, sizeof b, "botón sin mapear: %d", ev.jbutton.button);
            toast(b);
          }
        }
        break;
      case SDL_JOYBUTTONUP:
        if (!SDL_IsGameController(ev.jbutton.which) && map_joy(ev.jbutton.button) >= 0) release(map_joy(ev.jbutton.button));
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
      case SDL_KEYDOWN: if (!ev.key.repeat) press(map_key(ev.key.keysym.sym)); break;
      case SDL_KEYUP: release(map_key(ev.key.keysym.sym)); break;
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
    Uint32 now = SDL_GetTicks();
    if (g_held != A_NONE && SDL_TICKS_PASSED(now, g_held_next)) {
      act(g_held);
      g_held_next = now + 45;
    }
    draw();
    SDL_RenderPresent(R);
    if (!vsync) SDL_Delay(16); /* sin vsync: unos 60 fps sin gastar toda la CPU */
  }

  save_cfg();
  SDL_CloseAudioDevice(g_play);
  if (g_cap) SDL_CloseAudioDevice(g_cap);
  SDL_Quit();
  gb_free(&E);
  return 0;
}
