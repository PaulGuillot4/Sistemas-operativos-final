#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include "io_optimizado.h"
#include "buffer.h"
#include "rle.h"

int io_optimizado_save(const EditorState *e) {
    /* [1] Serializar lista enlazada → buffer plano en heap. Cero syscalls. */
    size_t plain_size;
    char *plain = buffer_serialize(e, &plain_size);
    if (!plain) return -1;

    /* [2] Comprimir con RLE en User Space. Cero syscalls. */
    size_t compressed_size;
    uint8_t *compressed = rle_compress((uint8_t *)plain, plain_size, &compressed_size);
    if (!compressed) { free(plain); return -1; }

    /* [3] Calcular checksum XOR de los datos originales. Cero syscalls. */
    uint32_t checksum = 0;
    for (size_t i = 0; i < plain_size; i++)
        checksum ^= (uint8_t)plain[i];
    free(plain); /* plain ya no se necesita */

    /* [4] Construir FileHeader de 64 bytes. Cero syscalls. */
    FileHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic[0] = 'R'; hdr.magic[1] = 'L';
    hdr.magic[2] = 'E'; hdr.magic[3] = 'O';
    hdr.version         = 1;
    hdr.original_size   = (uint32_t)plain_size;
    hdr.compressed_size = (uint32_t)compressed_size;
    hdr.checksum        = checksum;

    /* [5] Abrir archivo. 1 syscall. */
    int fd = open(e->filename, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { free(compressed); return -1; }

    /* [6] Escribir cabecera. 1 syscall. */
    if (write(fd, &hdr, sizeof(hdr)) != (ssize_t)sizeof(hdr)) {
        free(compressed); close(fd); return -1;
    }

    /* [7] Escribir payload comprimido en bloques de PAGE_SIZE (4096 bytes).
           Número de syscalls: ceil(compressed_size / 4096) */
    size_t written = 0;
    while (written < compressed_size) {
        size_t chunk = compressed_size - written;
        if (chunk > PAGE_SIZE) chunk = PAGE_SIZE;
        ssize_t n = write(fd, compressed + written, chunk);
        if (n <= 0) { free(compressed); close(fd); return -1; }
        written += (size_t)n;
    }

    free(compressed);
    /* [8] Cerrar. 1 syscall. */
    close(fd);
    return 0;
}

int io_optimizado_load(EditorState *e, const char *filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        editor_init(e);
        strncpy(e->filename, filename, FILENAME_MAXLEN - 1);
        e->filename[FILENAME_MAXLEN - 1] = '\0';
        return 0;
    }

    /* Leer cabecera de 64 bytes */
    FileHeader hdr;
    if (read(fd, &hdr, sizeof(hdr)) != (ssize_t)sizeof(hdr)) {
        close(fd); editor_init(e); return -1;
    }

    /* Validar magic number "RLEO" */
    if (memcmp(hdr.magic, "RLEO", 4) != 0) {
        close(fd); editor_init(e); return -1;
    }

    /* Leer payload comprimido en un loop (read() puede retornar short reads) */
    uint8_t *compressed = malloc(hdr.compressed_size);
    if (!compressed) { close(fd); return -1; }
    size_t total_read = 0;
    while (total_read < hdr.compressed_size) {
        ssize_t n = read(fd, compressed + total_read,
                         hdr.compressed_size - total_read);
        if (n <= 0) { free(compressed); close(fd); return -1; }
        total_read += (size_t)n;
    }
    close(fd);

    /* Descomprimir en User Space */
    size_t plain_size;
    uint8_t *plain = rle_decompress(compressed, hdr.compressed_size, &plain_size);
    free(compressed);
    if (!plain) return -1;

    /* Validar checksum */
    uint32_t checksum = 0;
    for (size_t i = 0; i < plain_size; i++)
        checksum ^= plain[i];
    if (checksum != hdr.checksum) {
        free(plain); return -1;
    }

    int ret = buffer_deserialize(e, (char *)plain, plain_size);
    free(plain);
    strncpy(e->filename, filename, FILENAME_MAXLEN - 1);
    e->filename[FILENAME_MAXLEN - 1] = '\0';
    return ret;
}
