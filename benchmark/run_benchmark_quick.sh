#!/bin/bash
# benchmark/run_benchmark_quick.sh
# Versión rápida (500KB) para demo en WSL con strace overhead

set -e

cd "$(dirname "$0")/.."
mkdir -p tests

echo "=============================================="
echo " Generando archivo de prueba (~500KB)"
echo "=============================================="
python3 -c "
import sys
line = b'A' * 79 + b'\n'
for _ in range(6250):
    sys.stdout.buffer.write(line)
" > tests/bench_input.txt
ls -lh tests/bench_input.txt
echo ""

echo "=============================================="
echo " EDITOR CLASICO — strace -c"
echo "=============================================="
strace -c ./editor_clasico --save-only tests/bench_input.txt 2>&1
echo ""

echo "=============================================="
echo " EDITOR CLASICO — time"
echo "=============================================="
{ time ./editor_clasico --save-only tests/bench_input.txt; } 2>&1
echo ""

echo "=============================================="
echo " EDITOR OPTIMIZADO — strace -c"
echo "=============================================="
strace -c ./editor_optimizado --save-only tests/bench_input.txt 2>&1
echo ""

echo "=============================================="
echo " EDITOR OPTIMIZADO — time"
echo "=============================================="
{ time ./editor_optimizado --save-only tests/bench_input.txt; } 2>&1
echo ""

echo "=============================================="
echo " TAMAÑO EN DISCO (comparación)"
echo "=============================================="
ls -lh tests/bench_input.txt tests/output_clasico.txt tests/output_optimizado.rleo
echo ""
echo "Ratio de compresión:"
ORIG=$(stat -c%s tests/bench_input.txt)
COMP=$(stat -c%s tests/output_optimizado.rleo)
python3 -c "print(f'  Original:   {${ORIG}/1024:.1f} KB')"
python3 -c "print(f'  Comprimido: {${COMP}/1024:.2f} KB')"
python3 -c "print(f'  Reducción:  {(1 - ${COMP}/${ORIG})*100:.1f}%')"
