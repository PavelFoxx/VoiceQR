/**
 * libjabcode - JABCode Encoding/Decoding Library
 *
 * Copyright 2016 by Fraunhofer SIT. All rights reserved.
 * See LICENSE file for full terms of use and distribution.
 *
 * Contact: Huajian Liu <liu@sit.fraunhofer.de>
 *			Waldemar Berchtold <waldemar.berchtold@sit.fraunhofer.de>
 *
 * @file sample.c
 * @brief Symbol sampling
 */

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "jabcode.h"
#include "detector.h"
#include "decoder.h"
#include "encoder.h"
#include "capture.h"

#define SAMPLE_AREA_WIDTH	(CROSS_AREA_WIDTH / 2 - 2) //width of the columns where the metadata and palette in slave symbol are located
#define SAMPLE_AREA_HEIGHT	20	//height of the metadata rows including the first row, though it does not contain metadata

// A planar transform alone leaves local errors from lens distortion and
// bent paper. Locate the yellow core between two cyan neighbors on each
// axis. The midpoint between both color transitions is a subpixel anchor.
static float redBlue(const jab_bitmap *im, float x, float y)
{
    x-=.5f;
    y-=.5f;
    if (!(x>=0 && y>=0 && x<im->width-1 && y<im->height-1)) return 0;
    int col=(int)x, row=(int)y;
    float u=x-col, v=y-row;
    const jab_byte *p=im->pixel+4*(row*im->width+col);
    float a=(1-u)*(p[0]-p[2])+u*(p[4]-p[6]);
    p+=4*im->width;
    float b=(1-u)*(p[0]-p[2])+u*(p[4]-p[6]);
    return (1-v)*a+v*b;
}

static int crossing(const jab_bitmap *im, jab_point center, jab_point dir, float *offset)
{
    float s[17];
    int peak=8;
    for (int i=0; i<=16; ++i) {
        float t=(i-8)*.15f;
        s[i]=redBlue(im,center.x+t*dir.x,center.y+t*dir.y);
    }
    for (int i=5;i<=11;++i) if (s[i]>s[peak]) peak=i;
    if (s[peak]<45) return 0;
    int l=peak,r=peak;
    while (l>0 && s[l]>0) --l;
    while (r<16 && s[r]>0) ++r;
    if (s[l]>0 || s[r]>0 || r-l<4 || r-l>11) return 0;
    float left=l-s[l]/(s[l+1]-s[l]);
    float right=r+s[r]/(s[r-1]-s[r]);
    if (right-left<4 || right-left>9) return 0;
    *offset=(left+right-16)*.075f;
    return fabsf(*offset)<.52f;
}

typedef struct {
    int count, pos[30];
    jab_point shift[30][30];
} AnchorGrid;

static void registerGrid(AnchorGrid *grid, jab_bitmap *im,
                         jab_perspective_transform *pt, int side)
{
    int idx=SIZE2VERSION(side)-1;
    int n=jabAnchorCount(idx);
    if (n<3 || n>30) return;
    grid->count=n;
    for (int k=0;k<n;++k) grid->pos[k]=jabAnchor(idx,k);
    for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
        if ((x==0 || x==n-1) && (y==0 || y==n-1)) continue;
        float u=grid->pos[x]+.5f, v=grid->pos[y]+.5f;
        jab_point p[]={{u,v},{u+1,v},{u,v+1}};
        warpPoints(pt,p,3);
        jab_point dx={p[1].x-p[0].x,p[1].y-p[0].y};
        jab_point dy={p[2].x-p[0].x,p[2].y-p[0].y};
        float a,b;
        if (!crossing(im,p[0],dx,&a) || !crossing(im,p[0],dy,&b)) continue;
        grid->shift[y][x]=(jab_point){.88f*(a*dx.x+b*dy.x),.88f*(a*dx.y+b*dy.y)};
    }
}

static void adjustRow(const AnchorGrid *g, jab_point *points, int w, int y)
{
    int r=0, c=0;
    while (r+2<g->count && g->pos[r+1]<y) ++r;
    float v=(float)(y-g->pos[r])/(g->pos[r+1]-g->pos[r]);
    v=fminf(1,fmaxf(0,v));
    for (int x=0;x<w;++x) {
        while (c+2<g->count && g->pos[c+1]<x) ++c;
        float u=(float)(x-g->pos[c])/(g->pos[c+1]-g->pos[c]);
        u=fminf(1,fmaxf(0,u));
        const jab_point *a=g->shift[r]+c, *b=g->shift[r+1]+c;
        points[x].x+=(1-v)*((1-u)*a[0].x+u*a[1].x)+v*((1-u)*b[0].x+u*b[1].x);
        points[x].y+=(1-v)*((1-u)*a[0].y+u*a[1].y)+v*((1-u)*b[0].y+u*b[1].y);
    }
}

static jab_bitmap* sampleGrid(jab_bitmap* bitmap, jab_perspective_transform* pt,
                              jab_vector2d side_size, int primary)
{
	jab_int32 mtx_bytes_per_pixel = bitmap->bits_per_pixel / 8;
	jab_int32 mtx_bytes_per_row = side_size.x * mtx_bytes_per_pixel;
	jab_bitmap* matrix = (jab_bitmap*)malloc(sizeof(jab_bitmap) + side_size.x*side_size.y*mtx_bytes_per_pixel*sizeof(jab_byte));
	if(matrix == NULL)
	{
		reportError("Memory allocation for symbol bitmap matrix failed");
		return NULL;
	}
	matrix->channel_count = bitmap->channel_count;
	matrix->bits_per_channel = bitmap->bits_per_channel;
	matrix->bits_per_pixel = matrix->bits_per_channel * matrix->channel_count;
	matrix->width = side_size.x;
	matrix->height= side_size.y;

	jab_int32 bmp_bytes_per_pixel = bitmap->bits_per_pixel / 8;
	jab_int32 bmp_bytes_per_row = bitmap->width * bmp_bytes_per_pixel;

	AnchorGrid grid={0};
    if (primary && jabInFrame() && side_size.x==side_size.y && side_size.x>=41 &&
        side_size.x<=512 && bitmap->bits_per_pixel==32)
        registerGrid(&grid,bitmap,pt,side_size.x);
    jab_point points[side_size.x];
    for(jab_int32 i=0; i<side_size.y; i++)
    {
		for(jab_int32 j=0; j<side_size.x; j++)
		{
			points[j].x = (jab_float)j + 0.5f;
			points[j].y = (jab_float)i + 0.5f;
		}
		warpPoints(pt, points, side_size.x);
        if (grid.count) adjustRow(&grid,points,side_size.x,i);
		for(jab_int32 j=0; j<side_size.x; j++)
		{
            if (!isfinite(points[j].x) || !isfinite(points[j].y)) {
                free(matrix);
                return NULL;
            }
            jab_int32 mapped_x = (jab_int32)points[j].x;
			jab_int32 mapped_y = (jab_int32)points[j].y;
			if(mapped_x < 0 || mapped_x > bitmap->width-1)
			{
				if(mapped_x == -1) mapped_x = 0;
				else if(mapped_x ==  bitmap->width) mapped_x = bitmap->width - 1;
				else {free(matrix);return NULL;}
			}
			if(mapped_y < 0 || mapped_y > bitmap->height-1)
			{
				if(mapped_y == -1) mapped_y = 0;
				else if(mapped_y ==  bitmap->height) mapped_y = bitmap->height - 1;
				else {free(matrix);return NULL;}
			}
            // Stay inside the cell on phone frames. For narrow modules
            // use subpixel sampling; for wider ones smooth the center.
            int k = j+1 < side_size.x ? j+1 : (j ? j-1 : j);
            float dx = points[k].x - points[j].x;
            float dy = points[k].y - points[j].y;
            jab_byte *out = matrix->pixel + i*mtx_bytes_per_row + j*mtx_bytes_per_pixel;
            if (dx*dx + dy*dy < 36.0f) {
                float u = MAX(0.0f, MIN(bitmap->width-1.0f, points[j].x-0.5f));
                float v = MAX(0.0f, MIN(bitmap->height-1.0f, points[j].y-0.5f));
                int x = (int)u, y = (int)v;
                const jab_byte *p = bitmap->pixel + y*bmp_bytes_per_row + x*bmp_bytes_per_pixel;
                int right = x+1 < bitmap->width ? bmp_bytes_per_pixel : 0;
                int down = y+1 < bitmap->height ? bmp_bytes_per_row : 0;
                u -= x;
                v -= y;
                for (int c = 0; c < matrix->channel_count; ++c) {
                    float top = p[c] + u*(p[right+c]-p[c]);
                    float bottom = p[down+c] + u*(p[down+right+c]-p[down+c]);
                    out[c] = (jab_byte)(top + v*(bottom-top) + .5f);
                }
                continue;
            }
            int left = mapped_x > 0 ? -bmp_bytes_per_pixel : 0;
            int right = mapped_x+1 < bitmap->width ? bmp_bytes_per_pixel : 0;
            int top = mapped_y > 0 ? -bmp_bytes_per_row : 0;
            int bottom = mapped_y+1 < bitmap->height ? bmp_bytes_per_row : 0;
            for (int c = 0; c < matrix->channel_count; ++c) {
                const jab_byte *p = bitmap->pixel + mapped_y*bmp_bytes_per_row + mapped_x*bmp_bytes_per_pixel + c;
                int sum = 4*p[0] + 2*(p[top]+p[bottom]+p[left]+p[right])
                        + p[top+left]+p[top+right]+p[bottom+left]+p[bottom+right];
                out[c] = (jab_byte)((sum+8)/16);
#if TEST_MODE
				test_mode_bitmap->pixel[mapped_y*bmp_bytes_per_row + mapped_x*bmp_bytes_per_pixel + c] = test_mode_color;
				if(c == 3 && test_mode_color == 0)
                    test_mode_bitmap->pixel[mapped_y*bmp_bytes_per_row + mapped_x*bmp_bytes_per_pixel + c] = 255;
#endif
			}
		}
    }
	return matrix;
}

jab_bitmap* sampleSymbol(jab_bitmap* im, jab_perspective_transform* pt, jab_vector2d size)
{
    return sampleGrid(im,pt,size,0);
}

jab_bitmap* samplePrimary(jab_bitmap* im, jab_perspective_transform* pt, jab_vector2d size)
{
    return sampleGrid(im,pt,size,1);
}

/**
 * @brief Sample a cross area between the host and slave symbols
 * @param bitmap the image bitmap
 * @param pt the transformation matrix
 * @return the sampled area matrix
*/
jab_bitmap* sampleCrossArea(jab_bitmap* bitmap, jab_perspective_transform* pt)
{
	jab_int32 mtx_bytes_per_pixel = bitmap->bits_per_pixel / 8;
	jab_int32 mtx_bytes_per_row = SAMPLE_AREA_WIDTH * mtx_bytes_per_pixel;
	jab_bitmap* matrix = (jab_bitmap*)malloc(sizeof(jab_bitmap) + SAMPLE_AREA_WIDTH*SAMPLE_AREA_HEIGHT*mtx_bytes_per_pixel*sizeof(jab_byte));
	if(matrix == NULL)
	{
		reportError("Memory allocation for cross area bitmap matrix failed");
		return NULL;
	}
	matrix->channel_count = bitmap->channel_count;
	matrix->bits_per_channel = bitmap->bits_per_channel;
	matrix->bits_per_pixel = matrix->bits_per_channel * matrix->channel_count;
	matrix->width = SAMPLE_AREA_WIDTH;
	matrix->height= SAMPLE_AREA_HEIGHT;

	jab_int32 bmp_bytes_per_pixel = bitmap->bits_per_pixel / 8;
	jab_int32 bmp_bytes_per_row = bitmap->width * bmp_bytes_per_pixel;

	//only sample the area where the metadata and palette are located
	jab_point points[SAMPLE_AREA_WIDTH];
    for(jab_int32 i=0; i<SAMPLE_AREA_HEIGHT; i++)
    {
		for(jab_int32 j=0; j<SAMPLE_AREA_WIDTH; j++)
		{
			points[j].x = (jab_float)j + CROSS_AREA_WIDTH / 2 + 0.5f;
			points[j].y = (jab_float)i + 0.5f;
		}
		warpPoints(pt, points, SAMPLE_AREA_WIDTH);
		for(jab_int32 j=0; j<SAMPLE_AREA_WIDTH; j++)
		{
			jab_int32 mapped_x = (jab_int32)points[j].x;
			jab_int32 mapped_y = (jab_int32)points[j].y;
			if(mapped_x < 0 || mapped_x > bitmap->width-1)
			{
				if(mapped_x == -1) mapped_x = 0;
				else if(mapped_x ==  bitmap->width) mapped_x = bitmap->width - 1;
				else {free(matrix);return NULL;}
			}
			if(mapped_y < 0 || mapped_y > bitmap->height-1)
			{
				if(mapped_y == -1) mapped_y = 0;
				else if(mapped_y ==  bitmap->height) mapped_y = bitmap->height - 1;
				else {free(matrix);return NULL;}
			}
			for(jab_int32 c=0; c<matrix->channel_count; c++)
			{
				//get the average of pixel values in 3x3 neighborhood as the sampled value
				jab_float sum = 0;
				for(jab_int32 dx=-1; dx<=1; dx++)
				{
					for(jab_int32 dy=-1; dy<=1; dy++)
					{
						jab_int32 px = mapped_x + dx;
						jab_int32 py = mapped_y + dy;
						if(px < 0 || px > bitmap->width - 1)  px = mapped_x;
						if(py < 0 || py > bitmap->height - 1) py = mapped_y;
						sum += bitmap->pixel[py*bmp_bytes_per_row + px*bmp_bytes_per_pixel + c];
					}
				}
				jab_byte ave = (jab_byte)(sum / 9.0f + 0.5f);
				matrix->pixel[i*mtx_bytes_per_row + j*mtx_bytes_per_pixel + c] = ave;
				//matrix->pixel[i*mtx_bytes_per_row + j*mtx_bytes_per_pixel + c] = bitmap->pixel[mapped_y*bmp_bytes_per_row + mapped_x*bmp_bytes_per_pixel + c];
			}
		}
    }
	return matrix;
}

