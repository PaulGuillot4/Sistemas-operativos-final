#ifndef RLE_H
#define RLE_H
#include <stdint.h>
#include <stddef.h>
uint8_t *rle_compress(const uint8_t *src, size_t src_size, size_t *out_size);
uint8_t *rle_decompress(const uint8_t *src, size_t src_size, size_t *out_size);
#endif
