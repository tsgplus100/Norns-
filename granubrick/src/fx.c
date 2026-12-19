/* GRANUBRICK: efectos de timbre. Ver fx.h.
 *
 * ROBOT      FFT de 1024 puntos, cada "salto" de SR/TONO muestras: se queda con la magnitud y pone
 *            la fase a cero (CAOS = fase al azar -> susurro). Cada trama es un pulso, así que la
 *            voz suena a TONO Hz fija: el robot clásico. FORMANTE estira la envolvente espectral.
 *            Después: modulador en anillo y diezmado (baja la frecuencia de muestreo).
 * ESPECTRAL  vocoder de fase (1024, salto 256): CONGELAR retiene el espectro, ESTIRAR y DESPLAZAR
 *            mueven los parciales (inarmónico, metálico), DIFUMINAR lo borronea en frecuencia,
 *            LIMPIAR deja solo los parciales fuertes, INCLINAR cambia el brillo.
 * RESONADOR  4 peines (delay muy corto con feedback, el "delay robótico") afinados a NOTA y a un
 *            ACORDE, con amortiguación en el lazo; feedback negativo = solo armónicos impares. */
#include "fx.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

#define FN 1024
#define FB (FN / 2 + 1)
#define PI_F 3.14159265f
#define RES_BUF 4096
#define RES_V 4

static float tw_c[FN / 2], tw_s[FN / 2], win[FN];
#define TRIG_N 4096
static float sin_t[TRIG_N + 1];
/* seno/coseno por tabla (error ~1e-6 con interpolación), atan2 rápido (~0,002 rad) */
static inline float fsin(float x) {
  float u = x * (TRIG_N / (2.f * PI_F));
  u -= TRIG_N * floorf(u / TRIG_N);
  int i = (int)u;
  float t = u - i;
  return sin_t[i] + (sin_t[i + 1] - sin_t[i]) * t;
}
static inline float fcos(float x) { return fsin(x + 0.5f * PI_F); }
static inline float fatan2(float y, float x) {
  float ax = fabsf(x), ay = fabsf(y);
  if (ax < 1e-20f && ay < 1e-20f) return 0.f;
  float a = ax > ay ? ay / ax : ax / ay, s2 = a * a;
  float r = ((-0.0464964749f * s2 + 0.15931422f) * s2 - 0.327622764f) * s2 * a + a;
  if (ay > ax) r = 1.57079637f - r;
  if (x < 0) r = PI_F - r;
  return y < 0 ? -r : r;
}
static int bitrev[FN], fft_ready;

static void fft_init(void) {
  if (fft_ready) return;
  int bits = 0;
  while ((1 << bits) < FN) bits++;
  for (int i = 0; i < FN; i++) {
    int r = 0;
    for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
    bitrev[i] = r;
    win[i] = 0.5f - 0.5f * cosf(2.f * PI_F * i / FN);
  }
  for (int i = 0; i <= TRIG_N; i++) sin_t[i] = sinf(2.f * PI_F * i / TRIG_N);
  for (int i = 0; i < FN / 2; i++) {
    tw_c[i] = cosf(2.f * PI_F * i / FN);
    tw_s[i] = sinf(2.f * PI_F * i / FN);
  }
  fft_ready = 1;
}

/* FFT compleja en el sitio; inv = 1 hace la inversa (sin dividir por N) */
static void fft(float *re, float *im, int inv) {
  for (int i = 0; i < FN; i++) {
    int j = bitrev[i];
    if (j > i) {
      float t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  for (int len = 2; len <= FN; len <<= 1) {
    int half = len >> 1, step = FN / len;
    for (int i = 0; i < FN; i += len)
      for (int j = 0; j < half; j++) {
        float c = tw_c[j * step], s = inv ? tw_s[j * step] : -tw_s[j * step];
        float *ar = &re[i + j], *ai = &im[i + j], *br = &re[i + j + half], *bi = &im[i + j + half];
        float xr = *br * c - *bi * s, xi = *br * s + *bi * c;
        *br = *ar - xr; *bi = *ai - xi;
        *ar += xr; *ai += xi;
      }
  }
}

/* STFT estéreo: los dos canales comparten FFT (izquierdo = parte real, derecho = imaginaria).
 * historia de entrada, acumulador de solapamiento y retardo del seco */
typedef struct {
  float hist[2][FN];
  float ola[2][FN];
  float dry[2][FN];
  int w, r, cnt;
} Stft;
#define FM (FN - 1)

/* empuja una muestra estéreo; devuelve 1 si toca calcular una trama (en zr/zi) */
static int stft_push(Stft *s, const float *x, int hop, float *zr, float *zi) {
  s->hist[0][s->w] = x[0];
  s->hist[1][s->w] = x[1];
  s->w = (s->w + 1) & FM;
  if (--s->cnt > 0) return 0;
  s->cnt = hop;
  for (int i = 0; i < FN; i++) {
    int k = (s->w + i) & FM;
    zr[i] = s->hist[0][k] * win[i];
    zi[i] = s->hist[1][k] * win[i];
  }
  return 1;
}
/* saca una muestra procesada (en x) y la seca alineada (mismo retardo) */
static void stft_pull(Stft *s, float *x, float *dry) {
  for (int c = 0; c < 2; c++) {
    float y = s->ola[c][s->r];
    s->ola[c][s->r] = 0.f;
    dry[c] = s->dry[c][s->r];
    s->dry[c][s->r] = x[c];
    x[c] = y;
  }
  s->r = (s->r + 1) & FM;
}

typedef struct {
  float fmag[FB], fdph[FB], aph[FB], oph[FB];
  int primed;
} Spec;

typedef struct {
  float buf[RES_V][RES_BUF];
  float lp[RES_V], d[RES_V];
  int w;
} Comb;

struct GbFx {
  Stft rob, sp;
  Spec spec[2];
  Comb comb[2];
  float re[FN], im[FN], mag[FB], tmag[FB], tdph[FB];
  float zr[FN], zi[FN], yr[2][FB], yi[2][FB];
  float rob_mix_s, sp_mix_s, res_mix_s, ring_mix_s;
  GbFxParams p;                 /* los de este bloque */
  int rob_hop, nv;
  float dcoef, ring_inc, dec, sm, rdrive, rdnorm;
  float dt[2][RES_V];           /* retardo de cada voz del resonador, por canal */
  float ring_ph, dec_acc, dec_hold[2];
  uint32_t rnd;
};

static float frand(GbFx *f) {
  f->rnd ^= f->rnd << 13; f->rnd ^= f->rnd >> 17; f->rnd ^= f->rnd << 5;
  return (f->rnd >> 8) * (1.f / 16777216.f);
}

GbFx *fx_new(void) {
  fft_init();
  GbFx *f = calloc(1, sizeof *f);
  if (!f) return NULL;
  f->rnd = 0x9e3779b9u;
  f->rob.cnt = 1;
  f->sp.cnt = 1;
  return f;
}

void fx_free(GbFx *f) { free(f); }

/* una trama estéreo: FFT compartida, se separan los canales, cada uno se procesa en
 * f->re/f->im (bins 0..N/2) con proc, se juntan, inversa y solapamiento con ganancia g */
typedef void (*SpecProc)(GbFx *f, const GbFxParams *p, int ch);
static void stereo_frame(GbFx *f, const GbFxParams *p, Stft *s, SpecProc proc, float g) {
  fft(f->zr, f->zi, 0);
  for (int ch = 0; ch < 2; ch++) {
    for (int k = 0; k < FB; k++) {
      int nk = (FN - k) & FM;
      float a = f->zr[k], b = f->zi[k], c = f->zr[nk], d = f->zi[nk];
      if (ch == 0) { f->re[k] = 0.5f * (a + c); f->im[k] = 0.5f * (b - d); }
      else         { f->re[k] = 0.5f * (b + d); f->im[k] = 0.5f * (c - a); }
    }
    proc(f, p, ch);
    f->im[0] = 0.f;
    f->im[FN / 2] = 0.f;
    memcpy(f->yr[ch], f->re, sizeof f->yr[ch]);
    memcpy(f->yi[ch], f->im, sizeof f->yi[ch]);
  }
  for (int k = 0; k < FN; k++) {
    int kk = k <= FN / 2 ? k : FN - k;
    float lr = f->yr[0][kk], li = f->yi[0][kk], rr = f->yr[1][kk], ri = f->yi[1][kk];
    if (k > FN / 2) { li = -li; ri = -ri; }
    f->zr[k] = lr - ri;
    f->zi[k] = li + rr;
  }
  fft(f->zr, f->zi, 1);
  g *= 1.f / FN;
  for (int i = 0; i < FN; i++) {
    int k = (s->r + i) & FM;
    s->ola[0][k] += f->zr[i] * win[i] * g;
    s->ola[1][k] += f->zi[i] * win[i] * g;
  }
}

/* ---- ROBOT */
static void robot_spec(GbFx *f, const GbFxParams *p, int ch) {
  (void)ch;
  for (int k = 0; k < FB; k++) f->mag[k] = sqrtf(f->re[k] * f->re[k] + f->im[k] * f->im[k]);
  float fw = powf(2.f, p->rob_form / 12.f);
  for (int k = 0; k < FB; k++) {
    float src = k / fw, m = 0.f;
    int j = (int)src;
    if (j + 1 < FB) { float t = src - j; m = f->mag[j] * (1.f - t) + f->mag[j + 1] * t; }
    float sg = (k & 1) ? -m : m; /* fase cero centrada en la trama */
    if (p->rob_chaos > 0.001f) {
      float ph = p->rob_chaos * (frand(f) * 2.f - 1.f) * PI_F;
      f->re[k] = fcos(ph) * sg;
      f->im[k] = fsin(ph) * sg;
    } else {
      f->re[k] = sg;
      f->im[k] = 0.f;
    }
  }
}

/* ---- ESPECTRAL */
static void spec_spec(GbFx *f, const GbFxParams *p, int ch) {
  Spec *sp = &f->spec[ch];
  const int hop = FN / 4;
  const float expct = 2.f * PI_F * hop / FN;
  float fz = p->sp_freeze;
  float st = powf(2.f, p->sp_stretch), sb = p->sp_shift / ((float)GB_SR / FN);
  /* sin congelar/estirar/desplazar no hace falta la fase: solo se cambian magnitudes */
  int pass = fz < 0.001f && fabsf(st - 1.f) < 0.001f && fabsf(sb) < 0.01f;
  for (int k = 0; k < FB; k++) {
    float m = sqrtf(f->re[k] * f->re[k] + f->im[k] * f->im[k]);
    f->tmag[k] = m; /* la original, para el modo directo */
    if (pass) { sp->fmag[k] = m; f->mag[k] = m; continue; }
    float ph = fatan2(f->im[k], f->re[k]);
    float dp = ph - sp->aph[k] - expct * k;
    dp -= 2.f * PI_F * floorf((dp + PI_F) / (2.f * PI_F));
    sp->aph[k] = ph;
    float inst = expct * k + dp;
    if (!sp->primed) { sp->fmag[k] = m; sp->fdph[k] = inst; sp->oph[k] = ph; }
    else if (fz < 0.99f) {
      sp->fmag[k] = sp->fmag[k] * fz + m * (1.f - fz);
      sp->fdph[k] = sp->fdph[k] * fz + inst * (1.f - fz);
    }
    f->mag[k] = sp->fmag[k];
    f->tdph[k] = sp->fdph[k];
  }
  sp->primed = !pass;
  if (!pass) {
    /* estirar / desplazar: cada bin de salida toma de (k - sb) / st */
    float nm[FB];
    for (int k = 0; k < FB; k++) {
      float src = (k - sb) / st, m = 0.f, dph = 0.f;
      int j = (int)floorf(src);
      if (j >= 0 && j + 1 < FB) {
        float t = src - j;
        m = f->mag[j] * (1.f - t) + f->mag[j + 1] * t;
        dph = f->tdph[t < 0.5f ? j : j + 1] * st + 2.f * PI_F * sb * hop / FN;
      }
      nm[k] = m;
      sp->oph[k] += dph;
      sp->oph[k] -= 2.f * PI_F * floorf((sp->oph[k] + PI_F) / (2.f * PI_F));
    }
    memcpy(f->mag, nm, sizeof nm);
  }
  /* difuminar en frecuencia (ida y vuelta) */
  if (p->sp_blur > 0.001f) {
    float a = p->sp_blur * 0.97f;
    for (int k = 1; k < FB; k++) f->mag[k] = f->mag[k] * (1.f - a) + f->mag[k - 1] * a;
    for (int k = FB - 2; k >= 0; k--) f->mag[k] = f->mag[k] * (1.f - a) + f->mag[k + 1] * a;
  }
  /* limpiar: fuera lo que esté por debajo del umbral */
  if (p->sp_gate > 0.001f) {
    float mx = 0.f;
    for (int k = 0; k < FB; k++) if (f->mag[k] > mx) mx = f->mag[k];
    float thr = mx * p->sp_gate * p->sp_gate * 0.5f;
    for (int k = 0; k < FB; k++) if (f->mag[k] < thr) f->mag[k] = 0.f;
  }
  /* inclinar: dB por octava alrededor de 1 kHz (exp2 de log2(k/kref) por bin) */
  float tl = p->sp_tilt;
  if (fabsf(tl) > 0.05f) {
    float kref = 1000.f / ((float)GB_SR / FN), e = tl / 6.0206f;
    for (int k = 0; k < FB; k++) f->mag[k] *= exp2f(e * log2f((k < 1 ? 1.f : (float)k) / kref));
  }
  for (int k = 0; k < FB; k++) {
    if (pass) { /* misma fase: se escala el complejo */
      float g = f->tmag[k] > 1e-20f ? f->mag[k] / f->tmag[k] : 0.f;
      f->re[k] *= g;
      f->im[k] *= g;
    } else {
      f->re[k] = f->mag[k] * fcos(sp->oph[k]);
      f->im[k] = f->mag[k] * fsin(sp->oph[k]);
    }
  }
}

/* ---- RESONADOR */
static const float CHORDS[][RES_V] = {
  {0, 0, 0, 0},     /* UNÍSONO */
  {0, 12, -12, 24}, /* OCTAVAS */
  {0, 7, 12, 19},   /* QUINTAS */
  {0, 4, 7, 12},    /* MAYOR */
  {0, 3, 7, 12},    /* MENOR */
  {0, 5, 7, 12},    /* SUS4 */
  {0, 4, 7, 10},    /* SÉPTIMA */
  {0, 1, 2, 3},     /* CLUSTER */
  {0, 12, 19, 28},  /* ARMÓNICOS */
};

static inline float sclip(float x) {
  if (x > 1.5f) return 1.f;
  if (x < -1.5f) return -1.f;
  return x - (4.f / 27.f) * x * x * x;
}

static float comb_tick(GbFx *f, Comb *c, int ch, float x) {
  const GbFxParams *p = &f->p;
  float exc = sclip(x * f->rdrive) * f->rdnorm;
  float sum = 0.f;
  for (int v = 0; v < f->nv; v++) {
    c->d[v] += (f->dt[ch][v] - c->d[v]) * 0.002f;
    float fp = (float)c->w - c->d[v];
    if (fp < 0) fp += RES_BUF;
    int i0 = (int)fp, i1 = (i0 + 1) % RES_BUF;
    float t = fp - i0;
    float rd = c->buf[v][i0] * (1.f - t) + c->buf[v][i1] * t;
    c->lp[v] += (rd - c->lp[v]) * f->dcoef;
    c->buf[v][c->w] = sclip(exc + p->res_fb * c->lp[v]);
    sum += c->lp[v];
  }
  c->w = (c->w + 1) % RES_BUF;
  /* nivel: un peine con feedback g sube hasta 1/(1-g); se compensa a medias */
  return sum / sqrtf((float)f->nv) * (1.f - fabsf(p->res_fb) * 0.8f) * 1.5f;
}

void fx_set(GbFx *f, const GbFxParams *p) {
  f->p = *p;
  f->sm = 1.f - expf(-1.f / (0.01f * GB_SR));
  int hop = (int)(GB_SR / (p->rob_hz < 20.f ? 20.f : p->rob_hz));
  f->rob_hop = hop < 32 ? 32 : hop;
  f->dcoef = 1.f - expf(-2.f * PI_F * p->res_damp / GB_SR);
  f->ring_inc = p->ring_hz / GB_SR;
  f->dec = 1.f + p->decim * p->decim * 47.f; /* hasta 1 kHz de muestreo */
  f->rdrive = 1.f + p->res_drive * 8.f;
  f->rdnorm = 1.f / (1.f + p->res_drive * 2.f);
  int chord = p->res_chord < 0 ? 0 : p->res_chord > 8 ? 8 : p->res_chord;
  f->nv = chord == 0 ? 1 : RES_V;
  for (int c = 0; c < 2; c++) {
    float cents = c ? p->res_spread * 0.5f : -p->res_spread * 0.5f;
    for (int v = 0; v < f->nv; v++) {
      /* las voces se abren un poco entre sí además de entre canales */
      float hz = p->res_hz * powf(2.f, (CHORDS[chord][v] + cents * (1.f + 0.3f * v) / 100.f) / 12.f);
      float d = GB_SR / (hz < 20.f ? 20.f : hz);
      if (d > RES_BUF - 4) d = RES_BUF - 4;
      if (d < 2.f) d = 2.f;
      f->dt[c][v] = d;
      if (f->comb[c].d[v] <= 0.f) f->comb[c].d[v] = d;
    }
  }
}

void fx_tick(GbFx *f, float *l, float *r) {
  const GbFxParams *p = &f->p;
  float sm = f->sm;
  f->rob_mix_s += (p->rob_mix - f->rob_mix_s) * sm;
  f->sp_mix_s += (p->sp_mix - f->sp_mix_s) * sm;
  f->res_mix_s += (p->res_mix - f->res_mix_s) * sm;
  f->ring_mix_s += (p->ring_mix - f->ring_mix_s) * sm;
  float x[2] = {*l, *r};

  /* ROBOT */
  if (f->rob_mix_s > 0.0005f || p->rob_mix > 0.f) {
    if (stft_push(&f->rob, x, f->rob_hop, f->zr, f->zi))
      stereo_frame(f, p, &f->rob, robot_spec, (float)f->rob_hop / (0.375f * FN));
    float dry[2];
    stft_pull(&f->rob, x, dry);
    for (int c = 0; c < 2; c++) x[c] = dry[c] * (1.f - f->rob_mix_s) + x[c] * f->rob_mix_s;
  }
  /* anillo y diezmado (página ROBOT, cada uno con su propio nivel) */
  if (f->ring_mix_s > 0.0005f || p->ring_mix > 0.f) {
    float rm = sinf(2.f * PI_F * f->ring_ph);
    f->ring_ph += f->ring_inc;
    if (f->ring_ph >= 1.f) f->ring_ph -= 1.f;
    for (int c = 0; c < 2; c++) x[c] = x[c] * (1.f - f->ring_mix_s) + x[c] * rm * f->ring_mix_s;
  }
  if (p->decim > 0.001f) {
    f->dec_acc += 1.f;
    if (f->dec_acc >= f->dec) { f->dec_acc -= f->dec; f->dec_hold[0] = x[0]; f->dec_hold[1] = x[1]; }
    x[0] = f->dec_hold[0];
    x[1] = f->dec_hold[1];
  }

  /* ESPECTRAL */
  if (f->sp_mix_s > 0.0005f || p->sp_mix > 0.f) {
    if (stft_push(&f->sp, x, FN / 4, f->zr, f->zi))
      stereo_frame(f, p, &f->sp, spec_spec, (FN / 4) / (0.375f * FN));
    float dry[2];
    stft_pull(&f->sp, x, dry);
    for (int c = 0; c < 2; c++) x[c] = dry[c] * (1.f - f->sp_mix_s) + x[c] * f->sp_mix_s;
  }

  /* RESONADOR */
  if (f->res_mix_s > 0.0005f || p->res_mix > 0.f) {
    for (int c = 0; c < 2; c++) {
      float y = comb_tick(f, &f->comb[c], c, x[c]);
      x[c] = x[c] * (1.f - f->res_mix_s) + y * f->res_mix_s;
    }
  }
  *l = x[0];
  *r = x[1];
}

void fx_process(GbFx *f, const GbFxParams *p, float *lr, int n) {
  fx_set(f, p);
  for (int s = 0; s < n; s++) fx_tick(f, &lr[2 * s], &lr[2 * s + 1]);
}
