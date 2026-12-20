// TORNA - lectura de bibliotecas de rekordbox
//
// 1. memorias USB/SD exportadas desde rekordbox ("Device Library"):
//    PIONEER/rekordbox/export.pdb  (pistas, artistas, tonos, playlists)
//    PIONEER/USBANLZ/.../ANLZ0000.DAT  (rejilla de golpes y memory cues)
// 2. colección exportada como XML (Archivo > Exportar colección en formato xml)
//
// formato de export.pdb y ANLZ según el análisis publicado por Deep Symmetry
// (crate-digger / dysentery) y pyrekordbox.

#include "torna.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static uint8_t *read_file(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > 512L * 1024 * 1024) { fclose(f); return NULL; }
  uint8_t *b = malloc((size_t)n + 1);
  if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
  fclose(f);
  if (b) { b[n] = 0; *len = (size_t)n; }
  return b;
}

static int file_exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

// escribe un punto de código como UTF-8
static size_t put_utf8(char *o, size_t room, uint32_t c) {
  if (c < 0x80) { if (room < 2) return 0; o[0] = (char)c; return 1; }
  if (c < 0x800) {
    if (room < 3) return 0;
    o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 0x3F));
    return 2;
  }
  if (c < 0x10000) {
    if (room < 4) return 0;
    o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F));
    return 3;
  }
  if (room < 5) return 0;
  o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 0x3F));
  o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F));
  return 4;
}

// ---------------------------------------------------------------------------
// export.pdb
// ---------------------------------------------------------------------------

typedef struct { const uint8_t *buf; size_t len; } Pdb;

// cadena DeviceSQL en s (dentro de buf) -> UTF-8
static void dstr(const Pdb *db, const uint8_t *s, char *out, size_t n) {
  out[0] = 0;
  if (!s || s < db->buf || s >= db->buf + db->len) return;
  size_t avail = (size_t)(db->buf + db->len - s), o = 0;
  uint8_t k = s[0];
  if (k & 1) {
    // ASCII corta: longitud total en los 7 bits altos
    size_t l = k >> 1;
    if (l < 1 || l > avail) return;
    for (size_t i = 1; i < l && o + 1 < n; i++) o += put_utf8(out + o, n - o, s[i]);
  } else if (k == 0x40 || k == 0x90) {
    if (avail < 4) return;
    size_t l = le16(s + 1);
    if (l < 4 || l > avail) return;
    const uint8_t *d = s + 4;
    size_t dl = l - 4;
    if (k == 0x40) {
      for (size_t i = 0; i < dl && o + 1 < n; i++) o += put_utf8(out + o, n - o, d[i]);
    } else {
      for (size_t i = 0; i + 1 < dl; i += 2) {
        uint32_t c = le16(d + i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < dl) {
          uint32_t c2 = le16(d + i + 2);
          if (c2 >= 0xDC00 && c2 < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); i += 2; }
        }
        size_t w = put_utf8(out + o, n - o, c);
        if (!w) break;
        o += w;
      }
    }
  }
  out[o] = 0;
}

typedef struct { uint32_t id; char name[96]; } IdName;

static int idname_cmp(const void *a, const void *b) {
  uint32_t x = ((const IdName *)a)->id, y = ((const IdName *)b)->id;
  return x < y ? -1 : x > y;
}

static const char *idname_find(IdName *v, int n, uint32_t id) {
  int lo = 0, hi = n - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    if (v[m].id == id) return v[m].name;
    if (v[m].id < id) lo = m + 1;
    else hi = m - 1;
  }
  return "";
}

#define GROW(arr, cnt, cap)                                       \
  do {                                                            \
    if ((cnt) == (cap)) {                                         \
      int nc = (cap) ? (cap) * 2 : 256;                           \
      void *np = realloc((arr), (size_t)nc * sizeof *(arr));      \
      if (!np) goto oom;                                          \
      (arr) = np;                                                 \
      (cap) = nc;                                                 \
    }                                                             \
  } while (0)

enum { T_TRACKS = 0, T_ARTISTS = 2, T_KEYS = 5, T_PL_TREE = 7, T_PL_ENTRIES = 8 };

int rb_open_pdb(RbLib *lib, const char *root) {
  memset(lib, 0, sizeof *lib);
  snprintf(lib->root, sizeof lib->root, "%s", root);
  char path[1200];
  snprintf(path, sizeof path, "%s/PIONEER/rekordbox/export.pdb", root);
  size_t len = 0;
  uint8_t *buf = read_file(path, &len);
  if (!buf) return 0;
  Pdb db = {buf, len};
  IdName *artists = NULL, *keys = NULL;
  int na = 0, ca = 0, nk = 0, ck = 0, ct = 0, cl = 0, ce = 0;
  // los ids de artista/tono de cada pista se resuelven al final
  uint32_t *t_artist = NULL, *t_key = NULL;
  int cta = 0;

  if (len < 28) goto bad;
  uint32_t plen = le32(buf + 4), ntables = le32(buf + 8);
  if (plen < 512 || plen > 65536 || ntables > 64 || 28 + ntables * 16 > len) goto bad;
  for (uint32_t ti = 0; ti < ntables; ti++) {
    const uint8_t *td = buf + 28 + ti * 16;
    uint32_t type = le32(td), first = le32(td + 8), last = le32(td + 12);
    if (type != T_TRACKS && type != T_ARTISTS && type != T_KEYS && type != T_PL_TREE && type != T_PL_ENTRIES)
      continue;
    uint32_t pi = first;
    for (int guard = 0; guard < 200000; guard++) {
      if ((uint64_t)(pi + 1) * plen > len) break;
      const uint8_t *pg = buf + (size_t)pi * plen;
      uint32_t ptype = le32(pg + 8), next = le32(pg + 12);
      uint8_t nsmall = pg[24], flags = pg[27];
      uint16_t nlarge = le16(pg + 34);
      if (ptype == type && !(flags & 0x40)) {
        int nrows = (nlarge > nsmall && nlarge != 0x1fff) ? nlarge : nsmall;
        int ngroups = nrows ? (nrows - 1) / 16 + 1 : 0;
        for (int g = 0; g < ngroups; g++) {
          size_t base = plen - (size_t)g * 0x24;
          if (base < 40 + 0x24) break;
          uint16_t present = le16(pg + base - 4);
          for (int j = 0; j < 16 && g * 16 + j < nrows; j++) {
            if (!(present & (1 << j))) continue;
            uint16_t ofs = le16(pg + base - 6 - 2 * j);
            if (40 + (size_t)ofs + 24 > plen) continue;
            const uint8_t *row = pg + 40 + ofs;
            switch (type) {
            case T_TRACKS: {
              if (40 + (size_t)ofs + 0x5E + 42 > plen) break;
              GROW(lib->t, lib->nt, ct);
              if (lib->nt >= cta) {
                int nc = ct;
                uint32_t *a = realloc(t_artist, nc * sizeof *a), *k;
                if (!a) goto oom;
                t_artist = a;
                k = realloc(t_key, nc * sizeof *k);
                if (!k) goto oom;
                t_key = k;
                cta = nc;
              }
              RbTrack *t = &lib->t[lib->nt];
              memset(t, 0, sizeof *t);
              t->id = le32(row + 0x48);
              uint32_t tempo = le32(row + 0x38);
              t->bpm = tempo / 100.0f;
              t->grid_first = -1;
              t->cue = -1;
              t_artist[lib->nt] = le32(row + 0x44);
              t_key[lib->nt] = le32(row + 0x20);
              char s[1024];
              dstr(&db, row + le16(row + 0x5E + 2 * 17), t->title, sizeof t->title);
              dstr(&db, row + le16(row + 0x5E + 2 * 20), s, sizeof s);
              if (s[0]) snprintf(t->path, sizeof t->path, "%s%s%s", root, s[0] == '/' ? "" : "/", s);
              dstr(&db, row + le16(row + 0x5E + 2 * 14), s, sizeof s);
              if (s[0]) snprintf(t->anlz, sizeof t->anlz, "%s%s%s", root, s[0] == '/' ? "" : "/", s);
              if (!t->title[0]) {
                dstr(&db, row + le16(row + 0x5E + 2 * 19), t->title, sizeof t->title);
              }
              if (t->path[0]) lib->nt++;
              break;
            }
            case T_ARTISTS: {
              GROW(artists, na, ca);
              uint16_t sub = le16(row);
              size_t no = sub == 0x64 ? le16(row + 10) : row[9];
              artists[na].id = le32(row + 4);
              dstr(&db, row + no, artists[na].name, sizeof artists[na].name);
              na++;
              break;
            }
            case T_KEYS:
              GROW(keys, nk, ck);
              keys[nk].id = le32(row);
              dstr(&db, row + 8, keys[nk].name, sizeof keys[nk].name);
              nk++;
              break;
            case T_PL_TREE: {
              GROW(lib->l, lib->nl, cl);
              RbList *l = &lib->l[lib->nl++];
              l->parent = le32(row);
              l->sort = le32(row + 8);
              l->id = le32(row + 12);
              l->folder = le32(row + 16) != 0;
              dstr(&db, row + 20, l->name, sizeof l->name);
              break;
            }
            case T_PL_ENTRIES:
              GROW(lib->e, lib->ne, ce);
              lib->e[lib->ne].idx = le32(row);
              lib->e[lib->ne].tr = le32(row + 4);
              lib->e[lib->ne].pl = le32(row + 8);
              lib->ne++;
              break;
            }
          }
        }
      }
      if (pi == last || next == pi) break;
      pi = next;
    }
  }

  if (na) qsort(artists, na, sizeof *artists, idname_cmp);
  if (nk) qsort(keys, nk, sizeof *keys, idname_cmp);
  for (int i = 0; i < lib->nt; i++) {
    snprintf(lib->t[i].artist, sizeof lib->t[i].artist, "%s", idname_find(artists, na, t_artist[i]));
    snprintf(lib->t[i].key, sizeof lib->t[i].key, "%s", idname_find(keys, nk, t_key[i]));
  }
  free(artists);
  free(keys);
  free(t_artist);
  free(t_key);
  free(buf);
  rb_sort(lib);
  return lib->nt > 0;

oom:
bad:
  free(artists);
  free(keys);
  free(t_artist);
  free(t_key);
  free(buf);
  rb_free(lib);
  return 0;
}

// ---------------------------------------------------------------------------
// ANLZ: rejilla de golpes y memory cues
// ---------------------------------------------------------------------------

int rb_read_anlz(const char *path, float *bpm, double *downbeat_s, double *cue_s) {
  size_t len = 0;
  uint8_t *b = read_file(path, &len);
  if (!b) return 0;
  int got = 0;
  *cue_s = -1;
  if (len >= 12 && !memcmp(b, "PMAI", 4)) {
    size_t p = be32(b + 4);
    while (p + 12 <= len) {
      const uint8_t *t = b + p;
      uint32_t lh = be32(t + 4), lt = be32(t + 8);
      if (lt < 12 || p + lt > len || lh > lt) break;
      if (!memcmp(t, "PQTZ", 4) && lh >= 24) {
        uint32_t n = be32(t + 20);
        if ((uint64_t)lh + (uint64_t)n * 8 <= lt && n > 0) {
          const uint8_t *e = t + lh;
          // primer golpe "1" del compás
          uint32_t k = 0;
          while (k < n && k < 8 && be16(e + k * 8) != 1) k++;
          if (k >= n || k >= 8) k = 0;
          *downbeat_s = be32(e + k * 8 + 4) / 1000.0;
          // tempo: si la rejilla es constante, mejor el promedio (más preciso que los ms)
          float t0 = be16(e + k * 8 + 2) / 100.0f;
          int constant = 1;
          for (uint32_t i = k; i < n; i++)
            if (be16(e + i * 8 + 2) != be16(e + k * 8 + 2)) { constant = 0; break; }
          *bpm = t0;
          if (constant && n - k > 64) {
            double span = (be32(e + (n - 1) * 8 + 4) - be32(e + k * 8 + 4)) / 1000.0;
            double avg = 60.0 * (n - 1 - k) / span;
            if (avg > t0 * 0.995 && avg < t0 * 1.005) *bpm = (float)avg;
          }
          got = *bpm > 0;
        }
      } else if (!memcmp(t, "PCOB", 4) && lh >= 24) {
        uint32_t kind = be32(t + 12);
        uint16_t n = be16(t + 18);
        size_t q = lh;
        for (int i = 0; i < n && q + 40 <= lt; i++) {
          const uint8_t *c = t + q;
          uint32_t le = be32(c + 8);
          if (memcmp(c, "PCPT", 4) || le < 40 || q + le > lt) break;
          uint32_t hot = be32(c + 12);
          double tm = be32(c + 32) / 1000.0;
          if (kind == 0 && hot == 0 && (*cue_s < 0 || tm < *cue_s)) *cue_s = tm;
          q += le;
        }
      }
      p += lt;
    }
  }
  free(b);
  return got;
}

// ---------------------------------------------------------------------------
// XML de rekordbox
// ---------------------------------------------------------------------------

// índice de archivos de audio para encontrar pistas cuyas rutas del PC no existen aquí
typedef struct { char *base; char *full; } FileIdx;
static FileIdx *fidx;
static int nfidx, cfidx;

static void index_dir(const char *dir, int depth) {
  if (depth > 6 || nfidx > 50000) return;
  DIR *dp = opendir(dir);
  if (!dp) return;
  struct dirent *de;
  while ((de = readdir(dp))) {
    if (de->d_name[0] == '.') continue;
    char full[1400];
    snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
    struct stat st;
    if (stat(full, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      if (strcmp(de->d_name, "PIONEER")) index_dir(full, depth + 1);
      continue;
    }
    size_t l = strlen(de->d_name);
    if (l < 5) continue;
    const char *ext = de->d_name + l - 4;
    if (strcasecmp(ext, ".mp3") && strcasecmp(ext, ".wav") && strcasecmp(de->d_name + l - 5, ".flac")) continue;
    if (nfidx == cfidx) {
      int nc = cfidx ? cfidx * 2 : 512;
      FileIdx *n = realloc(fidx, nc * sizeof *n);
      if (!n) break;
      fidx = n;
      cfidx = nc;
    }
    fidx[nfidx].base = strdup(de->d_name);
    fidx[nfidx].full = strdup(full);
    if (fidx[nfidx].base && fidx[nfidx].full) nfidx++;
  }
  closedir(dp);
}

static void index_free(void) {
  for (int i = 0; i < nfidx; i++) { free(fidx[i].base); free(fidx[i].full); }
  free(fidx);
  fidx = NULL;
  nfidx = cfidx = 0;
}

static const char *index_find(const char *base) {
  for (int i = 0; i < nfidx; i++)
    if (!strcasecmp(fidx[i].base, base)) return fidx[i].full;
  return NULL;
}

// valor de un atributo dentro de una etiqueta (s apunta después del nombre)
static int xattr(const char *s, const char *end, const char *name, char *out, size_t n) {
  size_t nl = strlen(name);
  out[0] = 0;
  for (const char *p = s; p + nl + 2 < end; p++) {
    if ((p == s || isspace((unsigned char)p[-1])) && !strncmp(p, name, nl) && p[nl] == '=' &&
        (p[nl + 1] == '"' || p[nl + 1] == '\'')) {
      char q = p[nl + 1];
      const char *v = p + nl + 2;
      size_t o = 0;
      while (v < end && *v != q && o + 4 < n) {
        if (*v == '&') {
          const char *sc = memchr(v, ';', (size_t)(end - v));
          if (sc && sc - v < 10) {
            uint32_t c = 0;
            if (!strncmp(v, "&amp;", 5)) c = '&';
            else if (!strncmp(v, "&lt;", 4)) c = '<';
            else if (!strncmp(v, "&gt;", 4)) c = '>';
            else if (!strncmp(v, "&quot;", 6)) c = '"';
            else if (!strncmp(v, "&apos;", 6)) c = '\'';
            else if (v[1] == '#') c = (uint32_t)(v[2] == 'x' ? strtoul(v + 3, NULL, 16) : strtoul(v + 2, NULL, 10));
            if (c) {
              o += put_utf8(out + o, n - o, c);
              v = sc + 1;
              continue;
            }
          }
        }
        out[o++] = *v++;
      }
      out[o] = 0;
      return 1;
    }
  }
  return 0;
}

static void url_decode(const char *in, char *out, size_t n) {
  size_t o = 0;
  for (const char *p = in; *p && o + 1 < n; p++) {
    if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
      char h[3] = {p[1], p[2], 0};
      out[o++] = (char)strtol(h, NULL, 16);
      p += 2;
    } else {
      out[o++] = *p;
    }
  }
  out[o] = 0;
}

// ruta del XML (file://localhost/...) -> archivo en la Brick
static void resolve_location(const char *loc, char *out, size_t n) {
  char dec[1024];
  url_decode(loc, dec, sizeof dec);
  const char *p = dec;
  if (!strncmp(p, "file://localhost", 16)) p += 16;
  else if (!strncmp(p, "file://", 7)) p += 7;
  // "/C:/..." de Windows
  if (p[0] == '/' && isalpha((unsigned char)p[1]) && p[2] == ':') p += 3;
  if (file_exists(p)) { snprintf(out, n, "%s", p); return; }
  const char *base = strrchr(p, '/');
  if (!base) base = strrchr(p, '\\');
  base = base ? base + 1 : p;
  const char *f = index_find(base);
  snprintf(out, n, "%s", f ? f : "");
}

// recorre etiquetas: devuelve el inicio de la siguiente "<" y su fin ">"
static const char *next_tag(const char *p, const char *end, const char **tend) {
  while (p < end) {
    const char *lt = memchr(p, '<', (size_t)(end - p));
    if (!lt) return NULL;
    if (!strncmp(lt, "<!--", 4)) {
      const char *e = strstr(lt, "-->");
      if (!e) return NULL;
      p = e + 3;
      continue;
    }
    const char *gt = memchr(lt, '>', (size_t)(end - lt));
    if (!gt) return NULL;
    *tend = gt;
    return lt;
  }
  return NULL;
}

static int tag_is(const char *t, const char *name) {
  size_t l = strlen(name);
  return !strncmp(t + 1, name, l) && (isspace((unsigned char)t[1 + l]) || t[1 + l] == '>' || t[1 + l] == '/');
}

int rb_open_xml(RbLib *lib, const char *xml_path, const char *search_dir) {
  memset(lib, 0, sizeof *lib);
  snprintf(lib->root, sizeof lib->root, "%s", xml_path);
  lib->is_xml = 1;
  size_t len = 0;
  char *buf = (char *)read_file(xml_path, &len);
  if (!buf) return 0;
  if (!strstr(buf, "<DJ_PLAYLISTS")) { free(buf); return 0; }

  // índice de audio: carpeta del XML y carpeta de música
  index_free();
  char dir[1024];
  snprintf(dir, sizeof dir, "%s", xml_path);
  char *sl = strrchr(dir, '/');
  if (sl) *sl = 0;
  index_dir(dir, 0);
  if (search_dir && strcmp(search_dir, dir)) index_dir(search_dir, 0);

  const char *end = buf + len, *p = buf, *te;
  int ct = 0, cl = 0, ce = 0;
  int section = 0;            // 1 colección, 2 playlists
  RbTrack *cur = NULL;        // pista abierta en la colección
  uint32_t stack[64];
  int sp = 0, keytype[64];
  uint32_t next_list = 1;
  char v[1024];
  while ((p = next_tag(p, end, &te))) {
    const char *t = p;
    p = te + 1;
    int closing = t[1] == '/', selfclose = te[-1] == '/';
    if (closing) {
      if (!strncmp(t, "</COLLECTION", 12)) section = 0;
      else if (!strncmp(t, "</PLAYLISTS", 11)) section = 0;
      else if (!strncmp(t, "</TRACK", 7)) cur = NULL;
      else if (!strncmp(t, "</NODE", 6) && sp > 0) sp--;
      continue;
    }
    if (tag_is(t, "COLLECTION")) { section = 1; continue; }
    if (tag_is(t, "PLAYLISTS")) { section = 2; sp = 0; continue; }
    if (section == 1 && tag_is(t, "TRACK")) {
      GROW(lib->t, lib->nt, ct);
      RbTrack *tr = &lib->t[lib->nt];
      memset(tr, 0, sizeof *tr);
      tr->grid_first = -1;
      tr->cue = -1;
      xattr(t, te, "TrackID", v, sizeof v);
      tr->id = (uint32_t)strtoul(v, NULL, 10);
      xattr(t, te, "Name", tr->title, sizeof tr->title);
      xattr(t, te, "Artist", tr->artist, sizeof tr->artist);
      xattr(t, te, "Tonality", tr->key, sizeof tr->key);
      if (xattr(t, te, "AverageBpm", v, sizeof v)) tr->bpm = (float)atof(v);
      if (xattr(t, te, "Location", v, sizeof v)) {
        snprintf(tr->loc, sizeof tr->loc, "%s", v);
        resolve_location(v, tr->path, sizeof tr->path);
      }
      lib->nt++;
      cur = selfclose ? NULL : tr;
      continue;
    }
    if (section == 1 && cur && tag_is(t, "TEMPO")) {
      if (cur->grid_first < 0 && xattr(t, te, "Inizio", v, sizeof v)) {
        double ini = atof(v);
        char bb[32], bt[16];
        xattr(t, te, "Bpm", bb, sizeof bb);
        xattr(t, te, "Battito", bt, sizeof bt);
        float bpm = (float)atof(bb);
        int battito = atoi(bt);
        if (bpm > 0) {
          // pasar al golpe 1 del compás
          int k = battito >= 1 && battito <= 4 ? (5 - battito) % 4 : 0;
          cur->grid_first = ini + k * 60.0 / bpm;
          cur->grid_bpm = bpm;
        }
      }
      continue;
    }
    if (section == 1 && cur && tag_is(t, "POSITION_MARK")) {
      char ty[8], num[8];
      xattr(t, te, "Type", ty, sizeof ty);
      xattr(t, te, "Num", num, sizeof num);
      if (atoi(ty) == 0 && atoi(num) == -1 && xattr(t, te, "Start", v, sizeof v)) {
        double s = atof(v);
        if (cur->cue < 0 || s < cur->cue) cur->cue = s;
      }
      continue;
    }
    if (section == 2 && tag_is(t, "NODE")) {
      char ty[8], nm[128], kt[8];
      xattr(t, te, "Type", ty, sizeof ty);
      xattr(t, te, "Name", nm, sizeof nm);
      xattr(t, te, "KeyType", kt, sizeof kt);
      uint32_t parent = sp > 0 ? stack[sp - 1] : 0;
      int is_root = sp == 0 && !strcmp(nm, "ROOT");
      uint32_t id = is_root ? 0 : next_list++;
      if (!is_root) {
        GROW(lib->l, lib->nl, cl);
        RbList *l = &lib->l[lib->nl++];
        l->id = id;
        l->parent = parent;
        l->sort = lib->nl;
        l->folder = atoi(ty) == 0;
        snprintf(l->name, sizeof l->name, "%s", nm);
      }
      if (!selfclose && sp < 64) {
        keytype[sp] = atoi(kt);
        stack[sp++] = id;
      }
      continue;
    }
    if (section == 2 && sp > 0 && tag_is(t, "TRACK")) {
      if (!xattr(t, te, "Key", v, sizeof v)) continue;
      uint32_t tid = 0;
      if (keytype[sp - 1] == 1) {
        for (int i = 0; i < lib->nt; i++)
          if (!strcmp(lib->t[i].loc, v)) { tid = lib->t[i].id; break; }
      } else {
        tid = (uint32_t)strtoul(v, NULL, 10);
      }
      GROW(lib->e, lib->ne, ce);
      lib->e[lib->ne].pl = stack[sp - 1];
      lib->e[lib->ne].tr = tid;
      lib->e[lib->ne].idx = lib->ne;
      lib->ne++;
      continue;
    }
  }
  free(buf);
  index_free();
  rb_sort(lib);
  return lib->nt > 0;

oom:
  free(buf);
  index_free();
  rb_free(lib);
  return 0;
}

// ---------------------------------------------------------------------------
// utilidades comunes
// ---------------------------------------------------------------------------

static int track_id_cmp(const void *a, const void *b) {
  uint32_t x = ((const RbTrack *)a)->id, y = ((const RbTrack *)b)->id;
  return x < y ? -1 : x > y;
}

static int entry_cmp(const void *a, const void *b) {
  const RbEntry *x = a, *y = b;
  if (x->pl != y->pl) return x->pl < y->pl ? -1 : 1;
  return x->idx < y->idx ? -1 : x->idx > y->idx;
}

void rb_sort(RbLib *lib) {
  if (lib->nt) qsort(lib->t, lib->nt, sizeof *lib->t, track_id_cmp);
  if (lib->ne) qsort(lib->e, lib->ne, sizeof *lib->e, entry_cmp);
}

RbTrack *rb_track(RbLib *lib, uint32_t id) {
  int lo = 0, hi = lib->nt - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    if (lib->t[m].id == id) return &lib->t[m];
    if (lib->t[m].id < id) lo = m + 1;
    else hi = m - 1;
  }
  return NULL;
}

void rb_free(RbLib *lib) {
  free(lib->t);
  free(lib->l);
  free(lib->e);
  lib->t = NULL;
  lib->l = NULL;
  lib->e = NULL;
  lib->nt = lib->nl = lib->ne = 0;
}
