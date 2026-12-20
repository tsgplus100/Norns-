// TORNA - motor de audio: carga de archivos, análisis y mezcla en tiempo real.

#include "torna.h"
#include "third_party/dr_mp3.h"
#include "third_party/dr_wav.h"
#include "third_party/dr_flac.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

Engine E;
const float LOOP_BEATS[LOOP_LENS] = {0.125f, 0.25f, 0.5f, 1, 2, 4, 8, 16, 32};
const char *ROUTE_NAME[ROUTES] = {"1-2", "3-4", "5-6", "7-8", "1 mono", "2 mono", "3 mono", "4 mono"};

int route_min_channels(int route) {
  switch (route) {
  case ROUTE_12: return 2;
  case ROUTE_34: return 4;
  case ROUTE_56: return 6;
  case ROUTE_78: return 8;
  case ROUTE_1: return 1;
  case ROUTE_2: return 2;
  case ROUTE_3: return 3;
  default: return 4;
  }
}

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ---------------------------------------------------------------------------
// carga
// ---------------------------------------------------------------------------

static int has_ext(const char *p, const char *ext) {
  size_t n = strlen(p), m = strlen(ext);
  return n > m && strcasecmp(p + n - m, ext) == 0;
}

void track_free(Track *t) {
  if (!t) return;
  free(t->pcm);
  free(t->wf_amp);
  free(t->wf_low);
  free(t);
}

#define CHUNK 16384

Track *track_load(const char *path, volatile float *progress, char *err, int errlen) {
  int16_t *raw = NULL;
  int64_t frames = 0, got = 0;
  int ch = 0, srate = 0;

  if (has_ext(path, ".wav")) {
    drwav w;
    if (!drwav_init_file(&w, path, NULL)) {
      snprintf(err, errlen, "no se pudo abrir el WAV");
      return NULL;
    }
    frames = (int64_t)w.totalPCMFrameCount;
    ch = w.channels;
    srate = w.sampleRate;
    if (frames <= 0 || ch < 1) {
      drwav_uninit(&w);
      snprintf(err, errlen, "WAV vacío o no soportado");
      return NULL;
    }
    raw = malloc((size_t)frames * ch * sizeof(int16_t));
    if (!raw) { drwav_uninit(&w); snprintf(err, errlen, "sin memoria"); return NULL; }
    while (got < frames) {
      int64_t want = frames - got < CHUNK ? frames - got : CHUNK;
      drwav_uint64 n = drwav_read_pcm_frames_s16(&w, want, raw + got * ch);
      if (n == 0) break;
      got += n;
      *progress = 0.6f * got / frames;
    }
    drwav_uninit(&w);
  } else if (has_ext(path, ".mp3")) {
    drmp3 m;
    if (!drmp3_init_file(&m, path, NULL)) {
      snprintf(err, errlen, "no se pudo abrir el MP3");
      return NULL;
    }
    ch = m.channels;
    srate = m.sampleRate;
    frames = (int64_t)drmp3_get_pcm_frame_count(&m);
    if (frames <= 0 || ch < 1) {
      drmp3_uninit(&m);
      snprintf(err, errlen, "MP3 vacío o dañado");
      return NULL;
    }
    drmp3_seek_to_pcm_frame(&m, 0);
    raw = malloc((size_t)frames * ch * sizeof(int16_t));
    if (!raw) { drmp3_uninit(&m); snprintf(err, errlen, "sin memoria"); return NULL; }
    while (got < frames) {
      int64_t want = frames - got < CHUNK ? frames - got : CHUNK;
      drmp3_uint64 n = drmp3_read_pcm_frames_s16(&m, want, raw + got * ch);
      if (n == 0) break;
      got += n;
      *progress = 0.6f * got / frames;
    }
    drmp3_uninit(&m);
  } else if (has_ext(path, ".flac")) {
    drflac *fl = drflac_open_file(path, NULL);
    if (!fl) {
      snprintf(err, errlen, "no se pudo abrir el FLAC");
      return NULL;
    }
    frames = (int64_t)fl->totalPCMFrameCount;
    ch = fl->channels;
    srate = fl->sampleRate;
    if (frames <= 0 || ch < 1) {
      drflac_close(fl);
      snprintf(err, errlen, "FLAC vacío o sin largo conocido");
      return NULL;
    }
    raw = malloc((size_t)frames * ch * sizeof(int16_t));
    if (!raw) { drflac_close(fl); snprintf(err, errlen, "sin memoria"); return NULL; }
    while (got < frames) {
      int64_t want = frames - got < CHUNK ? frames - got : CHUNK;
      drflac_uint64 n = drflac_read_pcm_frames_s16(fl, want, raw + got * ch);
      if (n == 0) break;
      got += n;
      *progress = 0.6f * got / frames;
    }
    drflac_close(fl);
  } else {
    snprintf(err, errlen, "solo WAV, MP3 o FLAC");
    return NULL;
  }

  if (got < 1) {
    free(raw);
    snprintf(err, errlen, "el archivo no tiene audio");
    return NULL;
  }

  Track *t = calloc(1, sizeof(Track));
  if (!t) { free(raw); snprintf(err, errlen, "sin memoria"); return NULL; }
  t->frames = got;
  t->srate = srate;
  if (ch == 2) {
    t->pcm = raw;
  } else {
    // mono o multicanal: se queda con los dos primeros canales (o duplica el mono)
    t->pcm = malloc((size_t)got * 2 * sizeof(int16_t));
    if (!t->pcm) { free(raw); free(t); snprintf(err, errlen, "sin memoria"); return NULL; }
    for (int64_t i = 0; i < got; i++) {
      t->pcm[i * 2] = raw[i * ch];
      t->pcm[i * 2 + 1] = raw[i * ch + (ch > 1 ? 1 : 0)];
    }
    free(raw);
  }
  snprintf(t->path, sizeof t->path, "%s", path);
  const char *base = strrchr(path, '/');
  base = base ? base + 1 : path;
  snprintf(t->title, sizeof t->title, "%s", base);
  char *dot = strrchr(t->title, '.');
  if (dot) *dot = 0;
  return t;
}

// ---------------------------------------------------------------------------
// análisis: forma de onda y tempo
// ---------------------------------------------------------------------------

static float comb_score(const float *on, int n, double period, double phase) {
  float s = 0;
  for (double x = phase; x < n - 1; x += period) {
    int i = (int)x;
    float f = (float)(x - i);
    s += on[i] * (1 - f) + on[i + 1] * f;
  }
  return s;
}

void track_analyze(Track *t, int detect_bpm) {
  int n = (int)(t->frames / WF_HOP) + 1;
  t->wf_n = n;
  t->wf_amp = calloc(n, 1);
  t->wf_low = calloc(n, 1);
  float *elow = calloc(n, sizeof(float));
  float *eall = calloc(n, sizeof(float));
  if (!t->wf_amp || !t->wf_low || !elow || !eall) {
    free(elow); free(eall);
    return;
  }

  // filtro pasa bajos de un polo (~150 Hz) para separar los graves
  float a = 1.0f - expf(-2.0f * (float)M_PI * 150.0f / t->srate);
  float lp = 0;
  for (int b = 0; b < n; b++) {
    int64_t s0 = (int64_t)b * WF_HOP, s1 = s0 + WF_HOP;
    if (s1 > t->frames) s1 = t->frames;
    int peak = 0;
    float sl = 0, sa = 0;
    for (int64_t i = s0; i < s1; i++) {
      int m = (t->pcm[i * 2] + t->pcm[i * 2 + 1]) / 2;
      int am = m < 0 ? -m : m;
      if (am > peak) peak = am;
      float x = m / 32768.0f;
      lp += a * (x - lp);
      sl += lp * lp;
      sa += x * x;
    }
    t->wf_amp[b] = (uint8_t)(peak >> 7);
    float ratio = sa > 1e-9f ? sqrtf(sl / sa) : 0;
    if (ratio > 1) ratio = 1;
    t->wf_low[b] = (uint8_t)(ratio * 255);
    elow[b] = sl;
    eall[b] = sa;
  }

  // vista general
  for (int o = 0; o < OV_BINS; o++) {
    int b0 = (int)((int64_t)o * n / OV_BINS), b1 = (int)((int64_t)(o + 1) * n / OV_BINS);
    if (b1 <= b0) b1 = b0 + 1;
    if (b1 > n) b1 = n;
    int mx = 0, lw = 0, c = 0;
    for (int b = b0; b < b1; b++) {
      if (t->wf_amp[b] > mx) mx = t->wf_amp[b];
      lw += t->wf_low[b];
      c++;
    }
    t->ov_amp[o] = mx;
    t->ov_low[o] = c ? lw / c : 0;
  }

  if (!detect_bpm) {
    free(elow);
    free(eall);
    return;
  }

  // envolvente de ataques (graves pesan más)
  float *on = calloc(n, sizeof(float));
  if (!on) { free(elow); free(eall); return; }
  for (int b = 1; b < n; b++) {
    float dl = logf(1 + 1000 * elow[b]) - logf(1 + 1000 * elow[b - 1]);
    float da = logf(1 + 1000 * eall[b]) - logf(1 + 1000 * eall[b - 1]);
    on[b] = (dl > 0 ? dl : 0) + 0.5f * (da > 0 ? da : 0);
  }
  free(elow);
  free(eall);
  // quitar la media local para que destaquen los golpes
  {
    float *tmp = malloc(n * sizeof(float));
    if (tmp) {
      int w = 16;
      double acc = 0;
      for (int b = 0; b < n; b++) {
        acc += on[b];
        if (b >= 2 * w + 1) acc -= on[b - 2 * w - 1];
        int c = b < 2 * w + 1 ? b + 1 : 2 * w + 1;
        tmp[b] = (float)(acc / c);
      }
      for (int b = 0; b < n; b++) {
        int src = b + w < n ? b + w : n - 1;
        float v = on[b] - tmp[src];
        on[b] = v > 0 ? v : 0;
      }
      free(tmp);
    }
  }

  // como mucho 4 minutos de análisis (desde el principio)
  int na = n;
  int maxb = (int)(240.0 * t->srate / WF_HOP);
  if (na > maxb) na = maxb;

  double hop_s = (double)WF_HOP / t->srate;
  double best_bpm = 0;
  {
    double best = -1;
    for (double bpm = 60; bpm <= 200; bpm += 0.5) {
      double L = 60.0 / bpm / hop_s;
      int li = (int)L;
      float fr = (float)(L - li);
      double s = 0;
      for (int k = 1; k <= 4; k *= 2) {
        int lk = (int)(L * k);
        float fk = (float)(L * k - lk);
        double sk = 0;
        for (int i = 0; i + lk + 1 < na; i++)
          sk += on[i] * (on[i + lk] * (1 - fk) + on[i + lk + 1] * fk);
        s += sk / k;
      }
      (void)li; (void)fr;
      // preferencia suave por tempos de baile (~125)
      double pr = log2(bpm / 125.0);
      s *= exp(-0.5 * pr * pr / (0.9 * 0.9));
      if (s > best) { best = s; best_bpm = bpm; }
    }
  }

  if (best_bpm > 0) {
    while (best_bpm < 88) best_bpm *= 2;
    while (best_bpm >= 176) best_bpm /= 2;
    // ajuste fino con un peine de golpes: tempo y fase a la vez
    double bestS = -1, fbpm = best_bpm, fph = 0;
    for (double bpm = best_bpm - 1.5; bpm <= best_bpm + 1.5; bpm += 0.02) {
      double P = 60.0 / bpm / hop_s;
      for (double ph = 0; ph < P; ph += 0.5) {
        double s = comb_score(on, na, P, ph);
        if (s > bestS) { bestS = s; fbpm = bpm; fph = ph; }
      }
    }
    double r = floor(fbpm + 0.5);
    if (fabs(fbpm - r) < 0.06) {
      // el tempo casi entero suele ser el real: recalcular la fase con él
      fbpm = r;
      double P = 60.0 / fbpm / hop_s;
      bestS = -1;
      for (double ph = 0; ph < P; ph += 0.25) {
        double s = comb_score(on, na, P, ph);
        if (s > bestS) { bestS = s; fph = ph; }
      }
    }
    t->bpm = (float)fbpm;
    double beat = 60.0 * t->srate / fbpm;
    double fb = fph * WF_HOP - WF_HOP * 0.5;
    while (fb < 0) fb += beat;
    t->first_beat = fmod(fb, beat);
  }
  free(on);
}

// ---------------------------------------------------------------------------
// rejillas corregidas a mano: "bpm golpe1_segundos ruta" por línea
// ---------------------------------------------------------------------------

static char grids_path[1100];

void grids_init(const char *path) { snprintf(grids_path, sizeof grids_path, "%s", path); }

static int grid_lookup(const char *track_path, float *bpm, double *first_s) {
  FILE *f = grids_path[0] ? fopen(grids_path, "r") : NULL;
  if (!f) return 0;
  char line[1400];
  int found = 0;
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    float b;
    double fs;
    int n = 0;
    if (sscanf(line, "%f %lf %n", &b, &fs, &n) == 2 && n > 0 && !strcmp(line + n, track_path)) {
      *bpm = b;
      *first_s = fs;
      found = 1;
    }
  }
  fclose(f);
  return found;
}

void grid_save(const Track *t) {
  if (!grids_path[0] || !t || t->bpm <= 0) return;
  char tmp[1200];
  snprintf(tmp, sizeof tmp, "%s.tmp", grids_path);
  FILE *in = fopen(grids_path, "r"), *out = fopen(tmp, "w");
  if (!out) { if (in) fclose(in); return; }
  char line[1400];
  if (in) {
    while (fgets(line, sizeof line, in)) {
      char l2[1400];
      snprintf(l2, sizeof l2, "%s", line);
      l2[strcspn(l2, "\r\n")] = 0;
      float b;
      double fs;
      int n = 0;
      if (sscanf(l2, "%f %lf %n", &b, &fs, &n) == 2 && n > 0 && !strcmp(l2 + n, t->path)) continue;
      fputs(line, out);
    }
    fclose(in);
  }
  fprintf(out, "%.4f %.5f %s\n", t->bpm, t->first_beat / t->srate, t->path);
  fclose(out);
  rename(tmp, grids_path);
}

// ---------------------------------------------------------------------------
// carga en segundo plano
// ---------------------------------------------------------------------------

typedef struct {
  int d;
  char path[1024];
  int has_meta;
  TrackMeta meta;
} LoadJob;

static int load_thread(void *arg) {
  LoadJob *job = arg;
  Deck *dk = &E.deck[job->d];
  char err[160] = "";
  Track *t = track_load(job->path, &dk->load_progress, err, sizeof err);
  if (t) {
    dk->load_progress = 0.7f;
    t->auto_cue = -1;
    // rejilla y cue de rekordbox, si los hay
    float bpm = 0;
    double first = -1, cue = -1;
    if (job->has_meta) {
      TrackMeta *m = &job->meta;
      if (m->title[0]) snprintf(t->title, sizeof t->title, "%s", m->title);
      if (m->anlz[0]) rb_read_anlz(m->anlz, &bpm, &first, &cue);
      if (bpm <= 0 && m->grid_bpm > 0 && m->grid_first >= 0) {
        bpm = m->grid_bpm;
        first = m->grid_first;
      }
      if (cue < 0) cue = m->cue;
    }
    // una rejilla corregida a mano en TORNA manda sobre todo lo demás
    float gb = 0;
    double gf = -1;
    int manual = grid_lookup(t->path, &gb, &gf);
    if (manual) { bpm = gb; first = gf; }
    if (bpm > 0 && first >= 0) {
      t->bpm = bpm;
      t->first_beat = first * t->srate;
      t->grid_rb = manual ? 2 : 1;
    }
    if (cue >= 0 && cue * t->srate < t->frames) t->auto_cue = cue * t->srate;
    track_analyze(t, !t->grid_rb);
    dk->load_progress = 1;
    dk->pending = t;
    dk->load_state = TRACK_READY;
  } else {
    snprintf(dk->load_msg, sizeof dk->load_msg, "%s", err);
    dk->load_state = TRACK_ERROR;
  }
  free(job);
  return 0;
}

void deck_load_async(int d, const char *path, const TrackMeta *meta) {
  Deck *dk = &E.deck[d];
  if (dk->load_state == TRACK_LOADING) return;
  LoadJob *job = malloc(sizeof *job);
  if (!job) return;
  job->d = d;
  snprintf(job->path, sizeof job->path, "%s", path);
  job->has_meta = meta != NULL;
  if (meta) job->meta = *meta;
  dk->load_progress = 0;
  dk->load_msg[0] = 0;
  const char *base = strrchr(path, '/');
  snprintf(dk->load_msg, sizeof dk->load_msg, "%s", meta && meta->title[0] ? meta->title : base ? base + 1 : path);
  dk->load_state = TRACK_LOADING;
  SDL_Thread *th = SDL_CreateThread(load_thread, "load", job);
  if (th) SDL_DetachThread(th);
  else {
    free(job);
    dk->load_state = TRACK_ERROR;
    snprintf(dk->load_msg, sizeof dk->load_msg, "no se pudo crear el hilo");
  }
}

void deck_poll_loaded(int d) {
  Deck *dk = &E.deck[d];
  if (dk->load_state != TRACK_READY || !dk->pending) return;
  Track *old;
  engine_lock();
  old = dk->track;
  dk->track = dk->pending;
  dk->pending = NULL;
  dk->pos = dk->track->auto_cue >= 0 ? dk->track->auto_cue : 0;
  dk->cue = dk->pos;
  dk->playing = 0;
  dk->preview = 0;
  dk->loop_on = 0;
  dk->bend = 0;
  dk->sync_trim = 0;
  dk->sync_offset = 0;
  dk->click_last = INT64_MIN / 2;
  engine_unlock();
  dk->load_state = TRACK_EMPTY;
  fprintf(stderr, "deck %c: %s  %.2f bpm  golpe 1 en %.3f s  rejilla %s  cue %.3f s\n", 'A' + d,
          dk->track->title, dk->track->bpm, dk->track->first_beat / dk->track->srate,
          dk->track->grid_rb == 2 ? "corregida" : dk->track->grid_rb ? "rekordbox" : "propia", dk->pos / dk->track->srate);
  track_free(old);
}

// ---------------------------------------------------------------------------
// tempo, fase, sync, loops
// ---------------------------------------------------------------------------

double deck_rate(const Deck *dk) {
  double r = 1.0 + (dk->pitch + dk->bend + dk->sync_trim) / 100.0;
  return r < 0.05 ? 0.05 : r;
}

float deck_bpm(const Deck *dk) {
  if (!dk->track || dk->track->bpm <= 0) return 0;
  return (float)(dk->track->bpm * (1.0 + dk->pitch / 100.0));
}

double deck_beat_len(const Deck *dk) {
  if (!dk->track) return 0;
  float bpm = dk->track->bpm > 0 ? dk->track->bpm : 120;
  return 60.0 * dk->track->srate / bpm;
}

double deck_phase4(const Deck *dk) {
  if (!dk->track || dk->track->bpm <= 0) return 0;
  double b = (dk->pos - dk->track->first_beat) / deck_beat_len(dk);
  b = fmod(b, 4.0);
  if (b < 0) b += 4;
  return b;
}

double deck_phase(const Deck *dk) {
  double p = deck_phase4(dk);
  return p - floor(p);
}

static double wrap_half(double x) {
  x -= floor(x + 0.5);
  return x;
}

void deck_sync_to(int d) {
  Deck *me = &E.deck[d], *o = &E.deck[1 - d];
  if (!me->track || !o->track || me->track->bpm <= 0 || o->track->bpm <= 0) return;
  double target = o->track->bpm * (1.0 + (o->pitch + o->bend) / 100.0);
  double ratio = target / me->track->bpm;
  while (ratio > 1.45) ratio /= 2;
  while (ratio < 0.72) ratio *= 2;
  me->pitch = (float)((ratio - 1) * 100);
  // llevar la fase a la del otro deck más el desfase guardado
  double diff = wrap_half(deck_phase(o) + me->sync_offset - deck_phase(me));
  me->pos += diff * deck_beat_len(me);
  if (me->pos < 0) me->pos += deck_beat_len(me);
  me->sync_trim = 0;
}

double deck_heard_pos(const Deck *dk) {
  // lo que suena por el parlante salió del motor hace ~1.5 buffers
  const Output *op = &E.out[deck_out((int)(dk - E.deck))];
  int sr = op->srate > 0 ? op->srate : 48000;
  double lat_s = 1.5 * E.buffer / sr + 0.010;
  double p = dk->pos;
  if (dk->playing && dk->track) {
    // la posición avanza de a bloques: interpolar con el reloj desde el último bloque
    double el = (double)(SDL_GetPerformanceCounter() - dk->cb_time) / SDL_GetPerformanceFrequency();
    double blk = (double)E.buffer / sr;
    if (dk->cb_time && el >= 0 && el < 3 * blk && !dk->loop_on) p = dk->cb_pos + el * deck_rate(dk) * dk->track->srate;
    p -= lat_s * deck_rate(dk) * dk->track->srate;
  }
  return p < 0 ? 0 : p;
}

double deck_phase_diff(void) {
  return wrap_half(deck_phase(&E.deck[1]) - deck_phase(&E.deck[0]));
}

void deck_update_sync(int d) {
  Deck *me = &E.deck[d], *o = &E.deck[1 - d];
  if (!me->sync || !me->track || !o->track || me->track->bpm <= 0 || o->track->bpm <= 0) {
    me->sync_trim = 0;
    return;
  }
  double target = o->track->bpm * (1.0 + o->pitch / 100.0);
  double ratio = target / me->track->bpm;
  while (ratio > 1.45) ratio /= 2;
  while (ratio < 0.72) ratio *= 2;
  me->pitch = (float)((ratio - 1) * 100);
  if (me->playing && o->playing && !me->loop_on && !o->loop_on) {
    double cur = wrap_half(deck_phase(me) - deck_phase(o));
    if (me->bend != 0 || o->bend != 0) {
      // alguien está empujando o frenando un deck: el nuevo desfase queda como referencia
      me->sync_offset = (float)cur;
      me->sync_trim = 0;
    } else {
      float trim = (float)(wrap_half(me->sync_offset - cur) * 6.0);
      if (trim > 3) trim = 3;
      if (trim < -3) trim = -3;
      me->sync_trim = trim;
    }
  } else {
    me->sync_trim = 0;
  }
}

void deck_set_loop(int d, int on) {
  Deck *dk = &E.deck[d];
  if (!dk->track) return;
  if (!on) { dk->loop_on = 0; return; }
  double bl = deck_beat_len(dk);
  double in = dk->pos;
  if (dk->track->bpm > 0) {
    // cuantizar la entrada al golpe anterior (o al siguiente si está muy cerca)
    double k = (in - dk->track->first_beat) / bl;
    double kq = floor(k + 0.1);
    in = dk->track->first_beat + kq * bl;
    if (in < 0) in = 0;
  }
  dk->loop_in = in;
  dk->loop_out = in + LOOP_BEATS[dk->loop_idx] * bl;
  if (dk->loop_out > dk->track->frames) dk->loop_out = (double)dk->track->frames;
  dk->loop_on = 1;
}

void deck_beat_jump(int d, float beats) {
  Deck *dk = &E.deck[d];
  if (!dk->track) return;
  double j = beats * deck_beat_len(dk);
  double np = dk->pos + j;
  if (np < 0 || np >= dk->track->frames) return;
  dk->pos = np;
  if (dk->loop_on) { dk->loop_in += j; dk->loop_out += j; }
}

// ---------------------------------------------------------------------------
// DSP
// ---------------------------------------------------------------------------

static BiquadCoef bq_make(int type, float f, float q, float db, float fs) {
  BiquadCoef c = {1, 0, 0, 0, 0};
  if (f > fs * 0.45f) f = fs * 0.45f;
  double A = pow(10.0, db / 40.0);
  double w0 = 2 * M_PI * f / fs, cw = cos(w0), sw = sin(w0);
  double al = sw / (2 * q), sA = sqrt(A);
  double b0, b1, b2, a0, a1, a2;
  switch (type) {
  case 0: // low shelf
    b0 = A * ((A + 1) - (A - 1) * cw + 2 * sA * al);
    b1 = 2 * A * ((A - 1) - (A + 1) * cw);
    b2 = A * ((A + 1) - (A - 1) * cw - 2 * sA * al);
    a0 = (A + 1) + (A - 1) * cw + 2 * sA * al;
    a1 = -2 * ((A - 1) + (A + 1) * cw);
    a2 = (A + 1) + (A - 1) * cw - 2 * sA * al;
    break;
  case 1: // peaking
    b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A;
    a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A;
    break;
  case 2: // high shelf
    b0 = A * ((A + 1) + (A - 1) * cw + 2 * sA * al);
    b1 = -2 * A * ((A - 1) + (A + 1) * cw);
    b2 = A * ((A + 1) + (A - 1) * cw - 2 * sA * al);
    a0 = (A + 1) - (A - 1) * cw + 2 * sA * al;
    a1 = 2 * ((A - 1) - (A + 1) * cw);
    a2 = (A + 1) - (A - 1) * cw - 2 * sA * al;
    break;
  case 3: // pasa bajos
    b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
    a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al;
    break;
  default: // pasa altos
    b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
    a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al;
    break;
  }
  c.b0 = (float)(b0 / a0); c.b1 = (float)(b1 / a0); c.b2 = (float)(b2 / a0);
  c.a1 = (float)(a1 / a0); c.a2 = (float)(a2 / a0);
  return c;
}

static inline float bq_run(const BiquadCoef *c, BiquadState *s, float x) {
  float y = c->b0 * x + s->z1;
  s->z1 = c->b1 * x - c->a1 * y + s->z2;
  s->z2 = c->b2 * x - c->a2 * y;
  return y;
}

// perilla de EQ -1..1 -> dB (corte total abajo, +6 dB arriba)
static float eq_db(float v) {
  if (v >= 0) return 6 * v;
  float a = 1 + v;
  if (a < 0.001f) return -60;
  float db = 20 * log10f(a);
  return db < -60 ? -60 : db;
}

static void deck_coefs(Deck *dk, float fs) {
  float want[5] = {dk->eq[0], dk->eq[1], dk->eq[2], dk->filter, fs};
  if (memcmp(want, dk->cache, sizeof want) == 0) return;
  int filt_was = fabsf(dk->cache[3]) >= 0.02f ? (dk->cache[3] < 0 ? -1 : 1) : 0;
  memcpy(dk->cache, want, sizeof want);
  dk->coef[0] = bq_make(2, 3500, 0.707f, eq_db(dk->eq[0]), fs);
  dk->coef[1] = bq_make(1, 1000, 0.7f, eq_db(dk->eq[1]), fs);
  dk->coef[2] = bq_make(0, 220, 0.707f, eq_db(dk->eq[2]), fs);
  float f = dk->filter;
  int filt_now = fabsf(f) >= 0.02f ? (f < 0 ? -1 : 1) : 0;
  if (filt_now != filt_was) memset(dk->st[3], 0, sizeof dk->st[3]);
  if (f <= -0.02f) {
    float cut = 20000.0f * powf(55.0f / 20000.0f, -f);
    dk->coef[3] = bq_make(3, cut, 1.1f, 0, fs);
  } else if (f >= 0.02f) {
    float cut = 20.0f * powf(9000.0f / 20.0f, f);
    dk->coef[3] = bq_make(4, cut, 1.1f, 0, fs);
  }
}

static inline float herm(float xm1, float x0, float x1, float x2, float t) {
  float c = (x1 - xm1) * 0.5f;
  float v = x0 - x1;
  float w = c + v;
  float a = w + v + (x2 - x0) * 0.5f;
  float b = w + a;
  return (((a * t) - b) * t + c) * t + x0;
}

#define MAXF 4096

// genera n cuadros estéreo del deck d a la frecuencia fs
static void render_deck(int d, float *out, int n, int fs) {
  Deck *dk = &E.deck[d];
  Track *t = dk->track;
  float vu = dk->vu * 0.9f;
  memset(out, 0, sizeof(float) * 2 * n);
  float gtarget = powf(10.0f, dk->gain * 12.0f / 20.0f);
  if (!t || !dk->playing) {
    dk->g_smooth = gtarget;
    dk->vu = vu;
    return;
  }
  deck_coefs(dk, (float)fs);
  dk->cb_pos = dk->pos;
  dk->cb_time = SDL_GetPerformanceCounter();
  double rate = deck_rate(dk) * t->srate / fs;
  int filt = fabsf(dk->filter) >= 0.02f;
  const int16_t *p = t->pcm;
  int64_t last = t->frames - 1;
  float g = dk->g_smooth;
  double bl = deck_beat_len(dk);
  for (int i = 0; i < n; i++) {
    if (dk->loop_on && dk->pos >= dk->loop_out) dk->pos -= dk->loop_out - dk->loop_in;
    if (dk->pos >= t->frames) {
      dk->playing = 0;
      dk->pos = (double)t->frames;
      break;
    }
    int64_t i0 = (int64_t)dk->pos;
    float fr = (float)(dk->pos - i0);
    int64_t im = i0 > 0 ? i0 - 1 : 0, i1 = i0 < last ? i0 + 1 : last, i2 = i1 < last ? i1 + 1 : last;
    float l = herm(p[im * 2], p[i0 * 2], p[i1 * 2], p[i2 * 2], fr) * (1.0f / 32768);
    float r = herm(p[im * 2 + 1], p[i0 * 2 + 1], p[i1 * 2 + 1], p[i2 * 2 + 1], fr) * (1.0f / 32768);
    for (int k = 0; k < 3; k++) {
      l = bq_run(&dk->coef[k], &dk->st[k][0], l);
      r = bq_run(&dk->coef[k], &dk->st[k][1], r);
    }
    if (filt) {
      l = bq_run(&dk->coef[3], &dk->st[3][0], l);
      r = bq_run(&dk->coef[3], &dk->st[3][1], r);
    }
    g += (gtarget - g) * 0.002f;
    l *= g;
    r *= g;
    if (dk->click && t->bpm > 0) {
      int64_t bi = (int64_t)floor((dk->pos - t->first_beat) / bl);
      if (bi != dk->click_last) {
        if (bi == dk->click_last + 1) {
          dk->click_n = 1;
          dk->click_hi = ((bi % 4) + 4) % 4 == 0;
        }
        dk->click_last = bi;
      }
      if (dk->click_n > 0) {
        float tt = (float)dk->click_n / fs;
        float c = 0.45f * sinf(2 * (float)M_PI * (dk->click_hi ? 2400.0f : 1500.0f) * tt) * expf(-tt * 260);
        l += c;
        r += c;
        if (++dk->click_n > fs / 30) dk->click_n = 0;
      }
    }
    out[i * 2] = l;
    out[i * 2 + 1] = r;
    float a = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
    if (a > vu) vu = a;
    dk->pos += rate;
  }
  dk->g_smooth = g;
  dk->vu = vu;
}

static inline float soft(float x) {
  float a = fabsf(x);
  if (a <= 0.85f) return x;
  float y = 0.85f + 0.15f * tanhf((a - 0.85f) / 0.15f);
  return x < 0 ? -y : y;
}

int deck_out(int d) {
  int o = E.deck[d].out;
  if (o == 1 && !(E.out[1].enabled && E.out[1].id)) o = 0;
  return o;
}

int decks_share_bus(void) {
  return deck_out(0) == deck_out(1) && E.deck[0].route == E.deck[1].route;
}

static float dbuf[2][MAXF * 2];

// suma el deck (estéreo en src) en los canales de su ruta
static void route_add(float *out, int ch, int n, const float *src, int route, float g) {
  int base = -1, mono = -1;
  switch (route) {
  case ROUTE_12: base = 0; break;
  case ROUTE_34: base = 2; break;
  case ROUTE_56: base = 4; break;
  case ROUTE_78: base = 6; break;
  case ROUTE_1: mono = 0; break;
  case ROUTE_2: mono = 1; break;
  case ROUTE_3: mono = 2; break;
  default: mono = 3; break;
  }
  if (base >= 0 && base + 1 < ch) {
    for (int i = 0; i < n; i++) {
      out[i * ch + base] += src[i * 2] * g;
      out[i * ch + base + 1] += src[i * 2 + 1] * g;
    }
  } else if (base >= 0 && base == 0 && ch == 1) {
    for (int i = 0; i < n; i++) out[i] += (src[i * 2] + src[i * 2 + 1]) * 0.5f * g;
  } else if (mono >= 0 && mono < ch) {
    for (int i = 0; i < n; i++) out[i * ch + mono] += (src[i * 2] + src[i * 2 + 1]) * 0.5f * g;
  }
  // si la ruta no cabe en el dispositivo, el deck no suena (la interfaz lo avisa)
}

static void audio_cb(void *ud, Uint8 *stream, int len) {
  int o = (int)(intptr_t)ud;
  Output *op = &E.out[o];
  int ch = op->channels;
  int total = len / (int)(sizeof(float) * ch);
  float *out = (float *)stream;
  memset(stream, 0, len);
  int mine[2] = {deck_out(0) == o, deck_out(1) == o};
  int share = decks_share_bus();
  while (total > 0) {
    int n = total > MAXF ? MAXF : total;
    float gA = 1, gB = 1;
    if (share) {
      // el crossfader solo actúa cuando los dos decks van al mismo bus;
      // con salidas separadas, la mezcla la hace tu mixer.
      float xf = E.xfader;
      float tA = xf <= 0 ? 1.0f : cosf(xf * (float)M_PI / 2);
      float tB = xf >= 0 ? 1.0f : cosf(-xf * (float)M_PI / 2);
      E.xf_smooth[0] += (tA - E.xf_smooth[0]) * 0.2f;
      E.xf_smooth[1] += (tB - E.xf_smooth[1]) * 0.2f;
      gA = E.xf_smooth[0];
      gB = E.xf_smooth[1];
    }
    for (int d = 0; d < 2; d++) {
      if (!mine[d]) continue;
      render_deck(d, dbuf[d], n, op->srate);
      route_add(out, ch, n, dbuf[d], E.deck[d].route, (d ? gB : gA) * E.master);
    }
    for (int i = 0; i < n * ch; i++) out[i] = soft(out[i]);
    out += n * ch;
    total -= n;
  }
}

void engine_lock(void) {
  for (int o = 0; o < 2; o++)
    if (E.out[o].id) SDL_LockAudioDevice(E.out[o].id);
}

void engine_unlock(void) {
  for (int o = 1; o >= 0; o--)
    if (E.out[o].id) SDL_UnlockAudioDevice(E.out[o].id);
}

static void out_close(int o) {
  if (E.out[o].id) {
    SDL_CloseAudioDevice(E.out[o].id);
    E.out[o].id = 0;
  }
}

void engine_close_all(void) {
  out_close(1);
  out_close(0);
}

// canales preferidos del dispositivo según SDL (0 si no se sabe)
static int device_pref_channels(const char *name) {
#if SDL_VERSION_ATLEAST(2, 0, 16)
  int n = SDL_GetNumAudioDevices(0);
  for (int i = 0; i < n; i++) {
    const char *nm = SDL_GetAudioDeviceName(i, 0);
    if (!nm) continue;
    if (name[0] ? strcmp(nm, name) == 0 : i == 0) {
      SDL_AudioSpec sp;
      if (SDL_GetAudioDeviceSpec(i, 0, &sp) == 0) return sp.channels;
    }
  }
#else
  (void)name;
#endif
  return 0;
}

static void out_open(int o) {
  Output *op = &E.out[o];
  out_close(o);
  op->status[0] = 0;
  if (o == 1 && !op->enabled) return;
  int want = op->want_ch;
  if (want <= 0) {
    want = device_pref_channels(op->name);
    if (want < 2) want = 2;
    if (want > 8) want = 8;
  }
  SDL_AudioSpec w, have;
  SDL_zero(w);
  w.freq = 48000;
  w.format = AUDIO_F32SYS;
  w.channels = (Uint8)want;
  w.samples = (Uint16)E.buffer;
  w.callback = audio_cb;
  w.userdata = (void *)(intptr_t)o;
  const char *name = op->name[0] ? op->name : NULL;
  int flags = SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE;
  op->id = SDL_OpenAudioDevice(name, 0, &w, &have, flags);
  if (!op->id && name && o == 0) {
    snprintf(op->status, sizeof op->status, "no abre \"%.60s\": uso el predeterminado", name);
    op->id = SDL_OpenAudioDevice(NULL, 0, &w, &have, flags);
  }
  if (!op->id) {
    if (!op->status[0]) snprintf(op->status, sizeof op->status, "error: %.150s", SDL_GetError());
    op->srate = 48000;
    op->channels = 2;
    return;
  }
  op->srate = have.freq;
  op->channels = have.channels;
  if (have.channels != want)
    snprintf(op->status, sizeof op->status, "pedí %d canales, el dispositivo da %d", want, have.channels);
}

void engine_open_all(void) {
  engine_close_all();
  out_open(0);
  out_open(1);
  for (int d = 0; d < 2; d++) memset(E.deck[d].cache, 0, sizeof E.deck[d].cache);
  for (int o = 0; o < 2; o++)
    if (E.out[o].id) SDL_PauseAudioDevice(E.out[o].id, 0);
}
