#ifndef BUFFER_H
#define BUFFER_H
#include "types.h"
void  editor_init(EditorState *e);
Line *buffer_new_line(void);
int   buffer_insert_char(EditorState *e, char c);
int   buffer_delete_char(EditorState *e);
int   buffer_split_line(EditorState *e);
void  buffer_move_up(EditorState *e);
void  buffer_move_down(EditorState *e);
void  buffer_move_left(EditorState *e);
void  buffer_move_right(EditorState *e);
void  buffer_free(EditorState *e);
char *buffer_serialize(const EditorState *e, size_t *out_size);
int   buffer_deserialize(EditorState *e, const char *data, size_t size);
#endif
