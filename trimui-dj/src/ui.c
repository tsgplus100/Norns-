// TORNA - dibujo de la interfaz (decks, formas de onda, perillas, crossfader)

#include "torna.h"
#include "third_party/font8x8_basic.h"
#include "third_party/font8x8_ext_latin.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

SDL_Renderer *R;
static SDL_Texture *font_tex;

const char *PARAM_NAME[NPARAMS] = {"GAIN", "HI", "MID", "LOW", "FILT", "PTCH", "LOOP"};

// paleta
static const SDL_Color C_BG = {12, 13, 16, 255};
static const SDL_Color C_PANEL = {22, 24, 29, 255};
static const SDL_Color C_PANEL2 = {30, 33, 40, 255};
static const SDL_Color C_LINE = {48, 52, 62, 255};
static const SDL_Color C_TEXT = {236, 233, 226, 255};
static const SDL_Color C_DIM = {128, 134, 145, 255};
static const SDL_Color C_RED = {255, 77, 77, 255};
static const SDL_Color C_GREEN = {120, 230, 120, 255};
static const SDL_Color C_ACC[2] = {{255, 159, 28, 255}, {46, 196, 182, 255}};
static const SDL_Color C_ACC_DK[2] = {{120, 62, 6, 255}, {14, 84, 80, 255}};
static const SDL_Color C_ACC_LT[2] = {{255, 226, 170, 255}, {190, 250, 240, 255}};

// ---------------------------------------------------------------------------
// primitivas
// ---------------------------------------------------------------------------

void ui_init(SDL_Renderer *r) {
  R = r;
  // atlas de 16x16 glifos de 8x8: códigos 0..255 (latin-1)
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 128, 128, 32, SDL_PIXELFORMAT_ARGB8888);
  if (!s) return;
  SDL_FillRect(s, NULL, 0);
  Uint32 *px = s->pixels;
  int pitch = s->pitch / 4;
  for (int c = 0; c < 256; c++) {
    const char *g = NULL;
    if (c < 128) g = font8x8_basic[c];
    else if (c >= 160) g = font8x8_ext_latin[c - 160];
    if (!g) continue;
    int ox = (c % 16) * 8, oy = (c / 16) * 8;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++)
        if (g[y] & (1 << x)) px[(oy + y) * pitch + ox + x] = 0xFFFFFFFF;
  }
  font_tex = SDL_CreateTextureFromSurface(R, s);
  SDL_SetTextureBlendMode(font_tex, SDL_BLENDMODE_BLEND);
  SDL_FreeSurface(s);
  SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
}

// decodifica un carácter UTF-8 a latin-1 (o '?')
static int next_char(const unsigned char **ps) {
  const unsigned char *s = *ps;
  int c = *s++;
  if (c >= 0xC0 && c < 0xE0 && (*s & 0xC0) == 0x80) {
    c = ((c & 0x1F) << 6) | (*s++ & 0x3F);
  } else if (c >= 0xE0) {
    while ((*s & 0xC0) == 0x80) s++;
    c = '?';
  }
  if (c > 255) c = '?';
  *ps = s;
  return c;
}

int ui_text_w(int scale, const char *s) {
  int n = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p) { next_char(&p); n++; }
  return n * 8 * scale;
}

void ui_text(int x, int y, int scale, SDL_Color c, const char *s) {
  if (!font_tex) return;
  SDL_SetTextureColorMod(font_tex, c.r, c.g, c.b);
  SDL_SetTextureAlphaMod(font_tex, c.a);
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int ch = next_char(&p);
    SDL_Rect src = {(ch % 16) * 8, (ch / 16) * 8, 8, 8};
    SDL_Rect dst = {x, y, 8 * scale, 8 * scale};
    if (ch != ' ') SDL_RenderCopy(R, font_tex, &src, &dst);
    x += 8 * scale;
  }
}

// texto recortado a un ancho máximo (con "..")
void ui_text_clip(int x, int y, int scale, SDL_Color c, const char *s, int maxw) {
  char buf[256];
  int maxc = maxw / (8 * scale);
  if (maxc < 3) return;
  const unsigned char *p = (const unsigned char *)s;
  int n = 0;
  size_t bi = 0;
  while (*p && bi < sizeof buf - 4) {
    const unsigned char *st = p;
    next_char(&p);
    if (n == maxc - 2 && *p) {
      // ¿cabe el resto?
      const unsigned char *q = p;
      int rest = 0;
      while (*q) { next_char(&q); rest++; }
      if (rest > 1) { buf[bi++] = '.'; buf[bi++] = '.'; break; }
    }
    while (st < p && bi < sizeof buf - 4) buf[bi++] = (char)*st++;
    n++;
  }
  buf[bi] = 0;
  ui_text(x, y, scale, c, buf);
}

void ui_fill(int x, int y, int w, int h, SDL_Color c) {
  SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
  SDL_Rect r = {x, y, w, h};
  SDL_RenderFillRect(R, &r);
}

void ui_rect(int x, int y, int w, int h, SDL_Color c) {
  SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
  SDL_Rect r = {x, y, w, h};
  SDL_RenderDrawRect(R, &r);
}

void ui_line(int x1, int y1, int x2, int y2, SDL_Color c) {
  SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
  SDL_RenderDrawLine(R, x1, y1, x2, y2);
}

static SDL_Color mix(SDL_Color a, SDL_Color b, float t) {
  SDL_Color c = {(Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t),
                 (Uint8)(a.b + (b.b - a.b) * t), 255};
  return c;
}

static SDL_Color alpha(SDL_Color c, Uint8 a) {
  c.a = a;
  return c;
}

static void chip(int x, int y, const char *s, SDL_Color bg, SDL_Color fg) {
  int w = ui_text_w(2, s) + 12;
  ui_fill(x, y, w, 22, bg);
  ui_text(x + 6, y + 3, 2, fg, s);
}

static int chip_w(const char *s) { return ui_text_w(2, s) + 12; }

static void fmt_time(char *b, size_t n, double sec) {
  if (sec < 0) sec = 0;
  int s = (int)sec;
  snprintf(b, n, "%d:%02d.%d", s / 60, s % 60, (int)((sec - s) * 10));
}

// ---------------------------------------------------------------------------
// formas de onda
// ---------------------------------------------------------------------------

#define NB 6
static SDL_Rect wbatch[2][NB][1100];
static int wcount[2][NB];

static void wave_flush(int deck) {
  for (int played = 0; played < 2; played++)
    for (int b = 0; b < NB; b++) {
      if (!wcount[played][b]) continue;
      float t = (float)b / (NB - 1);  // 0 = mucho grave, 1 = agudo
      SDL_Color c = mix(C_ACC[deck], C_ACC_LT[deck], t);
      if (played) c = mix(c, C_BG, 0.55f);
      SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
      SDL_RenderFillRects(R, wbatch[played][b], wcount[played][b]);
      wcount[played][b] = 0;
    }
}

static void wave_col(int played, int x, int cy, int h, int low) {
  int b = (255 - low) * NB / 256;
  if (b >= NB) b = NB - 1;
  if (h < 1) h = 1;
  int i = wcount[played][b];
  if (i >= 1100) return;
  wbatch[played][b][i] = (SDL_Rect){x, cy - h, 1, 2 * h};
  wcount[played][b] = i + 1;
}

// forma de onda ampliada, centrada en la posición actual
static void draw_zoom(int d, int x0, int y0, int w, int h, double seconds) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  ui_fill(x0, y0, w, h, C_PANEL);
  int cy = y0 + h / 2;
  if (!t || !t->wf_amp) {
    ui_line(x0, cy, x0 + w, cy, C_LINE);
    return;
  }
  double fpp = seconds * t->srate / w;  // cuadros por píxel
  double pos = dk->pos;
  double start = floor(pos / fpp) * fpp - (w / 2) * fpp;
  int playx = x0 + w / 2;

  // región del loop
  if (dk->loop_on) {
    int lx0 = x0 + (int)((dk->loop_in - start) / fpp);
    int lx1 = x0 + (int)((dk->loop_out - start) / fpp);
    if (lx0 < x0) lx0 = x0;
    if (lx1 > x0 + w) lx1 = x0 + w;
    if (lx1 > lx0) ui_fill(lx0, y0, lx1 - lx0, h, alpha(C_GREEN, 40));
  }

  // rejilla de golpes
  if (t->bpm > 0) {
    double bl = deck_beat_len(dk);
    double k0 = ceil((start - t->first_beat) / bl);
    for (double k = k0;; k++) {
      double f = t->first_beat + k * bl;
      int x = x0 + (int)((f - start) / fpp);
      if (x >= x0 + w) break;
      long ki = (long)k;
      int bar = ((ki % 4) + 4) % 4 == 0;
      int g = GRID.deck == d;
      SDL_Color c = bar ? (g ? alpha(C_RED, 230) : alpha(C_TEXT, 90)) : alpha(C_TEXT, g ? 120 : 30);
      ui_line(x, y0, x, y0 + h - 1, c);
      if (bar) ui_fill(x - 2, y0, 5, 4, alpha(C_TEXT, 140));
    }
  }

  int half = h / 2 - 3;
  for (int x = 0; x < w; x++) {
    double f0 = start + x * fpp, f1 = f0 + fpp;
    if (f1 <= 0 || f0 >= t->frames) continue;
    int b0 = (int)(f0 / WF_HOP), b1 = (int)(f1 / WF_HOP);
    if (b0 < 0) b0 = 0;
    if (b1 <= b0) b1 = b0 + 1;
    if (b1 > t->wf_n) b1 = t->wf_n;
    int mx = 0, lw = 0, c = 0;
    for (int b = b0; b < b1; b++) {
      if (t->wf_amp[b] > mx) mx = t->wf_amp[b];
      lw += t->wf_low[b];
      c++;
    }
    if (!c) continue;
    wave_col(x0 + x < playx, x0 + x, cy, mx * half / 255, lw / c);
  }
  wave_flush(d);

  // marca de cue
  int cx = x0 + (int)((dk->cue - start) / fpp);
  if (cx >= x0 && cx < x0 + w) {
    ui_line(cx, y0, cx, y0 + h - 1, alpha(C_RED, 200));
    for (int i = 0; i < 7; i++) ui_line(cx - 6 + i, y0 + h - 1 - i, cx + 6 - i, y0 + h - 1 - i, C_RED);
  }
  // cabezal
  ui_fill(playx - 1, y0, 3, h, C_TEXT);
  for (int i = 0; i < 6; i++) ui_line(playx - 6 + i, y0 + i, playx + 6 - i, y0 + i, C_TEXT);
}

// vista general de todo el tema
static void draw_overview(int d, int x0, int y0, int w, int h) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  ui_fill(x0, y0, w, h, C_PANEL);
  if (!t || !t->wf_amp) return;
  int cy = y0 + h / 2, half = h / 2 - 1;
  int playx = x0 + (int)(dk->pos * w / t->frames);
  for (int x = 0; x < w; x++) {
    int o = x * OV_BINS / w;
    wave_col(x0 + x < playx, x0 + x, cy, t->ov_amp[o] * half / 255, t->ov_low[o]);
  }
  wave_flush(d);
  if (dk->loop_on) {
    int a = x0 + (int)(dk->loop_in * w / t->frames), b = x0 + (int)(dk->loop_out * w / t->frames);
    ui_fill(a, y0, b - a < 2 ? 2 : b - a, h, alpha(C_GREEN, 90));
  }
  int cx = x0 + (int)(dk->cue * w / t->frames);
  ui_fill(cx - 1, y0, 2, h, C_RED);
  ui_fill(playx - 1, y0 - 2, 3, h + 4, C_TEXT);
  // marcas cada minuto
  for (double m = 60; m * t->srate < t->frames; m += 60) {
    int x = x0 + (int)(m * t->srate * w / t->frames);
    ui_line(x, y0 + h - 4, x, y0 + h - 1, C_DIM);
  }
}

// cuatro casillas con el golpe actual dentro del compás
static void draw_beats(int d, int x, int y) {
  Deck *dk = &E.deck[d];
  int on = dk->track && dk->track->bpm > 0;
  int cur = on ? (int)deck_phase4(dk) : -1;
  for (int i = 0; i < 4; i++) {
    SDL_Color c = i == cur ? (dk->playing ? C_ACC[d] : C_ACC_DK[d]) : C_PANEL2;
    ui_fill(x + i * 22, y, 18, 10, c);
  }
}

// ---------------------------------------------------------------------------
// cabecera de un deck
// ---------------------------------------------------------------------------

static void draw_deck_header(int d, int x, int y, int w, int focus, double now) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  char b[128];
  SDL_Color acc = C_ACC[d];

  // letra del deck
  ui_fill(x, y, 34, 34, focus ? acc : C_PANEL2);
  ui_text(x + 9, y + 5, 3, focus ? C_BG : acc, d ? "B" : "A");

  // título
  const char *title = t ? t->title : "(vacío: START para cargar)";
  if (dk->load_state == TRACK_LOADING) title = dk->load_msg;
  ui_text_clip(x + 44, y + 1, 2, t ? C_TEXT : C_DIM, title, w - 44 - 250);

  // chips de estado
  int cx = x + 44, cyy = y + 22;
  if (dk->load_state == TRACK_LOADING) {
    snprintf(b, sizeof b, "CARGANDO %d%%", (int)(dk->load_progress * 100));
    chip(cx, cyy, b, C_PANEL2, acc);
    cx += chip_w(b) + 6;
  } else if (dk->load_state == TRACK_ERROR) {
    snprintf(b, sizeof b, "ERROR: %.40s", dk->load_msg);
    chip(cx, cyy, b, C_RED, C_BG);
    cx += chip_w(b) + 6;
  }
  if (t) {
    int blink = (int)(now * 2) % 2;
    if (dk->playing) chip(cx, cyy, "PLAY", acc, C_BG), cx += chip_w("PLAY") + 6;
    else chip(cx, cyy, "PAUSA", C_PANEL2, blink ? C_TEXT : C_DIM), cx += chip_w("PAUSA") + 6;
    if (dk->sync) chip(cx, cyy, "SYNC", C_GREEN, C_BG), cx += chip_w("SYNC") + 6;
    if (t->grid_rb == 1) chip(cx, cyy, "RB", C_PANEL2, C_ACC_LT[d]), cx += chip_w("RB") + 6;
    if (t->grid_rb == 2) chip(cx, cyy, "GRID", C_PANEL2, C_ACC_LT[d]), cx += chip_w("GRID") + 6;
    if (dk->loop_on) {
      float lb = LOOP_BEATS[dk->loop_idx];
      if (lb < 1) snprintf(b, sizeof b, "LOOP 1/%d", (int)(1 / lb + 0.5f));
      else snprintf(b, sizeof b, "LOOP %d", (int)lb);
      chip(cx, cyy, b, C_GREEN, C_BG);
      cx += chip_w(b) + 6;
    }
  }
  // ruta de salida
  {
    int o = deck_out(d);
    Output *op = &E.out[o];
    int ok = op->id && route_min_channels(dk->route) <= op->channels;
    snprintf(b, sizeof b, "> S%d %s", o + 1, ROUTE_NAME[dk->route]);
    chip(cx, cyy, b, ok ? C_PANEL2 : C_RED, ok ? C_DIM : C_BG);
  }

  // tiempo, bpm, pitch a la derecha
  if (t) {
    double rem = (t->frames - dk->pos) / t->srate;
    char tb[32];
    fmt_time(tb, sizeof tb, rem);
    snprintf(b, sizeof b, "-%s", tb);
    SDL_Color tc = rem < 30 && dk->playing && ((int)(now * 3) % 2) ? C_RED : C_TEXT;
    ui_text(x + w - ui_text_w(3, b), y, 3, tc, b);
    float bpm = deck_bpm(dk);
    if (bpm > 0) snprintf(b, sizeof b, "%.1f BPM", bpm);
    else snprintf(b, sizeof b, "--- BPM");
    ui_text(x + w - 128 - ui_text_w(2, b), y + 26, 2, acc, b);
    snprintf(b, sizeof b, "%+.2f%%", dk->pitch + dk->bend);
    ui_text(x + w - ui_text_w(2, b), y + 26, 2, dk->bend != 0 ? C_ACC_LT[d] : C_DIM, b);
  }
}

// ---------------------------------------------------------------------------
// perillas
// ---------------------------------------------------------------------------

static void knob(int cx, int cy, int r, float v, int bipolar, SDL_Color acc, int sel, int active) {
  const float a0 = -225 * (float)M_PI / 180, a1 = 45 * (float)M_PI / 180;
  // arco de fondo
  float vs = bipolar ? 0.5f : 0.0f;
  float vn = bipolar ? (v + 1) / 2 : v;
  for (int k = 0; k < 3; k++) {
    float rr = r - k;
    float px = 0, py = 0;
    for (int i = 0; i <= 40; i++) {
      float tt = (float)i / 40;
      float a = a0 + (a1 - a0) * tt;
      float x = cx + cosf(a) * rr, y = cy + sinf(a) * rr;
      int lit = (tt >= fminf(vs, vn) - 0.001f && tt <= fmaxf(vs, vn) + 0.001f);
      if (i) ui_line((int)px, (int)py, (int)x, (int)y, lit ? acc : C_LINE);
      px = x;
      py = y;
    }
  }
  float a = a0 + (a1 - a0) * vn;
  ui_line(cx, cy, cx + (int)(cosf(a) * (r - 6)), cy + (int)(sinf(a) * (r - 6)), active ? C_TEXT : C_DIM);
  ui_line(cx + 1, cy, cx + 1 + (int)(cosf(a) * (r - 6)), cy + (int)(sinf(a) * (r - 6)), active ? C_TEXT : C_DIM);
  if (sel) ui_rect(cx - r - 8, cy - r - 30, 2 * r + 16, 2 * r + 62, acc);
}

static void fmt_db(char *b, size_t n, float db) {
  int r = (int)lroundf(db);
  if (r == 0) snprintf(b, n, "0");
  else snprintf(b, n, "%+d", r);
}

static void param_value(int d, int p, char *b, size_t n, float *v, int *bip) {
  Deck *dk = &E.deck[d];
  *bip = 1;
  switch (p) {
  case P_GAIN:
    *v = dk->gain;
    fmt_db(b, n, dk->gain * 12);
    break;
  case P_HIGH: case P_MID: case P_LOW: {
    float e = dk->eq[p - P_HIGH];
    *v = e;
    if (e <= -0.995f) snprintf(b, n, "KILL");
    else if (e >= 0) fmt_db(b, n, 6 * e);
    else fmt_db(b, n, 20 * log10f(1 + e));
    break;
  }
  case P_FILTER:
    *v = dk->filter;
    if (fabsf(dk->filter) < 0.02f) snprintf(b, n, "OFF");
    else snprintf(b, n, "%s%d", dk->filter < 0 ? "LP" : "HP", (int)(fabsf(dk->filter) * 100));
    break;
  case P_PITCH:
    *v = dk->pitch / E.pitch_range;
    if (*v > 1) *v = 1;
    if (*v < -1) *v = -1;
    if (fabsf(dk->pitch) < 0.005f) snprintf(b, n, "0");
    else snprintf(b, n, "%+.2f", dk->pitch);
    break;
  default: {
    *bip = 0;
    *v = (float)dk->loop_idx / (LOOP_LENS - 1);
    float lb = LOOP_BEATS[dk->loop_idx];
    if (lb < 1) snprintf(b, n, "1/%d", (int)(1 / lb + 0.5f));
    else snprintf(b, n, "%d", (int)lb);
    break;
  }
  }
}

static void draw_params(int d, int x, int y, int w, int sel, int focus) {
  int kw = w / NPARAMS;
  ui_fill(x, y, w, 118, C_PANEL);
  ui_fill(x, y, 4, 118, focus ? C_ACC[d] : C_LINE);
  for (int p = 0; p < NPARAMS; p++) {
    int cx = x + kw * p + kw / 2, cy = y + 60;
    char b[32];
    float v;
    int bip;
    param_value(d, p, b, sizeof b, &v, &bip);
    const char *nm = PARAM_NAME[p];
    int on = !(p == P_FILTER && fabsf(E.deck[d].filter) < 0.02f) &&
             !(p == P_LOOP && !E.deck[d].loop_on);
    ui_text(cx - ui_text_w(2, nm) / 2, y + 10, 2,
            focus && p == sel ? C_ACC[d] : C_DIM, nm);
    knob(cx, cy, 22, v, bip, on ? C_ACC[d] : C_ACC_DK[d], focus && p == sel, on);
    ui_text(cx - ui_text_w(2, b) / 2, y + 92, 2, C_TEXT, b);
  }
}

// ---------------------------------------------------------------------------
// barra superior, crossfader, fase
// ---------------------------------------------------------------------------

static void draw_topbar(double now) {
  (void)now;
  ui_fill(0, 0, SCREEN_W, 34, C_PANEL);
  ui_text(12, 5, 3, C_ACC[0], "TOR");
  ui_text(12 + 72, 5, 3, C_ACC[1], "NA");
  char b[200];
  int x = 150;
  for (int o = 0; o < 2; o++) {
    Output *op = &E.out[o];
    if (o == 1 && !op->enabled) snprintf(b, sizeof b, "S2 apagada");
    else if (!op->id) snprintf(b, sizeof b, "S%d sin audio", o + 1);
    else snprintf(b, sizeof b, "S%d %.22s %dch", o + 1, op->name[0] ? op->name : "predeterm.", op->channels);
    ui_text(x, 10, 2, op->id ? C_DIM : (o == 1 && !op->enabled ? C_LINE : C_RED), b);
    x += ui_text_w(2, b) + 24;
  }
  // volumen master
  snprintf(b, sizeof b, "VOL %d", (int)(E.master * 100 + 0.5f));
  ui_text(SCREEN_W - 12 - ui_text_w(2, b), 10, 2, C_TEXT, b);
}

static void draw_vu(int x, int y, int h, float v, SDL_Color acc) {
  ui_fill(x, y, 8, h, C_PANEL2);
  float db = v > 1e-5f ? 20 * log10f(v) : -100;
  float t = (db + 40) / 40;
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  int hh = (int)(t * h);
  ui_fill(x, y + h - hh, 8, hh, v > 0.89f ? C_RED : acc);
}

static void draw_mixer_row(int y) {
  int share = decks_share_bus();
  // crossfader
  int xw = 360, xx = SCREEN_W / 2 - xw / 2;
  ui_text(xx, y, 2, share ? C_DIM : C_LINE, share ? "CROSSFADER" : "CROSSFADER (mezcla en tu mixer)");
  ui_fill(xx, y + 24, xw, 6, C_PANEL2);
  int kx = xx + (int)((E.xfader + 1) / 2 * (xw - 24));
  ui_fill(kx, y + 18, 24, 18, share ? C_TEXT : C_LINE);
  ui_text(xx - 26, y + 20, 2, C_ACC[0], "A");
  ui_text(xx + xw + 10, y + 20, 2, C_ACC[1], "B");

  // medidor de fase: dónde cae el golpe de B respecto al de A
  int px = 24, pw = 240;
  ui_text(px, y, 2, C_DIM, "FASE A/B");
  ui_fill(px, y + 22, pw, 12, C_PANEL2);
  ui_line(px + pw / 2, y + 18, px + pw / 2, y + 37, C_DIM);
  Deck *a = &E.deck[0], *b = &E.deck[1];
  if (a->track && b->track && a->track->bpm > 0 && b->track->bpm > 0) {
    double diff = deck_phase_diff();
    int dx = (int)(diff * pw);
    int ok = fabs(diff) < 0.02;
    SDL_Color c = ok ? C_GREEN : (fabs(diff) < 0.08 ? C_ACC[0] : C_RED);
    if (dx >= 0) ui_fill(px + pw / 2, y + 22, dx + 2, 12, c);
    else ui_fill(px + pw / 2 + dx, y + 22, -dx + 2, 12, c);
    char s[48];
    float ba = deck_bpm(a), bb = deck_bpm(b);
    snprintf(s, sizeof s, "%+.1f ms  dBPM %+.2f", diff * deck_beat_len(b) * 1000.0 / b->track->srate,
             bb - ba);
    ui_text(px, y + 42, 2, c, s);
  }

  // vúmetros de los decks
  draw_vu(SCREEN_W - 60, y, 50, E.deck[0].vu, C_ACC[0]);
  draw_vu(SCREEN_W - 46, y, 50, E.deck[1].vu, C_ACC[1]);
}

// panel del modo GRID (reemplaza a las perillas mientras se ajusta)
static void draw_grid_panel(int x, int y, int w) {
  int d = GRID.deck;
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  char b[160];
  ui_fill(x, y, w, 118, C_PANEL);
  ui_fill(x, y, 4, 118, C_ACC[d]);
  snprintf(b, sizeof b, "GRID DECK %c", 'A' + d);
  ui_text(x + 16, y + 10, 3, C_ACC[d], b);
  if (t && t->bpm > 0) snprintf(b, sizeof b, "%.2f BPM", t->bpm);
  else snprintf(b, sizeof b, "--- BPM");
  ui_text(x + 300, y + 10, 3, C_TEXT, b);
  if (GRID.taps) {
    snprintf(b, sizeof b, "taps %d  %.2f", GRID.taps, GRID.tap_bpm);
    ui_text(x + 600, y + 14, 2, GRID.taps >= 4 ? C_GREEN : C_ACC_LT[d], b);
  }
  // compás actual, para tapear desde el 1
  draw_beats(d, x + w - 100, y + 16);
  ui_text(x + 16, y + 50, 2, C_TEXT, "Y tap (empieza en el 1)   B golpe 1 aquí   X metrónomo");
  snprintf(b, sizeof b, "<> mover rejilla 1 ms   ^v BPM 0.01   A play   metrónomo %s", dk->click ? "ON" : "OFF");
  ui_text(x + 16, y + 76, 2, C_DIM, b);
}

// ---------------------------------------------------------------------------
// vista vertical: las formas de onda corren de abajo hacia arriba, lado a lado
// ---------------------------------------------------------------------------

static void wave_row(int played, int y, int cx, int h, int low) {
  int b = (255 - low) * NB / 256;
  if (b >= NB) b = NB - 1;
  if (h < 1) h = 1;
  int i = wcount[played][b];
  if (i >= 1100) return;
  wbatch[played][b][i] = (SDL_Rect){cx - h, y, 2 * h, 1};
  wcount[played][b] = i + 1;
}

#define V_PLAY 0.30  // altura del cabezal (desde arriba): lo que viene queda abajo

static void draw_zoom_v(int d, int x0, int y0, int w, int h, double seconds) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  ui_fill(x0, y0, w, h, C_PANEL);
  int cx = x0 + w / 2;
  int playoff = (int)(h * V_PLAY), playy = y0 + playoff;
  if (!t || !t->wf_amp) {
    ui_line(cx, y0, cx, y0 + h, C_LINE);
    ui_fill(x0, playy - 1, w, 3, C_LINE);
    return;
  }
  double fpp = seconds * t->srate / h;
  double start = floor(dk->pos / fpp) * fpp - playoff * fpp;

  if (dk->loop_on) {
    int a = y0 + (int)((dk->loop_in - start) / fpp), b = y0 + (int)((dk->loop_out - start) / fpp);
    if (a < y0) a = y0;
    if (b > y0 + h) b = y0 + h;
    if (b > a) ui_fill(x0, a, w, b - a, alpha(C_GREEN, 40));
  }
  if (t->bpm > 0) {
    double bl = deck_beat_len(dk);
    double k0 = ceil((start - t->first_beat) / bl);
    for (double k = k0;; k++) {
      double f = t->first_beat + k * bl;
      int y = y0 + (int)((f - start) / fpp);
      if (y >= y0 + h) break;
      long ki = (long)k;
      int bar = ((ki % 4) + 4) % 4 == 0;
      int g = GRID.deck == d;
      SDL_Color c = bar ? (g ? alpha(C_RED, 230) : alpha(C_TEXT, 90)) : alpha(C_TEXT, g ? 120 : 30);
      ui_line(x0, y, x0 + w - 1, y, c);
      if (bar) ui_fill(x0, y - 2, 4, 5, alpha(C_TEXT, 140));
    }
  }
  int half = w / 2 - 3;
  for (int y = 0; y < h; y++) {
    double f0 = start + y * fpp, f1 = f0 + fpp;
    if (f1 <= 0 || f0 >= t->frames) continue;
    int b0 = (int)(f0 / WF_HOP), b1 = (int)(f1 / WF_HOP);
    if (b0 < 0) b0 = 0;
    if (b1 <= b0) b1 = b0 + 1;
    if (b1 > t->wf_n) b1 = t->wf_n;
    int mx = 0, lw = 0, c = 0;
    for (int b = b0; b < b1; b++) {
      if (t->wf_amp[b] > mx) mx = t->wf_amp[b];
      lw += t->wf_low[b];
      c++;
    }
    if (!c) continue;
    wave_row(y0 + y < playy, y0 + y, cx, mx * half / 255, lw / c);
  }
  wave_flush(d);
  int cy = y0 + (int)((dk->cue - start) / fpp);
  if (cy >= y0 && cy < y0 + h) {
    ui_line(x0, cy, x0 + w - 1, cy, alpha(C_RED, 200));
    for (int i = 0; i < 7; i++) ui_line(x0 + i, cy - 6 + i, x0 + i, cy + 6 - i, C_RED);
  }
  ui_fill(x0, playy - 1, w, 3, C_TEXT);
  for (int i = 0; i < 6; i++) {
    ui_line(x0 + i, playy - 6 + i, x0 + i, playy + 6 - i, C_TEXT);
    ui_line(x0 + w - 1 - i, playy - 6 + i, x0 + w - 1 - i, playy + 6 - i, C_TEXT);
  }
}

static void draw_overview_v(int d, int x0, int y0, int w, int h) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  ui_fill(x0, y0, w, h, C_PANEL);
  if (!t || !t->wf_amp) return;
  int cx = x0 + w / 2, half = w / 2 - 1;
  int playy = y0 + (int)(dk->pos * h / t->frames);
  for (int y = 0; y < h; y++) {
    int o = y * OV_BINS / h;
    wave_row(y0 + y < playy, y0 + y, cx, t->ov_amp[o] * half / 255, t->ov_low[o]);
  }
  wave_flush(d);
  if (dk->loop_on) {
    int a = y0 + (int)(dk->loop_in * h / t->frames), b = y0 + (int)(dk->loop_out * h / t->frames);
    ui_fill(x0, a, w, b - a < 2 ? 2 : b - a, alpha(C_GREEN, 90));
  }
  ui_fill(x0, y0 + (int)(dk->cue * h / t->frames) - 1, w, 2, C_RED);
  ui_fill(x0 - 2, playy - 1, w + 4, 3, C_TEXT);
  for (double m = 60; m * t->srate < t->frames; m += 60) {
    int y = y0 + (int)(m * t->srate * h / t->frames);
    ui_line(x0, y, x0 + 3, y, C_DIM);
  }
}

// chip que salta de línea si no cabe
static void chip_wrap(int *cx, int *cy, int x0, int x1, const char *s, SDL_Color bg, SDL_Color fg) {
  int w = chip_w(s);
  if (*cx + w > x1 && *cx > x0) { *cx = x0; *cy += 26; }
  chip(*cx, *cy, s, bg, fg);
  *cx += w + 6;
}

// columna lateral de un deck: nombre, tiempo, BPM, estado
static int draw_header_v(int d, int x, int y, int w, int focus, double now) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  char b[128];
  SDL_Color acc = C_ACC[d];
  ui_fill(x, y, 34, 34, focus ? acc : C_PANEL2);
  ui_text(x + 9, y + 5, 3, focus ? C_BG : acc, d ? "B" : "A");
  const char *title = t ? t->title : "(vacío: START carga)";
  if (dk->load_state == TRACK_LOADING) title = dk->load_msg;
  ui_text_clip(x + 44, y + 9, 2, t ? C_TEXT : C_DIM, title, w - 44);
  int yy = y + 46;
  if (t) {
    double rem = (t->frames - dk->pos) / t->srate;
    char tb[32];
    fmt_time(tb, sizeof tb, rem);
    snprintf(b, sizeof b, "-%s", tb);
    SDL_Color tc = rem < 30 && dk->playing && ((int)(now * 3) % 2) ? C_RED : C_TEXT;
    ui_text(x, yy, 4, tc, b);
    float bpm = deck_bpm(dk);
    if (bpm > 0) snprintf(b, sizeof b, "%.1f", bpm);
    else snprintf(b, sizeof b, "---");
    ui_text(x, yy + 44, 3, acc, b);
    ui_text(x + ui_text_w(3, b) + 6, yy + 52, 2, C_DIM, "BPM");
    snprintf(b, sizeof b, "%+.2f%%", dk->pitch + dk->bend);
    ui_text(x + w - ui_text_w(2, b), yy + 52, 2, dk->bend != 0 ? C_ACC_LT[d] : C_DIM, b);
  }
  draw_beats(d, x, yy + 80);
  int cx = x, cy = yy + 100, x1 = x + w;
  if (dk->load_state == TRACK_LOADING) {
    snprintf(b, sizeof b, "CARGANDO %d%%", (int)(dk->load_progress * 100));
    chip_wrap(&cx, &cy, x, x1, b, C_PANEL2, acc);
  } else if (dk->load_state == TRACK_ERROR) {
    snprintf(b, sizeof b, "ERROR: %.14s", dk->load_msg);
    chip_wrap(&cx, &cy, x, x1, b, C_RED, C_BG);
  }
  if (t) {
    int blink = (int)(now * 2) % 2;
    if (dk->playing) chip_wrap(&cx, &cy, x, x1, "PLAY", acc, C_BG);
    else chip_wrap(&cx, &cy, x, x1, "PAUSA", C_PANEL2, blink ? C_TEXT : C_DIM);
    if (dk->sync) chip_wrap(&cx, &cy, x, x1, "SYNC", C_GREEN, C_BG);
    if (t->grid_rb == 1) chip_wrap(&cx, &cy, x, x1, "RB", C_PANEL2, C_ACC_LT[d]);
    if (t->grid_rb == 2) chip_wrap(&cx, &cy, x, x1, "GRID", C_PANEL2, C_ACC_LT[d]);
    if (dk->loop_on) {
      float lb = LOOP_BEATS[dk->loop_idx];
      if (lb < 1) snprintf(b, sizeof b, "LOOP 1/%d", (int)(1 / lb + 0.5f));
      else snprintf(b, sizeof b, "LOOP %d", (int)lb);
      chip_wrap(&cx, &cy, x, x1, b, C_GREEN, C_BG);
    }
  }
  {
    int o = deck_out(d);
    Output *op = &E.out[o];
    int ok = op->id && route_min_channels(dk->route) <= op->channels;
    snprintf(b, sizeof b, "> S%d %s", o + 1, ROUTE_NAME[dk->route]);
    chip_wrap(&cx, &cy, x, x1, b, ok ? C_PANEL2 : C_RED, ok ? C_DIM : C_BG);
  }
  return cy + 30;
}

// perillas en dos filas de cuatro
static void draw_params_v(int d, int x, int y, int w, int sel, int focus) {
  int kw = w / 4;
  for (int p = 0; p < NPARAMS; p++) {
    int col = p % 4, rw = p / 4;
    int cx = x + kw * col + kw / 2, top = y + rw * 128;
    char b[32];
    float v;
    int bip;
    param_value(d, p, b, sizeof b, &v, &bip);
    const char *nm = PARAM_NAME[p];
    int on = !(p == P_FILTER && fabsf(E.deck[d].filter) < 0.02f) && !(p == P_LOOP && !E.deck[d].loop_on);
    ui_text(cx - ui_text_w(2, nm) / 2, top + 6, 2, focus && p == sel ? C_ACC[d] : C_DIM, nm);
    knob(cx, top + 56, 24, v, bip, on ? C_ACC[d] : C_ACC_DK[d], focus && p == sel, on);
    ui_text(cx - ui_text_w(2, b) / 2, top + 92, 2, C_TEXT, b);
  }
}

static void draw_grid_panel_v(int x, int y, int w) {
  int d = GRID.deck;
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  char b[96];
  ui_fill(x - 4, y - 4, w + 8, 252, C_PANEL2);
  snprintf(b, sizeof b, "GRID DECK %c", 'A' + d);
  ui_text(x, y + 4, 3, C_ACC[d], b);
  if (t && t->bpm > 0) snprintf(b, sizeof b, "%.2f BPM", t->bpm);
  else snprintf(b, sizeof b, "--- BPM");
  ui_text(x, y + 40, 3, C_TEXT, b);
  if (GRID.taps) {
    snprintf(b, sizeof b, "taps %d  %.2f", GRID.taps, GRID.tap_bpm);
    ui_text(x, y + 74, 2, GRID.taps >= 4 ? C_GREEN : C_ACC_LT[d], b);
  }
  static const char *L[] = {"Y tap (desde el 1)", "B golpe 1 aquí", "<> rejilla 1 ms", "^v BPM 0.01",
                            "L1 /2   R1 x2", NULL};
  int yy = y + 102;
  for (int i = 0; L[i]; i++, yy += 22) ui_text(x, yy, 2, C_TEXT, L[i]);
  snprintf(b, sizeof b, "X metrónomo %s", dk->click ? "ON" : "OFF");
  ui_text(x, yy, 2, dk->click ? C_GREEN : C_DIM, b);
  ui_text(x, yy + 22, 2, C_DIM, "START salir");
}

static void draw_vu_h(int x, int y, int w, float v, SDL_Color acc) {
  ui_fill(x, y, w, 8, C_PANEL2);
  float db = v > 1e-5f ? 20 * log10f(v) : -100;
  float t = (db + 40) / 40;
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  ui_fill(x, y, (int)(t * w), 8, v > 0.89f ? C_RED : acc);
}

static void draw_vertical(int focus, const int param_sel[2], double now) {
  const int top = 42, bot = SCREEN_H - 36;  // zona útil
  const int PW = 316;                      // ancho de cada columna lateral
  const int wave_h = 590;
  double secs[2];
  for (int d = 0; d < 2; d++) secs[d] = GRID.deck == d ? 2.5 : 5.0;
  // centro: vista general + forma de onda de cada deck, lado a lado
  draw_overview_v(0, 334, top, 20, wave_h);
  draw_zoom_v(0, 358, top, 150, wave_h, secs[0]);
  draw_zoom_v(1, 516, top, 150, wave_h, secs[1]);
  draw_overview_v(1, 670, top, 20, wave_h);
  // fase y crossfader debajo de las ondas
  {
    int x = 340, w = 344, y = top + wave_h + 8;
    ui_fill(x, y + 4, w, 12, C_PANEL2);
    ui_line(x + w / 2, y, x + w / 2, y + 19, C_DIM);
    Deck *a = &E.deck[0], *b = &E.deck[1];
    if (a->track && b->track && a->track->bpm > 0 && b->track->bpm > 0) {
      double diff = deck_phase_diff();
      int dx = (int)(diff * w);
      SDL_Color c = fabs(diff) < 0.02 ? C_GREEN : (fabs(diff) < 0.08 ? C_ACC[0] : C_RED);
      if (dx >= 0) ui_fill(x + w / 2, y + 4, dx + 2, 12, c);
      else ui_fill(x + w / 2 + dx, y + 4, -dx + 2, 12, c);
      char s[48];
      snprintf(s, sizeof s, "%+.1f ms  dBPM %+.2f", diff * deck_beat_len(b) * 1000.0 / b->track->srate,
               deck_bpm(b) - deck_bpm(a));
      ui_text(x + w / 2 - ui_text_w(2, s) / 2, y + 22, 2, c, s);
    } else {
      ui_text(x + w / 2 - ui_text_w(2, "FASE A/B") / 2, y + 22, 2, C_DIM, "FASE A/B");
    }
    int share = decks_share_bus();
    int fy = y + 58, fw = 280, fx = x + (w - fw) / 2;
    ui_fill(fx, fy + 6, fw, 6, C_PANEL2);
    int kx = fx + (int)((E.xfader + 1) / 2 * (fw - 24));
    ui_fill(kx, fy, 24, 18, share ? C_TEXT : C_LINE);
    ui_text(fx - 24, fy + 2, 2, C_ACC[0], "A");
    ui_text(fx + fw + 8, fy + 2, 2, C_ACC[1], "B");
  }
  // columnas laterales
  for (int d = 0; d < 2; d++) {
    int x = d ? SCREEN_W - 8 - PW : 8;
    ui_fill(x, top, PW, bot - top, C_PANEL);
    ui_fill(d ? x + PW - 4 : x, top, 4, bot - top, focus == d ? C_ACC[d] : C_LINE);
    int ix = x + (d ? 12 : 16), iw = PW - 28;
    int y = draw_header_v(d, ix, top + 10, iw, focus == d, now);
    int ky = y + 8;
    if (ky < top + 280) ky = top + 280;
    if (GRID.deck == d) draw_grid_panel_v(ix, ky, iw);
    else draw_params_v(d, ix - 4, ky, iw + 8, param_sel[d], focus == d);
    draw_vu_h(ix, bot - 18, iw, E.deck[d].vu, C_ACC[d]);
  }
}

// ---------------------------------------------------------------------------
// pantalla principal
// ---------------------------------------------------------------------------

void ui_draw_main(int focus, const int param_sel[2], int shift, int view, double now) {
  SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255);
  SDL_RenderClear(R);
  draw_topbar(now);
  const int X = 12, W = SCREEN_W - 24;

  if (view == 2) {
    draw_vertical(focus, param_sel, now);
  } else if (view == 0) {
    for (int d = 0; d < 2; d++) {
      int y = 42 + d * 248;
      if (focus == d) ui_fill(0, y - 4, 4, 244, C_ACC[d]);
      draw_deck_header(d, X, y, W, focus == d, now);
      draw_zoom(d, X, y + 52, W, 130, GRID.deck == d ? 3.0 : 7.0);
      draw_overview(d, X, y + 190, W, 30);
      draw_beats(d, X, y + 226);
    }
    if (GRID.deck >= 0) draw_grid_panel(X, 538, W);
    else draw_params(0, X, 538, W / 2 - 6, param_sel[0], focus == 0);
    if (GRID.deck < 0) draw_params(1, X + W / 2 + 6, 538, W / 2 - 6, param_sel[1], focus == 1);
    draw_mixer_row(664);
  } else {
    int d = focus, o = 1 - focus;
    draw_deck_header(d, X, 42, W, 1, now);
    draw_zoom(d, X, 94, W, 290, GRID.deck == d ? 3.0 : 6.0);
    draw_overview(d, X, 392, W, 40);
    draw_beats(d, X, 438);
    // el otro deck en miniatura
    draw_deck_header(o, X, 458, W, 0, now);
    draw_overview(o, X, 500, W, 28);
    if (GRID.deck >= 0) draw_grid_panel(X, 538, W);
    else draw_params(d, X, 538, W, param_sel[d], 1);
    draw_mixer_row(664);
  }

  // línea de ayuda
  ui_fill(0, SCREEN_H - 28, SCREEN_W, 28, C_PANEL);
  const char *help = GRID.deck >= 0
    ? "GRID: START salir  L1 bpm/2  R1 bpm*2  joysticks: empujón"
    : shift
    ? "SEL+ <>xfade ^vvol L2/R2salto X:bpm/2 Y:bpm*2 B:rejilla A:vista"
    : "A play B cue X sync Y loop L1/R1 deck <>^v perilla L2/R2 nudge";
  ui_text(12, SCREEN_H - 22, 2, shift ? C_ACC[focus] : C_DIM, help);
}
