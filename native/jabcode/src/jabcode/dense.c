// VoiceQR camera decoding for 16..256-color primary JAB symbols.
#include <stdlib.h>
#include "jabcode.h"
#include "encoder.h"
#include "decoder.h"

typedef struct { float level[3][8]; } Reference;

static int cornerAt(const jab_bitmap *m, int x, int y)
{
    return y < m->height / 2 ? (x < m->width / 2 ? 0 : 1)
                              : (x < m->width / 2 ? 3 : 2);
}

// The second header uses saturated channels only. Derive a separate
// threshold for each channel from this corner's black and white modules.
jab_byte jabDenseHeader(const jab_bitmap *m, const jab_decoded_symbol *s, int x, int y)
{
    int colors = 1 << (s->metadata.Nc + 1);
    const jab_byte *black = s->palette + 3 * colors * cornerAt(m, x, y);
    const jab_byte *white = black + 3 * (colors - 1);
    const jab_byte *rgb = m->pixel + (m->width*y+x) * (m->bits_per_pixel/8);
    int value = 0;
    for (int c = 0; c < 3; ++c) {
        int threshold = white[c] > black[c]+55 ? (white[c]+black[c])/2 : 127;
        value = (value << 1) | (rgb[c] > threshold);
    }
    return value;
}

static float mix(float a, float b, float t) { return a + (b-a)*t; }

// Each component level occurs in many different reference colors. Use
// their median to avoid letting a single bright reflection set the gain.
static void measure(const jab_byte *palette, int colors, Reference *ref)
{
    int stride = 1;
    for (int c = 2; c >= 0; --c) {
        int levels = jabLevels(colors, c);
        float *curve = ref->level[c];
        for (int v = 0; v < levels; ++v) {
            int hist[256] = {0}, n = 0;
            for (int i = v*stride; i < colors; i += stride*levels)
                for (int j = 0; j < stride; ++j) {
                    ++hist[palette[3*(i+j)+c]];
                    ++n;
                }
            int median = 0, target = n/2;
            while (hist[median] <= target) target -= hist[median++];
            curve[v] = median;
        }
        // Keep the neutral endpoints if consistent with the other samples.
        for (int v = 0; v < levels; v += levels-1) {
            int anchor = palette[v == 0 ? c : 3*(colors-1)+c];
            if (abs(anchor - (int)curve[v]) <= 24)
                curve[v] = mix(curve[v], anchor, .35f);
        }
        stride *= levels;
    }
}

static int quantize(float value, const float *levels, int n)
{
    int lo = 0, hi = n-1;
    while (lo < hi) {
        int mid = (lo + hi)/2;
        if (2*value < levels[mid]+levels[mid+1]) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

// Refine the interpolated response to local illumination using data cells
// only. Shrink sparse clusters towards the calibrated curve. Reject an
// update when clipped/shadowed samples would collapse adjacent levels.
static void refine(Reference *ref, const jab_bitmap *m, const jab_byte *map,
                   int cx, int cy, const int *levels)
{
    int sum[3][8] = {{0}}, count[3][8] = {{0}};
    int step = m->bits_per_pixel/8;
    for (int y = MAX(0,cy-11); y <= MIN(m->height-1,cy+11); ++y)
        for (int x = MAX(0,cx-11); x <= MIN(m->width-1,cx+11); ++x) {
            int index = y*m->width+x;
            if (map[index]) continue;
            const jab_byte *rgb = m->pixel + step*index;
            for (int c = 0; c < 3; ++c) {
                int k = quantize(rgb[c], ref->level[c], levels[c]);
                sum[c][k] += rgb[c];
                ++count[c][k];
            }
        }
    for (int c = 0; c < 3; ++c) {
        float *curve = ref->level[c];
        for (int k = 0; k < levels[c]; ++k) {
            if (count[c][k] < 8) continue;
            float next = (sum[c][k]+16*curve[k])/(count[c][k]+16);
            if ((k == 0 || next > curve[k-1]+10) &&
                (k+1 == levels[c] || next < curve[k+1]-10))
                curve[k] = next;
        }
    }
}

static void interpolate(Reference *out, const Reference *tl, const Reference *tr,
                        const Reference *bl, const Reference *br,
                        float u, float v, const int *levels)
{
    for (int c = 0; c < 3; ++c)
        for (int k = 0; k < levels[c]; ++k)
            out->level[c][k] = mix(mix(tl->level[c][k], tr->level[c][k], u),
                                   mix(bl->level[c][k], br->level[c][k], u), v);
}

jab_data *jabDenseData(const jab_bitmap *m, const jab_decoded_symbol *s, const jab_byte *map)
{
    int colors = 1 << (s->metadata.Nc + 1);
    int levels[] = {jabLevels(colors, 0), jabLevels(colors, 1), jabLevels(colors, 2)};
    Reference corners[4];
    for (int i = 0; i < 4; ++i)
        measure(s->palette + 3*i*colors, colors, &corners[i]);
    // Replace washed-out channel references using the other corners.
    for (int c = 0; c < 3; ++c) {
        int good = 0;
        float avg[8] = {0};
        for (int i = 0; i < 4; ++i) {
            float *p = corners[i].level[c];
            int valid = p[levels[c]-1] - p[0] > 65;
            for (int k = 1; k < levels[c]; ++k)
                if (p[k] < p[k-1]+7) valid = 0;
            if (!valid) continue;
            good |= 1 << i;
            for (int k = 0; k < levels[c]; ++k) avg[k] += p[k];
        }
        int count = 0;
        for (int i = 0; i < 4; ++i) count += (good >> i) & 1;
        if (!count) return NULL;
        for (int i = 0; i < 4; ++i)
            if (!(good & (1 << i)))
                for (int k = 0; k < levels[c]; ++k)
                    corners[i].level[c][k] = avg[k]/count;
    }

    int w = m->width, h = m->height;
    int nx = (w+15)/16, ny = (h+15)/16;
    Reference grid[ny+1][nx+1];
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            Reference *r = &grid[j][i];
            interpolate(r, &corners[0], &corners[1], &corners[3], &corners[2],
                        (float)i/nx, (float)j/ny, levels);
            refine(r, m, map, i*(w-1)/nx, j*(h-1)/ny, levels);
        }

    jab_data *out = malloc(sizeof(jab_data) + w*h);
    if (!out) return NULL;
    out->length = 0;
    for (int x = 0; x < w; ++x) {
        float u = (float)x*nx/(w-1);
        int i = MIN((int)u, nx-1);
        for (int y = 0; y < h; ++y) {
            int index = y*w+x;
            if (map[index]) continue;
            float v = (float)y*ny/(h-1);
            int j = MIN((int)v, ny-1);
            Reference r;
            interpolate(&r, &grid[j][i], &grid[j][i+1], &grid[j+1][i], &grid[j+1][i+1],
                        u-i, v-j, levels);
            const jab_byte *rgb = m->pixel + index*(m->bits_per_pixel/8);
            int value = 0;
            for (int c = 0; c < 3; ++c)
                value = value*levels[c] + quantize(rgb[c], r.level[c], levels[c]);
            out->data[out->length++] = (jab_char)value;
        }
    }
    return out;
}
