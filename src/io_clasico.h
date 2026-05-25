#ifndef IO_CLASICO_H
#define IO_CLASICO_H
#include "types.h"
int io_clasico_save(const EditorState *e);
int io_clasico_load(EditorState *e, const char *filename);
#endif
