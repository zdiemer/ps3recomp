/* Near-layer clip scale: only viewports squeezed into the front 1/128 of the
 * depth range are rescaled, and only when a scale is set. */
#include <stdio.h>
#include "rsx_near_layer.h"

static int failures;

static void expect(float z_scale, float z_offset, float near_scale, float want)
{
    float xy[2] = {0.5f, -0.25f};
    rsx_near_layer_apply(xy, z_scale, z_offset, near_scale);
    if (xy[0] != 0.5f * want || xy[1] != -0.25f * want) {
        printf("FAIL z=%g/%g scale=%g: got %g,%g want x%g\n",
               z_scale, z_offset, near_scale, xy[0], xy[1], want);
        ++failures;
    }
}

int main(void)
{
    const float k = 1.7320508f;
    expect(0.0012f, 0.0012f, k, k);           /* Haze weapon layer [0, 0.0024] */
    expect(0.0012f, 0.0012f, 1.0f, 1.0f);     /* no scale set */
    expect(0.0012f, 0.0012f, 0.0f, 1.0f);     /* invalid scale ignored */
    expect(0.4987f, 0.5013f, k, 1.0f);        /* world [0.0026, 1] */
    expect(0.5f, 0.5f, k, 1.0f);              /* full range: 2D and post passes */
    expect(0.0f, 0.0f, k, 1.0f);              /* flat range */
    expect(0.0039f, 0.0039f, k, k);           /* [0, 0.0078] still near */
    expect(0.004f, 0.0045f, k, 1.0f);         /* ends past 1/128 */
    expect(0.001f, 0.0005f, k, 1.0f);         /* starts below 0 */
    if (failures) return 1;
    printf("Near-layer clip scale: weapon layer, world, full-range, flat and boundary viewports pass.\n");
    return 0;
}
