/* Near-layer clip scale.
 *
 * Titles draw first-person geometry (the held weapon and arms) into a sliver
 * of the depth range in front of the world, so it never intersects walls:
 * Haze squeezes that layer into depth [0, 0.0024] and the world into
 * [0.0026, 1]. A port that widens a title's field of view scales clip-space
 * x/y of everything by k; scaling the near layer's x/y back by 1/k keeps the
 * weapon exactly as the title drew it, the separate weapon field of view PC
 * shooters use. Valid for projections without off-centre terms, where
 * widening scales clip x/y and nothing else.
 *
 * The RSX viewport maps clip z in [-1, 1] to [offset - scale, offset + scale].
 */
#ifndef RSX_NEAR_LAYER_H
#define RSX_NEAR_LAYER_H

#define RSX_NEAR_LAYER_MAX_DEPTH (1.0f / 128.0f)

/* Nonzero when the viewport's depth range lies inside [0, 1/128]. */
static inline int rsx_near_layer(float z_scale, float z_offset)
{
    return z_scale > 0.0f && z_offset - z_scale >= -1.0e-6f &&
           z_offset + z_scale <= RSX_NEAR_LAYER_MAX_DEPTH;
}

/* Apply the near-layer scale to the epilogue's x/y clip multipliers. */
static inline void rsx_near_layer_apply(float xy_scale[2], float z_scale,
                                        float z_offset, float near_scale)
{
    if (near_scale != 1.0f && near_scale > 0.0f &&
        rsx_near_layer(z_scale, z_offset)) {
        xy_scale[0] *= near_scale;
        xy_scale[1] *= near_scale;
    }
}

#endif
