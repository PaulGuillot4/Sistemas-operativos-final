#!/usr/bin/env bash
# =============================================================================
# run_benchmark_seguro.sh — Benchmark completo: Clásico vs Optimizado vs Seguro
#
# Métricas medidas:
#   A. Editor clásico     : write() byte a byte, sin compresión, sin cifrado.
#   B. Editor optimizado  : RLE compress, bloques de 4096 bytes.
#   C. Editor seguro      : RLE compress → AES-256-CBC encrypt, 4096 byte blocks.
#
# Comandos de validación con strace y time:
#   strace aísla el overhead de syscalls y el tiempo de I/O.
#   time mide el tiempo total de wall-clock y CPU (user + sys).
# =============================================================================
set -e

BENCH_DIR="tests"
INPUT_FILE="$BENCH_DIR/bench_input.txt"
SIZE_MB="${1:-5}"  # Tamaño del archivo de prueba en MB (default: 5MB)

# Colores para terminal
RED='\033[0;31m'
GRN='\033[0;32m'
YLW='\033[1;33m'
BLU='\033[0;34m'
CYN='\033[0;36m'
NC='\033[0m' # Sin color
BOLD='\033[1m'

echo -e "\n${BOLD}${BLU}╔══════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BOLD}${BLU}║     BENCHMARK: Pipeline I/O Seguro (Compress + Encrypt)      ║${NC}"
echo -e "${BOLD}${BLU}╚══════════════════════════════════════════════════════════════╝${NC}\n"

# =============================================================================
# PASO 1: Generar archivo de prueba (texto con patrones repetitivos)
# =============================================================================
echo -e "${CYN}[1/6] Generando archivo de prueba de ${SIZE_MB} MB...${NC}"
mkdir -p "$BENCH_DIR"

python3 -c "
import sys
size_mb = int(sys.argv[1])
target = size_mb * 1024 * 1024
# Texto con alta repetitividad para demostrar la ventaja de RLE
patterns = [
    'Esta es una linea de texto de prueba para el benchmark del editor seguro.\n',
    'Los sistemas operativos gestionan la memoria virtual mediante paginas de 4096 bytes.\n',
    'AES-256-CBC es un algoritmo de cifrado simetrico por bloques de 128 bits.\n',
    'La entropia de Shannon mide la imprevisibilidad de un conjunto de datos.\n',
    'mlock() bloquea paginas de RAM para evitar que el kernel las envie al swap.\n',
    '    ' * 20 + '\n',  # Linea de espacios (alta repetitividad para RLE)
    'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n',  # Alta RLE
]
written = 0
idx = 0
while written < target:
    line = patterns[idx % len(patterns)]
    sys.stdout.write(line)
    written += len(line)
    idx += 1
" "$SIZE_MB" > "$INPUT_FILE"

ACTUAL_SIZE=$(wc -c < "$INPUT_FILE")
echo -e "   Archivo generado: ${INPUT_FILE} ($(numfmt --to=iec $ACTUAL_SIZE)B)"

# =============================================================================
# PASO 2: Benchmark A — Editor Clásico (baseline inseguro)
# =============================================================================
echo -e "\n${CYN}[2/6] Benchmark A — Editor Clásico (write byte a byte, sin compresión)${NC}"
echo -e "   ${YLW}Midiendo con 'time'...${NC}"

OUT_CLASICO="$BENCH_DIR/output_clasico.txt"
/usr/bin/time -v ./editor_clasico --save-only "$INPUT_FILE" 2>/tmp/time_clasico.txt || true

# Leer tiempo de /usr/bin/time
WALL_CLASICO=$(grep "Elapsed (wall clock)" /tmp/time_clasico.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
CPU_CLASICO=$(grep "Percent of CPU this job got" /tmp/time_clasico.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
SIZE_CLASICO=$(wc -c < "tests/output_clasico.txt" 2>/dev/null || echo 0)

echo -e "   Wall-clock: ${WALL_CLASICO}"
echo -e "   CPU usage:  ${CPU_CLASICO}"
echo -e "   Tamaño output: $(numfmt --to=iec $SIZE_CLASICO 2>/dev/null || echo ${SIZE_CLASICO})B"

# =============================================================================
# PASO 3: Benchmark B — Editor Optimizado (solo compresión)
# =============================================================================
echo -e "\n${CYN}[3/6] Benchmark B — Editor Optimizado (RLE, bloques 4096B)${NC}"
echo -e "   ${YLW}Midiendo con 'time'...${NC}"

/usr/bin/time -v ./editor_optimizado --save-only "$INPUT_FILE" 2>/tmp/time_optimizado.txt || true

WALL_OPTIM=$(grep "Elapsed (wall clock)" /tmp/time_optimizado.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
CPU_OPTIM=$(grep "Percent of CPU this job got" /tmp/time_optimizado.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
SIZE_OPTIM=$(wc -c < "tests/output_optimizado.rleo" 2>/dev/null || echo 0)

echo -e "   Wall-clock: ${WALL_OPTIM}"
echo -e "   CPU usage:  ${CPU_OPTIM}"
echo -e "   Tamaño output: $(numfmt --to=iec $SIZE_OPTIM 2>/dev/null || echo ${SIZE_OPTIM})B"

# =============================================================================
# PASO 4: Benchmark C — Editor Seguro (RLE + AES-256-CBC)
# =============================================================================
echo -e "\n${CYN}[4/6] Benchmark C — Editor Seguro (RLE + AES-256-CBC)${NC}"
echo -e "   ${YLW}Se solicitará un passphrase AES-256. Escriba cualquier contraseña:${NC}"

/usr/bin/time -v ./editor_seguro --save-only "$INPUT_FILE" 2>/tmp/time_seguro.txt || true

WALL_SEGURO=$(grep "Elapsed (wall clock)" /tmp/time_seguro.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
CPU_SEGURO=$(grep "Percent of CPU this job got" /tmp/time_seguro.txt 2>/dev/null | awk '{print $NF}' || echo "N/A")
SIZE_SEGURO=$(wc -c < "tests/output_seguro.rceo" 2>/dev/null || echo 0)

echo -e "   Wall-clock: ${WALL_SEGURO}"
echo -e "   CPU usage:  ${CPU_SEGURO}"
echo -e "   Tamaño output: $(numfmt --to=iec $SIZE_SEGURO 2>/dev/null || echo ${SIZE_SEGURO})B"

# =============================================================================
# PASO 5: Análisis con strace (conteo de syscalls)
# =============================================================================
echo -e "\n${CYN}[5/6] Análisis de syscalls con strace...${NC}"
echo -e "   ${YLW}Contando llamadas write() por editor:${NC}"

echo -n "   Editor clásico    (write syscalls): "
strace -e trace=write -c ./editor_clasico --save-only "$INPUT_FILE" 2>&1 | \
    grep "^write" | awk '{print $NF}' || echo "N/A"

echo -n "   Editor optimizado (write syscalls): "
strace -e trace=write -c ./editor_optimizado --save-only "$INPUT_FILE" 2>&1 | \
    grep "^write" | awk '{print $NF}' || echo "N/A"

# =============================================================================
# PASO 6: Tabla comparativa final
# =============================================================================
echo -e "\n${BOLD}${GRN}╔══════════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BOLD}${GRN}║              TABLA COMPARATIVA DE BENCHMARK                      ║${NC}"
echo -e "${BOLD}${GRN}╠══════════════════════════════════════════════════════════════════╣${NC}"
printf "${BOLD}${GRN}║ %-20s │ %-12s │ %-12s │ %-10s ║${NC}\n" \
       "Métrica" "A.Clásico" "B.Optimizado" "C.Seguro"
echo -e "${BOLD}${GRN}╠══════════════════════════════════════════════════════════════════╣${NC}"
printf "${GRN}║ %-20s │ %-12s │ %-12s │ %-10s ║${NC}\n" \
       "Tamaño output" \
       "$(numfmt --to=iec $SIZE_CLASICO 2>/dev/null || echo ${SIZE_CLASICO})" \
       "$(numfmt --to=iec $SIZE_OPTIM 2>/dev/null || echo ${SIZE_OPTIM})" \
       "$(numfmt --to=iec $SIZE_SEGURO 2>/dev/null || echo ${SIZE_SEGURO})"
printf "${GRN}║ %-20s │ %-12s │ %-12s │ %-10s ║${NC}\n" \
       "Wall-clock time" "$WALL_CLASICO" "$WALL_OPTIM" "$WALL_SEGURO"
printf "${GRN}║ %-20s │ %-12s │ %-12s │ %-10s ║${NC}\n" \
       "CPU usage" "$CPU_CLASICO" "$CPU_OPTIM" "$CPU_SEGURO"

# Calcular reducción de tamaño vs clásico
if [ "$SIZE_CLASICO" -gt 0 ] 2>/dev/null; then
    RED_OPTIM=$(awk "BEGIN {printf \"%.1f%%\", (1 - $SIZE_OPTIM/$SIZE_CLASICO)*100}")
    RED_SEGURO=$(awk "BEGIN {printf \"%.1f%%\", (1 - $SIZE_SEGURO/$SIZE_CLASICO)*100}")
    printf "${GRN}║ %-20s │ %-12s │ %-12s │ %-10s ║${NC}\n" \
           "Reducción vs A" "0%" "$RED_OPTIM" "$RED_SEGURO"
fi

echo -e "${BOLD}${GRN}╚══════════════════════════════════════════════════════════════════╝${NC}"

echo -e "\n${BOLD}${YLW}COMANDOS DE VALIDACIÓN MANUAL:${NC}"
echo -e "${BLU}"
cat << 'CMDS'
# ─── 1. Medir syscalls con strace (conteo detallado) ───────────────────────
# Editor clásico — mostrará millones de write(fd, buf, 1):
strace -e trace=write -c ./editor_clasico --save-only tests/bench_input.txt 2>&1

# Editor seguro — mostrará write(fd, buf, 4096) en bloques:
strace -e trace=write -c ./editor_seguro --save-only tests/bench_input.txt 2>&1

# ─── 2. Capturar TODAS las syscalls y su timing ────────────────────────────
strace -T -tt ./editor_seguro --save-only tests/bench_input.txt 2>&1 | \
    grep -E "write|open|close" | head -50

# ─── 3. Tiempo de CPU vs tiempo de pared (user/sys/wall separados) ─────────
time ./editor_clasico --save-only tests/bench_input.txt
time ./editor_optimizado --save-only tests/bench_input.txt
# Para editor_seguro, requiere passphrase interactivo:
time ./editor_seguro --save-only tests/bench_input.txt

# ─── 4. Tiempo detallado con /usr/bin/time (más métricas) ──────────────────
/usr/bin/time -v ./editor_seguro --save-only tests/bench_input.txt 2>&1 | \
    grep -E "wall clock|Maximum resident|Voluntary|Involuntary|Page faults"

# ─── 5. Comparar tamaños de archivos generados ─────────────────────────────
ls -lh tests/bench_input.txt tests/output_*.{txt,rleo,rceo} 2>/dev/null

# ─── 6. Verificar que el ciphertext no es comprimible (alta entropía) ───────
# El siguiente comando debe mostrar que gzip NO reduce el .rceo:
gzip -c tests/output_seguro.rceo | wc -c
# Si es mayor o igual al .rceo original, la encriptación está correcta.

# ─── 7. Verificar mlock() con /proc ────────────────────────────────────────
# Mientras corre el editor, en otra terminal:
# cat /proc/$(pgrep editor_seguro)/status | grep -i vmlock

# ─── 8. Perf stat para conteo de ciclos de CPU por etapa ───────────────────
perf stat -e cycles,instructions,cache-misses \
    ./editor_seguro --save-only tests/bench_input.txt 2>&1

CMDS
echo -e "${NC}"

echo -e "${BOLD}${GRN}✓ Benchmark completado.${NC}"
echo -e "${YLW}INTERPRETACIÓN DE RESULTADOS:${NC}"
echo -e "  • Si C.Seguro es ~10% más lento que A.Clásico pero con 70% menos I/O:"
echo -e "    → Pipeline exitoso: seguridad y compresión sin sacrificar rendimiento."
echo -e "  • Los bytes en disco de C.Seguro deben ser ≈ B.Optimizado + 1-16 bytes"
echo -e "    (solo el padding PKCS#7 de AES-CBC, overhead mínimo de seguridad)."
echo -e "  • La diferencia de CPU entre B y C es el costo real de AES-256."
