/* GRANUBRICK: motor granular / timestretch con efectos, 3 LFO y matriz de modulación */
#include "engine.h"
#include "fx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

static const char *const L_MODE[] = {"LIVE", "STRETCH"};
static const char *const L_SCALE[SC_COUNT] = {"OCTAVAS", "QUINTAS", "ARMÓNICOS", "SUBARMÓNICOS", "PENTATÓNICA",
                                             "MAYOR", "MENOR", "DÓRICA", "TONOS ENTEROS", "PROPIA"};
static const char *const L_LFO[LFO_NSHAPES] = {"SENO", "TRIÁNGULO", "RAMPA SUBE", "RAMPA BAJA",
                                               "CUADRADA", "AZAR S&H", "AZAR SUAVE"};
static const char *const L_RETRIG[] = {"LIBRE", "AL ATRAPAR", "BOTÓN L", "BOTÓN R", "AL FREEZE"};
static const char *const L_PATH[MP_COUNT] = {"PÉNDULO", "CÍRCULO", "OCHO", "ESPIRAL", "AZAR"};
static const char *const L_JOY[] = {"DIRECTO", "RETENER"};
static const char *const L_PAGES[] = {"L2/R2", "L1/R1"};
static const char *const L_SLOT[] = {"OFF", "1", "2", "3", "4", "5", "6", "7", "8"};
static const char *const L_CHORD[] = {"UNÍSONO", "OCTAVAS", "QUINTAS", "MAYOR", "MENOR", "SUS4", "SÉPTIMA",
                                      "CLUSTER", "ARMÓNICOS"};
static const char *const L_FXPOS[] = {"GRANOS", "ENTRADA", "SALIDA"};

#define LIN CURVE_LIN
#define EXP CURVE_EXP
#define ENU CURVE_ENUM

#define LFO_PARAMS(n, shape, rate)                                                                         \
  [P_L##n##_SHAPE] = {"FORMA", "lfo" #n "_shape", "", 0, LFO_NSHAPES - 1, shape, 1, ENU, 0, L_LFO},          \
  [P_L##n##_RATE] = {"VELOCIDAD", "lfo" #n "_rate", "Hz", 0.01f, 30, rate, 0.01f, EXP, 0, 0},                 \
  [P_L##n##_LEVEL] = {"NIVEL", "lfo" #n "_level", "%", 0, 100, 100, 1, LIN, 0, 0},                             \
  [P_L##n##_SYM] = {"SIMETRÍA", "lfo" #n "_sym", "%", 2, 98, 50, 1, LIN, 0, 0},                                \
  [P_L##n##_RETRIG] = {"REINICIO", "lfo" #n "_retrig", "", 0, 4, 0, 1, ENU, F_NOMOD, L_RETRIG}

const GbParamInfo GB_PARAMS[P_COUNT] = {
  /*                    name             key           unit   min     max     def    step   curve flags  labels */
  [P_SIZE]       = { "TAMAÑO",        "size",        "ms",  5,      1000,   120,   0.01f, EXP, 0, 0 },
  [P_SIZE_RND]   = { "TAMAÑO AZAR",   "size_rnd",    "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_DENS]       = { "DENSIDAD",      "dens",        "x",   0.5f,   16,     4,     0.25f, LIN, 0, 0 },
  [P_JITTER]     = { "IRREGULAR",     "jitter",      "%",   0,      100,    30,    1,     LIN, 0, 0 },
  [P_GRAIN_PROB] = { "PROB. GRANO",   "grain_prob",  "%",   0,      100,    100,   1,     LIN, 0, 0 },
  [P_ATTACK]     = { "ATAQUE",        "attack",      "%",   0,      100,    50,    1,     LIN, 0, 0 },
  [P_RELEASE]    = { "RELEASE",       "release",     "%",   0,      100,    50,    1,     LIN, 0, 0 },
  [P_CURVE]      = { "CURVA",         "curve",       "bi",  -100,   100,    0,     5,     LIN, 0, 0 },
  [P_REV]        = { "REVERSA",       "rev",         "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_SCAN]       = { "SCAN",          "scan",        "%",   0,      100,    0,     0.5f,  LIN, 0, 0 },
  [P_WINDOW]     = { "VENTANA",       "window",      "%",   1,      100,    100,   1,     LIN, 0, 0 },
  [P_SPRAY]      = { "DISPERSIÓN",    "spray",       "ms",  0,      1000,   30,    5,     LIN, 0, 0 },
  [P_ONSET]      = { "TRANSITORIOS",  "onset",       "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_DELAY]      = { "RETARDO",       "delay",       "ms",  1,      8000,   250,   0.01f, EXP, 0, 0 },
  [P_MODE]       = { "MODO",          "mode",        "",    0,      1,      0,     1,     ENU, 0, L_MODE },
  [P_FREEZE]     = { "FREEZE",        "freeze",      "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SPEED]      = { "VELOCIDAD",     "speed",       "bi",  -200,   200,    25,    5,     LIN, 0, 0 },
  [P_INERTIA]    = { "INERCIA",       "inertia",     "ms",  0,      3000,   0,     50,    LIN, 0, 0 },
  [P_GRAB]       = { "CAPTURA",       "grab",        "s",   0.5f,   10,     4,     0.5f,  LIN, F_NOMOD, 0 },
  [P_PITCH]      = { "TONO",          "pitch",       "st",  -24,    24,     0,     1,     LIN, 0, 0 },
  [P_SCALE]      = { "ESCALA",        "scale",       "",    0,      SC_COUNT - 1, SC_HARM, 1, ENU, 0, L_SCALE },
  [P_PITCH_PROB] = { "PROB. TONO",    "pitch_prob",  "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_RANGE]      = { "RANGO",         "range",       "st",  1,      36,     12,    1,     LIN, 0, 0 },
  [P_GLISS]      = { "GLISSANDO",     "gliss",       "bi",  -100,   100,    0,     5,     LIN, 0, 0 },
  [P_DRIFT]      = { "DERIVA",        "drift",       "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_PITCH_DIST] = { "TONO X DIST.",  "pitch_dist",  "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_DETUNE]     = { "DESAFINACIÓN",  "detune",      "ct",  0,      100,    0,     1,     LIN, 0, 0 },
  [P_PRND]       = { "TONO LIBRE",    "prnd",        "st",  0,      12,     0,     0.5f,  LIN, 0, 0 },
  [P_GFILT]      = { "FILTRO GRANO",  "gfilt",       "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_GFILT_RES]  = { "RESON. GRANO",  "gfilt_res",   "%",   0,      100,    50,    5,     LIN, 0, 0 },
  [P_CRUSH]      = { "CRUSH",         "crush",       "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_CRUSH_AMT]  = { "CRUSH INTENS.", "crush_amt",   "%",   0,      100,    50,    5,     LIN, 0, 0 },
  [P_DRIVE]      = { "SATURACIÓN",    "drive",       "%",   0,      100,    0,     2,     LIN, 0, 0 },
  [P_ROB_MIX]    = { "ROBOT",         "rob_mix",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_ROB_HZ]     = { "TONO ROBOT",    "rob_hz",      "Hz",  30,     800,    110,   0.01f, EXP, 0, 0 },
  [P_ROB_CHAOS]  = { "CAOS",          "rob_caos",    "%",   0,      100,    0,     2,     LIN, 0, 0 },
  [P_ROB_FORM]   = { "FORMANTE",      "rob_form",    "st",  -12,    12,     0,     0.5f,  LIN, 0, 0 },
  [P_RING_HZ]    = { "ANILLO HZ",     "ring_hz",     "Hz",  1,      3000,   80,    0.01f, EXP, 0, 0 },
  [P_RING_MIX]   = { "ANILLO",        "ring_mix",    "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_DECIM]      = { "DIEZMAR",       "decim",       "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SP_MIX]     = { "ESPECTRAL",     "sp_mix",      "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SP_FREEZE]  = { "CONGELAR",      "sp_freeze",   "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SP_BLUR]    = { "DIFUMINAR",     "sp_blur",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SP_SHIFT]   = { "DESPLAZAR",     "sp_shift",    "Hz",  -2000,  2000,   0,     10,    LIN, 0, 0 },
  [P_SP_STRETCH] = { "ESTIRAR",       "sp_stretch",  "bi",  -100,   100,    0,     2,     LIN, 0, 0 },
  [P_SP_GATE]    = { "LIMPIAR",       "sp_gate",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_SP_TILT]    = { "INCLINAR",      "sp_tilt",     "dB",  -12,    12,     0,     0.5f,  LIN, 0, 0 },
  [P_FX_POS]     = { "POSICIÓN FX",   "fx_pos",      "",    0,      2,      0,     1,     ENU, 0, L_FXPOS },
  [P_RES_MIX]    = { "RESONADOR",     "res_mix",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_RES_HZ]     = { "NOTA",          "res_hz",      "Hz",  30,     2000,   220,   0.01f, EXP, 0, 0 },
  [P_RES_CHORD]  = { "ACORDE",        "res_chord",   "",    0,      8,      0,     1,     ENU, 0, L_CHORD },
  [P_RES_FB]     = { "FEEDBACK",      "res_fb",      "bi",  -99,    99,     85,    1,     LIN, 0, 0 },
  [P_RES_DAMP]   = { "AMORTIG.",      "res_damp",    "Hz",  300,    20000,  6000,  0.01f, EXP, 0, 0 },
  [P_RES_SPREAD] = { "ABRIR",         "res_spread",  "ct",  0,      50,     6,     1,     LIN, 0, 0 },
  [P_RES_DRIVE]  = { "EXCITAR",       "res_drive",   "%",   0,      100,    0,     2,     LIN, 0, 0 },
  [P_MIX]        = { "DRY/WET",       "mix",         "%",   0,      100,    100,   1,     LIN, 0, 0 },
  [P_FEEDBACK]   = { "FEEDBACK",      "fb",          "%",   0,      95,     0,     1,     LIN, 0, 0 },
  [P_CUTOFF]     = { "CORTE",         "cutoff",      "Hz",  40,     20000,  20000, 0.01f, EXP, 0, 0 },
  [P_RESO]       = { "RESONANCIA",    "reso",        "%",   0,      100,    10,    2,     LIN, 0, 0 },
  [P_PAN]        = { "PANEO AZAR",    "pan",         "%",   0,      100,    50,    5,     LIN, 0, 0 },
  [P_PAN_ALT]    = { "PANEO ALTERNO", "pan_alt",     "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_WIDTH]      = { "ANCHO",         "width",       "%",   0,      200,    100,   5,     LIN, 0, 0 },
  [P_ROTATE]     = { "ROTACIÓN",      "rotate",      "deg", -45,    45,     0,     1,     LIN, 0, 0 },
  [P_BASS_MONO]  = { "GRAVES MONO",   "bass_mono",   "Hz",  20,     500,    20,    0.02f, EXP, 0, 0 },
  [P_MOT_PATH]   = { "TRAYECTORIA",   "mot_path",    "",    0,      MP_COUNT - 1, MP_CIRCLE, 1, ENU, 0, L_PATH },
  [P_MOT_RATE]   = { "VELOCIDAD",     "mot_rate",    "Hz",  0.01f,  10,     0.25f, 0.01f, EXP, 0, 0 },
  [P_MOT_DEPTH]  = { "PROFUNDIDAD",   "mot_depth",   "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_MOT_SPACE]  = { "DELANTE/ATRÁS", "mot_space",   "%",   0,      100,    50,    5,     LIN, 0, 0 },
  [P_DLY_TIME]   = { "TIEMPO",        "dly_time",    "ms",  10,     2000,   375,   0.01f, EXP, 0, 0 },
  [P_DLY_FB]     = { "FEEDBACK",      "dly_fb",      "%",   0,      100,    40,    1,     LIN, 0, 0 },
  [P_DLY_TONE]   = { "TONO",          "dly_tone",    "Hz",  300,    20000,  6000,  0.01f, EXP, 0, 0 },
  [P_DLY_PP]     = { "PING-PONG",     "dly_pp",      "%",   0,      100,    50,    5,     LIN, 0, 0 },
  [P_DLY_MIX]    = { "NIVEL",         "dly_mix",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_REV_MIX]    = { "MEZCLA",        "rev_mix",     "%",   0,      100,    0,     1,     LIN, 0, 0 },
  [P_REV_DECAY]  = { "DECAY",         "rev_decay",   "s",   0.3f,   30,     4,     0.01f, EXP, 0, 0 },
  [P_REV_DAMP]   = { "AMORTIG.",      "rev_damp",    "%",   0,      100,    40,    2,     LIN, 0, 0 },
  [P_REV_FREEZE] = { "CONGELAR",      "rev_freeze",  "%",   0,      100,    0,     5,     LIN, 0, 0 },
  [P_REV_MOD]    = { "MODULACIÓN",    "rev_mod",     "%",   0,      100,    30,    5,     LIN, 0, 0 },
  LFO_PARAMS(1, LFO_SINE, 0.5f), LFO_PARAMS(2, LFO_TRI, 0.13f), LFO_PARAMS(3, LFO_SMOOTH, 2.f),
  [P_MORPH_A]    = { "MEMORIA A",     "morph_a",     "",    0,      8,      0,     1,     ENU, F_NOMOD | F_SYS, L_SLOT },
  [P_MORPH_B]    = { "MEMORIA B",     "morph_b",     "",    0,      8,      0,     1,     ENU, F_NOMOD | F_SYS, L_SLOT },
  [P_MORPH]      = { "MORPH A>B",     "morph",       "%",   0,      100,    0,     1,     LIN, F_SYS, 0 },
  [P_INGAIN]     = { "GANANCIA IN",   "ingain",      "dB",  -24,    24,     0,     1,     LIN, 0, 0 },
  [P_GATE]       = { "PUERTA",        "gate",        "dB",  -80,    -20,    -80,   1,     LIN, 0, 0 },
  [P_VOL]        = { "VOLUMEN",       "vol",         "dB",  -48,    6,      0,     1,     LIN, 0, 0 },
  [P_JOYL_MODE]  = { "JOY IZQ",       "joyl_mode",   "",    0,      1,      0,     1,     ENU, F_NOMOD | F_SYS, L_JOY },
  [P_JOYR_MODE]  = { "JOY DER",       "joyr_mode",   "",    0,      1,      0,     1,     ENU, F_NOMOD | F_SYS, L_JOY },
  [P_JOY_SMOOTH] = { "SUAVIZ. JOY",   "joy_smooth",  "ms",  0,      500,    30,    5,     LIN, F_NOMOD | F_SYS, 0 },
  [P_BTN_RAMP]   = { "RAMPA BOTONES", "btn_ramp",    "ms",  0,      3000,   10,    10,    LIN, F_NOMOD | F_SYS, 0 },
  [P_PAGE_BTNS]  = { "PÁGINAS CON",   "page_btns",   "",    0,      1,      0,     1,     ENU, F_NOMOD | F_SYS, L_PAGES },
};

const char *GB_SRC_NAMES[GB_NSRC] = {"LFO 1", "LFO 2", "LFO 3", "JOY IZQ X", "JOY IZQ Y", "JOY DER X", "JOY DER Y",
                                     "JOY IZQ X 2", "JOY IZQ Y 2", "JOY DER X 2", "JOY DER Y 2",
                                     "BOTÓN L", "BOTÓN L HOLD", "BOTÓN R", "BOTÓN R HOLD",
                                     "CLIC L3", "CLIC L3 HOLD", "CLIC R3", "CLIC R3 HOLD", "ENVOLVENTE", "AZAR GRANO"};
const char *GB_SRC_KEYS[GB_NSRC] = {"lfo1", "lfo2", "lfo3", "jlx", "jly", "jrx", "jry", "jlx2", "jly2", "jrx2", "jry2",
                                    "btnl", "btnl_hold", "btnr", "btnr_hold", "btnl3", "btnl3_hold", "btnr3", "btnr3_hold",
                                    "env", "rnd"};

int gb_src_unipolar(int s) { return s >= S_BTNL && s <= S_ENV; }

/* ---------------------------------------------------------------- envolvente del grano */
/* rampa de coseno alzado, deformada por CURVA (-100 % rápida/log ... +100 % lenta/exp) */
#define RAMP_PTS 1024
#define RAMP_CURVES 17
static float g_ramp[RAMP_CURVES][RAMP_PTS + 2];
static int g_ramp_ready;

static void ramp_init(void) {
  if (g_ramp_ready) return;
  for (int c = 0; c < RAMP_CURVES; c++) {
    float k = (float)c / 8.f - 1.f;
    for (int i = 0; i <= RAMP_PTS + 1; i++) {
      float x = (float)i / RAMP_PTS;
      if (x > 1.f) x = 1.f;
      float y = 0.5f - 0.5f * cosf(PI_F * x);
      if (k > 0) y = powf(y, 1.f + 3.f * k);
      else if (k < 0) y = 1.f - powf(1.f - y, 1.f - 3.f * k);
      g_ramp[c][i] = y;
    }
  }
  g_ramp_ready = 1;
}

static inline float ramp(int c, float x) {
  float f = x * RAMP_PTS;
  int i = (int)f;
  if (i >= RAMP_PTS) return 1.f;
  if (i < 0) return 0.f;
  const float *r = g_ramp[c];
  return r[i] + (r[i + 1] - r[i]) * (f - i);
}

static inline float grain_env(const GbGrain *g) {
  if (g->age < g->att) return ramp(g->curve, g->age * g->inv_att);
  int left = g->len - g->age;
  if (left < g->rel) return ramp(g->curve, left * g->inv_rel);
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
static inline float onepole(float fc) { return 1.f - expf(-2.f * PI_F * fc / GB_SR); }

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
  float v = pi->min + n * (pi->max - pi->min);
  if (pi->curve == CURVE_ENUM) v = floorf(v + 0.5f);
  return v;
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
  if (pi->curve == CURVE_ENUM) {
    int i = (int)floorf(v + 0.5f);
    if (i < (int)pi->min) i = (int)pi->min;
    if (i > (int)pi->max) i = (int)pi->max;
    snprintf(buf, len, "%s", pi->labels[i]);
    return;
  }
  if (id == P_CUTOFF && v >= 19900.f) { snprintf(buf, len, "OFF"); return; }
  if (id == P_BASS_MONO && v <= 20.5f) { snprintf(buf, len, "OFF"); return; }
  if (id == P_GATE && v <= -79.5f) { snprintf(buf, len, "OFF"); return; }
  if (id == P_DRIFT && v <= 0.f) { snprintf(buf, len, "OFF"); return; }
  if (id == P_SP_SHIFT) { snprintf(buf, len, "%+.0f Hz", v); return; }
  if (id == P_SP_TILT) { snprintf(buf, len, "%+.1f dB/oct", v); return; }
  if (!strcmp(u, "ms")) {
    if (v >= 1000.f) snprintf(buf, len, "%.2f s", v / 1000.f);
    else snprintf(buf, len, "%.0f ms", v);
  } else if (!strcmp(u, "Hz")) {
    if (v >= 1000.f) snprintf(buf, len, "%.1f kHz", v / 1000.f);
    else if (v < 1.f) snprintf(buf, len, "%.2f Hz", v);
    else if (v < 10.f) snprintf(buf, len, "%.1f Hz", v);
    else snprintf(buf, len, "%.0f Hz", v);
  } else if (!strcmp(u, "st")) {
    if (id == P_PRND) snprintf(buf, len, "±%.1f st", v);
    else if (id == P_RANGE) snprintf(buf, len, "±%.0f st", v);
    else snprintf(buf, len, fabsf(v - roundf(v)) < 0.01f ? "%+.0f st" : "%+.1f st", v);
  } else if (!strcmp(u, "ct")) {
    snprintf(buf, len, "±%.0f ct", v);
  } else if (!strcmp(u, "x")) {
    snprintf(buf, len, "%.2f x", v);
  } else if (!strcmp(u, "s")) {
    snprintf(buf, len, v < 10.f ? "%.1f s" : "%.0f s", v);
  } else if (!strcmp(u, "dB")) {
    snprintf(buf, len, "%+.0f dB", v);
  } else if (!strcmp(u, "deg")) {
    snprintf(buf, len, "%+.0f°", v);
  } else if (!strcmp(u, "bi")) {
    snprintf(buf, len, "%+.0f %%", v);
  } else if (id == P_SCAN) {
    snprintf(buf, len, "%.1f %%", v);
  } else {
    snprintf(buf, len, "%.0f %%", v);
  }
}

void gb_format(const GbEngine *e, int id, char *buf, int len) { gb_format_value(id, e->p[id], buf, len); }

/* ---------------------------------------------------------------- vida */
static const int REV_LENS[GB_REV_LINES] = {1559, 1823, 2087, 2341, 2609, 2879, 3137, 3413};
static const int AP_LENS[4] = {142, 379, 107, 277};

int gb_init(GbEngine *e) {
  memset(e, 0, sizeof *e);
  ramp_init();
  e->ring_l = calloc(GB_RING_LEN, sizeof(float));
  e->ring_r = calloc(GB_RING_LEN, sizeof(float));
  e->loop_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->loop_r = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_r = calloc(GB_LOOP_MAX, sizeof(float));
  e->dly_l = calloc(GB_DLY_MAX, sizeof(float));
  e->dly_r = calloc(GB_DLY_MAX, sizeof(float));
  e->fx = fx_new();
  if (!e->ring_l || !e->ring_r || !e->loop_l || !e->loop_r || !e->rec_l || !e->rec_r || !e->dly_l || !e->dly_r || !e->fx) return -1;
  for (int i = 0; i < GB_REV_LINES; i++) {
    e->rev_len[i] = REV_LENS[i];
    e->rev_buf[i] = calloc(REV_LENS[i] + 64, sizeof(float));
    if (!e->rev_buf[i]) return -1;
  }
  for (int i = 0; i < 4; i++) e->ap_len[i] = AP_LENS[i];
  e->rng = 0x9e3779b9u;
  gb_reset_params(e);
  memcpy(e->m, e->p, sizeof e->m);
  e->mix_s = e->p[P_MIX] / 100.f;
  e->vol_s = db2lin(e->p[P_VOL]);
  e->ingain_s = db2lin(e->p[P_INGAIN]);
  e->speed_s = e->p[P_SPEED] / 100.f;
  e->dly_t = e->p[P_DLY_TIME] * GB_SR / 1000.f;
  for (int i = 0; i < 3; i++) {
    e->lfo_prev[i] = rnd01(e) * 2.f - 1.f;
    e->lfo_next[i] = rnd01(e) * 2.f - 1.f;
  }
  /* escala propia por defecto: menor pentatónica */
  const float cs[] = {0, 3, 5, 7, 10};
  memcpy(e->custom_scale, cs, sizeof cs);
  e->custom_n = 5;
  return 0;
}

void gb_free(GbEngine *e) {
  free(e->ring_l); free(e->ring_r);
  free(e->loop_l); free(e->loop_r);
  free(e->rec_l); free(e->rec_r);
  free(e->dly_l); free(e->dly_r);
  fx_free(e->fx);
  for (int i = 0; i < GB_REV_LINES; i++) free(e->rev_buf[i]);
  memset(e, 0, sizeof *e);
}

void gb_reset_params(GbEngine *e) {
  for (int i = 0; i < P_COUNT; i++) e->p[i] = GB_PARAMS[i].def;
}

void gb_clear_mod(GbEngine *e) { memset(e->mod, 0, sizeof e->mod); }

/* ---------------------------------------------------------------- transitorios */
/* detector simple por energía en tramos de 256 muestras */
static int detect_onsets(const float *l, const float *r, int n, int *out, int max) {
  int c = 0, gap = 1 << 30;
  float avg = 0.f;
  for (int s = 0; s + 256 <= n && c < max; s += 256) {
    float acc = 0.f;
    for (int i = 0; i < 256; i++) acc += fabsf(l[s + i]) + fabsf(r[s + i]);
    acc /= 512.f;
    if (acc > avg * 2.2f + 0.003f && gap > GB_SR / 20) {
      out[c++] = s;
      gap = 0;
    }
    gap += 256;
    avg = avg * 0.9f + acc * 0.1f;
  }
  return c;
}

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
  e->loop_on_n = detect_onsets(e->loop_l, e->loop_r, len, e->loop_on, GB_LOOP_ONSETS);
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
  e->grab_event = 1;
}

void gb_set_mode(GbEngine *e, int mode) {
  if (mode == GB_MODE_STRETCH && e->loop_len == 0) gb_grab(e);
  e->p[P_MODE] = (float)mode;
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
      e->p[P_MODE] = GB_MODE_STRETCH;
      e->mode = GB_MODE_STRETCH;
    }
  }
}

/* botón A: salta a 100 % y vuelve al valor que había */
void gb_toggle_freeze(GbEngine *e) {
  if (e->p[P_FREEZE] < 99.5f) {
    e->freeze_prev = e->p[P_FREEZE];
    e->p[P_FREEZE] = 100.f;
  } else {
    e->p[P_FREEZE] = e->freeze_prev < 99.5f ? e->freeze_prev : 0.f;
  }
}

/* ---------------------------------------------------------------- modulación */
static float lfo_wave(GbEngine *e, int i, double ph, float sym) {
  int shape = (int)e->m[P_LFO_BASE(i)];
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

static void lfo_retrig(GbEngine *e, int event) {
  for (int i = 0; i < 3; i++)
    if ((int)e->p[P_LFO_BASE(i) + 4] == event) {
      e->lfo_ph[i] = 0.0;
      e->lfo_prev[i] = e->lfo_next[i];
      e->lfo_next[i] = rnd01(e) * 2.f - 1.f;
    }
}

static inline float eval_param(const GbEngine *e, int id) {
  if (GB_PARAMS[id].flags & F_NOMOD) return e->p[id];
  float sum = 0.f;
  for (int s = 0; s < GB_NSRC; s++) sum += e->mod[s][id] * e->src[s];
  return sum == 0.f ? e->p[id] : denorm(id, gb_norm(id, e->p[id]) + sum);
}

/* intervalos posibles (en semitonos, sin el 0), ordenados, dentro de ±rango */
static int build_cands(const GbEngine *e, float range, float *out) {
  static const float S_OCT[] = {0}, S_FIFTH[] = {0, 7}, S_PENTA[] = {0, 2, 4, 7, 9},
                     S_MAJ[] = {0, 2, 4, 5, 7, 9, 11}, S_MIN[] = {0, 2, 3, 5, 7, 8, 10},
                     S_DOR[] = {0, 2, 3, 5, 7, 9, 10}, S_WHOLE[] = {0, 2, 4, 6, 8, 10};
  int sc = (int)e->m[P_SCALE], n = 0;
  if (sc == SC_HARM || sc == SC_SUBHARM) {
    for (int h = 16; h >= 2 && sc == SC_SUBHARM; h--) {
      float v = -12.f * log2f((float)h);
      if (-v <= range + 0.01f) out[n++] = v;
    }
    for (int h = 2; h <= 16 && sc == SC_HARM; h++) {
      float v = 12.f * log2f((float)h);
      if (v <= range + 0.01f) out[n++] = v;
    }
    return n;
  }
  const float *set;
  int sn;
  switch (sc) {
  case SC_OCT: set = S_OCT; sn = 1; break;
  case SC_FIFTH: set = S_FIFTH; sn = 2; break;
  case SC_PENTA: set = S_PENTA; sn = 5; break;
  case SC_MAJOR: set = S_MAJ; sn = 7; break;
  case SC_MINOR: set = S_MIN; sn = 7; break;
  case SC_DORIAN: set = S_DOR; sn = 7; break;
  case SC_WHOLE: set = S_WHOLE; sn = 6; break;
  default: set = e->custom_scale; sn = e->custom_n > 0 ? e->custom_n : 1; break;
  }
  for (int o = -3; o <= 3; o++)
    for (int d = 0; d < sn; d++) {
      float v = 12.f * o + set[d];
      if (fabsf(v) > 0.01f && fabsf(v) <= range + 0.01f && n < 96) out[n++] = v;
    }
  return n;
}

/* calcula los valores efectivos m[] y avanza las fuentes ns muestras */
static void mod_tick(GbEngine *e, int ns) {
  /* joysticks, suavizados */
  float tau = e->p[P_JOY_SMOOTH] / 1000.f;
  float c = tau <= 0.f ? 1.f : 1.f - expf(-(float)ns / (tau * GB_SR));
  for (int j = 0; j < 8; j++) e->src[S_JLX + j] += (e->joy_in[j] - e->src[S_JLX + j]) * c;

  /* botones: momentáneo y hold (alterna en cada pulsación), con rampa */
  float rt = e->p[P_BTN_RAMP] / 1000.f;
  float rc = rt <= 0.f ? 1.f : 1.f - expf(-(float)ns / (rt * GB_SR));
  for (int b = 0; b < GB_NBTN; b++) {
    if (e->btn_in[b] && !e->btn_prev[b]) {
      e->btn_hold[b] = !e->btn_hold[b];
      if (b < 2) lfo_retrig(e, b ? RT_BTNR : RT_BTNL);
    }
    e->btn_prev[b] = e->btn_in[b];
    float *mo = &e->src[S_BTNL + 2 * b], *ho = mo + 1;
    *mo += ((float)e->btn_in[b] - *mo) * rc;
    *ho += ((float)e->btn_hold[b] - *ho) * rc;
  }

  /* envolvente de la entrada: -60..0 dB -> 0..1 */
  float edb = 20.f * log10f(e->env + 1e-6f);
  float ev = (edb + 60.f) / 60.f;
  e->src[S_ENV] = ev < 0.f ? 0.f : ev > 1.f ? 1.f : ev;

  if (e->grab_event) { e->grab_event = 0; lfo_retrig(e, RT_GRAB); }

  /* valores efectivos: normalizado + suma de fuentes, recortado a 0..1 */
  for (int id = 0; id < P_COUNT; id++) e->m[id] = eval_param(e, id);

  /* modo y freeze (también se pueden modular: un botón puede congelar) */
  int nm = (int)e->m[P_MODE];
  if (nm != e->mode) {
    if (nm == GB_MODE_STRETCH && e->loop_len == 0) gb_grab(e);
    e->mode = nm;
  }
  /* FREEZE es un freno: 0 % = libre, 100 % = quieto */
  e->brake = e->m[P_FREEZE] / 100.f;
  int fz = e->m[P_FREEZE] >= 99.5f;
  if (fz && !e->freeze) lfo_retrig(e, RT_FREEZE);
  e->freeze = fz;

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

  /* deriva de tono: paseo al azar por los grados de la escala */
  float dr = e->m[P_DRIFT];
  if (dr > 0.f) {
    e->walk_acc += 0.02 * pow(100.0, dr / 100.0) * ns / GB_SR; /* 0,02 .. 2 pasos por segundo */
    if (e->walk_acc >= 1.0) {
      e->walk_acc -= 1.0;
      float cand[128];
      int n = build_cands(e, e->m[P_RANGE], cand);
      if (n > 0) {
        int best = 0;
        for (int i = 1; i < n; i++)
          if (fabsf(cand[i] - e->walk_semi) < fabsf(cand[best] - e->walk_semi)) best = i;
        int nx = best + (rnd01(e) < 0.5f ? -1 : 1);
        if (nx < 0) nx = 1 < n ? 1 : 0;
        if (nx >= n) nx = n >= 2 ? n - 2 : 0;
        e->walk_semi = cand[nx];
      }
    }
  }

  /* velocidad del cabezal con inercia (como una cinta) */
  float it = e->m[P_INERTIA] / 1000.f;
  float ic = it <= 0.f ? 1.f : 1.f - expf(-(float)ns / (it * GB_SR));
  e->speed_s += (e->m[P_SPEED] / 100.f - e->speed_s) * ic;

  /* motion: trayectoria (x = izquierda/derecha, z = delante/atrás) */
  e->mot_ph += e->m[P_MOT_RATE] * ns / (double)GB_SR;
  if (e->mot_ph >= 1.0) {
    e->mot_ph -= floor(e->mot_ph);
    e->mot_rx[0] = e->mot_rx[1]; e->mot_rx[1] = rnd01(e) * 2.f - 1.f;
    e->mot_rz[0] = e->mot_rz[1]; e->mot_rz[1] = rnd01(e) * 2.f - 1.f;
  }
  float ph = 2.f * PI_F * (float)e->mot_ph;
  switch ((int)e->m[P_MOT_PATH]) {
  case MP_PENDULUM: e->mot_x = sinf(ph); e->mot_z = 0.f; break;
  case MP_CIRCLE: e->mot_x = sinf(ph); e->mot_z = cosf(ph); break;
  case MP_EIGHT: e->mot_x = sinf(ph); e->mot_z = sinf(2.f * ph); break;
  case MP_SPIRAL: {
    float r = 0.5f + 0.5f * sinf(ph * 0.125f + (float)e->mot_ph); /* radio que respira */
    e->mot_x = sinf(ph * 2.f) * r; e->mot_z = cosf(ph * 2.f) * r;
    break;
  }
  default: {
    float t = 0.5f - 0.5f * cosf(PI_F * (float)e->mot_ph);
    e->mot_x = e->mot_rx[0] + (e->mot_rx[1] - e->mot_rx[0]) * t;
    e->mot_z = e->mot_rz[0] + (e->mot_rz[1] - e->mot_rz[0]) * t;
  }
  }

  e->rev_ph += ns / (double)GB_SR;
}

/* ---------------------------------------------------------------- granos */
static int snap_loop_onset(const GbEngine *e, double c) {
  /* transitorio más cercano a c (con vuelta), a menos de 200 ms; -1 si no hay */
  int n = e->loop_on_n;
  if (!n) return -1;
  int lo = 0, hi = n;
  while (lo < hi) { int mid = (lo + hi) / 2; if (e->loop_on[mid] < c) lo = mid + 1; else hi = mid; }
  int best = -1;
  double bd = GB_SR * 0.2;
  for (int k = lo - 1; k <= lo; k++) {
    int i = (k + n) % n;
    double d = fabs(e->loop_on[i] - c);
    if (d > e->loop_len / 2) d = e->loop_len - d;
    if (d < bd) { bd = d; best = e->loop_on[i]; }
  }
  return best;
}

static void spawn(GbEngine *e) {
  GbGrain *g = NULL;
  for (int i = 0; i < GB_MAX_GRAINS; i++)
    if (!e->g[i].active) { g = &e->g[i]; break; }
  if (!g) return;

  int stretch = e->mode == GB_MODE_STRETCH;
  if (stretch && e->loop_len < 1024) return;

  /* AZAR GRANO: valor nuevo por grano; recalcula lo que lee el grano */
  e->src[S_RND] = rnd01(e) * 2.f - 1.f;
  float m[P_COUNT];
  static const int GP[] = {P_SIZE, P_SIZE_RND, P_GRAIN_PROB, P_ATTACK, P_RELEASE, P_CURVE, P_REV, P_SCAN, P_WINDOW,
                           P_SPRAY, P_ONSET, P_DELAY, P_PITCH, P_SCALE, P_PITCH_PROB, P_RANGE, P_GLISS,
                           P_PITCH_DIST, P_DETUNE, P_PRND, P_GFILT, P_GFILT_RES, P_CRUSH, P_CRUSH_AMT, P_PAN,
                           P_PAN_ALT, P_DENS};
  for (unsigned i = 0; i < sizeof GP / sizeof GP[0]; i++) m[GP[i]] = eval_param(e, GP[i]);

  if (rnd01(e) * 100.f >= m[P_GRAIN_PROB]) return; /* este grano se salta */

  float sz = m[P_SIZE] * powf(4.f, m[P_SIZE_RND] / 100.f * (rnd01(e) * 2.f - 1.f));
  int len = (int)(sz * (GB_SR / 1000.f));
  if (len < 16) len = 16;
  if (len > 4 * GB_SR) len = 4 * GB_SR;

  /* dispersión: u decide dónde cae el grano y cuánto se aleja (para TONO X DIST.) */
  float u = rnd01(e), dist;
  double spray = m[P_SPRAY] * (GB_SR / 1000.0), off;
  if (!stretch) { off = spray * u; dist = u; }
  else { off = spray * (u * 2.0 - 1.0); dist = fabsf(u * 2.f - 1.f); }

  /* tono: transposición + tono libre + desafinación, y el intervalo de la escala */
  float base = m[P_PITCH] + m[P_PRND] * (rnd01(e) * 2.f - 1.f) + m[P_DETUNE] / 100.f * (rnd01(e) * 2.f - 1.f);
  float interval = 0.f;
  float pd = m[P_PITCH_DIST] / 100.f;
  float prob = m[P_PITCH_PROB] / 100.f;
  prob = prob + pd * dist * (1.f - prob);
  if (prob > 0.f && rnd01(e) < prob) {
    float range = m[P_RANGE] * (1.f - pd + pd * dist);
    if (range < 1.f) range = 1.f;
    float cand[128];
    float saved = e->m[P_SCALE];
    e->m[P_SCALE] = m[P_SCALE];
    int n = build_cands(e, range, cand);
    e->m[P_SCALE] = saved;
    if (n > 0) {
      if (m[P_SCALE] == e->m[P_SCALE] && e->m[P_DRIFT] > 0.f) {
        /* con DERIVA, todos los granos tonales van al grado donde está el paseo */
        int best = 0;
        for (int i = 1; i < n; i++)
          if (fabsf(cand[i] - e->walk_semi) < fabsf(cand[best] - e->walk_semi)) best = i;
        interval = cand[best];
      } else {
        interval = cand[(int)(rnd01(e) * n) % n];
      }
    }
  }
  float s0 = base, s1 = base + interval;
  int glide = 0;
  float gls = m[P_GLISS] / 100.f;
  if (interval != 0.f && gls != 0.f) {
    glide = (int)(fabsf(gls) * len);
    if (glide < 1) glide = 1;
    if (gls < 0) { s0 = base + interval; s1 = base; } /* del intervalo a casa */
  } else {
    s0 = s1;
  }
  double r0 = pow(2.0, s0 / 12.0), r1 = pow(2.0, s1 / 12.0);
  int rev = rnd01(e) * 100.f < m[P_REV];
  double span = len * (r0 > r1 ? r0 : r1); /* muestras de origen que recorre el grano (como mucho) */
  int snap = rnd01(e) * 100.f < m[P_ONSET];

  if (!stretch) {
    /* LIVE: RETARDO + SCAN (0..100 % = hasta 9 s atrás) + dispersión hacia el pasado */
    double d = m[P_DELAY] * (GB_SR / 1000.0) + m[P_SCAN] / 100.0 * (GB_RING_LEN - 2 * GB_SR) + e->live_lag + off;
    double adv = e->freeze ? 0 : len; /* lo que avanza la escritura durante el grano */
    double mn, mx;
    if (!rev) { mn = span - adv + 64; mx = GB_RING_LEN - adv - 64; }
    else      { mn = 64;              mx = GB_RING_LEN - span - adv - 64; }
    if (mn < 64) mn = 64;
    if (snap && !rev) {
      double bd = GB_SR * 0.2;
      for (int i = 0; i < GB_LIVE_ONSETS; i++) {
        uint32_t o = e->live_on[i];
        if (!o) continue;
        double back = (double)((e->wpos - o) & GB_RING_MASK);
        if (back < mn || back > mx) continue;
        if (fabs(back - d) < bd) { bd = fabs(back - d); d = back; }
      }
    }
    if (d > mx) d = mx;
    if (d < mn) d = mn;
    g->src = 0;
    g->pos = (double)e->wpos - d;
    if (g->pos < 0) g->pos += GB_RING_LEN;
  } else {
    /* STRETCH: SCAN (dentro del bucle) + cabezal (dentro de la VENTANA) ± dispersión */
    double c = m[P_SCAN] / 100.0 * e->loop_len + e->playhead + off;
    g->src = 1;
    g->pos = rev ? c + span * 0.5 : c - span * 0.5;
    if (snap && !rev) {
      int o = snap_loop_onset(e, fmod(fmod(c, e->loop_len) + e->loop_len, e->loop_len));
      if (o >= 0) g->pos = o;
    }
    g->pos = fmod(g->pos, e->loop_len);
    if (g->pos < 0) g->pos += e->loop_len;
  }
  g->inc = rev ? -r0 : r0;
  g->glide = glide;
  g->inc_mul = glide ? pow(r1 / r0, 1.0 / glide) : 1.0;
  g->len = len;
  g->age = 0;

  /* ataque y release, en % del grano (si suman más de 100 %, se reparten) */
  float a = m[P_ATTACK] / 100.f, r = m[P_RELEASE] / 100.f;
  if (a + r > 1.f) { float k = 1.f / (a + r); a *= k; r *= k; }
  g->att = (int)(a * len); if (g->att < 16) g->att = 16;
  g->rel = (int)(r * len); if (g->rel < 16) g->rel = 16;
  g->inv_att = 1.f / g->att;
  g->inv_rel = 1.f / g->rel;
  g->curve = (int)((m[P_CURVE] + 100.f) / 200.f * (RAMP_CURVES - 1) + 0.5f);

  /* paneo: al azar + alterno (izquierda, derecha, izquierda...) */
  static int alt;
  alt = !alt;
  float p = (rnd01(e) - 0.5f) * (m[P_PAN] / 100.f) + (alt ? -0.5f : 0.5f) * (m[P_PAN_ALT] / 100.f);
  p = 0.5f + (p < -0.5f ? -0.5f : p > 0.5f ? 0.5f : p);
  g->gl = cosf(p * PI_F * 0.5f) * 1.41421356f;
  g->gr = sinf(p * PI_F * 0.5f) * 1.41421356f;
  g->amp = 1.f / sqrtf(m[P_DENS] < 1.f ? 1.f : m[P_DENS]);

  /* filtro paso banda propio, con frecuencia al azar (150 Hz .. 8 kHz) */
  g->filt = rnd01(e) * 100.f < m[P_GFILT];
  if (g->filt) {
    float fc = 150.f * powf(8000.f / 150.f, rnd01(e));
    float gg = tanf(PI_F * fc / GB_SR);
    g->fk = 2.f - 1.9f * (m[P_GFILT_RES] / 100.f);
    g->fa1 = 1.f / (1.f + gg * (gg + g->fk));
    g->fa2 = gg * g->fa1;
    g->fa3 = gg * g->fa2;
    g->ic1[0] = g->ic1[1] = g->ic2[0] = g->ic2[1] = 0.f;
  }
  /* crush: menos bits y menos muestreo */
  g->crush = rnd01(e) * 100.f < m[P_CRUSH];
  if (g->crush) {
    float ci = m[P_CRUSH_AMT] / 100.f;
    g->qscale = powf(2.f, 15.f - 13.f * ci);
    g->decim = 1 + (int)(15.f * ci * ci);
  }
  g->active = 1;
}

/* ---------------------------------------------------------------- efectos */
static inline float rev_read(const GbEngine *e, int i, float delay) {
  int n = e->rev_len[i] + 64;
  float fp = (float)e->rev_wi[i] - delay;
  if (fp < 0) fp += n;
  int a = (int)fp;
  if (a >= n) a -= n;
  float t = fp - (int)fp;
  int b = a + 1 >= n ? 0 : a + 1;
  return e->rev_buf[i][a] * (1.f - t) + e->rev_buf[i][b] * t;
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
  /* saturación */
  float drive = m[P_DRIVE] / 100.f, dg = 1.f + 15.f * drive * drive, dnorm = 1.f / sqrtf(dg);
  /* estéreo */
  float width = m[P_WIDTH] / 100.f;
  float rot = m[P_ROTATE] * PI_F / 180.f, rc = cosf(rot), rs = sinf(rot);
  int bassmono = m[P_BASS_MONO] > 20.5f;
  float bcoef = onepole(m[P_BASS_MONO]);
  /* motion */
  float mdepth = m[P_MOT_DEPTH] / 100.f, mspace = m[P_MOT_SPACE] / 100.f;
  float px = e->mot_x * mdepth;
  float back = (e->mot_z > 0 ? e->mot_z : 0.f) * mspace * mdepth;
  float front = (e->mot_z < 0 ? -e->mot_z : 0.f) * mspace * mdepth;
  float pa = fabsf(px) * PI_F * 0.5f, pc = cosf(pa), ps = sinf(pa);
  float mcoef = onepole(20000.f * (1.f - back) + 2200.f * back);
  float mgain = 1.f - 0.45f * back + 0.12f * front;
  float haas = fabsf(px) * 28.f; /* hasta ~0,6 ms de diferencia entre oídos */
  int motion = mdepth > 0.001f;
  /* delay */
  float dtt = m[P_DLY_TIME] * GB_SR / 1000.f;
  float dfb = m[P_DLY_FB] / 100.f * 0.98f, dpp = m[P_DLY_PP] / 100.f;
  float dcoef = onepole(m[P_DLY_TONE]);
  float dmix_t = m[P_DLY_MIX] / 100.f;
  /* reverb */
  float rmix_t = m[P_REV_MIX] / 100.f;
  float rfz = m[P_REV_FREEZE] / 100.f;
  float rdamp = onepole(18000.f * powf(1500.f / 18000.f, m[P_REV_DAMP] / 100.f));
  rdamp = rdamp + (1.f - rdamp) * rfz; /* congelada: sin amortiguar */
  float rg[GB_REV_LINES], rdel[GB_REV_LINES];
  float rmod = m[P_REV_MOD] / 100.f * 12.f;
  for (int i = 0; i < GB_REV_LINES; i++) {
    float gi = powf(10.f, -3.f * e->rev_len[i] / (m[P_REV_DECAY] * GB_SR));
    rg[i] = gi + (1.f - gi) * rfz;
    rdel[i] = e->rev_len[i] - 16.f + rmod * sinf((float)e->rev_ph * (0.5f + 0.11f * i) * 2.f * PI_F + i);
  }
  int rev_on = rmix_t > 0.f || e->rev_mix_s > 0.0005f;
  int dly_on = dmix_t > 0.f || e->dly_mix_s > 0.0005f;
  /* puerta */
  float gate_thr = db2lin(m[P_GATE]);
  int gate = m[P_GATE] > -79.5f;
  float env_a = 1.f - expf(-1.f / (0.005f * GB_SR)), env_r = 1.f - expf(-1.f / (0.2f * GB_SR));

  /* efectos de timbre */
  GbFxParams fp;
  fp.rob_mix = m[P_ROB_MIX] / 100.f; fp.rob_hz = m[P_ROB_HZ]; fp.rob_chaos = m[P_ROB_CHAOS] / 100.f;
  fp.rob_form = m[P_ROB_FORM]; fp.ring_hz = m[P_RING_HZ]; fp.ring_mix = m[P_RING_MIX] / 100.f;
  fp.decim = m[P_DECIM] / 100.f;
  fp.sp_mix = m[P_SP_MIX] / 100.f; fp.sp_freeze = m[P_SP_FREEZE] / 100.f; fp.sp_blur = m[P_SP_BLUR] / 100.f;
  fp.sp_shift = m[P_SP_SHIFT]; fp.sp_stretch = m[P_SP_STRETCH] / 100.f; fp.sp_gate = m[P_SP_GATE] / 100.f;
  fp.sp_tilt = m[P_SP_TILT];
  fp.res_mix = m[P_RES_MIX] / 100.f; fp.res_hz = m[P_RES_HZ]; fp.res_fb = m[P_RES_FB] / 100.f;
  fp.res_damp = m[P_RES_DAMP]; fp.res_spread = m[P_RES_SPREAD]; fp.res_drive = m[P_RES_DRIVE] / 100.f;
  fp.res_chord = (int)m[P_RES_CHORD];
  int fx_want = fp.rob_mix > 0.f || fp.ring_mix > 0.f || fp.decim > 0.f || fp.sp_mix > 0.f || fp.res_mix > 0.f;
  if (fx_want) e->fx_hold = GB_SR / 4; /* 250 ms de cola al apagarlos */
  int fx_on = e->fx_hold > 0, fxpos = (int)m[P_FX_POS];
  if (fx_on) { fx_set(e->fx, &fp); if (!fx_want) e->fx_hold -= n; }

  float inpk = e->in_peak, outpk = e->out_peak;
  int active = 0;

  for (int s = 0; s < n; s++) {
    e->mix_s += (mix_t - e->mix_s) * sm;
    e->vol_s += (vol_t - e->vol_s) * sm;
    e->ingain_s += (ing_t - e->ingain_s) * sm;
    e->rev_mix_s += (rmix_t - e->rev_mix_s) * sm;
    e->dly_mix_s += (dmix_t - e->dly_mix_s) * sm;
    float il = in ? in[2 * s] * e->ingain_s : 0.f;
    float ir = in ? in[2 * s + 1] * e->ingain_s : 0.f;
    if (fx_on && fxpos == 1) fx_tick(e->fx, &il, &ir);
    float ia = fabsf(il) > fabsf(ir) ? fabsf(il) : fabsf(ir);
    if (ia > inpk) inpk = ia;
    e->env += (ia - e->env) * (ia > e->env ? env_a : env_r);

    /* puerta: con histéresis y 200 ms de espera antes de cerrar */
    int writing = !e->freeze;
    if (gate) {
      if (e->env > gate_thr) { e->gate_open = 1.f; e->gate_hold = GB_SR / 5; }
      else if (e->env < gate_thr * 0.5f && e->gate_hold > 0) e->gate_hold--;
      if (e->gate_hold <= 0) e->gate_open = 0.f;
      if (e->gate_open < 0.5f) writing = 0;
    }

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
      float l, r;
      if (gr->crush && gr->age % gr->decim) {
        l = gr->hold_l; r = gr->hold_r;
      } else {
        if (gr->src == 0) read_ring(e, gr->pos, &l, &r);
        else read_loop(e, gr->pos, &l, &r);
        if (gr->crush) {
          l = roundf(l * gr->qscale) / gr->qscale;
          r = roundf(r * gr->qscale) / gr->qscale;
          gr->hold_l = l; gr->hold_r = r;
        }
      }
      if (gr->filt) {
        for (int c = 0; c < 2; c++) {
          float x = c ? r : l;
          float v3 = x - gr->ic2[c];
          float v1 = gr->fa1 * gr->ic1[c] + gr->fa2 * v3;
          float v2 = gr->ic2[c] + gr->fa2 * gr->ic1[c] + gr->fa3 * v3;
          gr->ic1[c] = 2.f * v1 - gr->ic1[c];
          gr->ic2[c] = 2.f * v2 - gr->ic2[c];
          if (c) r = v1 * gr->fk * 1.5f; else l = v1 * gr->fk * 1.5f;
        }
      }
      float w = grain_env(gr) * gr->amp;
      wl += l * w * gr->gl;
      wr += r * w * gr->gr;
      gr->pos += gr->inc;
      if (gr->glide > 0) { gr->inc *= gr->inc_mul; gr->glide--; }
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
    e->fb_l = wl;
    e->fb_r = wr;

    /* saturación */
    if (drive > 0.f) {
      wl = softclip(wl * dg) * dnorm;
      wr = softclip(wr * dg) * dnorm;
    }
    if (fx_on && fxpos == 0) fx_tick(e->fx, &wl, &wr);

    /* estéreo: ancho (M/S), graves en mono, rotación */
    {
      float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
      if (bassmono) { e->bass_lp += (side - e->bass_lp) * bcoef; side -= e->bass_lp; }
      float l2 = mid + side, r2 = mid - side;
      wl = l2 * rc - r2 * rs;
      wr = l2 * rs + r2 * rc;
    }

    /* motion: panorama con trayectoria y profundidad (filtro + nivel + Haas) */
    if (motion) {
      float l2, r2;
      if (px >= 0) { l2 = wl * pc; r2 = wr + wl * ps; }
      else         { r2 = wr * pc; l2 = wl + wr * ps; }
      e->mot_lp[0] += (l2 - e->mot_lp[0]) * mcoef;
      e->mot_lp[1] += (r2 - e->mot_lp[1]) * mcoef;
      l2 = e->mot_lp[0] * mgain;
      r2 = e->mot_lp[1] * mgain;
      e->haas[0][e->haas_i] = l2;
      e->haas[1][e->haas_i] = r2;
      int far = px >= 0 ? 0 : 1; /* el oído lejano llega un poco tarde */
      float fp = (float)e->haas_i - haas;
      if (fp < 0) fp += 64.f;
      int ia2 = (int)fp, ib2 = (ia2 + 1) & 63;
      float t = fp - ia2;
      float dl = e->haas[far][ia2] * (1.f - t) + e->haas[far][ib2] * t;
      if (far == 0) l2 = dl; else r2 = dl;
      e->haas_i = (e->haas_i + 1) & 63;
      wl = l2;
      wr = r2;
    }

    /* delay (con tiempo suavizado: al modularlo suena como cinta) */
    if (dly_on) {
      e->dly_t += (dtt - e->dly_t) * 0.0004f;
      float fp = (float)e->dly_w - e->dly_t;
      if (fp < 0) fp += GB_DLY_MAX;
      int ia2 = (int)fp, ib2 = ia2 + 1 >= GB_DLY_MAX ? 0 : ia2 + 1;
      float t = fp - ia2;
      float dl = e->dly_l[ia2] * (1.f - t) + e->dly_l[ib2] * t;
      float dr = e->dly_r[ia2] * (1.f - t) + e->dly_r[ib2] * t;
      e->dly_lp[0] += (dl - e->dly_lp[0]) * dcoef;
      e->dly_lp[1] += (dr - e->dly_lp[1]) * dcoef;
      float fl = e->dly_lp[0], fr = e->dly_lp[1];
      float inl = wl + dpp * wr, inr = wr * (1.f - dpp);
      e->dly_l[e->dly_w] = softclip(inl + dfb * (fl * (1.f - dpp) + fr * dpp));
      e->dly_r[e->dly_w] = softclip(inr + dfb * (fr * (1.f - dpp) + fl * dpp));
      if (++e->dly_w >= GB_DLY_MAX) e->dly_w = 0;
      wl += dl * e->dly_mix_s;
      wr += dr * e->dly_mix_s;
    } else {
      e->dly_t = dtt;
    }

    /* reverb: FDN de 8 líneas con modulación, difusión de entrada y congelación */
    if (rev_on) {
      float x = 0.5f * (wl + wr);
      for (int a = 0; a < 4; a++) { /* difusores (paso todo) */
        float *b = e->ap_buf[a];
        int i = e->ap_i[a];
        float d = b[i];
        float v = x + 0.6f * d;
        b[i] = v;
        x = d - 0.6f * v;
        if (++e->ap_i[a] >= e->ap_len[a]) e->ap_i[a] = 0;
      }
      float y[GB_REV_LINES], sum = 0.f;
      for (int i = 0; i < GB_REV_LINES; i++) {
        float v = rev_read(e, i, rdel[i]);
        e->rev_lp[i] += (v - e->rev_lp[i]) * rdamp;
        y[i] = e->rev_lp[i];
        sum += y[i];
      }
      sum *= 2.f / GB_REV_LINES;
      float inr = x * (1.f - rfz) * 0.5f;
      float lin = wl * (1.f - rfz) * 0.25f, rin = wr * (1.f - rfz) * 0.25f;
      for (int i = 0; i < GB_REV_LINES; i++) {
        float fbv = (y[i] - sum) * rg[i] + ((i & 1) ? -inr : inr) + ((i & 1) ? rin : lin);
        e->rev_buf[i][e->rev_wi[i]] = softclip(fbv);
        if (++e->rev_wi[i] >= e->rev_len[i] + 64) e->rev_wi[i] = 0;
      }
      float rl = 0.4f * (y[0] - y[2] + y[4] - y[6]), rr = 0.4f * (y[1] - y[3] + y[5] - y[7]);
      float rm = e->rev_mix_s, cg = cosf(rm * PI_F * 0.5f), sg = sinf(rm * PI_F * 0.5f);
      wl = wl * cg + rl * sg;
      wr = wr * cg + rr * sg;
    }

    /* escritura en el anillo (con feedback) y transitorios en vivo */
    if (writing) {
      e->ring_l[e->wpos & GB_RING_MASK] = softclip(il + fb * e->fb_l);
      e->ring_r[e->wpos & GB_RING_MASK] = softclip(ir + fb * e->fb_r);
      e->det_acc += fabsf(il) + fabsf(ir);
      if (++e->det_n >= 256) {
        float en = e->det_acc / 512.f;
        if (en > e->det_avg * 2.2f + 0.003f && e->det_gap > GB_SR / 20) {
          e->live_on[e->live_on_i] = (e->wpos - 255) & GB_RING_MASK;
          if (!e->live_on[e->live_on_i]) e->live_on[e->live_on_i] = 1;
          e->live_on_i = (e->live_on_i + 1) % GB_LIVE_ONSETS;
          e->det_gap = 0;
        }
        e->det_gap += 256;
        e->det_avg = e->det_avg * 0.9f + en * 0.1f;
        e->det_acc = 0.f;
        e->det_n = 0;
      }
      e->wpos = (e->wpos + 1) & GB_RING_MASK;
      /* LIVE: el freno deja atrás al cabezal; soltado del todo, vuelve al presente a 2x */
      if (e->brake > 0.001f) e->live_lag += e->brake; /* (las rampas nunca llegan a 0 exacto) */
      else if (e->live_lag > 0.0) e->live_lag = e->live_lag > 1.0 ? e->live_lag - 1.0 : 0.0;
      double maxlag = GB_RING_LEN - 2 * GB_SR - (m[P_DELAY] * (GB_SR / 1000.0) + m[P_SCAN] / 100.0 * (GB_RING_LEN - 2 * GB_SR));
      if (maxlag < 0) maxlag = 0;
      if (e->live_lag > maxlag) e->live_lag = maxlag;
    }

    /* grabación de bucle */
    if (e->recording) {
      e->rec_l[e->rec_len] = il;
      e->rec_r[e->rec_len] = ir;
      if (++e->rec_len >= GB_LOOP_MAX) gb_toggle_rec(e);
    }

    /* cabezal de STRETCH, dentro de la VENTANA */
    if (e->mode == GB_MODE_STRETCH && !e->freeze && e->loop_len > 0) {
      double wlen = m[P_WINDOW] / 100.0 * e->loop_len;
      if (wlen < 256) wlen = 256;
      e->playhead += e->speed_s * (1.f - e->brake);
      if (e->playhead >= wlen) e->playhead = fmod(e->playhead, wlen);
      else if (e->playhead < 0) e->playhead = wlen + fmod(e->playhead, wlen);
    }

    float mx = e->mix_s;
    float pl = il * (1.f - mx) + wl * mx, pr = ir * (1.f - mx) + wr * mx;
    if (fx_on && fxpos == 2) fx_tick(e->fx, &pl, &pr);
    float ol = softclip(pl * e->vol_s);
    float orr = softclip(pr * e->vol_s);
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
  double d = e->m[P_DELAY] * (GB_SR / 1000.0) + e->m[P_SCAN] / 100.0 * (GB_RING_LEN - 2 * GB_SR) + e->live_lag;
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
