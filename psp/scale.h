/* scale.h - bilinear resize of 32-bit pixels (used for the "reduced" picture size). */
#ifndef PSPSTREAM_SCALE_H
#define PSPSTREAM_SCALE_H

#include <stdint.h>

/* dst width must be <= 512. Source must be at least 2x2. */
void scale_bilinear(const uint32_t *src, int sw, int sh, int sstride,
                    uint32_t *dst, int dw, int dh, int dstride);

/* Faster, blockier: each output pixel copies the nearest source pixel. */
void scale_nearest(const uint32_t *src, int sw, int sh, int sstride,
                   uint32_t *dst, int dw, int dh, int dstride);

#endif
