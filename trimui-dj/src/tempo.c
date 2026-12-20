// TORNA - detector de tempo, fase y golpe 1
//
// 1. Flujo espectral (estilo "SuperFlux") sobre el audio a 1/4 de la frecuencia:
//    resalta los ataques (bombo, caja) e ignora subidas lentas como el bombeo
//    de un pad con sidechain.
// 2. Tempo: autocorrelación de los ataques, sumando 1, 2, 3 y 4 golpes, solo
//    dentro del rango elegido (así no hay dudas de mitad/doble).
// 3. Ajuste fino de tempo y fase con un peine sobre todo el tema.
// 4. Fase al milisegundo: promedio de la envolvente alrededor de cada golpe.
// 5. Golpe 1: los cambios de armonía/bajo caen al empezar el compás, y los
//    temas suelen arrancar en un golpe 1.

#include "torna.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

float bpm_range_lo = 88;  // rango de búsqueda: [lo, 2*lo)

#define FN 512           // tamaño de la FFT (sobre audio a 1/4)
#define FH 64            // salto entre ventanas
#define NBANDS 12

// FFT compleja in situ (radix 2)
static void fft(float *re, float *im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float ang = -2.0f * (float)M_PI / len;
    float wr = cosf(ang), wi = sinf(ang);
    for (int i = 0; i < n; i += len) {
      float cr = 1, ci = 0;
      for (int k = 0; k < len / 2; k++) {
        int a = i + k, b = a + len / 2;
        float xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
        re[b] = re[a] - xr; im[b] = im[a] - xi;
        re[a] += xr; im[a] += xi;
        float t = cr * wr - ci * wi;
        ci = cr * wi + ci * wr;
        cr = t;
      }
    }
  }
}

// valor interpolado de un arreglo en una posición fraccionaria
static float lerp_at(const float *a, int n, double x) {
  if (x < 0 || x >= n - 1) return 0;
  int i = (int)x;
  float f = (float)(x - i);
  return a[i] * (1 - f) + a[i + 1] * f;
}

static double comb(const float *on, int n, double P, double ph) {
  double s = 0;
  int c = 0;
  for (double x = ph; x < n - 1; x += P, c++) s += lerp_at(on, n, x);
  return c ? s / c : 0;
}

// quita la media local y deja solo lo que sobresale
static void detrend(float *on, int n, int w) {
  float *m = malloc(n * sizeof(float));
  if (!m) return;
  double acc = 0;
  for (int i = 0; i < n + w; i++) {
    if (i < n) acc += on[i];
    if (i - 2 * w - 1 >= 0 && i - 2 * w - 1 < n) acc -= on[i - 2 * w - 1];
    int c = i - w;
    if (c >= 0 && c < n) {
      int lo = c - w < 0 ? 0 : c - w, hi = c + w >= n ? n - 1 : c + w;
      m[c] = (float)(acc / (hi - lo + 1));
    }
  }
  for (int i = 0; i < n; i++) {
    float v = on[i] - m[i];
    on[i] = v > 0 ? v : 0;
  }
  free(m);
}

void tempo_detect(const Track *t, float *out_bpm, double *out_first) {
  *out_bpm = 0;
  *out_first = 0;
  const int dec = 4;
  double fs = (double)t->srate / dec;            // ~11 kHz
  double fps = fs / FH;                          // ventanas por segundo (~172)
  int64_t maxf = (int64_t)(300.0 * t->srate);    // como mucho 5 minutos
  int64_t nfr = t->frames < maxf ? t->frames : maxf;
  int nd = (int)(nfr / dec);
  int nf = nd > FN ? (nd - FN) / FH + 1 : 0;
  if (nf < 400) return;

  // audio mono a 1/4 (promedio de 4 muestras), normalizado
  float *x = malloc(nd * sizeof(float));
  float *on = calloc(nf, sizeof(float)), *onl = calloc(nf, sizeof(float));
  float *bands = calloc((size_t)nf * NBANDS, sizeof(float));
  float *prev2 = calloc(FN / 2, sizeof(float)), *prev1 = calloc(FN / 2, sizeof(float)), *cur = calloc(FN / 2, sizeof(float));
  if (!x || !on || !onl || !bands || !prev2 || !prev1 || !cur) goto out;
  {
    float pk = 1e-6f;
    for (int i = 0; i < nd; i++) {
      int64_t s = (int64_t)i * dec;
      int acc = 0;
      for (int k = 0; k < dec; k++) acc += t->pcm[(s + k) * 2] + t->pcm[(s + k) * 2 + 1];
      x[i] = acc / (2.0f * dec * 32768.0f);
      if (fabsf(x[i]) > pk) pk = fabsf(x[i]);
    }
    for (int i = 0; i < nd; i++) x[i] /= pk;
  }

  // límites de las bandas (bins de ~21.5 Hz): logarítmicas de 40 Hz a 5 kHz
  int bedge[NBANDS + 1];
  for (int b = 0; b <= NBANDS; b++) {
    double f = 40.0 * pow(5000.0 / 40.0, (double)b / NBANDS);
    int k = (int)(f * FN / fs + 0.5);
    if (k < 1) k = 1;
    if (k > FN / 2 - 1) k = FN / 2 - 1;
    bedge[b] = k;
  }
  int klow = (int)(150.0 * FN / fs + 0.5);  // graves: bombo
  if (klow < 2) klow = 2;

  {
    float win[FN], re[FN], im[FN];
    for (int i = 0; i < FN; i++) win[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / FN);
    for (int f = 0; f < nf; f++) {
      const float *src = x + (size_t)f * FH;
      for (int i = 0; i < FN; i++) { re[i] = src[i] * win[i]; im[i] = 0; }
      fft(re, im, FN);
      for (int k = 0; k < FN / 2; k++) cur[k] = logf(1 + 30.0f * sqrtf(re[k] * re[k] + im[k] * im[k]));
      // flujo: comparado con el máximo vecino de hace 2 ventanas
      float fa = 0, fl = 0;
      if (f >= 2) {
        for (int k = 1; k < FN / 2 - 1; k++) {
          float m = prev2[k];
          if (prev2[k - 1] > m) m = prev2[k - 1];
          if (prev2[k + 1] > m) m = prev2[k + 1];
          float d = cur[k] - m;
          if (d > 0) {
            fa += d;
            if (k <= klow) fl += d;
          }
        }
      }
      on[f] = fa;
      onl[f] = fl;
      float *bd = bands + (size_t)f * NBANDS;
      for (int b = 0; b < NBANDS; b++) {
        float s = 0;
        for (int k = bedge[b]; k < bedge[b + 1] || k == bedge[b]; k++) s += cur[k];
        bd[b] = s / (bedge[b + 1] - bedge[b] > 0 ? bedge[b + 1] - bedge[b] : 1);
      }
      float *tmp = prev2; prev2 = prev1; prev1 = cur; cur = tmp;
    }
  }
  detrend(on, nf, (int)(0.15 * fps));
  detrend(onl, nf, (int)(0.15 * fps));
  {
    // mezcla: todo el espectro + graves (normalizados por su media)
    double ma = 0, ml = 0;
    for (int i = 0; i < nf; i++) { ma += on[i]; ml += onl[i]; }
    ma = ma / nf + 1e-9;
    ml = ml / nf + 1e-9;
    for (int i = 0; i < nf; i++) {
      onl[i] = (float)(onl[i] / ml);
      on[i] = (float)(on[i] / ma) + onl[i];
    }
  }

  // --- tempo: autocorrelación dentro del rango ---
  double lo = bpm_range_lo, hi = 2 * bpm_range_lo;
  int maxlag = (int)(4 * 60.0 / lo * fps) + 3;
  if (maxlag > nf / 2) maxlag = nf / 2;
  float *ac = calloc(maxlag + 1, sizeof(float));
  if (!ac) goto out;
  {
    double m = 0;
    for (int i = 0; i < nf; i++) m += on[i];
    m /= nf;
    for (int L = 1; L <= maxlag; L++) {
      double s = 0;
      for (int i = 0; i + L < nf; i++) s += (on[i] - m) * (on[i + L] - m);
      ac[L] = (float)(s / (nf - L));
    }
  }
  double best = -1e30, cbpm = 0;
  for (double b = lo; b < hi; b += 0.05) {
    double L = 60.0 / b * fps, s = 0;
    for (int k = 1; k <= 4; k++) s += lerp_at(ac, maxlag + 1, k * L);
    if (s > best) { best = s; cbpm = b; }
  }
  free(ac);
  if (cbpm <= 0) goto out;

  // --- ajuste fino: tempo y fase con un peine sobre todo el tema ---
  double fbpm = cbpm, fph = 0, bs = -1;
  for (int pass = 0; pass < 2; pass++) {
    double span = pass ? 0.06 : 0.6, step = pass ? 0.002 : 0.02, c0 = fbpm;
    for (double b = c0 - span; b <= c0 + span + 1e-9; b += step) {
      double P = 60.0 / b * fps;
      for (double ph = 0; ph < P; ph += pass ? 0.25 : 1.0) {
        double s = comb(on, nf, P, ph);
        if (s > bs) { bs = s; fbpm = b; fph = ph; }
      }
    }
  }
  {
    // un tempo casi entero suele ser el real
    double r = floor(fbpm + 0.5);
    if (fabs(fbpm - r) < 0.05) {
      double P = 60.0 / r * fps, b2 = -1, ph2 = 0;
      for (double ph = 0; ph < P; ph += 0.25) {
        double s = comb(on, nf, P, ph);
        if (s > b2) { b2 = s; ph2 = ph; }
      }
      if (b2 > 0.97 * bs) { fbpm = r; fph = ph2; }
    }
  }
  double P = 60.0 / fbpm * fps;           // golpe en ventanas
  double beat = 60.0 * t->srate / fbpm;   // golpe en muestras

  // centro de la ventana FFT -> muestras
  double first = (fph * FH + FN / 2.0) * dec;

  // --- fase al milisegundo ---
  // El peine ya deja el golpe a pocos ms. Aquí se promedia, alrededor de cada
  // golpe, la energía del ataque (la señal derivada: el "click" del golpe, sin
  // la oscilación de los graves) y se busca dónde empieza a subir.
  {
    const int ms = t->srate / 1000;
    enum { PRE = 40, POST = 40, W = PRE + POST, SRCH = 25 };
    double avg[W];
    memset(avg, 0, sizeof avg);
    int used = 0;
    double thr = 0;
    {
      int nb = 0;
      for (double fx = fph; fx < nf - 1; fx += P) { thr += lerp_at(on, nf, fx); nb++; }
      thr = nb ? 0.6 * thr / nb : 0;  // solo golpes con ataque claro
    }
    for (double fx = fph; fx < nf - 1; fx += P) {
      if (lerp_at(on, nf, fx) < thr) continue;
      int64_t c = (int64_t)(first + (fx - fph) * FH * dec);
      if (c - PRE * ms - 1 < 0 || c + POST * ms >= t->frames) continue;
      for (int w = 0; w < W; w++) {
        int64_t s0 = c + (int64_t)(w - PRE) * ms;
        double e = 0;
        int pv = t->pcm[(s0 - 1) * 2] + t->pcm[(s0 - 1) * 2 + 1];
        for (int k = 0; k < ms; k++) {
          int v = t->pcm[(s0 + k) * 2] + t->pcm[(s0 + k) * 2 + 1];
          double d = v - pv;
          e += d * d;
          pv = v;
        }
        avg[w] += e;
      }
      used++;
    }
    if (used >= 4) {
      double sm[W];
      for (int w = 0; w < W; w++)
        sm[w] = (avg[w > 0 ? w - 1 : 0] + 2 * avg[w] + avg[w < W - 1 ? w + 1 : W - 1]) / 4;
      int pk = PRE;
      for (int w = PRE - SRCH; w <= PRE + SRCH; w++)
        if (sm[w] > sm[pk]) pk = w;
      double base = sm[pk];
      for (int w = PRE - SRCH - 10; w <= pk; w++)
        if (sm[w] < base) base = sm[w];
      double th = base + 0.3 * (sm[pk] - base);
      int st = pk;
      while (st > PRE - SRCH - 10 && sm[st - 1] > th) st--;
      if (getenv("TORNA_TDBG")) fprintf(stderr, "peine %.4f  ataque %+d ms (pico %+d)\n", first / t->srate, st - PRE, pk - PRE);
      if (sm[pk] > 2 * base) first += (double)(st - PRE) * ms;
    }
  }

  // --- golpe 1 del compás ---
  {
    int nbt = (int)((nf - fph) / P);
    double score[4] = {0, 0, 0, 0};
    if (nbt > 16) {
      float *be = calloc((size_t)nbt * NBANDS, sizeof(float));
      float *bon = calloc(nbt, sizeof(float));
      if (be && bon) {
        for (int b = 0; b < nbt; b++) {
          int f0 = (int)(fph + b * P), f1 = (int)(fph + (b + 1) * P);
          if (f1 > nf) f1 = nf;
          for (int f = f0; f < f1; f++)
            for (int k = 0; k < NBANDS; k++) be[b * NBANDS + k] += bands[(size_t)f * NBANDS + k];
          for (int k = 0; k < NBANDS; k++) be[b * NBANDS + k] /= (f1 > f0 ? f1 - f0 : 1);
          bon[b] = lerp_at(onl, nf, fph + b * P);
        }
        // cambio de timbre/armonía entre el golpe anterior y este
        double nov[4] = {0, 0, 0, 0}, kk[4] = {0, 0, 0, 0}, nt = 1e-9, kt = 1e-9;
        for (int b = 1; b < nbt; b++) {
          double d = 0;
          for (int k = 0; k < NBANDS; k++) {
            double v = be[b * NBANDS + k] - be[(b - 1) * NBANDS + k];
            d += v > 0 ? v : -v;
          }
          nov[b % 4] += d;
          nt += d;
          kk[b % 4] += bon[b];
          kt += bon[b];
        }
        // primer golpe con sonido: los temas suelen empezar en el 1
        int firstb = -1;
        {
          double mean = 0;
          for (int b = 0; b < nbt; b++)
            for (int k = 0; k < NBANDS; k++) mean += be[b * NBANDS + k];
          mean /= nbt;
          for (int b = 0; b < nbt && firstb < 0; b++) {
            double e = 0;
            for (int k = 0; k < NBANDS; k++) e += be[b * NBANDS + k];
            if (e > 0.5 * mean) firstb = b;
          }
        }
        for (int m = 0; m < 4; m++) {
          score[m] = 4 * (nov[m] / nt - 0.25) * 4 + 4 * (kk[m] / kt - 0.25);
          if (firstb >= 0 && firstb % 4 == m) score[m] += 0.6;
        }
      }
      free(be);
      free(bon);
    }
    int bm = 0;
    for (int m = 1; m < 4; m++)
      if (score[m] > score[bm]) bm = m;
    first += bm * beat;
  }

  first = fmod(first, 4 * beat);
  if (first < 0) first += 4 * beat;
  *out_bpm = (float)fbpm;
  *out_first = first;
out:
  free(x); free(on); free(onl); free(bands); free(prev2); free(prev1); free(cur);
}
