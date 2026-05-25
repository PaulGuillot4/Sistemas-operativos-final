#ifndef EDITOR_H
#define EDITOR_H
#include "types.h"
void editor_enable_raw_mode(void);
void editor_get_window_size(EditorState *e);
void editor_render(const EditorState *e);
void editor_run(EditorState *e, IoSaveFn io_save);
#endif
