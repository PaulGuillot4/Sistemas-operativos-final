# Editor de Archivos con Optimización de Bus I/O en Linux/C
**Fecha:** 2026-05-05  
**Curso:** Sistemas Operativos — Parcial 3  
**Enfoque:** Monolítico con módulos en archivos .c separados, dos binarios

---

## 1. Resumen del Proyecto

Editor de texto en C nativo para Linux que demuestra empíricamente la ventaja de comprimir datos en User Space antes de invocar syscalls del kernel. El proyecto produce dos binarios comparables:

- `editor_clasico` — I/O ingenuo con writes pequeños y sin compresión (texto plano)
- `editor_optimizado` — compresión RLE + writes alineados a página de 4KB + cabecera binaria

El benchmark con `strace -c` y `time` sobre un archivo de 50MB demuestra la reducción en llamadas `write()`, tiempo en modo Sys y volumen de datos a disco.

---

## 2. Estructura de Archivos

```
proyecto/
├── Makefile
├── src/
│   ├── main_clasico.c       # Punto de entrada editor clásico
│   ├── main_optimizado.c    # Punto de entrada editor optimizado
│   ├── editor.c             # UI: raw mode termios, render ANSI, input loop
│   ├── editor.h
│   ├── buffer.c             # Lista enlazada de líneas
│   ├── buffer.h
│   ├── rle.c                # Compresión/descompresión RLE pura en C
│   ├── rle.h
│   ├── io_clasico.c         # I/O: fwrite carácter a carácter, sin compresión
│   └── io_optimizado.c      # I/O: RLE + write alineado 4KB + FileHeader binario
├── include/
│   └── types.h              # structs compartidos: FileHeader, Line, EditorState
├── tests/
│   └── test_50mb.txt        # Archivo de prueba generado por el script
├── benchmark/
│   └── run_benchmark.sh     # strace + time + ls -lh sobre ambos binarios
└── docs/
    └── superpowers/specs/
        └── 2026-05-05-editor-io-design.md
```

**Modo headless para benchmark:** ambos binarios aceptan el flag `--save-only <archivo>` que carga el archivo, lo guarda inmediatamente con su método de I/O y sale. Esto permite que `run_benchmark.sh` mida el I/O sin interacción humana. Sin el flag, el editor abre en modo interactivo normal.

**Targets del Makefile:**
- `make all` — compila ambos binarios
- `make editor_clasico` — solo el clásico
- `make editor_optimizado` — solo el optimizado
- `make benchmark` — ejecuta `run_benchmark.sh`
- `make valgrind` — corre valgrind sobre editor_optimizado
- `make clean` — limpia binarios y objetos

---

## 3. Estructuras de Datos (`include/types.h`)

### 3.1 Nodo de lista enlazada (una línea del texto)

```c
typedef struct Line {
    char        *data;      /* contenido en heap, terminado en '\0' */
    size_t       len;       /* longitud actual sin contar '\0' */
    size_t       capacity;  /* capacidad allocada */
    struct Line *prev;
    struct Line *next;
} Line;
```

### 3.2 Estado global del editor

```c
typedef struct {
    Line   *head;           /* primera línea de la lista */
    Line   *tail;           /* última línea */
    Line   *current;        /* línea donde está el cursor */
    int     cursor_col;     /* columna del cursor en línea actual */
    int     total_lines;
    int     screen_rows;    /* filas del terminal (ioctl TIOCGWINSZ) */
    int     screen_cols;    /* columnas del terminal */
    char    filename[256];
    int     modified;       /* 1 si hay cambios sin guardar */
} EditorState;
```

### 3.3 Cabecera binaria del archivo optimizado

```c
typedef struct __attribute__((packed)) {
    char     magic[4];          /* "RLEO" — identificador del formato */
    uint32_t version;           /* versión = 1 */
    uint32_t original_size;     /* tamaño original en bytes */
    uint32_t compressed_size;   /* tamaño del payload RLE */
    uint32_t checksum;          /* XOR de todos los bytes originales */
    uint8_t  reserved[44];      /* padding hasta 64 bytes exactos */
} FileHeader;
/* static_assert(sizeof(FileHeader) == 64) en tiempo de compilación */
```

**Por qué `__attribute__((packed))`:** sin este atributo, el compilador podría insertar bytes de padding entre campos para alinear a fronteras de 4u8 bytes, haciendo que `sizeof(FileHeader) != 64`. Con `packed`, los bytes son contiguos y predecibles — crítico para leer/escribir la cabecera con una sola llamada `read()`/`write()`.

### 3.4 Gestión de memoria — ciclo de vida

| Recurso | Alloca | Libera | Verificación |
|---|---|---|---|
| `Line->data` | `malloc` en `buffer_new_line()` | `free` en `buffer_free()` | valgrind |
| Lista enlazada completa | nodo a nodo en `buffer_insert_line()` | recorrido en `buffer_free()` | valgrind |
| Buffer RLE comprimido | `malloc` en `rle_compress()` | caller en `io_optimizado_save()` | valgrind |
| Buffer RLE descomprimido | `malloc` en `rle_decompress()` | caller en `io_optimizado_load()` | valgrind |
| `EditorState` | stack en `main()` | automático al retornar | — |

---

## 4. Pipeline de I/O

### 4.1 Editor Clásico — Guardar

```
EditorState (lista enlazada)
    │
    ▼
recorrer nodo a nodo
    │
    ▼  (por cada carácter)
write(fd, &c, 1)  ←── syscall por cada byte (N = tamaño del archivo)
    │
    ▼
archivo .txt en disco (texto plano, tamaño original)
```

**Resultado:** miles de syscalls `write()`, mucho tiempo en modo Sys, alto volumen de datos a disco.

### 4.2 Editor Optimizado — Guardar

```
EditorState (lista enlazada)
    │
    ▼
[1] serializar a buffer plano en heap  ←── 0 syscalls
    │  char *plain = malloc(total_chars)
    ▼
[2] rle_compress(plain, plain_size)    ←── 0 syscalls, CPU en User Space
    │  char *compressed = malloc(worst_case)
    ▼
[3] construir FileHeader               ←── 0 syscalls
    │  magic="RLEO", tamaños, checksum XOR
    ▼
[4] open(filename, O_WRONLY|O_CREAT|O_TRUNC, 0644)  ←── 1 syscall
    │
    ▼
[5] write(fd, &header, 64)             ←── 1 syscall
    │
    ▼
[6] write() en bloques de 4096 bytes  ←── ceil(compressed_size/4096) syscalls
    │  (alineado al tamaño de página del kernel)
    ▼
[7] close(fd)                          ←── 1 syscall
    │
    ▼
[8] free(compressed); free(plain)      ←── 0 syscalls
    │
    ▼
archivo .rleo en disco (64B header + payload RLE)
```

### 4.3 Editor Optimizado — Abrir

```
open() → read(64B) → validar magic "RLEO"
      → read(compressed_size bytes) → rle_decompress()
      → parsear líneas por '\n' → construir lista enlazada
      → close() → free(buffers intermedios)
```

**Syscalls directas usadas:** `open`, `read`, `write`, `close`, `lseek` — cero `<stdio.h>`.

---

## 5. Algoritmo RLE (`rle.c`)

### Formato de compresión

Para texto, RLE codifica secuencias repetidas:
```
"AAABBBCCCC" → [3,'A'][3,'B'][4,'C']
```

Cada "token" en el stream comprimido:
- Si el siguiente byte es un carácter repetido N veces (N >= 3): emitir `[0xFF, N, char]` (3 bytes en vez de N)
- Si es una secuencia literal (sin repetición): emitir `[count, byte0, byte1, ...]`

### Firma de funciones

```c
/* Comprime src en un nuevo buffer allocado. Caller libera el retorno.
   *out_size recibe el tamaño comprimido. Retorna NULL si falla malloc. */
uint8_t *rle_compress(const uint8_t *src, size_t src_size, size_t *out_size);

/* Descomprime. Caller libera el retorno.
   *out_size recibe el tamaño original. Retorna NULL si datos corruptos. */
uint8_t *rle_decompress(const uint8_t *src, size_t src_size, size_t *out_size);
```

---

## 6. UI del Editor (`editor.c`)

### Inicialización raw mode

```c
tcgetattr(STDIN_FILENO, &orig_termios);  /* salva estado original */
raw = orig_termios;
raw.c_iflag &= ~(IXON | ICRNL);
raw.c_lflag &= ~(ECHO | ICANON | ISIG);
raw.c_cc[VMIN] = 1;
raw.c_cc[VTIME] = 0;
tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
/* atexit() registra restauración automática del terminal */
```

### Controles

| Tecla | Acción |
|---|---|
| `↑` / `↓` | mover entre nodos de la lista enlazada |
| `←` / `→` | mover `cursor_col` |
| Char imprimible | `buffer_insert_char()` en `current->data` |
| `Backspace` | `buffer_delete_char()` |
| `Enter` | `buffer_split_line()` — nuevo nodo en la lista |
| `Ctrl+S` | llamar `io_save()` (clasico u optimizado según binario) |
| `Ctrl+Q` | `buffer_free()` → restaurar terminal → `exit(0)` |

### Render

En cada evento de teclado: `write(STDOUT_FILENO, "\x1b[2J\x1b[H", 7)` limpia pantalla, luego recorre la lista enlazada escribiendo cada `Line->data` con `write()`. Se muestra barra de estado en la última fila con nombre de archivo y estado `[modificado]`.

---

## 7. Benchmark y Profiling

### Script `benchmark/run_benchmark.sh`

```bash
#!/bin/bash
set -e

# Generar archivo de prueba 50MB
python3 -c "import sys; sys.stdout.write('Hello World Linux IO\n' * 2500000)" > tests/test_50mb.txt

echo "=============================="
echo " EDITOR CLASICO"
echo "=============================="
strace -c ./editor_clasico tests/test_50mb.txt
echo "--- time ---"
{ time ./editor_clasico tests/test_50mb.txt; } 2>&1

echo "=============================="
echo " EDITOR OPTIMIZADO"
echo "=============================="
strace -c ./editor_optimizado tests/test_50mb.txt
echo "--- time ---"
{ time ./editor_optimizado tests/test_50mb.txt; } 2>&1

echo "=============================="
echo " TAMAÑO EN DISCO"
echo "=============================="
ls -lh tests/test_50mb.txt tests/output_clasico.txt tests/output_optimizado.rleo 2>/dev/null

echo "=============================="
echo " VALGRIND (optimizado)"
echo "=============================="
valgrind --leak-check=full --error-exitcode=1 ./editor_optimizado tests/test_50mb.txt
```

### Métricas esperadas (tabla del reporte)

| Métrica | Editor Clásico | Editor Optimizado | Impacto |
|---|---|---|---|
| Volumen a disco | 50 MB | ~15-20 MB (RLE) | -60-70% |
| Llamadas `write()` | ~50,000+ | ~4,000 (bloques 4KB) | -92% |
| Tiempo Sys (kernel) | alto | bajo | -70%+ |
| Tiempo User (CPU) | bajo | medio (RLE) | aumento esperado |
| Tiempo total (real) | alto | menor | -20-30% |

### Validación de memoria

```bash
valgrind --leak-check=full --show-leak-kinds=all ./editor_optimizado tests/test_50mb.txt
# Criterio de éxito: "All heap blocks were freed -- no leaks are possible"
```

---

## 8. Criterios de Éxito

- [ ] `editor_clasico` abre, edita y guarda archivos .txt correctamente
- [ ] `editor_optimizado` abre, edita y guarda archivos .rleo correctamente
- [ ] Al abrir un .rleo con `editor_optimizado`, el texto se recupera íntegro (sin garbage)
- [ ] `valgrind` reporta 0 leaks y 0 errors en ambos binarios
- [ ] `strace -c` muestra reducción >80% en llamadas `write()` en el optimizado
- [ ] `sizeof(FileHeader) == 64` verificado con `static_assert` en compilación
- [ ] El terminal siempre se restaura al salir (incluso ante Ctrl+C)
- [ ] El editor no crashea con archivos de 50MB
