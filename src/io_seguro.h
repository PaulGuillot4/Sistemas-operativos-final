/*
 * io_seguro.h — Interfaz del módulo de I/O seguro (Compresión + Encriptación).
 *
 * Formato del archivo .rceo (RLE + Crypto Encrypted Output):
 *
 *  ┌────────────────────────────────────────────────────┐
 *  │  SecureHeader (96 bytes, exactamente)              │
 *  │  ├─ magic[4]        : "RCEO"                       │
 *  │  ├─ version         : 2                             │
 *  │  ├─ original_size   : tamaño antes de comprimir    │
 *  │  ├─ compressed_size : tamaño después de RLE        │
 *  │  ├─ cipher_size     : tamaño del ciphertext final  │
 *  │  ├─ checksum        : XOR de datos originales      │
 *  │  ├─ iv[16]          : IV de AES-256-CBC (público)  │
 *  │  └─ reserved[44]    : cero-fill                    │
 *  ├────────────────────────────────────────────────────┤
 *  │  Payload: ciphertext(AES-256-CBC(RLE(plaintext)))  │
 *  └────────────────────────────────────────────────────┘
 *
 * PIPELINE (orden crítico por entropía):
 *   plaintext → [RLE compress] → [AES-256-CBC encrypt] → write() → disco
 */
#ifndef IO_SEGURO_H
#define IO_SEGURO_H

#include "types.h"

int io_seguro_save(const EditorState *e);
int io_seguro_load(EditorState *e, const char *filename);

#endif /* IO_SEGURO_H */
