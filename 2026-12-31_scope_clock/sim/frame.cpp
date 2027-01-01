// Prints the X and Y levels of one frame. Usage: frame SECONDS_SINCE_MIDNIGHT, or: frame unset
#include <stdio.h>
#include <stdlib.h>
#include "../face.h"
int main(int argc, char **argv) {
  static uint32_t out[FRAME_SAMPLES];
  static Face f;
  if (argc < 2) return 1;
  if (argv[1][0] == 'u') f.not_set(out); else f.clock(atoi(argv[1]), out);
  if (!f.complete()) { fprintf(stderr, "the drawing has too many pieces\n"); return 2; }
  for (int i = 0; i < FRAME_SAMPLES; i++) printf("%u %u\n", out[i] & 0xffff, out[i] >> 16);
}
