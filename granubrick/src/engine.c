/* GRANUBRICK: motor granular / timestretch con 3 LFO y matriz de modulación */
#include "engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

#define LFO_PARAMS(n)                                                                              \
  [P_L##n##_SHAPE] = {"FORMA", "lfo" #n "_shape", "lfo", 0, LFO_NSHAPES - 1, 0, 1, CURVE_ENUM, F_NOMOD}, \
  [P_L##n##_RATE] = {"VELOCIDAD", "lfo" #n "_rate", "Hz", 0.01f, 30, 0.5f, 0.01f, CURVE_EXP, 0},        \
  [P_L##n##_LEVEL] = {"NIVEL", "lfo" #n "_level", "%", 0, 100, 100, 1, CURVE_LIN, 0},                     \
  [P_L##n##_SYM] = {"SIMETRÍA", "lfo" #n "_sym", "%", 2, 98, 50, 1, CURVE_LIN, 0}

const GbParamInfo GB_PARAMS[P_COUNT] = {
  /*                name           key       unit  min     max     def    step   curve      flags */
  [P_SIZE]     = { "TAMAÑO",      "size",    "ms", 5,     1000,  120,   0.01f, CURVE_EXP, 0 },
  [P_DENS]     = { "DENSIDAD",    "dens",    "x",  0.5f,  16,    4,     0.25f, CURVE_LIN, 0 },
  [P_JITTER]   = { "IRREGULAR",   "jitter",  "%",  0,     100,   30,    1,     CURVE_LIN, 0 },
  [P_SPRAY]    = { "DISPERSIÓN",  "spray",   "ms", 0,     1000,  30,    5,     CURVE_LIN, 0 },
  [P_ATTACK]   = { "ATAQUE",      "attack",  "%",  0,     100,   50,    1,     CURVE_LIN, 0 },
  [P_RELEASE]  = { "RELEASE",     "release", "%",  0,     100,   50,    1,     CURVE_LIN, 0 },
  [P_PAN]      = { "PANEO AZAR",  "pan",     "%",  0,     100,   50,    5,     CURVE_LIN, 0 },
  [P_REV]      = { "REVERSA",     "rev",     "%",  0,     100,   0,     5,     CURVE_LIN, 0 },
  [P_SCAN]     = { "SCAN",        "scan",    "%",  0,     100,   0,     0.5f,  CURVE_LIN, 0 },
  [P_SPEED]    = { "VELOCIDAD",   "speed",   "%",  -200,  200,   25,    5,     CURVE_LIN, 0 },
  [P_DELAY]    = { "RETARDO",     "delay",   "ms", 1,     8000,  250,   0.01f, CURVE_EXP, 0 },
  [P_GRAB]     = { "CAPTURA",     "grab",    "s",  0.5f,  10,    4,     0.5f,  CURVE_LIN, F_NOMOD },
  [P_PITCH]    = { "TONO",        "pitch",   "st", -24,   24,    0,     1,     CURVE_LIN, 0 },
  [P_PRND]     = { "TONO AZAR",   "prnd",    "st", 0,     12,    0,     0.5f,  CURVE_LIN, 0 },
  [P_CUTOFF]   = { "FILTRO",      "cutoff",  "Hz", 40,    20000, 20000, 0.01f, CURVE_EXP, 0 },
  [P_RESO]     = { "RESONANCIA",  "reso",    "%",  0,     100,   10,    2,     CURVE_LIN, 0 },
  [P_FEEDBACK] = { "FEEDBACK",    "fb",      "%",  0,     95,    0,     1,     CURVE_LIN, 0 },
  [P_MIX]      = { "MEZCLA",      "mix",     "%",  0,     100,   100,   5,     CURVE_LIN, 0 },
  [P_INGAIN]   = { "GANANCIA IN", "ingain",  "dB", -24,   24,    0,     1,     CURVE_LIN, 0 },
  [P_VOL]      = { "VOLUMEN",     "vol",     "dB", -48,   6,     0,     1,     CURVE_LIN, 0 },
  LFO_PARAMS(1), LFO_PARAMS(2), LFO_PARAMS(3),
  [P_JOYL_MODE]  = { "JOY IZQ",    "joyl_mode", "joy", 0, 1,   0,     1,     CURVE_ENUM, F_NOMOD },
  [P_JOYR_MODE]  = { "JOY DER",    "joyr_mode", "joy", 0, 1,   0,     1,     CURVE_ENUM, F_NOMOD },
  [P_JOY_SMOOTH] = { "SUAVIZADO",  "joy_smooth", "ms", 0, 500, 30,    5,     CURVE_LIN, F_NOMOD },
};

const char *GB_SRC_NAMES[GB_NSRC] = {"LFO 1", "LFO 2", "LFO 3", "JOY IZQ X", "JOY IZQ Y", "JOY DER X", "JOY DER Y"};
const char *GB_SRC_KEYS[GB_NSRC] = {"lfo1", "lfo2", "lfo3", "jlx", "jly", "jrx", "jry"};
static const char *LFO_SHAPE_NAMES[LFO_NSHAPES] = {"SENO", "TRIÁNGULO", "RAMPA SUBE", "RAMPA BAJA",
                                                   "CUADRADA", "AZAR S&H", "AZAR SUAVE"};

/* ---------------------------------------------------------------- envolvente */
/* rampa de coseno alzado tabulada: el ataque y el release de cada grano */
#define RAMP_PTS 1024
static float g_ramp[RAMP_PTS + 2];
static int g_ramp_ready;

static void ramp_init(void) {
  if (g_ramp_ready) return;
  for (int i = 0; i <= RAMP_PTS + 1; i++) {
    float x = (float)i / RAMP_PTS;
    if (x > 1.f) x = 1.f;
    g_ramp[i] = 0.5f - 0.5f * cosf(PI_F * x);
  }
  g_ramp_ready = 1;
}

static inline float ramp(float x) { /* x en 0..1 */
  float f = x * RAMP_PTS;
  int i = (int)f;
  if (i >= RAMP_PTS) return 1.f;
  if (i < 0) return 0.f;
  return g_ramp[i] + (g_ramp[i + 1] - g_ramp[i]) * (f - i);
}

static inline float grain_env(const GbGrain *g) {
  if (g->age < g->att) return ramp(g->age * g->inv_att);
  int left = g->len - g->age;
  if (left < g->rel) return ramp(left * g->inv_rel);
  return 1.f;
}

/* ---------------------------------------------------------------- utilidades */
static inline uint32_t xs(GbEngine *e) {
  uint32_t x = e->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return e->rng = x;
}
static inline float rnd01(GbEngine *e) { return (xs(e) >> 8) * (1.f / 16777216.f); }

static inline float softclip(float x) {
  if (x > 3.f) return 1.f;
  if (x < -3.f) return -1.f;
  float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

static inline float db2lin(float db) { return powf(10.f, db / 20.f); }

/* interpolación de Hermite (4 puntos) */
static inline float herm(float xm1, float x0, float x1, float x2, float t) {
  float c = (x1 - xm1) * 0.5f;
  float v = x0 - x1;
  float w = c + v;
  float a = w + v + (x2 - x0) * 0.5f;
  float b = w + a;
  return ((a * t - b) * t + c) * t + x0;
}

static inline void read_ring(const GbEngine *e, double pos, float *l, float *r) {
  double fl = floor(pos);
  float t = (float)(pos - fl);
  uint32_t i = (uint32_t)(int64_t)fl;
  uint32_t a = (i - 1) & GB_RING_MASK, b = i & GB_RING_MASK, c = (i + 1) & GB_RING_MASK, d = (i + 2) & GB_RING_MASK;
  *l = herm(e->ring_l[a], e->ring_l[b], e->ring_l[c], e->ring_l[d], t);
  *r = herm(e->ring_r[a], e->ring_r[b], e->ring_r[c], e->ring_r[d], t);
}

static inline int wrapi(int i, int n) {
  i %= n;
  return i < 0 ? i + n : i;
}

static inline void read_loop(const GbEngine *e, double pos, float *l, float *r) {
  int n = e->loop_len;
  double fl = floor(pos);
  float t = (float)(pos - fl);
  int i = wrapi((int)fl, n);
  int a = i ? i - 1 : n - 1, c = i + 1 < n ? i + 1 : 0, d = c + 1 < n ? c + 1 : 0;
  *l = herm(e->loop_l[a], e->loop_l[i], e->loop_l[c], e->loop_l[d], t);
  *r = herm(e->loop_r[a], e->loop_r[i], e->loop_r[c], e->loop_r[d], t);
}

/* ---------------------------------------------------------------- parámetros */
float gb_norm(int id, float v) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  if (pi->curve == CURVE_EXP) return logf(v / pi->min) / logf(pi->max / pi->min);
  return (v - pi->min) / (pi->max - pi->min);
}

static float denorm(int id, float n) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  if (n < 0.f) n = 0.f;
  if (n > 1.f) n = 1.f;
  if (pi->curve == CURVE_EXP) return pi->min * powf(pi->max / pi->min, n);
  return pi->min + n * (pi->max - pi->min);
}

int gb_param_by_key(const char *key) {
  for (int i = 0; i < P_COUNT; i++)
    if (!strcmp(GB_PARAMS[i].key, key)) return i;
  return -1;
}

int gb_src_by_key(const char *key) {
  for (int i = 0; i < GB_NSRC; i++)
    if (!strcmp(GB_SRC_KEYS[i], key)) return i;
  return -1;
}

int gb_is_modulated(const GbEngine *e, int id) {
  for (int s = 0; s < GB_NSRC; s++)
    if (e->mod[s][id] != 0.f) return 1;
  return 0;
}

void gb_nudge(GbEngine *e, int id, int dir, int fine) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  float v = e->p[id];
  if (pi->curve == CURVE_EXP) {
    float f = pi->step * (fine ? 0.2f : 1.f);
    v *= powf(pi->max / pi->min, f * dir);
  } else if (pi->curve == CURVE_ENUM) {
    v += dir;
    if (v > pi->max) v = pi->min; /* da la vuelta */
    if (v < pi->min) v = pi->max;
  } else {
    v += pi->step * (fine ? 0.1f : 1.f) * dir;
    float q = pi->step * 0.1f; /* evita -0.0 y restos de coma flotante */
    v = roundf(v / q) * q;
  }
  if (v < pi->min) v = pi->min;
  if (v > pi->max) v = pi->max;
  e->p[id] = v;
}

void gb_format_value(int id, float v, char *buf, int len) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  const char *u = pi->unit;
  if (id == P_CUTOFF && v >= 19900.f) { snprintf(buf, len, "OFF"); return; }
  if (!strcmp(u, "lfo")) {
    snprintf(buf, len, "%s", LFO_SHAPE_NAMES[(int)v % LFO_NSHAPES]);
  } else if (!strcmp(u, "joy")) {
    snprintf(buf, len, "%s", v >= 0.5f ? "RETENER" : "DIRECTO");
  } else if (!strcmp(u, "ms")) {
    if (v >= 1000.f) snprintf(buf, len, "%.2f s", v / 1000.f);
    else snprintf(buf, len, "%.0f ms", v);
  } else if (!strcmp(u, "Hz")) {
    if (v >= 1000.f) snprintf(buf, len, "%.1f kHz", v / 1000.f);
    else if (v < 1.f) snprintf(buf, len, "%.2f Hz", v);
    else if (v < 10.f) snprintf(buf, len, "%.1f Hz", v);
    else snprintf(buf, len, "%.0f Hz", v);
  } else if (!strcmp(u, "st")) {
    if (id == P_PRND) snprintf(buf, len, "±%.1f st", v);
    else snprintf(buf, len, fabsf(v - roundf(v)) < 0.01f ? "%+.0f st" : "%+.1f st", v);
  } else if (!strcmp(u, "x")) {
    snprintf(buf, len, "%.2f x", v);
  } else if (!strcmp(u, "s")) {
    snprintf(buf, len, "%.1f s", v);
  } else if (!strcmp(u, "dB")) {
    snprintf(buf, len, "%+.0f dB", v);
  } else if (id == P_SPEED) {
    snprintf(buf, len, "%+.0f %%", v);
  } else if (id == P_SCAN) {
    snprintf(buf, len, "%.1f %%", v);
  } else {
    snprintf(buf, len, "%.0f %%", v);
  }
}

void gb_format(const GbEngine *e, int id, char *buf, int len) { gb_format_value(id, e->p[id], buf, len); }

/* ---------------------------------------------------------------- vida */
int gb_init(GbEngine *e) {
  memset(e, 0, sizeof *e);
  ramp_init();
  e->ring_l = calloc(GB_RING_LEN, sizeof(float));
  e->ring_r = calloc(GB_RING_LEN, sizeof(float));
  e->loop_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->loop_r = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_r = calloc(GB_LOOP_MAX, sizeof(float));
  if (!e->ring_l || !e->ring_r || !e->loop_l || !e->loop_r || !e->rec_l || !e->rec_r) return -1;
  e->rng = 0x9e3779b9u;
  gb_reset_params(e);
  memcpy(e->m, e->p, sizeof e->m);
  e->mix_s = e->p[P_MIX] / 100.f;
  e->vol_s = db2lin(e->p[P_VOL]);
  e->ingain_s = db2lin(e->p[P_INGAIN]);
  for (int i = 0; i < 3; i++) {
    e->lfo_prev[i] = rnd01(e) * 2.f - 1.f;
    e->lfo_next[i] = rnd01(e) * 2.f - 1.f;
  }
  return 0;
}

void gb_free(GbEngine *e) {
  free(e->ring_l); free(e->ring_r);
  free(e->loop_l); free(e->loop_r);
  free(e->rec_l); free(e->rec_r);
  memset(e, 0, sizeof *e);
}

void gb_reset_params(GbEngine *e) {
  for (int i = 0; i < P_COUNT; i++) e->p[i] = GB_PARAMS[i].def;
  /* los tres LFO empiezan distintos */
  e->p[P_L2_SHAPE] = LFO_TRI;    e->p[P_L2_RATE] = 0.13f;
  e->p[P_L3_SHAPE] = LFO_SMOOTH; e->p[P_L3_RATE] = 2.f;
}

void gb_clear_mod(GbEngine *e) { memset(e->mod, 0, sizeof e->mod); }

/* ---------------------------------------------------------------- comandos */
static void swap_loop(GbEngine *e, int len) {
  float *t;
  t = e->loop_l; e->loop_l = e->rec_l; e->rec_l = t;
  t = e->loop_r; e->loop_r = e->rec_r; e->rec_r = t;
  /* los granos del bucle viejo se apagan: leerían otro audio */
  for (int i = 0; i < GB_MAX_GRAINS; i++)
    if (e->g[i].src == 1) e->g[i].active = 0;
  e->loop_len = len;
  e->playhead = 0;
}

void gb_grab(GbEngine *e) {
  int n = (int)(e->p[P_GRAB] * GB_SR);
  if (n > GB_RING_LEN - GB_SR) n = GB_RING_LEN - GB_SR;
  if (n > GB_LOOP_MAX) n = GB_LOOP_MAX;
  e->recording = 0;
  uint32_t start = e->wpos - (uint32_t)n;
  for (int i = 0; i < n; i++) {
    uint32_t k = (start + (uint32_t)i) & GB_RING_MASK;
    e->rec_l[i] = e->ring_l[k];
    e->rec_r[i] = e->ring_r[k];
  }
  swap_loop(e, n);
}

void gb_set_mode(GbEngine *e, int mode) {
  if (mode == GB_MODE_STRETCH && e->loop_len == 0) gb_grab(e);
  e->mode = mode;
}

void gb_toggle_rec(GbEngine *e) {
  if (!e->recording) {
    e->recording = 1;
    e->rec_len = 0;
  } else {
    e->recording = 0;
    if (e->rec_len > GB_SR / 20) {
      swap_loop(e, e->rec_len);
      e->mode = GB_MODE_STRETCH;
    }
  }
}

void gb_toggle_freeze(GbEngine *e) { e->freeze = !e->freeze; }

/* ---------------------------------------------------------------- modulación */
static float lfo_wave(GbEngine *e, int i, double ph, float sym) {
  int shape = (int)e->p[P_LFO_BASE(i)];
  /* simetría: deforma la fase (en CUADRADA es el ancho de pulso) */
  float s = sym / 100.f;
  float w = ph < s ? 0.5f * (float)ph / s : 0.5f + 0.5f * ((float)ph - s) / (1.f - s);
  switch (shape) {
  case LFO_SINE: return sinf(2.f * PI_F * w);
  case LFO_TRI: return w < 0.25f ? 4.f * w : w < 0.75f ? 2.f - 4.f * w : 4.f * w - 4.f;
  case LFO_SAWUP: return 2.f * w - 1.f;
  case LFO_SAWDN: return 1.f - 2.f * w;
  case LFO_SQUARE: return w < 0.5f ? 1.f : -1.f;
  case LFO_SH: return e->lfo_next[i];
  case LFO_SMOOTH: {
    float t = 0.5f - 0.5f * cosf(PI_F * (float)ph);
    return e->lfo_prev[i] + (e->lfo_next[i] - e->lfo_prev[i]) * t;
  }
  }
  return 0.f;
}

/* calcula los valores efectivos m[] y avanza las fuentes ns muestras */
static void mod_tick(GbEngine *e, int ns) {
  /* joysticks, suavizados */
  float tau = e->p[P_JOY_SMOOTH] / 1000.f;
  float c = tau <= 0.f ? 1.f : 1.f - expf(-(float)ns / (tau * GB_SR));
  for (int j = 0; j < 4; j++) e->src[S_JLX + j] += (e->joy_in[j] - e->src[S_JLX + j]) * c;

  /* valores efectivos: normalizado + suma de fuentes, recortado a 0..1 */
  for (int id = 0; id < P_COUNT; id++) {
    if (GB_PARAMS[id].flags & F_NOMOD) { e->m[id] = e->p[id]; continue; }
    float sum = 0.f;
    for (int s = 0; s < GB_NSRC; s++) sum += e->mod[s][id] * e->src[s];
    e->m[id] = sum == 0.f ? e->p[id] : denorm(id, gb_norm(id, e->p[id]) + sum);
  }

  /* LFO (con sus parámetros ya modulados: un LFO o un joystick puede mover a otro) */
  for (int i = 0; i < 3; i++) {
    int b = P_LFO_BASE(i);
    e->lfo_ph[i] += e->m[b + 1] * ns / (double)GB_SR;
    if (e->lfo_ph[i] >= 1.0) {
      e->lfo_ph[i] -= floor(e->lfo_ph[i]);
      e->lfo_prev[i] = e->lfo_next[i];
      e->lfo_next[i] = rnd01(e) * 2.f - 1.f;
    }
    e->src[S_LFO1 + i] = lfo_wave(e, i, e->lfo_ph[i], e->m[b + 3]) * e->m[b + 2] / 100.f;
  }
}

/* ---------------------------------------------------------------- granos */
static void spawn(GbEngine *e) {
  GbGrain *g = NULL;
  for (int i = 0; i < GB_MAX_GRAINS; i++)
    if (!e->g[i].active) { g = &e->g[i]; break; }
  if (!g) return;

  const float *m = e->m;
  int stretch = e->mode == GB_MODE_STRETCH;
  if (stretch && e->loop_len < 1024) return;

  int len = (int)(m[P_SIZE] * (GB_SR / 1000.f));
  if (len < 16) len = 16;
  float semis = m[P_PITCH] + m[P_PRND] * (rnd01(e) * 2.f - 1.f);
  double rate = pow(2.0, semis / 12.0);
  int rev = rnd01(e) * 100.f < m[P_REV];
  double span = len * rate; /* muestras de origen que recorre el grano */
  double spray = m[P_SPRAY] * (GB_SR / 1000.0);

  if (!stretch) {
    /* LIVE: RETARDO + SCAN (0..100 % = hasta 9 s atrás) + dispersión hacia el pasado */
    double d = m[P_DELAY] * (GB_SR / 1000.0) + m[P_SCAN] / 100.0 * (GB_RING_LEN - 2 * GB_SR) + spray * rnd01(e);
    double adv = e->freeze ? 0 : len; /* lo que avanza la escritura durante el grano */
    double mn, mx;
    if (!rev) { mn = span - adv + 64; mx = GB_RING_LEN - adv - 64; }
    else      { mn = 64;              mx = GB_RING_LEN - span - adv - 64; }
    if (mn < 64) mn = 64;
    if (d > mx) d = mx;
    if (d < mn) d = mn;
    g->src = 0;
    g->pos = (double)e->wpos - d;
    if (g->pos < 0) g->pos += GB_RING_LEN;
  } else {
    /* STRETCH: cabezal + SCAN (desplazamiento dentro del bucle) ± dispersión */
    double c = e->playhead + m[P_SCAN] / 100.0 * e->loop_len + spray * (rnd01(e) * 2.0 - 1.0);
    g->src = 1;
    g->pos = rev ? c + span * 0.5 : c - span * 0.5;
    g->pos = fmod(g->pos, e->loop_len);
    if (g->pos < 0) g->pos += e->loop_len;
  }
  g->inc = rev ? -rate : rate;
  g->len = len;
  g->age = 0;

  /* ataque y release, en % del grano (si suman más de 100 %, se reparten) */
  float a = m[P_ATTACK] / 100.f, r = m[P_RELEASE] / 100.f;
  if (a + r > 1.f) { float k = 1.f / (a + r); a *= k; r *= k; }
  g->att = (int)(a * len); if (g->att < 16) g->att = 16;
  g->rel = (int)(r * len); if (g->rel < 16) g->rel = 16;
  g->inv_att = 1.f / g->att;
  g->inv_rel = 1.f / g->rel;

  float p = 0.5f + (rnd01(e) - 0.5f) * (m[P_PAN] / 100.f);
  g->gl = cosf(p * PI_F * 0.5f) * 1.41421356f;
  g->gr = sinf(p * PI_F * 0.5f) * 1.41421356f;
  g->amp = 1.f / sqrtf(m[P_DENS] < 1.f ? 1.f : m[P_DENS]);
  g->active = 1;
}

static void process_chunk(GbEngine *e, const float *in, float *out, int n) {
  const float *m = e->m;
  float size_s = m[P_SIZE] * (GB_SR / 1000.f);
  float interval = size_s / m[P_DENS];
  float jit = m[P_JITTER] / 100.f;
  float fb = m[P_FEEDBACK] / 100.f;
  float mix_t = m[P_MIX] / 100.f, vol_t = db2lin(m[P_VOL]), ing_t = db2lin(m[P_INGAIN]);
  float sm = 1.f - expf(-1.f / (0.01f * GB_SR)); /* 10 ms */
  int filt = m[P_CUTOFF] < 19900.f;
  float g = tanf(PI_F * (m[P_CUTOFF] < 20000.f ? m[P_CUTOFF] : 20000.f) / GB_SR);
  float k = 2.f - 1.96f * (m[P_RESO] / 100.f);
  float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
  double speed = m[P_SPEED] / 100.0;
  float inpk = e->in_peak, outpk = e->out_peak;
  int active = 0;

  for (int s = 0; s < n; s++) {
    e->mix_s += (mix_t - e->mix_s) * sm;
    e->vol_s += (vol_t - e->vol_s) * sm;
    e->ingain_s += (ing_t - e->ingain_s) * sm;
    float il = in ? in[2 * s] * e->ingain_s : 0.f;
    float ir = in ? in[2 * s + 1] * e->ingain_s : 0.f;
    float ia = fabsf(il) > fabsf(ir) ? fabsf(il) : fabsf(ir);
    if (ia > inpk) inpk = ia;

    /* nuevos granos */
    e->next_grain -= 1.0;
    while (e->next_grain <= 0.0) {
      spawn(e);
      double u = rnd01(e);
      double ex = -log(u < 1e-6 ? 1e-6 : u); /* exponencial, media 1 */
      double step = interval * ((1.0 - jit) + jit * ex);
      if (step < 1.0) step = 1.0;
      e->next_grain += step;
    }

    /* suma de granos */
    float wl = 0.f, wr = 0.f;
    active = 0;
    for (int i = 0; i < GB_MAX_GRAINS; i++) {
      GbGrain *gr = &e->g[i];
      if (!gr->active) continue;
      if (gr->src == 1 && e->loop_len < 4) { gr->active = 0; continue; }
      float w = grain_env(gr) * gr->amp;
      float l, r;
      if (gr->src == 0) read_ring(e, gr->pos, &l, &r);
      else read_loop(e, gr->pos, &l, &r);
      wl += l * w * gr->gl;
      wr += r * w * gr->gr;
      gr->pos += gr->inc;
      if (gr->src == 0) {
        if (gr->pos >= GB_RING_LEN) gr->pos -= GB_RING_LEN;
        else if (gr->pos < 0) gr->pos += GB_RING_LEN;
      } else {
        if (gr->pos >= e->loop_len) gr->pos -= e->loop_len;
        else if (gr->pos < 0) gr->pos += e->loop_len;
      }
      if (++gr->age >= gr->len) gr->active = 0;
      active++;
    }

    /* filtro (SVF TPT, paso bajo) */
    if (filt) {
      for (int c = 0; c < 2; c++) {
        float x = c ? wr : wl;
        float v3 = x - e->svf_ic2[c];
        float v1 = a1 * e->svf_ic1[c] + a2 * v3;
        float v2 = e->svf_ic2[c] + a2 * e->svf_ic1[c] + a3 * v3;
        e->svf_ic1[c] = 2.f * v1 - e->svf_ic1[c];
        e->svf_ic2[c] = 2.f * v2 - e->svf_ic2[c];
        if (c) wr = v2; else wl = v2;
      }
    }

    /* escritura en el anillo (con feedback) */
    if (!e->freeze) {
      e->ring_l[e->wpos & GB_RING_MASK] = softclip(il + fb * e->fb_l);
      e->ring_r[e->wpos & GB_RING_MASK] = softclip(ir + fb * e->fb_r);
      e->wpos = (e->wpos + 1) & GB_RING_MASK;
    }
    e->fb_l = wl;
    e->fb_r = wr;

    /* grabación de bucle */
    if (e->recording) {
      e->rec_l[e->rec_len] = il;
      e->rec_r[e->rec_len] = ir;
      if (++e->rec_len >= GB_LOOP_MAX) gb_toggle_rec(e);
    }

    /* cabezal de STRETCH */
    if (e->mode == GB_MODE_STRETCH && !e->freeze && e->loop_len > 0) {
      e->playhead += speed;
      if (e->playhead >= e->loop_len) e->playhead -= e->loop_len;
      else if (e->playhead < 0) e->playhead += e->loop_len;
    }

    float mx = e->mix_s;
    float ol = softclip((il * (1.f - mx) + wl * mx) * e->vol_s);
    float orr = softclip((ir * (1.f - mx) + wr * mx) * e->vol_s);
    out[2 * s] = ol;
    out[2 * s + 1] = orr;
    float oa = fabsf(ol) > fabsf(orr) ? fabsf(ol) : fabsf(orr);
    if (oa > outpk) outpk = oa;
  }
  e->in_peak = inpk;
  e->out_peak = outpk;
  e->active_grains = active;
}

void gb_process(GbEngine *e, const float *in, float *out, int n) {
  /* caída de los medidores, una vez por bloque */
  e->in_peak *= 0.97f;
  e->out_peak *= 0.97f;
  while (n > 0) {
    int c = n > GB_CTRL ? GB_CTRL : n;
    mod_tick(e, c);
    process_chunk(e, in, out, c);
    if (in) in += 2 * c;
    out += 2 * c;
    n -= c;
  }
}

/* ---------------------------------------------------------------- pantalla */
float gb_read_pos(const GbEngine *e) {
  if (e->mode == GB_MODE_STRETCH) {
    if (!e->loop_len) return 0.f;
    double c = e->playhead + e->m[P_SCAN] / 100.0 * e->loop_len;
    c = fmod(c, e->loop_len);
    return (float)(c / e->loop_len);
  }
  double d = e->m[P_DELAY] * (GB_SR / 1000.0) + e->m[P_SCAN] / 100.0 * (GB_RING_LEN - 2 * GB_SR);
  return 1.f - (float)(d / GB_RING_LEN);
}

int gb_grain_view(const GbEngine *e, GbGrainView *v, int max) {
  int c = 0;
  for (int i = 0; i < GB_MAX_GRAINS && c < max; i++) {
    const GbGrain *g = &e->g[i];
    if (!g->active) continue;
    v[c].env = grain_env(g);
    v[c].src = g->src;
    if (g->src == 0) {
      uint32_t back = (e->wpos - (uint32_t)g->pos) & GB_RING_MASK;
      v[c].pos = 1.f - (float)back / GB_RING_LEN;
    } else {
      v[c].pos = e->loop_len ? (float)(g->pos / e->loop_len) : 0.f;
    }
    c++;
  }
  return c;
}
