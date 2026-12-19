// muestra lo que TORNA lee de una biblioteca de rekordbox:
//   rbdump /media/USB          (memoria exportada)
//   rbdump coleccion.xml [carpeta_de_musica]
#include "../src/torna.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "uso: rbdump RAIZ_USB | archivo.xml [carpeta]\n"); return 1; }
  RbLib lib;
  size_t l = strlen(argv[1]);
  int xml = l > 4 && !strcmp(argv[1] + l - 4, ".xml");
  int ok = xml ? rb_open_xml(&lib, argv[1], argc > 2 ? argv[2] : NULL) : rb_open_pdb(&lib, argv[1]);
  if (!ok) { printf("no se pudo leer\n"); return 1; }
  printf("%d pistas, %d listas, %d entradas\n", lib.nt, lib.nl, lib.ne);
  for (int i = 0; i < lib.nt; i++) {
    RbTrack *t = &lib.t[i];
    printf("  #%u  %s - %s  %.2f bpm  tono %s\n      %s\n", t->id, t->artist, t->title, t->bpm, t->key,
           t->path[0] ? t->path : "(sin archivo)");
    if (t->anlz[0]) {
      float bpm = 0; double db = -1, cue = -1;
      int g = rb_read_anlz(t->anlz, &bpm, &db, &cue);
      printf("      anlz %s: rejilla %d  %.3f bpm  golpe 1 %.3f s  cue %.3f s\n", t->anlz, g, bpm, db, cue);
    }
    if (t->grid_first >= 0 || t->cue >= 0)
      printf("      xml: rejilla %.2f bpm golpe 1 %.3f s  cue %.3f s\n", t->grid_bpm, t->grid_first, t->cue);
  }
  for (int i = 0; i < lib.nl; i++) {
    RbList *p = &lib.l[i];
    printf("  lista %u (padre %u, orden %u) %s %s:", p->id, p->parent, p->sort, p->folder ? "carpeta" : "playlist", p->name);
    for (int k = 0; k < lib.ne; k++) if (lib.e[k].pl == p->id) printf(" %u", lib.e[k].tr);
    printf("\n");
  }
  rb_free(&lib);
  return 0;
}
