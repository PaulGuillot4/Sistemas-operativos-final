#include <stdlib.h>
#include <string.h>
#include "rle.h"

uint8_t *rle_compress(const uint8_t *src, size_t src_size, size_t *out_size) {
    if (src_size == 0 || src == NULL) {
        *out_size = 0;
        return calloc(1, 1);
    }
    /* Peor caso: cada byte se convierte en 2 bytes [1, byte] */
    uint8_t *dst = malloc(src_size * 2);
    if (!dst) return NULL;
    size_t di = 0;
    size_t i  = 0;
    while (i < src_size) {
        uint8_t c   = src[i];
        size_t  run = 1;
        /* Contar cuántos bytes consecutivos iguales hay (máx 255 por token) */
        while (i + run < src_size && src[i + run] == c && run < 255)
            run++;
        dst[di++] = (uint8_t)run;
        dst[di++] = c;
        i += run;
    }
    *out_size = di;
    return dst;
}

uint8_t *rle_decompress(const uint8_t *src, size_t src_size, size_t *out_size) {
    if (src_size == 0 || src == NULL) {
        *out_size = 0;
        return calloc(1, 1);
    }
    /* Primera pasada: calcular tamaño del output */
    size_t total = 0;
    for (size_t i = 0; i + 1 < src_size; i += 2)
        total += src[i]; /* src[i] es el count */
    uint8_t *dst = malloc(total + 1); /* +1 para NUL de seguridad */
    if (!dst) return NULL;
    size_t di = 0;
    for (size_t i = 0; i + 1 < src_size; i += 2) {
        uint8_t count = src[i];
        uint8_t ch    = src[i + 1];
        memset(&dst[di], ch, count);
        di += count;
    }
    dst[di] = '\0';
    *out_size = di;
    return dst;
}
