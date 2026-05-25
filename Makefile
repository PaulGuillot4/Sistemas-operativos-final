CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -std=c99 -D_GNU_SOURCE -I include -I src
SRCDIR  = src

SHARED_SRCS = $(SRCDIR)/buffer.c $(SRCDIR)/editor.c

CLASICO_SRCS    = $(SRCDIR)/main_clasico.c    $(SHARED_SRCS) $(SRCDIR)/io_clasico.c
OPTIMIZADO_SRCS = $(SRCDIR)/main_optimizado.c $(SHARED_SRCS) $(SRCDIR)/rle.c \
                  $(SRCDIR)/io_optimizado.c $(SRCDIR)/io_clasico.c
SEGURO_SRCS     = $(SRCDIR)/main_seguro.c     $(SHARED_SRCS) $(SRCDIR)/rle.c \
                  $(SRCDIR)/io_seguro.c $(SRCDIR)/crypto.c $(SRCDIR)/io_clasico.c

.PHONY: all clean benchmark valgrind test benchmark_seguro

all: editor_clasico editor_optimizado editor_seguro

editor_clasico: $(CLASICO_SRCS) include/types.h src/buffer.h src/editor.h src/io_clasico.h
	$(CC) $(CFLAGS) -o $@ $(CLASICO_SRCS)

editor_optimizado: $(OPTIMIZADO_SRCS) include/types.h src/buffer.h src/editor.h \
                   src/rle.h src/io_optimizado.h src/io_clasico.h
	$(CC) $(CFLAGS) -o $@ $(OPTIMIZADO_SRCS)

# editor_seguro: enlaza con libcrypto (OpenSSL) para AES-256-CBC y SHA-256
# -lcrypto: librería criptográfica de OpenSSL (solo EVP buffer→buffer, sin I/O)
# Instalar en Ubuntu/Debian: sudo apt-get install libssl-dev
# Instalar en Fedora/RHEL:   sudo dnf install openssl-devel
editor_seguro: $(SEGURO_SRCS) include/types.h src/buffer.h src/editor.h \
               src/rle.h src/io_seguro.h src/crypto.h src/io_clasico.h
	$(CC) $(CFLAGS) -o $@ $(SEGURO_SRCS) -lcrypto

test_buffer: $(SRCDIR)/buffer.c tests/test_buffer.c include/types.h src/buffer.h
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/buffer.c tests/test_buffer.c

test_rle: $(SRCDIR)/rle.c tests/test_rle.c src/rle.h
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/rle.c tests/test_rle.c

# test_crypto: verifica AES-256-CBC round-trip, entropía, destrucción de llave.
# Enlaza con -lcrypto (OpenSSL) y con -lrt para clock_gettime en glibc < 2.17.
test_crypto: $(SRCDIR)/crypto.c tests/test_crypto.c src/crypto.h
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/crypto.c tests/test_crypto.c -lcrypto -lrt

test: test_buffer test_rle test_crypto
	./test_buffer && ./test_rle && ./test_crypto

benchmark: all
	chmod +x benchmark/run_benchmark.sh
	./benchmark/run_benchmark.sh

# Benchmark del pipeline seguro: genera archivo de prueba y mide las 3 etapas
benchmark_seguro: editor_seguro editor_clasico editor_optimizado
	chmod +x benchmark/run_benchmark_seguro.sh
	./benchmark/run_benchmark_seguro.sh

valgrind: editor_optimizado
	valgrind --leak-check=full --show-leak-kinds=all --error-exitcode=1 \
	    ./editor_optimizado --save-only tests/bench_input.txt

# valgrind para el pipeline seguro (requiere un archivo de prueba)
valgrind_seguro: editor_seguro
	@echo "Nota: valgrind_seguro requiere interacción (passphrase)."
	valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes \
	    ./editor_seguro --save-only tests/bench_input.txt

clean:
	rm -f editor_clasico editor_optimizado editor_seguro \
	    test_buffer test_rle test_crypto \
	    tests/*.txt tests/*.rleo tests/*.rceo
