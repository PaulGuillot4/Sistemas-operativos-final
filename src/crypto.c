/*
 * crypto.c — Implementación de la capa criptográfica AES-256-CBC en memoria.
 *
 * ═══════════════════════════════════════════════════════════════════════════
 * TEORÍA DE ENTROPÍA — POR QUÉ COMPRIMIMOS PRIMERO Y CIFRAMOS DESPUÉS
 * ═══════════════════════════════════════════════════════════════════════════
 *
 * La ENTROPÍA de Shannon mide la imprevisibilidad de un conjunto de datos.
 * Un archivo de texto plano tiene BAJA entropía: contiene patrones repetitivos
 * (vocales, palabras comunes, secuencias de espacios) que los algoritmos de
 * compresión explotan para reducir su tamaño.
 *
 * La ENCRIPTACIÓN (AES, ChaCha20, etc.) produce ciphertext con entropía
 * MÁXIMA (~8 bits/byte). Los bytes de salida son estadísticamente
 * indistinguibles del ruido blanco aleatorio. NO HAY PATRONES.
 *
 * CONSECUENCIA FATAL si se encripta primero:
 *   Texto plano (baja entropía)
 *     → AES-256-CBC →
 *   Ciphertext (entropía ~8 bits/byte, ruido blanco)
 *     → zlib/RLE deflate →
 *   RESULTADO: el "comprimido" es igual o MAYOR que el ciphertext original.
 *   La compresión no encuentra ningún patrón que eliminar.
 *   Todo el ahorro de I/O se pierde.
 *
 * ORDEN CORRECTO (el que implementamos):
 *   Texto plano (baja entropía)
 *     → zlib/RLE deflate →
 *   Datos comprimidos (entropía media, ~70% reducción para texto)
 *     → AES-256-CBC →
 *   Ciphertext comprimido (entropía ~8 bits/byte, pero PEQUEÑO)
 *   Resultado: datos seguros Y reducidos en el disco.
 *
 * ═══════════════════════════════════════════════════════════════════════════
 * GESTIÓN SEGURA DE LLAVES — mlock() + explicit_bzero()
 * ═══════════════════════════════════════════════════════════════════════════
 *
 * PROBLEMA 1 — Swap/Paginación:
 *   Linux puede enviar cualquier página de memoria RAM al disco de swap cuando
 *   hay presión de memoria. Si la página que contiene nuestra llave AES se
 *   envía a swap, queda en disco en texto plano indefinidamente.
 *
 *   SOLUCIÓN: mlock(key_ptr, key_size) instruye al kernel que NUNCA pague
 *   esa página al área de swap. La página queda "pinned" en RAM física.
 *
 * PROBLEMA 2 — Memory Scraping / Core Dump:
 *   Si la llave permanece en la pila (stack) o el heap después de usarse,
 *   un atacante con acceso al proceso (ptrace, /proc/pid/mem, core dump)
 *   puede leerla. Un memset() normal puede ser eliminado por el compilador
 *   como "código muerto" si detecta que la memoria no se lee después.
 *
 *   SOLUCIÓN: explicit_bzero() (GNU libc / BSD) es una función diseñada
 *   específicamente para NO ser optimizada. Garantiza que los bytes se
 *   escriban a cero incluso si el compilador sabe que no se leerán después.
 *
 * ═══════════════════════════════════════════════════════════════════════════
 */

#define _GNU_SOURCE   /* Para explicit_bzero() en glibc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <sys/mman.h>   /* mlock(), munlock() */

/* OpenSSL EVP — solo operaciones buffer→buffer en RAM, NUNCA a disco */
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <openssl/err.h>

#include "crypto.h"

/* ──────────────────────────────────────────────────────────────────────────
 * Función auxiliar: leer passphrase sin eco (modo silencioso de terminal)
 * ────────────────────────────────────────────────────────────────────────── */
static int read_passphrase_noecho(char *buf, size_t maxlen) {
    struct termios old_term, new_term;

    /* Guardar configuración original de terminal */
    if (tcgetattr(STDIN_FILENO, &old_term) != 0) return -1;

    new_term = old_term;
    /* Desactivar ECHO para que la contraseña no aparezca en pantalla */
    new_term.c_lflag &= ~(unsigned)ECHO;
    new_term.c_lflag |=  (unsigned)ECHONL; /* aún imprimir el newline */

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &new_term) != 0) return -1;

    /* Leer passphrase */
    if (fgets(buf, (int)maxlen, stdin) == NULL) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &old_term);
        return -1;
    }

    /* Restaurar terminal */
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &old_term);

    /* Eliminar el newline final */
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') buf[len - 1] = '\0';

    return 0;
}

/* ──────────────────────────────────────────────────────────────────────────
 * crypto_read_key_secure:
 *   1. Pide passphrase por stdin (sin eco)
 *   2. Aplica mlock() al buffer de la llave ANTES de derivar la clave
 *   3. Deriva AES-256 key mediante SHA-256 del passphrase
 *   4. Purga el passphrase de memoria con explicit_bzero()
 * ────────────────────────────────────────────────────────────────────────── */
int crypto_read_key_secure(CryptoKey *ck) {
    /*
     * mlock() sobre la estructura CryptoKey completa.
     * El tamaño debe ser múltiplo del tamaño de página del SO (4096 bytes
     * en x86/x86-64/ARM64). Aunque CryptoKey es más pequeña, mlock() opera
     * a nivel de página; bloqueará la página completa que la contiene.
     *
     * Por qué 4096 bytes de página:
     *   La MMU (Memory Management Unit) del hardware gestiona memoria en
     *   páginas de 4096 bytes. Esta es la granularidad mínima de mapeo
     *   virtual→físico en x86. El kernel solo puede enviar/traer páginas
     *   completas al swap; no puede paginar medio struct. Al bloquear la
     *   página, garantizamos que ningún byte del struct llegue al disco.
     */
    if (mlock(ck, sizeof(CryptoKey)) != 0) {
        /* mlock puede fallar si el proceso no tiene CAP_IPC_LOCK o si
         * RLIMIT_MEMLOCK es muy pequeño. En ese caso, advertimos pero
         * continuamos (el riesgo de swap existe, pero el programa funciona). */
        perror("[CRYPTO WARN] mlock() falló — la llave podría llegar a swap");
    }

    /* Buffer temporal para el passphrase del usuario.
     * También lo bloqueamos en RAM por las mismas razones. */
    char passphrase[512];
    memset(passphrase, 0, sizeof(passphrase));
    if (mlock(passphrase, sizeof(passphrase)) != 0) {
        /* No fatal — continuar */
    }

    fprintf(stderr, "\n[CRYPTO] Ingrese la llave de encriptación (passphrase): ");
    fflush(stderr);

    if (read_passphrase_noecho(passphrase, sizeof(passphrase)) != 0) {
        explicit_bzero(passphrase, sizeof(passphrase));
        munlock(passphrase, sizeof(passphrase));
        return -1;
    }

    size_t pass_len = strlen(passphrase);
    if (pass_len == 0) {
        fprintf(stderr, "[CRYPTO ERROR] Passphrase vacío.\n");
        explicit_bzero(passphrase, sizeof(passphrase));
        munlock(passphrase, sizeof(passphrase));
        return -1;
    }

    /*
     * Derivación de llave: SHA-256(passphrase) → 32 bytes AES-256 key.
     *
     * NOTA ACADÉMICA: En producción real se usaría PBKDF2, bcrypt o Argon2
     * (funciones de derivación de llave lentas/costosas para resistir ataques
     * de diccionario). Para este ejercicio académico, SHA-256 es suficiente
     * para demostrar el concepto.
     *
     * SHA-256 produce exactamente 32 bytes = 256 bits = AES_KEY_SIZE.
     * Esto evita usar una llave de longitud variable directamente.
     */
    SHA256((const unsigned char *)passphrase, pass_len, ck->key);

    /*
     * DESTRUCCIÓN INMEDIATA del passphrase en texto plano.
     * explicit_bzero() garantiza cero bytes, resistente a optimizaciones
     * del compilador (a diferencia de memset() que puede ser eliminado
     * por el compilador como "store muerto").
     */
    explicit_bzero(passphrase, sizeof(passphrase));
    munlock(passphrase, sizeof(passphrase));

    fprintf(stderr, "[CRYPTO] Llave derivada y passphrase purgado de RAM.\n");
    return 0;
}

/* ──────────────────────────────────────────────────────────────────────────
 * crypto_generate_iv: Genera IV aleatorio usando /dev/urandom (CSPRNG del kernel)
 * ────────────────────────────────────────────────────────────────────────── */
int crypto_generate_iv(CryptoKey *ck) {
    /*
     * /dev/urandom: generador de números pseudoaleatorios criptográficamente
     * seguros del kernel Linux. Nunca bloquea (a diferencia de /dev/random).
     * En kernels >= 3.17 se puede usar getrandom() syscall, pero /dev/urandom
     * es portable y suficiente para IVs de AES.
     *
     * El IV NO es secreto — se almacena en texto plano en la cabecera del
     * archivo. Su única función es garantizar que dos cifrados del mismo
     * plaintext produzcan ciphertexts diferentes (seguridad semántica).
     */
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) { perror("open(/dev/urandom)"); return -1; }

    ssize_t n = read(fd, ck->iv, AES_IV_SIZE);
    close(fd);

    if (n != AES_IV_SIZE) {
        fprintf(stderr, "[CRYPTO ERROR] No se pudo leer %d bytes del IV.\n",
                AES_IV_SIZE);
        return -1;
    }
    return 0;
}

/* ──────────────────────────────────────────────────────────────────────────
 * crypto_encrypt_buffer: AES-256-CBC encryption, buffer→buffer en RAM.
 *
 * RESTRICCIÓN TÉCNICA CUMPLIDA:
 *   - Se usa EVP_EncryptInit_ex, EVP_EncryptUpdate, EVP_EncryptFinal_ex.
 *   - Estas funciones operan EXCLUSIVAMENTE sobre buffers en memoria RAM.
 *   - NO se usa ninguna función BIO_write a archivo u otra función de I/O.
 *   - El ciphertext resultante se retorna en *cipher_out (heap).
 *   - La llamada write() al disco la hace exclusivamente io_seguro.c.
 *
 * PADDING PKCS#7:
 *   AES-CBC cifra en bloques de 16 bytes. Si plain_size % 16 != 0,
 *   OpenSSL añade entre 1 y 16 bytes de padding PKCS#7 al final.
 *   El tamaño máximo de salida es: plain_size + AES_BLOCK_SIZE.
 *   Por eso: cipher_size puede ser hasta plain_size + 15 bytes más grande.
 *
 * DESTRUCCIÓN DE LLAVE:
 *   Inmediatamente después de EVP_EncryptInit_ex (que copia la llave al
 *   contexto interno de OpenSSL), se llama explicit_bzero() sobre ck->key.
 *   La llave ya no existe en nuestra memoria — solo en el contexto EVP
 *   que es destruido con EVP_CIPHER_CTX_free() al finalizar.
 * ────────────────────────────────────────────────────────────────────────── */
int crypto_encrypt_buffer(const CryptoKey *ck,
                          const uint8_t   *plain,
                          size_t           plain_size,
                          uint8_t        **cipher_out,
                          size_t          *cipher_size)
{
    if (!plain || plain_size == 0 || !cipher_out || !cipher_size) return -1;

    /* Tamaño máximo del ciphertext: plaintext + 1 bloque de padding completo */
    size_t max_cipher = plain_size + AES_BLOCK_SIZE;

    uint8_t *cipher = malloc(max_cipher);
    if (!cipher) return -1;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) { free(cipher); return -1; }

    /*
     * Inicializar contexto AES-256-CBC.
     * EVP_EncryptInit_ex COPIA la llave y el IV al contexto interno de OpenSSL.
     * Después de este punto, ck->key puede (y debe) ser destruido.
     *
     * Casting de const: necesario porque EVP_EncryptInit_ex espera uint8_t*
     * no const, pero no modifica los datos.
     */
    if (EVP_EncryptInit_ex(ctx,
                           EVP_aes_256_cbc(),  /* Algoritmo: AES-256-CBC */
                           NULL,               /* Usar engine default */
                           ck->key,            /* Llave de 256 bits */
                           ck->iv             /* IV de 128 bits */
                           ) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(cipher);
        ERR_print_errors_fp(stderr);
        return -1;
    }

    /*
     * ─── DESTRUCCIÓN INMEDIATA DE LA LLAVE ───────────────────────────────
     * La llave ya fue copiada al contexto EVP. La nuestra en RAM es basura
     * criptográfica peligrosa. La destruimos AHORA con explicit_bzero().
     *
     * explicit_bzero() vs memset():
     *   - memset() puede ser eliminado por optimizaciones del compilador
     *     (dead store elimination) si detecta que la memoria no se lee.
     *   - explicit_bzero() está marcada como "side-effect observable" en
     *     glibc. El compilador NO puede eliminarla.
     *   - En compiladores sin explicit_bzero, la alternativa es volatile
     *     memset o usar SecureZeroMemory() en Windows.
     *
     * NOTA: El cast a (void*) remueve el const para poder escribir.
     *       Esto es intencional: la seguridad requiere modificar la memoria.
     */
    explicit_bzero((void *)ck->key, AES_KEY_SIZE);
    /* ─────────────────────────────────────────────────────────────────────── */

    /*
     * EVP_EncryptUpdate: procesa el plaintext en bloques de 16 bytes.
     * Produce ciphertext en 'cipher' y actualiza 'out_len'.
     * Esta función opera COMPLETAMENTE en memoria RAM. Zero I/O syscalls.
     */
    int out_len = 0;
    if (EVP_EncryptUpdate(ctx,
                          cipher,             /* Buffer de salida en RAM */
                          &out_len,           /* Bytes escritos */
                          plain,              /* Buffer de entrada en RAM */
                          (int)plain_size     /* Bytes a procesar */
                          ) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(cipher);
        ERR_print_errors_fp(stderr);
        return -1;
    }

    /*
     * EVP_EncryptFinal_ex: aplica el padding PKCS#7 y cifra el bloque final.
     * Escribe entre 1 y 16 bytes adicionales al buffer de salida.
     * También opera exclusivamente en memoria RAM.
     */
    int final_len = 0;
    if (EVP_EncryptFinal_ex(ctx, cipher + out_len, &final_len) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(cipher);
        ERR_print_errors_fp(stderr);
        return -1;
    }

    *cipher_size = (size_t)(out_len + final_len);
    *cipher_out  = cipher;

    /* Destruir el contexto EVP — esto purga la copia interna de la llave */
    EVP_CIPHER_CTX_free(ctx);
    return 0;
}

/* ──────────────────────────────────────────────────────────────────────────
 * crypto_decrypt_buffer: AES-256-CBC decryption, buffer→buffer en RAM.
 * ────────────────────────────────────────────────────────────────────────── */
int crypto_decrypt_buffer(const CryptoKey *ck,
                          const uint8_t   *cipher,
                          size_t           cipher_size,
                          uint8_t        **plain_out,
                          size_t          *plain_size)
{
    if (!cipher || cipher_size == 0 || !plain_out || !plain_size) return -1;

    /* El plaintext siempre es <= ciphertext (el padding se elimina) */
    uint8_t *plain = malloc(cipher_size);
    if (!plain) return -1;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) { free(plain); return -1; }

    if (EVP_DecryptInit_ex(ctx, EVP_aes_256_cbc(), NULL,
                           ck->key, ck->iv) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(plain);
        ERR_print_errors_fp(stderr);
        return -1;
    }

    /* Destruir llave inmediatamente después de inicializar el contexto */
    explicit_bzero((void *)ck->key, AES_KEY_SIZE);

    int out_len = 0;
    if (EVP_DecryptUpdate(ctx, plain, &out_len,
                          cipher, (int)cipher_size) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(plain);
        ERR_print_errors_fp(stderr);
        return -1;
    }

    int final_len = 0;
    if (EVP_DecryptFinal_ex(ctx, plain + out_len, &final_len) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        free(plain);
        fprintf(stderr, "[CRYPTO ERROR] Llave incorrecta o datos corruptos.\n");
        ERR_print_errors_fp(stderr);
        return -1;
    }

    *plain_size = (size_t)(out_len + final_len);
    *plain_out  = plain;

    EVP_CIPHER_CTX_free(ctx);
    return 0;
}

/* ──────────────────────────────────────────────────────────────────────────
 * crypto_wipe_key: Purga segura y libera pin de memoria
 * ────────────────────────────────────────────────────────────────────────── */
void crypto_wipe_key(CryptoKey *ck) {
    explicit_bzero(ck, sizeof(CryptoKey));  /* Purgar llave e IV */
    munlock(ck, sizeof(CryptoKey));         /* Liberar pin de RAM */
}
