/* Destination rectangle of the game image in the scanout. Pure arithmetic,
 * shared by the D3D12 presenter and the pointer mapping. */
#ifndef RSX_PRESENT_RECT_H
#define RSX_PRESENT_RECT_H
#include <stdint.h>

/* Largest rectangle with the content's aspect ratio inside the output,
 * centred; the whole output when stretching. Bars split their remainder with
 * the extra pixel on the right/bottom. */
static void rsx_present_rect(uint32_t out_w, uint32_t out_h, uint32_t content_w, uint32_t content_h,
                             int stretch, uint32_t rect[4])
{
    rect[0] = rect[1] = 0; rect[2] = out_w; rect[3] = out_h;
    if (stretch || !out_w || !out_h || !content_w || !content_h) return;
    if ((uint64_t)out_w * content_h > (uint64_t)out_h * content_w) {
        uint32_t w = (uint32_t)(((uint64_t)out_h * content_w + content_h / 2) / content_h);
        if (!w) w = 1;
        rect[0] = (out_w - w) / 2; rect[2] = w;
    } else {
        uint32_t h = (uint32_t)(((uint64_t)out_w * content_h + content_w / 2) / content_w);
        if (!h) h = 1;
        rect[1] = (out_h - h) / 2; rect[3] = h;
    }
}
#endif
