/* GRANUBRICK: motor granular / timestretch para entrada en vivo.
 * Sin dependencias: lo usan la app (main.c) y la prueba offline (tools/render.c). */
#pragma once
#include <stdint.h>

#define GB_SR          48000
#define GB_RING_BITS   19                  /* 2^19 muestras = 10,9 s de entrada en vivo */
#define GB_RING_LEN    (1 << GB_RING_BITS)
#define GB_RING_MASK   (GB_RING_LEN - 1)
#define GB_LOOP_MAX    (GB_SR * 30)        /* captura para STRETCH: hasta 30 s */
#define GB_MAX_GRAINS  96

enum { GB_MODE_LIVE = 0, GB_MODE_STRETCH = 1 };

enum {
  /* GRANO */
  P_SIZE, P_DENS, P_JITTER, P_SHAPE,
  /* TONO */
  P_PITCH, P_PRND, P_REV, P_PAN,
  /* TIEMPO */
  P_DELAY, P_SPRAY, P_SPEED, P_GRAB,
  /* MEZCLA */
  P_FEEDBACK, P_CUTOFF, P_RESO, P_MIX,
  /* AUDIO */
  P_INGAIN, P_VOL,
  P_COUNT
};

enum { CURVE_LIN = 0, CURVE_EXP = 1 };

typedef struct {
  const char *name;
  const char *unit;   /* "ms" "x" "%" "st" "Hz" "s" "dB" */
  float min, max, def, step;
  int curve;
} GbParamInfo;

extern const GbParamInfo GB_PARAMS[P_COUNT];

typedef struct {
  int active;
  int src;            /* 0 anillo en vivo, 1 bucle capturado */
  double pos, inc;    /* posición de lectura y avance (negativo = reversa) */
  int len, age;
  float gl, gr, amp, shape;
} GbGrain;

typedef struct {        /* lo que ve la pantalla */
  float pos;            /* 0..1 dentro del buffer que se dibuja */
  float env;            /* envolvente actual 0..1 */
  int src;
} GbGrainView;

typedef struct {
  float p[P_COUNT];
  int mode;
  int freeze;

  float *ring_l, *ring_r;
  uint32_t wpos;

  float *loop_l, *loop_r;   /* bucle activo */
  float *rec_l, *rec_r;     /* bucle que se está grabando */
  int loop_len;
  int rec_len;
  int recording;
  double playhead;

  GbGrain g[GB_MAX_GRAINS];
  double next_grain;
  uint32_t rng;

  float svf_ic1[2], svf_ic2[2];
  float fb_l, fb_r;
  float in_peak, out_peak;
  int active_grains;
  /* suavizado de parámetros por muestra */
  float mix_s, vol_s, ingain_s;
} GbEngine;

int  gb_init(GbEngine *e);
void gb_free(GbEngine *e);
void gb_reset_params(GbEngine *e);
/* in y out: estéreo intercalado, float, n frames (in puede ser NULL = silencio) */
void gb_process(GbEngine *e, const float *in, float *out, int n);

/* comandos (llamar con el audio bloqueado) */
void gb_set_mode(GbEngine *e, int mode);   /* al pasar a STRETCH sin bucle, captura los últimos P_GRAB s */
void gb_toggle_rec(GbEngine *e);           /* graba/para un bucle nuevo para STRETCH */
void gb_grab(GbEngine *e);                 /* copia los últimos P_GRAB s del anillo al bucle */
void gb_toggle_freeze(GbEngine *e);

void gb_nudge(GbEngine *e, int id, int dir, int fine);
void gb_format(const GbEngine *e, int id, char *buf, int len);
float gb_norm(const GbEngine *e, int id);   /* 0..1 para dibujar la barra */

/* para la pantalla (llamar con el audio bloqueado) */
int gb_grain_view(const GbEngine *e, GbGrainView *v, int max);
