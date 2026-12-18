/* prueba offline del motor: procesa un WAV como si fuera la entrada en vivo.
 *   render in.wav out.wav SEGUNDOS [param=valor ...] [mod=fuente:param:cantidad] [joy=N:valor (0-3 ejes, 4-7 2.ª capa)]
 *          [grab@T] [stretch@T] [live@T] [freeze@T] [rec@T] [btnl_on@T btnl_off@T btnr_on@T btnr_off@T]
 *   fuentes: lfo1 lfo2 lfo3 jlx jly jrx jry btnl btnl_hold btnr btnr_hold env rnd; cantidad en % (-100..100); joy N = 0..3 (lx ly rx ry), valor -1..1
 * el WAV de entrada se repite si es más corto. también mide el tiempo de CPU. */
#include "../src/engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>


static float *load_wav(const char *path, int *frames) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  unsigned char h[12];
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return NULL; }
  int ch = 0, bits = 0, fmt = 0, sr = 0;
  float *out = NULL;
  for (;;) {
    unsigned char c[8];
    if (fread(c, 1, 8, f) != 8) break;
    unsigned sz = c[4] | c[5] << 8 | c[6] << 16 | (unsigned)c[7] << 24;
    if (!memcmp(c, "fmt ", 4)) {
      unsigned char b[64] = {0};
      fread(b, 1, sz < 64 ? sz : 64, f);
      if (sz > 64) fseek(f, sz - 64, SEEK_CUR);
      fmt = b[0] | b[1] << 8; ch = b[2] | b[3] << 8; sr = b[4] | b[5] << 8 | b[6] << 16; bits = b[14] | b[15] << 8;
      if (fmt == 0xFFFE) fmt = b[24] | b[25] << 8;
    } else if (!memcmp(c, "data", 4)) {
      int bps = bits / 8, n = sz / (bps * ch);
      unsigned char *raw = malloc(sz);
      fread(raw, 1, sz, f);
      out = malloc(sizeof(float) * 2 * n);
      for (int i = 0; i < n; i++)
        for (int k = 0; k < 2; k++) {
          int cc = k < ch ? k : 0;
          unsigned char *p = raw + (i * ch + cc) * bps;
          float v = 0;
          if (fmt == 3 && bits == 32) memcpy(&v, p, 4);
          else if (bits == 16) v = (short)(p[0] | p[1] << 8) / 32768.f;
          else if (bits == 24) v = ((int)(p[0] << 8 | p[1] << 16 | (unsigned)p[2] << 24) >> 8) / 8388608.f;
          out[2 * i + k] = v;
        }
      free(raw);
      *frames = n;
      break;
    } else fseek(f, sz + (sz & 1), SEEK_CUR);
  }
  fclose(f);
  if (sr && sr != GB_SR) fprintf(stderr, "aviso: %s está a %d Hz (el motor va a %d)\n", path, sr, GB_SR);
  return out;
}

static void put32(FILE *f, unsigned v) { fputc(v, f); fputc(v >> 8, f); fputc(v >> 16, f); fputc(v >> 24, f); }
static void put16(FILE *f, unsigned v) { fputc(v, f); fputc(v >> 8, f); }

static void save_wav(const char *path, const float *x, int n) {
  FILE *f = fopen(path, "wb");
  fwrite("RIFF", 1, 4, f); put32(f, 36 + n * 4); fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16); put16(f, 1); put16(f, 2); put32(f, GB_SR); put32(f, GB_SR * 4); put16(f, 4); put16(f, 16);
  fwrite("data", 1, 4, f); put32(f, n * 4);
  for (int i = 0; i < 2 * n; i++) {
    float v = x[i] < -1 ? -1 : x[i] > 1 ? 1 : x[i];
    put16(f, (unsigned)(short)lrintf(v * 32767));
  }
  fclose(f);
}

typedef struct { double t; char what[16]; int done; } Ev;

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "uso: render in.wav out.wav segundos [param=v] [accion@t]\n"); return 1; }
  int inn = 0;
  float *in = load_wav(argv[1], &inn);
  if (!in) { fprintf(stderr, "no puedo leer %s\n", argv[1]); return 1; }
  double secs = atof(argv[3]);
  static GbEngine e;
  if (gb_init(&e)) return 1;
  Ev ev[32]; int nev = 0;
  for (int i = 4; i < argc; i++) {
    char *eq = strchr(argv[i], '='), *at = strchr(argv[i], '@');
    if (eq) {
      *eq = 0;
      if (!strcmp(argv[i], "mod")) {
        char sk[16], pk[32];
        float amt;
        int sidx, pidx;
        if (sscanf(eq + 1, "%15[^:]:%31[^:]:%f", sk, pk, &amt) != 3 || (sidx = gb_src_by_key(sk)) < 0 ||
            (pidx = gb_param_by_key(pk)) < 0) { fprintf(stderr, "mod mal escrito: %s\n", eq + 1); return 1; }
        e.mod[sidx][pidx] = amt / 100.f;
        continue;
      }
      if (!strcmp(argv[i], "joy")) {
        int j; float v;
        if (sscanf(eq + 1, "%d:%f", &j, &v) != 2 || j < 0 || j > 7) { fprintf(stderr, "joy mal escrito\n"); return 1; }
        e.joy_in[j] = v;
        continue;
      }
      int k = gb_param_by_key(argv[i]);
      if (k < 0) { fprintf(stderr, "parámetro desconocido %s\n", argv[i]); return 1; }
      e.p[k] = (float)atof(eq + 1);
    } else if (at && nev < 32) {
      *at = 0;
      snprintf(ev[nev].what, 16, "%s", argv[i]);
      ev[nev].t = atof(at + 1); ev[nev].done = 0; nev++;
    }
  }
  int total = (int)(secs * GB_SR), bs = 256;
  float *out = calloc(2 * total + 2 * bs, sizeof(float));
  float *blk = malloc(sizeof(float) * 2 * bs);
  int ip = 0;
  clock_t c0 = clock();
  for (int pos = 0; pos < total; pos += bs) {
    for (int i = 0; i < nev; i++)
      if (!ev[i].done && pos >= ev[i].t * GB_SR) {
        ev[i].done = 1;
        if (!strcmp(ev[i].what, "grab")) { gb_grab(&e); gb_set_mode(&e, GB_MODE_STRETCH); }
        else if (!strcmp(ev[i].what, "btnl_on")) e.btn_in[0] = 1;
        else if (!strcmp(ev[i].what, "btnl_off")) e.btn_in[0] = 0;
        else if (!strcmp(ev[i].what, "btnr_on")) e.btn_in[1] = 1;
        else if (!strcmp(ev[i].what, "btnr_off")) e.btn_in[1] = 0;
        else if (!strcmp(ev[i].what, "btnl3_on")) e.btn_in[2] = 1;
        else if (!strcmp(ev[i].what, "btnl3_off")) e.btn_in[2] = 0;
        else if (!strcmp(ev[i].what, "btnr3_on")) e.btn_in[3] = 1;
        else if (!strcmp(ev[i].what, "btnr3_off")) e.btn_in[3] = 0;
        else if (!strcmp(ev[i].what, "stretch")) gb_set_mode(&e, GB_MODE_STRETCH);
        else if (!strcmp(ev[i].what, "live")) gb_set_mode(&e, GB_MODE_LIVE);
        else if (!strcmp(ev[i].what, "freeze")) gb_toggle_freeze(&e);
        else if (!strcmp(ev[i].what, "rec")) gb_toggle_rec(&e);
      }
    for (int i = 0; i < bs; i++) {
      blk[2 * i] = in[2 * ip]; blk[2 * i + 1] = in[2 * ip + 1];
      if (++ip >= inn) ip = 0;
    }
    gb_process(&e, blk, out + 2 * pos, bs);
  }
  double cpu = (double)(clock() - c0) / CLOCKS_PER_SEC;
  double rms = 0, pk = 0;
  for (int i = 0; i < 2 * total; i++) { rms += out[i] * out[i]; if (fabs(out[i]) > pk) pk = fabs(out[i]); }
  rms = sqrt(rms / (2 * total));
  printf("%s: %.1f s, rms %.3f, pico %.3f, cpu %.3f s (%.1f%% de tiempo real), granos al final %d\n",
         argv[2], secs, rms, pk, cpu, 100 * cpu / secs, e.active_grains);
  save_wav(argv[2], out, total);
  gb_free(&e);
  return 0;
}
