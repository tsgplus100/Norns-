/* GRANUBRICK: efectos de timbre (ROBOT, ESPECTRAL, RESONADOR).
 * Independientes entre sí; cada uno con su mezcla. Los parámetros llegan ya modulados. */
#pragma once

typedef struct GbFx GbFx;

typedef struct {
  /* ROBOT: robotizador por FFT (fase a cero = voz de robot a TONO Hz) + anillo + diezmado */
  float rob_mix, rob_hz, rob_chaos, rob_form;   /* 0..1, Hz, 0..1, semitonos */
  float ring_hz, ring_mix, decim;               /* Hz, 0..1, 0..1 */
  /* ESPECTRAL: congelar, difuminar, desplazar, estirar, limpiar, inclinar */
  float sp_mix, sp_freeze, sp_blur, sp_shift;   /* 0..1, 0..1, 0..1, Hz */
  float sp_stretch, sp_gate, sp_tilt;           /* -1..1, 0..1, dB/octava */
  /* RESONADOR: banco de 4 peines afinados a un acorde */
  float res_mix, res_hz, res_fb, res_damp;      /* 0..1, Hz, -0.99..0.99, Hz */
  float res_spread, res_drive;                  /* cents, 0..1 */
  int res_chord;
} GbFxParams;

GbFx *fx_new(void);
void fx_free(GbFx *fx);
/* fija los parámetros (una vez por bloque de control) */
void fx_set(GbFx *fx, const GbFxParams *p);
/* procesa una muestra estéreo, en el sitio */
void fx_tick(GbFx *fx, float *l, float *r);
/* comodidad: n muestras intercaladas (fx_set + fx_tick) */
void fx_process(GbFx *fx, const GbFxParams *p, float *lr, int n);
