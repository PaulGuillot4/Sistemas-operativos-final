#ifndef IO_OPTIMIZADO_H
#define IO_OPTIMIZADO_H
#include "types.h"
int io_optimizado_save(const EditorState *e);
int io_optimizado_load(EditorState *e, const char *filename);
#endif
