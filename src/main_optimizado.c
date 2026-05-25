#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "types.h"
#include "buffer.h"
#include "editor.h"
#include "io_clasico.h"    /* para io_clasico_load (carga texto plano) */
#include "io_optimizado.h"

static void usage(const char *prog) {
    fprintf(stderr, "Uso: %s <archivo.rleo>\n", prog);
    fprintf(stderr, "     %s --save-only <archivo.txt>   (modo benchmark)\n", prog);
    exit(1);
}

int main(int argc, char *argv[]) {
    if (argc < 2) usage(argv[0]);

    int headless = 0;
    const char *filename = NULL;

    if (argc == 3 && strcmp(argv[1], "--save-only") == 0) {
        headless = 1;
        filename = argv[2];
    } else if (argc == 2) {
        filename = argv[1];
    } else {
        usage(argv[0]);
    }

    EditorState e;
    memset(&e, 0, sizeof(e));

    if (headless) {
        /* Benchmark: cargar texto plano, guardar con RLE+FileHeader */
        if (io_clasico_load(&e, filename) != 0) {
            fprintf(stderr, "Error cargando '%s'\n", filename);
            return 1;
        }
        snprintf(e.filename, FILENAME_MAXLEN, "tests/output_optimizado.rleo");
        int ret = io_optimizado_save(&e);
        buffer_free(&e);
        return ret == 0 ? 0 : 1;
    }

    /* Modo interactivo: cargar .rleo si existe */
    if (io_optimizado_load(&e, filename) != 0) {
        fprintf(stderr, "Error cargando '%s'\n", filename);
        return 1;
    }

    editor_run(&e, io_optimizado_save);
    buffer_free(&e);
    return 0;
}
