// Pick a square VoiceQR version by sampling actual color transitions on the
// perspective-corrected grid. Do not change the JAB mask, palette or data.
#include "jabcode.h"

#include "detector.h"
#include "capture.h"
#include <math.h>
#include <stdlib.h>

// Score a few strips first, then rescore only the best candidates.
// The comparison uses actual RGB edges, independent of palette size.
static double scoreGrid(jab_bitmap *image, jab_finder_pattern *fp,
                        jab_point *q, int n, int strips, int samples) {
    jab_vector2d dims = {n, n};
    jab_perspective_transform *pt =
        q ? perspectiveTransform(0, 0, n, 0, n, n, 0, n, q[0].x, q[0].y, q[1].x,
                                 q[1].y, q[2].x, q[2].y, q[3].x, q[3].y)
          : getPerspectiveTransform(fp[0].center, fp[1].center, fp[2].center,
                                    fp[3].center, dims);
    if (!pt) return 0;
    int sum = 0, count = 0;
    // On a correct grid, channel differences across the module boundary
    // are much larger than differences across the middle of a cell.
    for (int i = 1; i <= strips; i++) {
      float y = 0.5f + (int)(i * n / (float)(strips+1));
      for (int col = 0; col < samples; col++) {
        int j = 1 + (col*(n-2) + (i*13)%samples)/samples;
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
    return count*4 >= strips*samples*7 ? (double)sum/count : 0;
}

static int findGrid(jab_bitmap *image, jab_finder_pattern *fp, jab_point *q) {
  static _Thread_local int recent;
  const int pixels = image->width < image->height ? image->width : image->height;
  if (jabInFrame() && recent &&
      scoreGrid(image,fp,q,recent,10,MIN(96,recent-2)) > 72)
    return recent;
  int choices[4] = {0};
  double scores[4] = {0};
  for (int version=1; version<=JAB_MAX_VERSION; ++version) {
    int n = VERSION2SIZE(version);
    if (n*2 > pixels) break;
    double score=scoreGrid(image,fp,q,n,5,MIN(40,n-2));
    if (score <= scores[3]) continue;
    int pos=3;
    while (pos && score>scores[pos-1]) {
      scores[pos]=scores[pos-1];
      choices[pos]=choices[pos-1];
      --pos;
    }
    scores[pos]=score;
    choices[pos]=n;
  }
  int side=0;
  double best=36;
  for (int i=0; i<4 && choices[i]; ++i) {
    int n=choices[i];
    double score=scoreGrid(image,fp,q,n,16,MIN(160,n-2));
    if (score>best) { best=score; side=n; }
  }
  if (jabInFrame()) recent=side;
  return side;
}

int voiceqrGridSide(jab_bitmap *image, jab_finder_pattern *fp) {
  return findGrid(image, fp, NULL);
}
int voiceqrOuterSide(jab_bitmap *image, jab_point *q) {
  return findGrid(image, NULL, q);
}
