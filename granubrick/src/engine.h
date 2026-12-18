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
#define GB_CTRL        32                  /* la modulación se calcula cada 32 muestras (0,67 ms) */

enum { GB_MODE_LIVE = 0, GB_MODE_STRETCH = 1 };

enum {
  /* GRANO */
  P_SIZE, P_DENS, P_JITTER, P_SPRAY,
  /* FORMA */
  P_ATTACK, P_RELEASE, P_PAN, P_REV,
  /* SCAN */
  P_SCAN, P_SPEED, P_DELAY, P_GRAB,
  /* TONO */
  P_PITCH, P_PRND, P_CUTOFF, P_RESO,
  /* MEZCLA */
  P_FEEDBACK, P_MIX, P_INGAIN, P_VOL,
  /* LFO 1..3 (cada uno: forma, velocidad, nivel, simetría) */
  P_L1_SHAPE, P_L1_RATE, P_L1_LEVEL, P_L1_SYM,
  P_L2_SHAPE, P_L2_RATE, P_L2_LEVEL, P_L2_SYM,
  P_L3_SHAPE, P_L3_RATE, P_L3_LEVEL, P_L3_SYM,
  /* SISTEMA (joysticks) */
  P_JOYL_MODE, P_JOYR_MODE, P_JOY_SMOOTH,
  P_COUNT
};
#define P_LFO_BASE(i) (P_L1_SHAPE + 4 * (i))

/* fuentes de modulación */
enum { S_LFO1, S_LFO2, S_LFO3, S_JLX, S_JLY, S_JRX, S_JRY, GB_NSRC };
extern const char *GB_SRC_NAMES[GB_NSRC];
extern const char *GB_SRC_KEYS[GB_NSRC];

enum { LFO_SINE, LFO_TRI, LFO_SAWUP, LFO_SAWDN, LFO_SQUARE, LFO_SH, LFO_SMOOTH, LFO_NSHAPES };

enum { CURVE_LIN = 0, CURVE_EXP = 1, CURVE_ENUM = 2 };
#define F_NOMOD 1  /* no se puede modular */

typedef struct {
  const char *name;
  const char *key;    /* nombre en granubrick.cfg y en tools/render */
  const char *unit;   /* "ms" "x" "%" "st" "Hz" "s" "dB" "lfo" "joy" */
  float min, max, def, step;
  int curve;
  int flags;
} GbParamInfo;

extern const GbParamInfo GB_PARAMS[P_COUNT];

typedef struct {
  int active;
  int src;            /* 0 anillo en vivo, 1 bucle capturado */
  double pos, inc;    /* posición de lectura y avance (negativo = reversa) */
  int len, age, att, rel;
  float inv_att, inv_rel;
  float gl, gr, amp;
} GbGrain;

typedef struct {        /* lo que ve la pantalla */
  float pos;            /* 0..1 dentro del buffer que se dibuja */
  float env;            /* envolvente actual 0..1 */
  int src;
} GbGrainView;

typedef struct {
  float p[P_COUNT];               /* valores que pone el usuario */
  float m[P_COUNT];               /* valores efectivos, ya modulados */
  float mod[GB_NSRC][P_COUNT];    /* matriz: cantidad -1..1 de cada fuente en cada destino */
  float src[GB_NSRC];             /* salida actual de cada fuente, -1..1 */
  float joy_in[4];                /* posición de los joysticks que da la interfaz, -1..1 */
  double lfo_ph[3];
  float lfo_prev[3], lfo_next[3];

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
  float mix_s, vol_s, ingain_s;   /* suavizado por muestra */
} GbEngine;

int  gb_init(GbEngine *e);
void gb_free(GbEngine *e);
void gb_reset_params(GbEngine *e);
void gb_clear_mod(GbEngine *e);
/* in y out: estéreo intercalado, float, n frames (in puede ser NULL = silencio) */
void gb_process(GbEngine *e, const float *in, float *out, int n);

/* comandos (llamar con el audio bloqueado) */
void gb_set_mode(GbEngine *e, int mode);   /* al pasar a STRETCH sin bucle, captura los últimos P_GRAB s */
void gb_toggle_rec(GbEngine *e);           /* graba/para un bucle nuevo para STRETCH */
void gb_grab(GbEngine *e);                 /* copia los últimos P_GRAB s del anillo al bucle */
void gb_toggle_freeze(GbEngine *e);

void gb_nudge(GbEngine *e, int id, int dir, int fine);
void gb_format(const GbEngine *e, int id, char *buf, int len);
void gb_format_value(int id, float v, char *buf, int len);
float gb_norm(int id, float v);     /* 0..1 para dibujar la barra */
int gb_param_by_key(const char *key);
int gb_src_by_key(const char *key);
int gb_is_modulated(const GbEngine *e, int id);

/* para la pantalla (llamar con el audio bloqueado) */
int gb_grain_view(const GbEngine *e, GbGrainView *v, int max);
float gb_read_pos(const GbEngine *e);  /* centro de lectura actual, 0..1 en lo que se dibuja */
