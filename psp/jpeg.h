/*
 * jpeg.h - small baseline JPEG decoder used by PSP Stream.
 *
 * Supports what an Android phone produces with Bitmap.compress():
 * baseline (sequential Huffman) JPEG, 8-bit, grayscale or YCbCr with
 * 4:4:4, 4:2:2, 4:4:0 or 4:2:0 sampling, optional restart markers.
 */
#ifndef PSPSTREAM_JPEG_H
#define PSPSTREAM_JPEG_H

#include <stdint.h>

#define JPEG_OK              0
#define JPEG_ERR_NOT_JPEG   -1
#define JPEG_ERR_TRUNCATED  -2
#define JPEG_ERR_PROGRESSIVE -3
#define JPEG_ERR_UNSUPPORTED -4
#define JPEG_ERR_BAD_TABLE  -5
#define JPEG_ERR_DATA       -6

/* Reads only the image size. Returns JPEG_OK or an error code. */
int jpeg_info(const uint8_t *data, int size, int *width, int *height);

/*
 * Decodes the image into 32-bit pixels in the PSP's 8888 format
 * (0xAABBGGRR, red in the lowest byte). "stride" is the row length of the
 * destination in pixels. Pixels beyond max_w x max_h are not written.
 */
int jpeg_decode(const uint8_t *data, int size, uint32_t *out, int stride,
                int max_w, int max_h);

const char *jpeg_error_string(int code);

#endif
