#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "rle.h"

static int failed = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); failed++; } \
    else          { printf("PASS: %s\n", msg); } \
} while(0)

int main(void) {
    size_t comp_size, decomp_size;

    /* --- Caso básico: run de 10 'A's --- */
    const uint8_t *src1 = (uint8_t *)"AAAAAAAAAA"; /* 10 bytes */
    uint8_t *comp1 = rle_compress(src1, 10, &comp_size);
    CHECK(comp1 != NULL,         "compress: not NULL");
    CHECK(comp_size == 2,        "compress: 10xA -> 2 bytes [10,'A']");
    CHECK(comp1[0] == 10,        "compress: count == 10");
    CHECK(comp1[1] == 'A',       "compress: char == 'A'");

    uint8_t *dec1 = rle_decompress(comp1, comp_size, &decomp_size);
    CHECK(dec1 != NULL,          "decompress: not NULL");
    CHECK(decomp_size == 10,     "decompress: size == 10");
    CHECK(memcmp(dec1, src1, 10) == 0, "decompress: round-trip 'AAAAAAAAAA'");
    free(comp1); free(dec1);

    /* --- Round-trip texto mixto --- */
    const char *src2 = "Hello World\nHello World\n";
    size_t len2 = strlen(src2);
    uint8_t *comp2 = rle_compress((uint8_t *)src2, len2, &comp_size);
    CHECK(comp2 != NULL,         "compress mixed: not NULL");
    CHECK(comp_size <= len2 * 2, "compress mixed: within worst case");

    uint8_t *dec2 = rle_decompress(comp2, comp_size, &decomp_size);
    CHECK(dec2 != NULL,          "decompress mixed: not NULL");
    CHECK(decomp_size == len2,   "decompress mixed: size matches");
    CHECK(memcmp(dec2, src2, len2) == 0, "decompress mixed: round-trip OK");
    free(comp2); free(dec2);

    /* --- Run de 300 bytes (>255, requiere 2 tokens) --- */
    uint8_t src3[300];
    memset(src3, 'Z', 300);
    uint8_t *comp3 = rle_compress(src3, 300, &comp_size);
    CHECK(comp3 != NULL,         "compress 300xZ: not NULL");
    CHECK(comp_size == 4,        "compress 300xZ: 4 bytes [255,'Z'][45,'Z']");
    CHECK(comp3[0] == 255,       "compress 300xZ: first count == 255");
    CHECK(comp3[1] == 'Z',       "compress 300xZ: first char == 'Z'");
    CHECK(comp3[2] == 45,        "compress 300xZ: second count == 45");
    CHECK(comp3[3] == 'Z',       "compress 300xZ: second char == 'Z'");

    uint8_t *dec3 = rle_decompress(comp3, comp_size, &decomp_size);
    CHECK(dec3 != NULL,          "decompress 300xZ: not NULL");
    CHECK(decomp_size == 300,    "decompress 300xZ: size == 300");
    CHECK(memcmp(dec3, src3, 300) == 0, "decompress 300xZ: round-trip OK");
    free(comp3); free(dec3);

    /* --- Caso vacío --- */
    uint8_t *comp4 = rle_compress(NULL, 0, &comp_size);
    CHECK(comp4 != NULL,         "compress empty: not NULL");
    CHECK(comp_size == 0,        "compress empty: size == 0");
    uint8_t *dec4 = rle_decompress(comp4, 0, &decomp_size);
    CHECK(dec4 != NULL,          "decompress empty: not NULL");
    CHECK(decomp_size == 0,      "decompress empty: size == 0");
    free(comp4); free(dec4);

    /* --- Compresión masiva: 79xA + '\n' x 10000 lineas --- */
    size_t line_len = 80; /* 79 'A's + '\n' */
    size_t lines = 10000;
    size_t big_size = line_len * lines;
    uint8_t *big = malloc(big_size);
    for (size_t i = 0; i < lines; i++) {
        memset(&big[i * line_len], 'A', 79);
        big[i * line_len + 79] = '\n';
    }
    uint8_t *comp_big = rle_compress(big, big_size, &comp_size);
    CHECK(comp_big != NULL,      "compress big: not NULL");
    CHECK(comp_size == lines * 4, "compress big: 4 bytes per line");

    uint8_t *dec_big = rle_decompress(comp_big, comp_size, &decomp_size);
    CHECK(dec_big != NULL,       "decompress big: not NULL");
    CHECK(decomp_size == big_size, "decompress big: size matches");
    CHECK(memcmp(dec_big, big, big_size) == 0, "decompress big: round-trip OK");
    free(big); free(comp_big); free(dec_big);

    if (failed == 0) printf("\nAll RLE tests PASSED\n");
    else             fprintf(stderr, "\n%d test(s) FAILED\n", failed);
    return failed;
}
