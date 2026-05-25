/*
 * crypto.h — Interfaz pública de la capa criptográfica simétrica (AES-256-CBC).
 *
 * RESTRICCIÓN ARQUITECTÓNICA (Regla 6):
 *   - Toda operación criptográfica ocurre EXCLUSIVAMENTE en buffers de memoria RAM.
 *   - Está PROHIBIDO usar funciones de OpenSSL que escriban a disco (BIO_write a file).
 *   - Solo se usan: EVP_EncryptInit_ex, EVP_EncryptUpdate, EVP_EncryptFinal_ex
 *     y sus contrapartes de descifrado, que operan buffer→buffer en User Space.
 *   - La llamada al syscall write() al disco la realiza únicamente io_seguro.c,
 *     después de recibir el ciphertext en memoria.
 */
#ifndef CRYPTO_H
#define CRYPTO_H

#include <stdint.h>
#include <stddef.h>

/* Tamaños fijos para AES-256-CBC */
#define AES_KEY_SIZE   32   /* 256 bits = 32 bytes */
#define AES_IV_SIZE    16   /* 128 bits = 16 bytes (tamaño de bloque AES) */
#define AES_BLOCK_SIZE 16   /* Tamaño de bloque AES para calcular padding */

/*
 * Estructura que encapsula la llave e IV.
 * SEGURIDAD: El campo 'key' DEBE estar bloqueado en RAM con mlock() antes
 * de usarse, y purgado con explicit_bzero() inmediatamente después.
 */
typedef struct {
    uint8_t key[AES_KEY_SIZE];  /* Llave de 256 bits — NUNCA hardcodear */
    uint8_t iv[AES_IV_SIZE];    /* Vector de Inicialización aleatorio */
} CryptoKey;

/*
 * crypto_read_key_secure:
 *   Solicita la llave interactivamente por stdin (sin eco en terminal).
 *   Aplica mlock() a la región de memoria de la llave para impedir que el
 *   kernel Linux la envíe a la partición de Swap (swap-out).
 *   Deriva una llave de 256 bits mediante SHA-256 del passphrase ingresado.
 *
 * Retorna: 0 en éxito, -1 en error.
 */
int crypto_read_key_secure(CryptoKey *ck);

/*
 * crypto_generate_iv:
 *   Genera un IV aleatorio usando /dev/urandom.
 *   El IV NO es secreto; se almacena en texto plano en la cabecera del archivo.
 *   Su propósito es garantizar que el mismo plaintext produzca diferentes
 *   ciphertexts en cada operación (seguridad semántica / IND-CPA).
 *
 * Retorna: 0 en éxito, -1 en error.
 */
int crypto_generate_iv(CryptoKey *ck);

/*
 * crypto_encrypt_buffer:
 *   Cifra 'plain_size' bytes de 'plain' usando AES-256-CBC con la llave e IV
 *   contenidos en 'ck'. Todo ocurre en User Space / memoria RAM.
 *
 *   El buffer de salida 'cipher_out' es allocado por esta función; el llamador
 *   es responsable de liberarlo con free().
 *
 *   Gestión de padding (PKCS#7):
 *     AES-CBC trabaja en bloques de 16 bytes. Si plain_size no es múltiplo
 *     de 16, OpenSSL añade entre 1 y 16 bytes de padding PKCS#7.
 *     Por eso cipher_size >= plain_size (overhead máximo: +15 bytes).
 *
 * DESTRUCCIÓN DE LLAVE: Inmediatamente después de inicializar el contexto EVP,
 *   se llama explicit_bzero() sobre ck->key para eliminar la llave de la RAM
 *   y prevenir ataques de Memory Scraping / core dump leaks.
 *
 * Retorna: 0 en éxito, -1 en error.
 */
int crypto_encrypt_buffer(const CryptoKey *ck,
                          const uint8_t   *plain,
                          size_t           plain_size,
                          uint8_t        **cipher_out,
                          size_t          *cipher_size);

/*
 * crypto_decrypt_buffer:
 *   Descifra 'cipher_size' bytes de 'cipher' usando AES-256-CBC.
 *   Elimina el padding PKCS#7 y retorna el plaintext original.
 *
 * Retorna: 0 en éxito, -1 en error.
 */
int crypto_decrypt_buffer(const CryptoKey *ck,
                          const uint8_t   *cipher,
                          size_t           cipher_size,
                          uint8_t        **plain_out,
                          size_t          *plain_size);

/*
 * crypto_wipe_key:
 *   Purga la llave de memoria usando explicit_bzero() (resistente a
 *   optimizaciones del compilador que eliminarían un memset() "muerto").
 *   Luego llama munlock() para liberar el pin de memoria.
 */
void crypto_wipe_key(CryptoKey *ck);

#endif /* CRYPTO_H */
