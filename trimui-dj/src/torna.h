// TORNA - reproductor de DJ de dos decks para la Trimui Brick (Knulli)
// encabezado compartido entre el motor de audio, la interfaz y main.

#ifndef TORNA_H
#define TORNA_H

#include <stdint.h>
#include <SDL.h>

#define TORNA_VERSION "1.0"

#define SCREEN_W 1024
#define SCREEN_H 768

// la forma de onda se guarda con un punto cada WF_HOP cuadros de audio
#define WF_HOP 256
// la vista general (overview) tiene este número de columnas
#define OV_BINS 960

enum { TRACK_EMPTY, TRACK_LOADING, TRACK_READY, TRACK_ERROR };

typedef struct Track {
  int16_t *pcm;        // estéreo intercalado
  int64_t frames;
  int srate;
  uint8_t *wf_amp;     // amplitud por bloque de WF_HOP cuadros
  uint8_t *wf_low;     // proporción de graves (0..255) por bloque
  int wf_n;
  uint8_t ov_amp[OV_BINS];
  uint8_t ov_low[OV_BINS];
  float bpm;           // tempo original del archivo (0 = desconocido)
  double first_beat;   // posición de un golpe de la rejilla, en cuadros
  char title[160];
  char path[1024];
} Track;

typedef struct {
  float b0, b1, b2, a1, a2;
} BiquadCoef;

typedef struct {
  float z1, z2;
} BiquadState;

enum { LOOP_LENS = 9 };
extern const float LOOP_BEATS[LOOP_LENS];

// rutas de canal de un deck dentro de su salida
enum { ROUTE_12, ROUTE_34, ROUTE_56, ROUTE_78, ROUTE_1, ROUTE_2, ROUTE_3, ROUTE_4, ROUTES };
extern const char *ROUTE_NAME[ROUTES];
int route_min_channels(int route);

typedef struct Deck {
  Track *track;
  double pos;          // posición en cuadros del archivo
  int playing;
  int preview;         // reproduciendo mientras se mantiene CUE
  double cue;
  float pitch;         // porcentaje
  float bend;          // empujón temporal (porcentaje), L2/R2
  float sync_trim;     // corrección fina de fase cuando SYNC está activo
  int sync;
  int loop_on;
  double loop_in, loop_out;
  int loop_idx;        // índice en LOOP_BEATS
  float gain;          // -1..1  (-12..+12 dB)
  float eq[3];         // alto, medio, bajo: -1 (corte) .. 0 .. +1 (+6 dB)
  float filter;        // -1 pasa bajos .. 0 nada .. +1 pasa altos
  // ruteo
  int out;             // 0 = salida 1, 1 = salida 2
  int route;           // ROUTE_*
  // estado DSP (solo lo toca el hilo de audio)
  float cache[5];
  BiquadCoef coef[4];
  BiquadState st[4][2];
  float g_smooth;
  // medidores
  volatile float vu;
  // carga en segundo plano
  volatile int load_state;
  volatile float load_progress;
  Track *volatile pending;
  char load_msg[160];
} Deck;

typedef struct Output {
  SDL_AudioDeviceID id;
  int enabled;         // la salida 2 puede estar apagada
  char name[256];      // "" = predeterminado
  int want_ch;         // 0 = automático, o 2/4/6/8
  int srate;
  int channels;        // canales que entregó el dispositivo
  char status[200];
} Output;

typedef struct Engine {
  Output out[2];
  float xfader;        // -1 = A .. +1 = B
  float master;        // 0..1.5
  float xf_smooth[2];
  float pitch_range;
  int buffer;
  Deck deck[2];
} Engine;

extern Engine E;

// audio.c
void engine_open_all(void);
void engine_close_all(void);
void engine_lock(void);
void engine_unlock(void);
int deck_out(int d);                       // salida efectiva (si la 2 no está abierta, la 1)
int decks_share_bus(void);                 // ¿ambos decks a la misma salida y canales?
void deck_load_async(int d, const char *path);
void deck_poll_loaded(int d);
void track_free(Track *t);
double deck_rate(const Deck *dk);         // factor de velocidad respecto a la original
float deck_bpm(const Deck *dk);           // bpm efectivo
double deck_beat_len(const Deck *dk);     // cuadros por golpe (del archivo)
double deck_phase(const Deck *dk);        // 0..1 dentro del golpe
double deck_phase4(const Deck *dk);       // 0..4 dentro del compás
double deck_phase_diff(void);             // B respecto a A, en golpes (-0.5..0.5)
void deck_sync_to(int d);
void deck_set_loop(int d, int on);
void deck_beat_jump(int d, float beats);
void deck_update_sync(int d);
Track *track_load(const char *path, volatile float *progress, char *err, int errlen);
void track_analyze(Track *t);

// ui.c
extern SDL_Renderer *R;
void ui_init(SDL_Renderer *r);
void ui_text(int x, int y, int scale, SDL_Color c, const char *s);
int ui_text_w(int scale, const char *s);
void ui_fill(int x, int y, int w, int h, SDL_Color c);
void ui_rect(int x, int y, int w, int h, SDL_Color c);
void ui_line(int x1, int y1, int x2, int y2, SDL_Color c);
void ui_draw_main(int focus, const int param_sel[2], int shift, int single, double now);

enum { P_GAIN, P_HIGH, P_MID, P_LOW, P_FILTER, P_PITCH, P_LOOP, NPARAMS };
extern const char *PARAM_NAME[NPARAMS];

#endif
