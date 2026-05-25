/*
 * main_seguro.c — Punto de entrada del editor con pipeline Compresión+Encriptación.
 *
 * Modos de operación:
 *   1. Modo interactivo:   ./editor_seguro <archivo.rceo>
 *   2. Modo benchmark:     ./editor_seguro --save-only <archivo.txt>
 *      Carga texto plano, aplica pipeline RLE+AES, mide tiempos.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "types.h"
#include "buffer.h"
#include "editor.h"
#include "io_clasico.h"    /* para io_clasico_load (carga texto plano) */
#include "io_seguro.h"

static void usage(const char *prog) {
    fprintf(stderr,
        "Uso: %s <archivo.rceo>\n"
        "     %s --save-only <archivo.txt>   (modo benchmark)\n"
        "\n"
        "  <archivo.rceo>  : Abre/crea archivo en formato seguro (RLE+AES-256-CBC)\n"
        "  --save-only     : Modo benchmark: carga .txt plano, guarda como .rceo\n"
        "\n"
        "Controles del editor:\n"
        "  Ctrl+S  : Guardar (solicita passphrase AES-256)\n"
        "  Ctrl+Q  : Salir\n"
        "  Flechas : Navegar\n"
        "  Enter   : Nueva línea\n"
        "  Bksp    : Borrar carácter\n",
        prog, prog);
    exit(1);
}

int main(int argc, char *argv[]) {
    if (argc < 2) usage(argv[0]);

    int         headless = 0;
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
        /*
         * Modo benchmark:
         *   1. Cargar archivo de texto plano con io_clasico_load.
         *   2. Guardar con el pipeline seguro (RLE + AES-256-CBC).
         *   3. El profiling interno imprime las 3 métricas separadas.
         */
        fprintf(stderr, "[BENCHMARK] Cargando '%s' como texto plano...\n",
                filename);

        if (io_clasico_load(&e, filename) != 0) {
            fprintf(stderr, "[BENCHMARK ERROR] No se pudo cargar '%s'.\n",
                    filename);
            return 1;
        }

        /* Archivo de salida en tests/ con extensión .rceo */
        snprintf(e.filename, FILENAME_MAXLEN,
                 "tests/output_seguro.rceo");

        fprintf(stderr, "[BENCHMARK] Guardando como '%s'...\n", e.filename);

        int ret = io_seguro_save(&e);
        buffer_free(&e);

        if (ret == 0) {
            fprintf(stderr, "[BENCHMARK] ✓ Guardado exitoso.\n");
            fprintf(stderr, "[BENCHMARK] Compare los tamaños:\n");
            fprintf(stderr, "  ls -lh %s tests/output_seguro.rceo\n", filename);
        } else {
            fprintf(stderr, "[BENCHMARK ERROR] El guardado falló.\n");
        }
        return ret == 0 ? 0 : 1;
    }

    /*
     * Modo interactivo:
     *   Cargar archivo .rceo (solicita passphrase para descifrar).
     *   Si no existe, iniciar con buffer vacío.
     */
    fprintf(stderr, "[EDITOR] Abriendo '%s'...\n", filename);

    if (io_seguro_load(&e, filename) != 0) {
        fprintf(stderr, "[EDITOR ERROR] No se pudo cargar '%s'.\n", filename);
        return 1;
    }

    editor_run(&e, io_seguro_save);
    buffer_free(&e);
    return 0;
}
