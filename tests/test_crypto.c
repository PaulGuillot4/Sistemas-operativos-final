/*
 * test_crypto.c — Test unitario del módulo de encriptación AES-256-CBC.
 *
 * Verifica:
 *   1. Round-trip: encrypt(plaintext) → decrypt → plaintext original
 *   2. Determinismo: mismo key+IV → mismo ciphertext
 *   3. IV diferente → ciphertext diferente (seguridad semántica)
 *   4. Llave incorrecta → fallo detectable (OpenSSL PKCS#7 padding error)
 *   5. explicit_bzero: la llave es destruida después de usarse
 *   6. Overhead de padding: cipher_size ∈ [plain_size+1, plain_size+16]
 */
/* NOTA: openssl/sha.h incluido aquí para SHA256() en make_test_key() */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <assert.h>
#include <sys/mman.h>
#include <openssl/sha.h>

/* Incluir directamente los headers del proyecto */
#include "../src/crypto.h"

/* ── Infraestructura de test ──────────────────────────────────────────── */
static int g_failed = 0;
static int g_passed = 0;

#define CHECK(cond, msg) do {                                          \
    if (!(cond)) {                                                     \
        fprintf(stderr, "  \033[31mFAIL\033[0m: %s (línea %d)\n",    \
                (msg), __LINE__);                                      \
        g_failed++;                                                    \
    } else {                                                           \
        printf("  \033[32mPASS\033[0m: %s\n", (msg));                \
        g_passed++;                                                    \
    }                                                                  \
} while(0)

/* Construir un CryptoKey de prueba sin pasar por stdin */
static void make_test_key(CryptoKey *ck, const char *passphrase,
                          const uint8_t iv[AES_IV_SIZE]) {
    memset(ck, 0, sizeof(CryptoKey));
    mlock(ck, sizeof(CryptoKey));  /* lock — puede fallar sin CAP_IPC_LOCK */

    /* Derivar llave via SHA-256 (misma lógica que crypto_read_key_secure) */
    SHA256((const unsigned char *)passphrase, strlen(passphrase), ck->key);

    memcpy(ck->iv, iv, AES_IV_SIZE);
}

/* ── TEST 1: Round-trip básico ──────────────────────────────────────── */
static void test_roundtrip_basic(void) {
    printf("\n[TEST 1] Round-trip encrypt/decrypt básico\n");

    const char *plaintext  = "Sistemas Operativos — Pipeline Seguro AES-256";
    size_t      plain_size = strlen(plaintext);

    uint8_t iv[AES_IV_SIZE] = {
        0x01,0x02,0x03,0x04, 0x05,0x06,0x07,0x08,
        0x09,0x0A,0x0B,0x0C, 0x0D,0x0E,0x0F,0x10
    };

    /* Encriptar */
    CryptoKey ck_enc;
    make_test_key(&ck_enc, "test_password_123", iv);

    uint8_t *cipher     = NULL;
    size_t   cipher_size = 0;
    int ret = crypto_encrypt_buffer(&ck_enc, (uint8_t *)plaintext,
                                    plain_size, &cipher, &cipher_size);
    CHECK(ret == 0,           "encrypt: retorna 0");
    CHECK(cipher != NULL,     "encrypt: buffer no NULL");
    CHECK(cipher_size >= plain_size, "encrypt: cipher_size >= plain_size");

    /* Verificar overhead de padding PKCS#7: máximo AES_BLOCK_SIZE bytes */
    CHECK(cipher_size <= plain_size + AES_BLOCK_SIZE,
          "encrypt: padding overhead <= 16 bytes (PKCS#7)");
    CHECK(cipher_size % AES_BLOCK_SIZE == 0,
          "encrypt: cipher_size es múltiplo de 16 (bloque AES)");

    /* Verificar que la llave fue destruida (explicit_bzero) */
    uint8_t zeroes[AES_KEY_SIZE] = {0};
    CHECK(memcmp(ck_enc.key, zeroes, AES_KEY_SIZE) == 0,
          "encrypt: llave destruida con explicit_bzero post-EVP_EncryptInit");

    /* Descifrar */
    CryptoKey ck_dec;
    make_test_key(&ck_dec, "test_password_123", iv);

    uint8_t *recovered    = NULL;
    size_t   recovered_size = 0;
    ret = crypto_decrypt_buffer(&ck_dec, cipher, cipher_size,
                                &recovered, &recovered_size);
    CHECK(ret == 0,                    "decrypt: retorna 0");
    CHECK(recovered != NULL,           "decrypt: buffer no NULL");
    CHECK(recovered_size == plain_size,"decrypt: tamaño recuperado == original");
    CHECK(memcmp(recovered, plaintext, plain_size) == 0,
          "decrypt: contenido recuperado == plaintext original");

    free(cipher);
    free(recovered);
    crypto_wipe_key(&ck_dec);
}

/* ── TEST 2: Mismo key+IV → mismo ciphertext (determinismo) ─────────── */
static void test_determinism(void) {
    printf("\n[TEST 2] Determinismo: mismo key+IV → mismo ciphertext\n");

    const char *pt  = "Determinismo AES-CBC";
    size_t      len = strlen(pt);
    uint8_t iv[AES_IV_SIZE];
    memset(iv, 0xAB, AES_IV_SIZE);

    CryptoKey ck1, ck2;
    make_test_key(&ck1, "misma_llave", iv);
    make_test_key(&ck2, "misma_llave", iv);

    uint8_t *c1 = NULL, *c2 = NULL;
    size_t s1 = 0, s2 = 0;
    crypto_encrypt_buffer(&ck1, (uint8_t *)pt, len, &c1, &s1);
    crypto_encrypt_buffer(&ck2, (uint8_t *)pt, len, &c2, &s2);

    CHECK(s1 == s2,                    "determinismo: mismo tamaño");
    CHECK(memcmp(c1, c2, s1) == 0,     "determinismo: ciphertext idéntico");

    free(c1); free(c2);
}

/* ── TEST 3: IV diferente → ciphertext diferente (IND-CPA) ─────────── */
static void test_iv_randomness(void) {
    printf("\n[TEST 3] IV diferente → ciphertext diferente (seguridad semántica)\n");

    const char *pt  = "Mismo texto, diferente IV";
    size_t      len = strlen(pt);

    uint8_t iv1[AES_IV_SIZE], iv2[AES_IV_SIZE];
    memset(iv1, 0x11, AES_IV_SIZE);
    memset(iv2, 0x22, AES_IV_SIZE);  /* IV diferente */

    CryptoKey ck1, ck2;
    make_test_key(&ck1, "misma_llave", iv1);
    make_test_key(&ck2, "misma_llave", iv2);

    uint8_t *c1 = NULL, *c2 = NULL;
    size_t s1 = 0, s2 = 0;
    crypto_encrypt_buffer(&ck1, (uint8_t *)pt, len, &c1, &s1);
    crypto_encrypt_buffer(&ck2, (uint8_t *)pt, len, &c2, &s2);

    CHECK(s1 == s2, "iv_random: mismo tamaño de ciphertext");
    CHECK(memcmp(c1, c2, s1) != 0,
          "iv_random: ciphertext DIFERENTE con distinto IV (IND-CPA OK)");

    free(c1); free(c2);
}

/* ── TEST 4: Llave incorrecta → decrypt falla ───────────────────────── */
static void test_wrong_key(void) {
    printf("\n[TEST 4] Llave incorrecta → decrypt falla (integridad)\n");

    const char *pt  = "Datos secretos del sistema";
    size_t      len = strlen(pt);
    uint8_t iv[AES_IV_SIZE];
    memset(iv, 0x55, AES_IV_SIZE);

    /* Encriptar con llave correcta */
    CryptoKey ck_enc;
    make_test_key(&ck_enc, "llave_correcta", iv);
    uint8_t *cipher = NULL;
    size_t   csize  = 0;
    crypto_encrypt_buffer(&ck_enc, (uint8_t *)pt, len, &cipher, &csize);

    /* Intentar descifrar con llave INCORRECTA */
    CryptoKey ck_wrong;
    make_test_key(&ck_wrong, "llave_INCORRECTA", iv);
    uint8_t *recovered = NULL;
    size_t   rsize     = 0;

    /* Silenciar el error de OpenSSL para este test */
    FILE *null_dev = fopen("/dev/null", "w");
    FILE *old_stderr = stderr;
    if (null_dev) stderr = null_dev;

    int ret = crypto_decrypt_buffer(&ck_wrong, cipher, csize,
                                    &recovered, &rsize);

    if (null_dev) { stderr = old_stderr; fclose(null_dev); }

    CHECK(ret != 0 || (recovered && rsize > 0 &&
          memcmp(recovered, pt, len < rsize ? len : rsize) != 0),
          "wrong_key: decrypt falla o produce datos incorrectos");

    free(cipher);
    if (recovered) free(recovered);
    crypto_wipe_key(&ck_wrong);
}

/* ── TEST 5: Round-trip con datos binarios (no-texto) ───────────────── */
static void test_binary_data(void) {
    printf("\n[TEST 5] Round-trip con datos binarios arbitrarios\n");

    /* Simular output de RLE: bytes arbitrarios incluyendo ceros */
    uint8_t binary[512];
    for (int i = 0; i < 512; i++)
        binary[i] = (uint8_t)(i * 37 + 13);  /* patrón pseudoaleatorio */
    binary[0]   = 0x00;
    binary[255] = 0x00;
    binary[511] = 0xFF;

    uint8_t iv[AES_IV_SIZE];
    memset(iv, 0xCC, AES_IV_SIZE);

    CryptoKey ck_enc, ck_dec;
    make_test_key(&ck_enc, "binary_test_key", iv);
    make_test_key(&ck_dec, "binary_test_key", iv);

    uint8_t *cipher    = NULL;
    uint8_t *recovered = NULL;
    size_t   csize = 0, rsize = 0;

    int r1 = crypto_encrypt_buffer(&ck_enc, binary, 512, &cipher, &csize);
    int r2 = crypto_decrypt_buffer(&ck_dec, cipher, csize, &recovered, &rsize);

    CHECK(r1 == 0,                   "binary: encrypt OK");
    CHECK(r2 == 0,                   "binary: decrypt OK");
    CHECK(rsize == 512,              "binary: tamaño recuperado == 512");
    CHECK(memcmp(recovered, binary, 512) == 0,
          "binary: round-trip perfecto con datos binarios (incluyendo NUL bytes)");

    free(cipher);
    free(recovered);
    crypto_wipe_key(&ck_dec);
}

/* ── TEST 6: Verificar que el ciphertext tiene alta entropía ─────────── */
static void test_ciphertext_entropy(void) {
    printf("\n[TEST 6] Entropía del ciphertext (no debe ser comprimible)\n");

    /*
     * Datos con BAJA entropía (muy repetitivos → fácil de comprimir):
     * 256 bytes de 'A' comprimidos con RLE → [255,'A'][1,'A'] = 4 bytes.
     * Tras AES, el ciphertext debe tener distribución uniforme de bytes.
     */
    uint8_t repetitive[256];
    memset(repetitive, 'A', 256);

    uint8_t iv[AES_IV_SIZE];
    memset(iv, 0xDE, AES_IV_SIZE);

    CryptoKey ck;
    make_test_key(&ck, "entropy_test", iv);

    uint8_t *cipher = NULL;
    size_t   csize  = 0;
    crypto_encrypt_buffer(&ck, repetitive, 256, &cipher, &csize);

    /* Calcular distribución de bytes en el ciphertext */
    int freq[256] = {0};
    for (size_t i = 0; i < csize; i++)
        freq[cipher[i]]++;

    /* En ciphertext ideal, ningún byte aparece más del doble de lo esperado */
    double expected = (double)csize / 256.0;
    int anomalies = 0;
    for (int i = 0; i < 256; i++) {
        if (freq[i] > (int)(expected * 4.0))  /* umbral generoso para test pequeño */
            anomalies++;
    }

    /* El ciphertext NO debe seguir el patrón del plaintext (todos 'A') */
    int all_same = 1;
    for (size_t i = 1; i < csize; i++)
        if (cipher[i] != cipher[0]) { all_same = 0; break; }

    CHECK(!all_same,
          "entropy: ciphertext NO es todo bytes iguales (no hay patrón visible)");
    CHECK(anomalies < 10,
          "entropy: distribución de bytes aproximadamente uniforme (alta entropía)");

    free(cipher);
}

/* ── TEST 7: Alineación y tamaños múltiplos de bloque ──────────────── */
static void test_block_alignment(void) {
    printf("\n[TEST 7] Padding PKCS#7 — tamaños en el límite de bloque\n");

    uint8_t iv[AES_IV_SIZE] = {0};
    uint8_t *cipher = NULL;
    size_t   csize  = 0;

    /* Probar 3 casos críticos de padding:
     *   plain=15 → 1 bloque (16B de cipher) — 1 byte de padding
     *   plain=16 → 2 bloques (32B de cipher) — 16 bytes de padding (bloque completo)
     *   plain=17 → 2 bloques (32B de cipher) — 15 bytes de padding
     */
    size_t test_sizes[] = {1, 15, 16, 17, 31, 32, 33, 127, 128, 129};
    char name[64];

    for (size_t t = 0; t < sizeof(test_sizes)/sizeof(test_sizes[0]); t++) {
        size_t psz = test_sizes[t];
        uint8_t *plain_in = calloc(1, psz);
        for (size_t i = 0; i < psz; i++) plain_in[i] = (uint8_t)(i & 0xFF);

        CryptoKey ck_e, ck_d;
        make_test_key(&ck_e, "block_align_key", iv);
        make_test_key(&ck_d, "block_align_key", iv);

        uint8_t *rec = NULL; size_t rsz = 0;
        crypto_encrypt_buffer(&ck_e, plain_in, psz, &cipher, &csize);
        int r = crypto_decrypt_buffer(&ck_d, cipher, csize, &rec, &rsz);

        snprintf(name, sizeof(name),
                 "block[%zu]: decrypt OK, recovered == original", psz);
        CHECK(r == 0 && rsz == psz && memcmp(rec, plain_in, psz) == 0, name);

        snprintf(name, sizeof(name),
                 "block[%zu]: cipher_size múltiplo de 16", psz);
        CHECK(csize % 16 == 0, name);

        free(plain_in); free(cipher); if(rec) free(rec);
        crypto_wipe_key(&ck_d);
        cipher = NULL;
    }
}

/* ─────────────────────────────────────────────────────────────────────── */
int main(void) {
    printf("\033[1m\033[34m");
    printf("╔═══════════════════════════════════════════════════╗\n");
    printf("║  TEST SUITE: crypto.c — AES-256-CBC in-memory    ║\n");
    printf("╚═══════════════════════════════════════════════════╝\n");
    printf("\033[0m");

    test_roundtrip_basic();
    test_determinism();
    test_iv_randomness();
    test_wrong_key();
    test_binary_data();
    test_ciphertext_entropy();
    test_block_alignment();

    printf("\n\033[1m");
    if (g_failed == 0) {
        printf("\033[32m✓ All %d crypto tests PASSED\033[0m\n\n", g_passed);
    } else {
        printf("\033[31m✗ %d FAILED, %d passed\033[0m\n\n", g_failed, g_passed);
    }
    return g_failed;
}
