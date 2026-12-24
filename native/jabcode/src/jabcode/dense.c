// VoiceQR camera decoding for 16..256-color primary JAB symbols.
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "capture.h"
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

// Keep only sufficient statistics in rectified module space. Pixels
// from different poses must never be averaged in sensor coordinates.
typedef struct { float sum, weight; } Estimate;
typedef struct {
    long long stream, last;
    int width, height, colors, mask, wc, wr, frames;
    unsigned char signature[144];
    Estimate *values;
} Burst;

static Burst burst;
static long long frameTime;
static int accumulated;

static void clearBurst(void)
{
    free(burst.values);
    memset(&burst, 0, sizeof burst);
}

void jabStartFrame(long long stream, long long millis)
{
    if (stream != burst.stream || millis-burst.last > 850 || millis < burst.last)
        clearBurst();
    burst.stream = stream;
    frameTime = millis;
    accumulated = 0;
}

void jabFinishFrame(int success)
{
    if (success) clearBurst();
    frameTime = 0;
    accumulated = 0;
}

int jabInFrame(void) { return frameTime != 0; }
int jabAccumulated(void) { return accumulated; }

// Compare a spatial fingerprint as well as protected metadata. Two codes
// in a series often share all header fields. Ignore uniform exposure shifts.
static Estimate *beginEstimate(const jab_bitmap *m, const jab_decoded_symbol *s,
                               const jab_byte *map, int colors)
{
    if (!frameTime || accumulated || colors < 16) return NULL;
    int width=m->width, height=m->height, wc=s->metadata.ecl.x, wr=s->metadata.ecl.y;
    unsigned char key[144];
    int changed=0, count=0;
    for (int i=0; i<144; ++i) {
        int pos=((2*i+1)*width*height)/288;
        while (pos<width*height && map[pos]) ++pos;
        if (pos>=width*height) { key[i]=0; continue; }
        const jab_byte *p=m->pixel+pos*(m->bits_per_pixel/8);
        int a=p[0]-p[2], b=p[1]-p[2];
        key[i]=(a>22) | ((a<-22)<<1) | ((b>22)<<2) | ((b<-22)<<3);
        int old=burst.signature[i];
        if (((old&1) && a<-22) || ((old&2) && a>22) ||
            ((old&4) && b<-22) || ((old&8) && b>22)) ++changed;
        ++count;
    }
    int match=burst.values && burst.width==width && burst.height==height &&
        burst.colors==colors && burst.mask==s->metadata.mask_type &&
        burst.wc==wc && burst.wr==wr && changed*6<count && burst.frames<5;
    if (!match) {
        long long stream=burst.stream;
        clearBurst();
        burst.stream=stream;
        burst.values=calloc(3*width*height,sizeof(Estimate));
        if (!burst.values) return NULL;
        burst.width=width;
        burst.height=height;
        burst.colors=colors;
        burst.mask=s->metadata.mask_type;
        burst.wc=wc;
        burst.wr=wr;
        memcpy(burst.signature,key,sizeof key);
    }
    burst.last=frameTime;
    accumulated=++burst.frames;
    return burst.values;
}

// Isolate cross-channel response using pairs in each reference cube
// which differ in exactly one coordinate. Require agreement across corners.
// The curves already include the response at average channel intensity,
// so subtract only the departure from that midpoint.
static void estimateLeak(const jab_byte *palette, int colors, const int *levels,
                         float leak[3][3])
{
    int stride=1;
    for (int source=2; source>=0; --source) {
        int delta=stride*(levels[source]-1);
        for (int dest=0; dest<3; ++dest) {
            if (source==dest) continue;
            float gains[4];
            int good=0;
            for (int corner=0; corner<4; ++corner) {
                const jab_byte *p=palette+3*corner*colors;
                int signal=0, response=0, pairs=0;
                for (int i=0; i<colors; ++i) {
                    if ((i/stride)%levels[source]) continue;
                    int range=p[3*(i+delta)+source]-p[3*i+source];
                    int diff=p[3*(i+delta)+dest]-p[3*i+dest];
                    if (range<80 || abs(diff)*3>range) continue;
                    signal+=range;
                    response+=diff;
                    ++pairs;
                }
                if (pairs<colors/levels[source]/2 || !signal) continue;
                float gain=(float)response/signal;
                int at=good++;
                while (at && gains[at-1]>gain) {
                    gains[at]=gains[at-1];
                    --at;
                }
                gains[at]=gain;
            }
            if (good<3) continue;
            float mid=(gains[(good-1)/2]+gains[good/2])*.5f;
            if (fabsf(mid)<.012f || fabsf(mid)>.24f) continue;
            int votes=0;
            for (int k=0;k<good;++k) votes+=fabsf(gains[k]-mid)<.05f;
            if (votes>=3) leak[dest][source]=.8f*mid;
        }
        stride*=levels[source];
    }
}

// Convert a channel into fractional palette levels before combining frames.
// Use the local distance between levels to downweight weak contrast. Limit
// the influence of isolated samples far from an established estimate.
static float channelEstimate(float sample, const float *curve, int n, int level,
                             Estimate *history, float *quality)
{
    int lo=level-(sample<curve[level]);
    lo=lo<0 ? 0 : lo>n-2 ? n-2 : lo;
    float gap=fmaxf(5,curve[lo+1]-curve[lo]);
    float x=lo+(sample-curve[lo])/gap;
    x=fminf(n-1,fmaxf(0,x));
    float weight=fminf(1.0f,gap*(n-1)/205.0f);
    if (history) {
        if (history->weight>0) {
            float delta=fabsf(x-history->sum/history->weight);
            if (delta>1.0f) weight/=delta*delta;
        }
        history->sum+=x*weight;
        history->weight+=weight;
        x=history->sum/history->weight;
        weight=fminf(1.0f,history->weight);
    }
    *quality=weight;
    return x;
}

// Distances to the closest competing level of each bit. A mask XOR
// changes bit polarity but preserves this magnitude and the MSB-first order.
static void bitConfidence(jab_byte **dst, float x, int nearest, int n, float quality)
{
    float residual=x-nearest;
    for (int bit=n/2; bit; bit/=2) {
        int base=(nearest/bit)*bit;
        float dist=4;
        if (base>0) dist=x-(base-1);
        if (base+bit<n) dist=fminf(dist,base+bit-x);
        float margin=fmaxf(0,dist*dist-residual*residual);
        *(*dst)++=(jab_byte)(1+fminf(95,36*quality*margin));
    }
}

jab_data *jabDenseData(const jab_bitmap *m, const jab_decoded_symbol *s, const jab_byte *map,
                       jab_byte **confidence)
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
    Estimate *history=beginEstimate(m,s,map,colors);
    if (jabInFrame()) *confidence=malloc(w*h*(s->metadata.Nc+1));
    jab_byte *reliability=*confidence;
    float leak[3][3]={{0}};
    if (reliability && colors>=64) estimateLeak(s->palette,colors,levels,leak);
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
            for (int c = 0; c < 3; ++c) {
                float sample=rgb[c];
                if (reliability && colors>=64) {
                    for (int k=0;k<3;++k) {
                        float mid=.5f*(r.level[k][0]+r.level[k][levels[k]-1]);
                        sample-=leak[c][k]*(rgb[k]-mid);
                    }
                }
                int level=quantize(sample,r.level[c],levels[c]);
                if (reliability) {
                    float quality;
                    float estimate=channelEstimate(sample,r.level[c],levels[c],level,
                                             history ? history+3*index+c : NULL,&quality);
                    level=(int)(estimate+.5f);
                    bitConfidence(&reliability,estimate,level,levels[c],quality);
                }
                value=value*levels[c]+level;
            }
            out->data[out->length++] = (jab_char)value;
        }
    }
    return out;
}
