// prueba del detector de tempo: bpmtest archivo... -> "archivo bpm golpe1_s"
#include "../src/torna.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  if (getenv("BPM_LO")) bpm_range_lo = (float)atof(getenv("BPM_LO"));
  for (int i = 1; i < argc; i++) {
    volatile float pr = 0;
    char err[160];
    Track *t = track_load(argv[i], &pr, err, sizeof err);
    if (!t) { printf("%s ERROR %s\n", argv[i], err); continue; }
    track_analyze(t, 1);
    printf("%s %.3f %.4f\n", argv[i], t->bpm, t->first_beat / t->srate);
    track_free(t);
  }
  return 0;
}
