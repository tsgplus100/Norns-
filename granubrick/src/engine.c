/* GRANUBRICK: motor granular / timestretch */
#include "engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

const GbParamInfo GB_PARAMS[P_COUNT] = {
  /* name           unit   min     max      def     step   curve */
  [P_SIZE]     = { "TAMAÑO",      "ms", 5,     1000,  120,   0.01f, CURVE_EXP },
  [P_DENS]     = { "DENSIDAD",    "x",  0.5f,  16,    4,     0.25f, CURVE_LIN },
  [P_JITTER]   = { "IRREGULAR",   "%",  0,     100,   30,    1,     CURVE_LIN },
  [P_SHAPE]    = { "FORMA",       "%",  0,     100,   0,     1,     CURVE_LIN },
  [P_PITCH]    = { "TONO",        "st", -24,   24,    0,     1,     CURVE_LIN },
  [P_PRND]     = { "TONO AZAR",   "st", 0,     12,    0,     0.5f,  CURVE_LIN },
  [P_REV]      = { "REVERSA",     "%",  0,     100,   0,     5,     CURVE_LIN },
  [P_PAN]      = { "PANEO",       "%",  0,     100,   50,    5,     CURVE_LIN },
  [P_DELAY]    = { "RETARDO",     "ms", 1,     8000,  250,   0.01f, CURVE_EXP },
  [P_SPRAY]    = { "DISPERSIÓN",  "ms", 0,     1000,  30,    5,     CURVE_LIN },
  [P_SPEED]    = { "VELOCIDAD",   "%",  -200,  200,   25,    5,     CURVE_LIN },
  [P_GRAB]     = { "CAPTURA",     "s",  0.5f,  10,    4,     0.5f,  CURVE_LIN },
  [P_FEEDBACK] = { "FEEDBACK",    "%",  0,     95,    0,     1,     CURVE_LIN },
  [P_CUTOFF]   = { "FILTRO",      "Hz", 40,    20000, 20000, 0.01f, CURVE_EXP },
  [P_RESO]     = { "RESONANCIA",  "%",  0,     100,   10,    2,     CURVE_LIN },
  [P_MIX]      = { "MEZCLA",      "%",  0,     100,   100,   5,     CURVE_LIN },
  [P_INGAIN]   = { "GANANCIA IN", "dB", -24,   24,    0,     1,     CURVE_LIN },
  [P_VOL]      = { "VOLUMEN",     "dB", -48,   6,     0,     1,     CURVE_LIN },
};

/* ---------------------------------------------------------------- ventanas */
/* FORMA 0..100 %: 0 = Hann, 50 = plana (Tukey), 100 = percusiva. Se tabulan
 * 65 formas x 1024 puntos; cada grano elige la suya al nacer. */
#define WIN_SHAPES 65
#define WIN_PTS 1024
static float g_win[WIN_SHAPES][WIN_PTS + 1];
static int g_win_ready;

static float win_fn(float t, float shape) {
  if (t <= 0.f || t >= 1.f) return 0.f;
  if (shape <= 0.5f) {
    float a = 1.f - shape * 1.8f; /* 1 -> 0,1 */
    float h = a * 0.5f;
    if (t < h) return 0.5f - 0.5f * cosf(PI_F * t / h);
    if (t > 1.f - h) return 0.5f - 0.5f * cosf(PI_F * (1.f - t) / h);
    return 1.f;
  } else {
    float s = (shape - 0.5f) * 2.f;
    float att = 0.05f * (1.f - s) + 0.004f * s;
    if (t < att) return 0.5f - 0.5f * cosf(PI_F * t / att);
    float x = (t - att) / (1.f - att);
    float d = powf(1.f - x, 0.05f + 3.95f * s * s);
    float tail = (1.f - x) * 20.f;
    return d * (tail < 1.f ? tail : 1.f);
  }
}

static void win_init(void) {
  if (g_win_ready) return;
  for (int s = 0; s < WIN_SHAPES; s++)
    for (int i = 0; i <= WIN_PTS; i++)
      g_win[s][i] = win_fn((float)i / WIN_PTS, (float)s / (WIN_SHAPES - 1));
  g_win_ready = 1;
}

static inline float win_at(int shape, float t) {
  float f = t * WIN_PTS;
  int i = (int)f;
  if (i < 0) return 0.f;
  if (i >= WIN_PTS) return 0.f;
  float fr = f - i;
  const float *w = g_win[shape];
  return w[i] + (w[i + 1] - w[i]) * fr;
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

/* ---------------------------------------------------------------- vida */
int gb_init(GbEngine *e) {
  memset(e, 0, sizeof *e);
  win_init();
  e->ring_l = calloc(GB_RING_LEN, sizeof(float));
  e->ring_r = calloc(GB_RING_LEN, sizeof(float));
  e->loop_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->loop_r = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_l = calloc(GB_LOOP_MAX, sizeof(float));
  e->rec_r = calloc(GB_LOOP_MAX, sizeof(float));
  if (!e->ring_l || !e->ring_r || !e->loop_l || !e->loop_r || !e->rec_l || !e->rec_r) return -1;
  e->rng = 0x9e3779b9u;
  gb_reset_params(e);
  e->mix_s = e->p[P_MIX] / 100.f;
  e->vol_s = db2lin(e->p[P_VOL]);
  e->ingain_s = db2lin(e->p[P_INGAIN]);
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

/* ---------------------------------------------------------------- parámetros */
void gb_nudge(GbEngine *e, int id, int dir, int fine) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  float v = e->p[id];
  if (pi->curve == CURVE_EXP) {
    float f = pi->step * (fine ? 0.2f : 1.f);
    v *= powf(pi->max / pi->min, f * dir);
  } else {
    v += pi->step * (fine ? 0.1f : 1.f) * dir;
    /* evita -0.0 y restos de coma flotante */
    float q = pi->step * 0.1f;
    v = roundf(v / q) * q;
  }
  if (v < pi->min) v = pi->min;
  if (v > pi->max) v = pi->max;
  e->p[id] = v;
}

float gb_norm(const GbEngine *e, int id) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  float v = e->p[id];
  if (pi->curve == CURVE_EXP) return logf(v / pi->min) / logf(pi->max / pi->min);
  return (v - pi->min) / (pi->max - pi->min);
}

void gb_format(const GbEngine *e, int id, char *buf, int len) {
  const GbParamInfo *pi = &GB_PARAMS[id];
  float v = e->p[id];
  const char *u = pi->unit;
  if (id == P_CUTOFF && v >= 19900.f) { snprintf(buf, len, "OFF"); return; }
  if (!strcmp(u, "ms")) {
    if (v >= 1000.f) snprintf(buf, len, "%.2f s", v / 1000.f);
    else snprintf(buf, len, "%.0f ms", v);
  } else if (!strcmp(u, "Hz")) {
    if (v >= 1000.f) snprintf(buf, len, "%.1f kHz", v / 1000.f);
    else snprintf(buf, len, "%.0f Hz", v);
  } else if (!strcmp(u, "st")) {
    snprintf(buf, len, fabsf(v - roundf(v)) < 0.01f ? "%+.0f st" : "%+.1f st", v);
    if (id == P_PRND) snprintf(buf, len, "±%.1f st", v);
  } else if (!strcmp(u, "x")) {
    snprintf(buf, len, "%.2f x", v);
  } else if (!strcmp(u, "s")) {
    snprintf(buf, len, "%.1f s", v);
  } else if (!strcmp(u, "dB")) {
    snprintf(buf, len, "%+.0f dB", v);
  } else if (id == P_SPEED) {
    snprintf(buf, len, "%+.0f %%", v);
  } else {
    snprintf(buf, len, "%.0f %%", v);
  }
}

/* ---------------------------------------------------------------- granos */
static void spawn(GbEngine *e) {
  GbGrain *g = NULL;
  for (int i = 0; i < GB_MAX_GRAINS; i++)
    if (!e->g[i].active) { g = &e->g[i]; break; }
  if (!g) return;

  int stretch = e->mode == GB_MODE_STRETCH;
  if (stretch && e->loop_len < 1024) return;

  int len = (int)(e->p[P_SIZE] * (GB_SR / 1000.f));
  if (len < 16) len = 16;
  float semis = e->p[P_PITCH] + e->p[P_PRND] * (rnd01(e) * 2.f - 1.f);
  double rate = pow(2.0, semis / 12.0);
  int rev = rnd01(e) * 100.f < e->p[P_REV];
  double span = len * rate; /* muestras de origen que recorre el grano */
  double spray = e->p[P_SPRAY] * (GB_SR / 1000.0);

  if (!stretch) {
    double d = e->p[P_DELAY] * (GB_SR / 1000.0) + spray * rnd01(e);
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
    double c = e->playhead + spray * (rnd01(e) * 2.0 - 1.0);
    g->src = 1;
    g->pos = rev ? c + span * 0.5 : c - span * 0.5;
    g->pos = fmod(g->pos, e->loop_len);
    if (g->pos < 0) g->pos += e->loop_len;
  }
  g->inc = rev ? -rate : rate;
  g->len = len;
  g->age = 0;
  float p = 0.5f + (rnd01(e) - 0.5f) * (e->p[P_PAN] / 100.f);
  g->gl = cosf(p * PI_F * 0.5f) * 1.41421356f;
  g->gr = sinf(p * PI_F * 0.5f) * 1.41421356f;
  g->amp = 1.f / sqrtf(e->p[P_DENS] < 1.f ? 1.f : e->p[P_DENS]);
  g->shape = (float)(int)(e->p[P_SHAPE] / 100.f * (WIN_SHAPES - 1) + 0.5f);
  g->active = 1;
}

void gb_process(GbEngine *e, const float *in, float *out, int n) {
  /* coeficientes por bloque */
  float size_s = e->p[P_SIZE] * (GB_SR / 1000.f);
  float interval = size_s / e->p[P_DENS];
  float jit = e->p[P_JITTER] / 100.f;
  float fb = e->p[P_FEEDBACK] / 100.f;
  float mix_t = e->p[P_MIX] / 100.f, vol_t = db2lin(e->p[P_VOL]), ing_t = db2lin(e->p[P_INGAIN]);
  float sm = 1.f - expf(-1.f / (0.01f * GB_SR)); /* 10 ms */
  int filt = e->p[P_CUTOFF] < 19900.f;
  float g = tanf(PI_F * e->p[P_CUTOFF] / GB_SR);
  float k = 2.f - 1.96f * (e->p[P_RESO] / 100.f);
  float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
  double speed = e->p[P_SPEED] / 100.0;
  float inpk = e->in_peak * 0.97f, outpk = e->out_peak * 0.97f;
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
      float w = win_at((int)gr->shape, (float)gr->age / gr->len) * gr->amp;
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
      float v3 = wl - e->svf_ic2[0];
      float v1 = a1 * e->svf_ic1[0] + a2 * v3;
      float v2 = e->svf_ic2[0] + a2 * e->svf_ic1[0] + a3 * v3;
      e->svf_ic1[0] = 2.f * v1 - e->svf_ic1[0];
      e->svf_ic2[0] = 2.f * v2 - e->svf_ic2[0];
      wl = v2;
      v3 = wr - e->svf_ic2[1];
      v1 = a1 * e->svf_ic1[1] + a2 * v3;
      v2 = e->svf_ic2[1] + a2 * e->svf_ic1[1] + a3 * v3;
      e->svf_ic1[1] = 2.f * v1 - e->svf_ic1[1];
      e->svf_ic2[1] = 2.f * v2 - e->svf_ic2[1];
      wr = v2;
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

    float m = e->mix_s;
    float ol = softclip((il * (1.f - m) + wl * m) * e->vol_s);
    float orr = softclip((ir * (1.f - m) + wr * m) * e->vol_s);
    out[2 * s] = ol;
    out[2 * s + 1] = orr;
    float oa = fabsf(ol) > fabsf(orr) ? fabsf(ol) : fabsf(orr);
    if (oa > outpk) outpk = oa;
  }
  e->in_peak = inpk;
  e->out_peak = outpk;
  e->active_grains = active;
}

int gb_grain_view(const GbEngine *e, GbGrainView *v, int max) {
  int c = 0;
  for (int i = 0; i < GB_MAX_GRAINS && c < max; i++) {
    const GbGrain *g = &e->g[i];
    if (!g->active) continue;
    float t = (float)g->age / g->len;
    v[c].env = win_at((int)g->shape, t);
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
