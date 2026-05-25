#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>
#include <stddef.h>

#define PAGE_SIZE        4096
#define FILENAME_MAXLEN  256

/* Nodo de la lista enlazada — una línea de texto */
typedef struct Line {
    char        *data;      /* heap buffer, siempre NUL-terminado */
    size_t       len;       /* chars usados, sin contar NUL */
    size_t       capacity;  /* bytes allocados */
    struct Line *prev;
    struct Line *next;
} Line;

/* Estado global del editor (vive en el stack de main) */
typedef struct {
    Line   *head;
    Line   *tail;
    Line   *current;        /* línea bajo el cursor */
    int     cursor_col;
    int     total_lines;
    int     screen_rows;
    int     screen_cols;
    int     row_offset;     /* primera línea visible (para scroll) */
    char    filename[FILENAME_MAXLEN];
    int     modified;
} EditorState;

/* Cabecera binaria del formato .rleo — exactamente 64 bytes */
typedef struct __attribute__((packed)) {
    char     magic[4];          /* "RLEO" */
    uint32_t version;           /* siempre 1 */
    uint32_t original_size;     /* bytes antes de comprimir */
    uint32_t compressed_size;   /* bytes del payload RLE */
    uint32_t checksum;          /* XOR de todos los bytes originales */
    uint8_t  reserved[44];      /* cero-filled, completa 64 bytes */
} FileHeader;

_Static_assert(sizeof(FileHeader) == 64, "FileHeader must be exactly 64 bytes");

/* Punteros de función para estrategia de I/O */
typedef int (*IoSaveFn)(const EditorState *e);
typedef int (*IoLoadFn)(EditorState *e, const char *filename);

#endif /* TYPES_H */
