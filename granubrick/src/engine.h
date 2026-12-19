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
#define GB_DLY_MAX     (GB_SR * 2 + 8)     /* delay: hasta 2 s */
#define GB_REV_LINES   8
#define GB_LIVE_ONSETS 256
#define GB_LOOP_ONSETS 2048

enum { GB_MODE_LIVE = 0, GB_MODE_STRETCH = 1 };

enum {
  /* GRANO */
  P_SIZE, P_SIZE_RND, P_DENS, P_JITTER, P_GRAIN_PROB,
  /* FORMA */
  P_ATTACK, P_RELEASE, P_CURVE, P_REV,
  /* SCAN */
  P_SCAN, P_WINDOW, P_SPRAY, P_ONSET, P_DELAY,
  /* STRETCH */
  P_MODE, P_SPEED, P_FREEZE, P_INERTIA, P_GRAB,
  /* TONO */
  P_PITCH, P_SCALE, P_PITCH_PROB, P_RANGE, P_GLISS,
  /* TONO 2 */
  P_DRIFT, P_PITCH_DIST, P_DETUNE, P_PRND,
  /* COLOR */
  P_GFILT, P_GFILT_RES, P_CRUSH, P_CRUSH_AMT, P_DRIVE,
  /* ROBOT */
  P_ROB_MIX, P_ROB_HZ, P_ROB_CHAOS, P_ROB_FORM, P_RING_HZ, P_RING_MIX, P_DECIM,
  /* ESPECTRAL */
  P_SP_MIX, P_SP_FREEZE, P_SP_BLUR, P_SP_SHIFT, P_SP_STRETCH, P_SP_GATE, P_SP_TILT, P_FX_POS,
  /* RESONADOR */
  P_RES_MIX, P_RES_HZ, P_RES_CHORD, P_RES_FB, P_RES_DAMP, P_RES_SPREAD, P_RES_DRIVE,
  /* MEZCLA */
  P_MIX, P_FEEDBACK, P_CUTOFF, P_RESO,
  /* ESTÉREO */
  P_PAN, P_PAN_ALT, P_WIDTH, P_ROTATE, P_BASS_MONO,
  /* MOTION */
  P_MOT_PATH, P_MOT_RATE, P_MOT_DEPTH, P_MOT_SPACE,
  /* DELAY */
  P_DLY_TIME, P_DLY_FB, P_DLY_TONE, P_DLY_PP, P_DLY_MIX,
  /* REVERB */
  P_REV_MIX, P_REV_DECAY, P_REV_DAMP, P_REV_FREEZE, P_REV_MOD,
  /* LFO 1..3 (forma, velocidad, nivel, simetría, reinicio) */
  P_L1_SHAPE, P_L1_RATE, P_L1_LEVEL, P_L1_SYM, P_L1_RETRIG,
  P_L2_SHAPE, P_L2_RATE, P_L2_LEVEL, P_L2_SYM, P_L2_RETRIG,
  P_L3_SHAPE, P_L3_RATE, P_L3_LEVEL, P_L3_SYM, P_L3_RETRIG,
  /* MORPH */
  P_MORPH_A, P_MORPH_B, P_MORPH,
  /* ENTRADA */
  P_INGAIN, P_GATE, P_VOL,
  /* SISTEMA */
  P_JOYL_MODE, P_JOYR_MODE, P_JOY_SMOOTH, P_BTN_RAMP, P_PAGE_BTNS,
  P_COUNT
};
#define P_LFO_BASE(i) (P_L1_SHAPE + 5 * (i))

/* fuentes de modulación */
/* joysticks: 4 ejes normales + 4 de la 2.ª capa (mientras se mantiene SELECT/START).
 * botones: L, R, L3 y R3 (clic de los sticks), cada uno momentáneo y HOLD, seguidos */
enum { S_LFO1, S_LFO2, S_LFO3, S_JLX, S_JLY, S_JRX, S_JRY, S_J2LX, S_J2LY, S_J2RX, S_J2RY,
       S_BTNL, S_BTNL_HOLD, S_BTNR, S_BTNR_HOLD, S_BTNL3, S_BTNL3_HOLD, S_BTNR3, S_BTNR3_HOLD,
       S_ENV, S_RND, GB_NSRC };
#define GB_NBTN 4
extern const char *GB_SRC_NAMES[GB_NSRC];
extern const char *GB_SRC_KEYS[GB_NSRC];

enum { LFO_SINE, LFO_TRI, LFO_SAWUP, LFO_SAWDN, LFO_SQUARE, LFO_SH, LFO_SMOOTH, LFO_NSHAPES };
enum { RT_FREE, RT_GRAB, RT_BTNL, RT_BTNR, RT_FREEZE };
enum { SC_OCT, SC_FIFTH, SC_HARM, SC_SUBHARM, SC_PENTA, SC_MAJOR, SC_MINOR, SC_DORIAN, SC_WHOLE, SC_CUSTOM, SC_COUNT };
enum { MP_PENDULUM, MP_CIRCLE, MP_EIGHT, MP_SPIRAL, MP_RANDOM, MP_COUNT };

enum { CURVE_LIN = 0, CURVE_EXP = 1, CURVE_ENUM = 2 };
#define F_NOMOD 1   /* no se puede modular */
#define F_SYS   2   /* ajuste del sistema: no va en las memorias ni en el morph */

typedef struct {
  const char *name;
  const char *key;    /* nombre en granubrick.cfg, en las memorias y en tools/render */
  const char *unit;   /* "ms" "x" "%" "st" "ct" "Hz" "s" "dB" "deg" "bi" o "" en las listas */
  float min, max, def, step;
  int curve;
  int flags;
  const char *const *labels;  /* para CURVE_ENUM */
} GbParamInfo;

extern const GbParamInfo GB_PARAMS[P_COUNT];

typedef struct {
  int active;
  int src;            /* 0 anillo en vivo, 1 bucle capturado */
  double pos, inc;    /* posición de lectura y avance (negativo = reversa) */
  double inc_mul;     /* glissando: inc se multiplica por esto mientras glide > 0 */
  int glide;
  int len, age, att, rel, curve;
  float inv_att, inv_rel;
  float gl, gr, amp;
  /* filtro paso banda propio */
  int filt;
  float fa1, fa2, fa3, fk, ic1[2], ic2[2];
  /* crush */
  int crush, decim;
  float qscale, hold_l, hold_r;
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
  float src[GB_NSRC];             /* salida actual de cada fuente (LFO y joysticks -1..1; botones, envolvente 0..1) */
  float joy_in[8];                /* joysticks (4 ejes + 4 de la 2.ª capa), de la interfaz, -1..1 */
  int btn_in[GB_NBTN];            /* L, R, L3, R3 pulsados, de la interfaz */
  int btn_prev[GB_NBTN], btn_hold[GB_NBTN];
  double lfo_ph[3];
  float lfo_prev[3], lfo_next[3];

  /* escala propia (de granubrick.cfg: escala 0 3 7 10) */
  float custom_scale[12];
  int custom_n;
  float walk_semi;
  double walk_acc;

  int mode;
  int freeze;               /* FREEZE al 100 %: todo quieto */
  float brake;              /* FREEZE 0..1: freno del cabezal */
  float freeze_prev;        /* valor al que vuelve el botón A */
  double live_lag;          /* LIVE: cuánto se ha quedado atrás el cabezal por el freno (muestras) */
  float speed_s;

  float *ring_l, *ring_r;
  uint32_t wpos;

  float *loop_l, *loop_r;   /* bucle activo */
  float *rec_l, *rec_r;     /* bucle que se está grabando */
  int loop_len;
  int rec_len;
  int recording;
  double playhead;

  /* transitorios */
  uint32_t live_on[GB_LIVE_ONSETS];
  int live_on_i;
  float det_acc, det_avg;
  int det_n, det_gap;
  int loop_on[GB_LOOP_ONSETS];
  int loop_on_n;

  GbGrain g[GB_MAX_GRAINS];
  double next_grain;
  uint32_t rng;

  float env, gate_open;
  int gate_hold;

  float svf_ic1[2], svf_ic2[2];
  float fb_l, fb_r;
  float bass_lp;
  /* motion */
  double mot_ph;
  float mot_x, mot_z, mot_rx[2], mot_rz[2];
  float mot_lp[2];
  float haas[2][64];
  int haas_i;
  /* delay */
  float *dly_l, *dly_r;
  struct GbFx *fx;                /* ROBOT, ESPECTRAL, RESONADOR (fx.c) */
  int fx_hold;                    /* muestras que siguen activos tras apagarlos (colas) */
  int dly_w;
  float dly_t, dly_lp[2];
  /* reverb */
  float *rev_buf[GB_REV_LINES];
  int rev_len[GB_REV_LINES], rev_wi[GB_REV_LINES];
  float rev_lp[GB_REV_LINES];
  double rev_ph;
  float ap_buf[4][512];
  int ap_len[4], ap_i[4];

  float in_peak, out_peak;
  int active_grains;
  int grab_event;
  float mix_s, vol_s, ingain_s, rev_mix_s, dly_mix_s;   /* suavizado por muestra */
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
int gb_src_unipolar(int s);

/* para la pantalla (llamar con el audio bloqueado) */
int gb_grain_view(const GbEngine *e, GbGrainView *v, int max);
float gb_read_pos(const GbEngine *e);  /* centro de lectura actual, 0..1 en lo que se dibuja */
