// Pick a square VoiceQR version by sampling actual color transitions on the
// perspective-corrected grid. Do not change the JAB mask, palette or data.
#include "jabcode.h"

#include "detector.h"
#include <math.h>
#include <stdlib.h>

static int findGrid(jab_bitmap *image, jab_finder_pattern *fp, jab_point *q) {
  double best = 0;
  int side = 0;
  for (int n = 21; n <= 145; n += 4) {
    jab_vector2d dims = {n, n};
    jab_perspective_transform *pt =
        q ? perspectiveTransform(0, 0, n, 0, n, n, 0, n, q[0].x, q[0].y, q[1].x,
                                 q[1].y, q[2].x, q[2].y, q[3].x, q[3].y)
          : getPerspectiveTransform(fp[0].center, fp[1].center, fp[2].center,
                                    fp[3].center, dims);
    if (!pt)
      continue;
    int sum = 0, count = 0;
    // On a correct grid, channel differences across the module boundary
    // are much larger than differences across the middle of a cell.
    for (int i = 1; i <= 16; i++) {
      float y = 0.5f + (int)(i * n / 17.0f);
      for (int j = 1; j < n - 1; j++) {
        jab_point p[] = {{j - .26f, y}, {j + .26f, y}, {j + .74f, y},
                         {y, j - .26f}, {y, j + .26f}, {y, j + .74f}};
        warpPoints(pt, p, 6);
        for (int a = 0; a < 6; a += 3) {
          const jab_byte *q[3];
          int valid = 1;
          for (int t = 0; t < 3; t++) {
            float x = p[a + t].x, z = p[a + t].y;
            if (!(x >= 0 && x < image->width && z >= 0 && z < image->height)) {
              valid = 0;
              break;
            }
            q[t] = image->pixel + 4 * ((int)z * image->width + (int)x);
          }
          if (valid) {
            for (int k = 0; k < 3; k++) {
              sum += abs(q[0][k] - q[1][k]) - abs(q[1][k] - q[2][k]);
            }
            count++;
          }
        }
      }
    }
    free(pt);
    if (count > n * 28 && sum > best * count) {
      best = (double)sum / count;
      side = n;
    }
  }
  return best > 36 ? side : 0;
}

int voiceqrGridSide(jab_bitmap *image, jab_finder_pattern *fp) {
  return findGrid(image, fp, NULL);
}
int voiceqrOuterSide(jab_bitmap *image, jab_point *q) {
  return findGrid(image, NULL, q);
}
