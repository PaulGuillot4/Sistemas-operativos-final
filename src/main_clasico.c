#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "types.h"
#include "buffer.h"
#include "editor.h"
#include "io_clasico.h"

static void usage(const char *prog) {
    fprintf(stderr, "Uso: %s <archivo>\n", prog);
    fprintf(stderr, "     %s --save-only <archivo>   (modo benchmark)\n", prog);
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

    /* Cargar archivo (o iniciar vacío si no existe) */
    if (io_clasico_load(&e, filename) != 0) {
        fprintf(stderr, "Error cargando '%s'\n", filename);
        return 1;
    }

    /* Establecer nombre de salida para el modo headless */
    if (headless) {
        snprintf(e.filename, FILENAME_MAXLEN, "tests/output_clasico.txt");
        int ret = io_clasico_save(&e);
        buffer_free(&e);
        return ret == 0 ? 0 : 1;
    }

    /* Modo interactivo */
    editor_run(&e, io_clasico_save);

    /* editor_run no retorna (Ctrl+Q llama exit), pero por limpieza: */
    buffer_free(&e);
    return 0;
}
