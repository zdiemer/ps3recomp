/* Presentation rectangle: aspect-preserving fit and stretch for the scanout
 * geometries the presenter sees (16:9, 16:10, ultrawide, portrait, odd sizes). */
#include <stdio.h>
#include "rsx_present_rect.h"

static int failures;

static void expect(uint32_t out_w, uint32_t out_h, int stretch,
                   uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t r[4];
    rsx_present_rect(out_w, out_h, 1280, 720, stretch, r);
    if (r[0] != x || r[1] != y || r[2] != w || r[3] != h) {
        printf("FAIL %ux%u stretch=%d: got %u,%u %ux%u want %u,%u %ux%u\n",
               out_w, out_h, stretch, r[0], r[1], r[2], r[3], x, y, w, h);
        ++failures;
    }
    /* The rectangle stays inside the output and keeps 16:9 within a pixel. */
    if (r[0] + r[2] > out_w || r[1] + r[3] > out_h) {
        printf("FAIL %ux%u: rectangle outside the output\n", out_w, out_h); ++failures;
    }
    if (!stretch && out_w && out_h) {
        const double aspect = (double)r[2] / r[3];
        const double tolerance = 16.0 / 9.0 * (1.0 / r[3] + 1.0 / r[2]);
        if (aspect < 16.0 / 9.0 - tolerance || aspect > 16.0 / 9.0 + tolerance) {
            printf("FAIL %ux%u: aspect %f\n", out_w, out_h, aspect); ++failures;
        }
    }
}

int main(void)
{
    expect(1920, 1080, 0, 0, 0, 1920, 1080);   /* 16:9: no bars */
    expect(2560, 1440, 0, 0, 0, 2560, 1440);
    expect(1920, 1200, 0, 0, 60, 1920, 1080);  /* 16:10: top/bottom bars */
    expect(3440, 1440, 0, 440, 0, 2560, 1440); /* 21:9: side bars */
    expect(5120, 1440, 0, 1280, 0, 2560, 1440);/* 32:9 */
    expect(1080, 1920, 0, 0, 656, 1080, 608);  /* portrait: 607.5 rounds up */
    expect(1001, 999, 0, 0, 218, 1001, 563);   /* odd sizes */
    expect(1281, 720, 0, 0, 0, 1280, 720);     /* odd extra column goes right */
    expect(1282, 720, 0, 1, 0, 1280, 720);
    expect(3440, 1440, 1, 0, 0, 3440, 1440);   /* stretch fills */
    expect(1080, 1920, 1, 0, 0, 1080, 1920);
    expect(0, 0, 0, 0, 0, 0, 0);               /* no window yet */
    if (failures) return 1;
    printf("present rect: all cases passed\n");
    return 0;
}
