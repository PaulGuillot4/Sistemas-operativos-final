#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include "io_clasico.h"
#include "buffer.h"

int io_clasico_save(const EditorState *e) {
    int fd = open(e->filename, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;

    size_t size;
    char *buf = buffer_serialize(e, &size);
    if (!buf) { close(fd); return -1; }

    /* UN write() POR BYTE — intencionalmente ineficiente para el benchmark */
    for (size_t i = 0; i < size; i++) {
        if (write(fd, &buf[i], 1) != 1) {
            free(buf);
            close(fd);
            return -1;
        }
    }
    free(buf);
    close(fd);
    return 0;
}

int io_clasico_load(EditorState *e, const char *filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        /* Archivo no existe: empezar con buffer vacío */
        editor_init(e);
        strncpy(e->filename, filename, FILENAME_MAXLEN - 1);
        e->filename[FILENAME_MAXLEN - 1] = '\0';
        return 0;
    }

    /* Leer en bloques de PAGE_SIZE */
    size_t capacity = PAGE_SIZE;
    char *buf = malloc(capacity);
    if (!buf) { close(fd); return -1; }
    size_t total = 0;
    ssize_t n;
    while ((n = read(fd, buf + total, PAGE_SIZE)) > 0) {
        total += (size_t)n;
        if (total + PAGE_SIZE > capacity) {
            capacity *= 2;
            char *p = realloc(buf, capacity);
            if (!p) { free(buf); close(fd); return -1; }
            buf = p;
        }
    }
    close(fd);

    int ret = buffer_deserialize(e, buf, total);
    free(buf);
    strncpy(e->filename, filename, FILENAME_MAXLEN - 1);
    e->filename[FILENAME_MAXLEN - 1] = '\0';
    return ret;
}
