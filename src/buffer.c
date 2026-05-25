#include <stdlib.h>
#include <string.h>
#include "buffer.h"

#define INITIAL_CAP 64

static int line_grow(Line *l, size_t needed) {
    if (needed + 1 <= l->capacity) return 0;
    size_t cap = l->capacity;
    while (cap < needed + 1) cap *= 2;
    char *p = realloc(l->data, cap);
    if (!p) return -1;
    l->data = p;
    l->capacity = cap;
    return 0;
}

Line *buffer_new_line(void) {
    Line *l = calloc(1, sizeof(Line));
    if (!l) return NULL;
    l->data = malloc(INITIAL_CAP);
    if (!l->data) { free(l); return NULL; }
    l->data[0] = '\0';
    l->capacity = INITIAL_CAP;
    l->len = 0;
    return l;
}

void editor_init(EditorState *e) {
    memset(e, 0, sizeof(EditorState));
    Line *first = buffer_new_line();
    if (!first) return;
    e->head = e->tail = e->current = first;
    e->total_lines = 1;
}

int buffer_insert_char(EditorState *e, char c) {
    Line *l = e->current;
    if (line_grow(l, l->len + 1) != 0) return -1;
    memmove(&l->data[e->cursor_col + 1], &l->data[e->cursor_col],
            l->len - e->cursor_col + 1);
    l->data[e->cursor_col] = c;
    l->len++;
    e->cursor_col++;
    e->modified = 1;
    return 0;
}

int buffer_delete_char(EditorState *e) {
    if (e->cursor_col == 0) {
        if (!e->current->prev) return 0;
        Line *prev = e->current->prev;
        size_t prev_len = prev->len;
        if (line_grow(prev, prev_len + e->current->len) != 0) return -1;
        memcpy(&prev->data[prev_len], e->current->data, e->current->len + 1);
        prev->len += e->current->len;
        prev->next = e->current->next;
        if (e->current->next) e->current->next->prev = prev;
        else                  e->tail = prev;
        free(e->current->data);
        free(e->current);
        e->current = prev;
        e->cursor_col = (int)prev_len;
        e->total_lines--;
    } else {
        Line *l = e->current;
        memmove(&l->data[e->cursor_col - 1], &l->data[e->cursor_col],
                l->len - e->cursor_col + 1);
        l->len--;
        e->cursor_col--;
    }
    e->modified = 1;
    return 0;
}

int buffer_split_line(EditorState *e) {
    Line *nl = buffer_new_line();
    if (!nl) return -1;
    Line *cur = e->current;
    size_t rest = cur->len - e->cursor_col;
    if (line_grow(nl, rest) != 0) { free(nl->data); free(nl); return -1; }
    memcpy(nl->data, &cur->data[e->cursor_col], rest + 1);
    nl->len = rest;
    cur->data[e->cursor_col] = '\0';
    cur->len = e->cursor_col;
    nl->prev = cur;
    nl->next = cur->next;
    if (cur->next) cur->next->prev = nl;
    else           e->tail = nl;
    cur->next = nl;
    e->current = nl;
    e->cursor_col = 0;
    e->total_lines++;
    e->modified = 1;
    return 0;
}

void buffer_move_up(EditorState *e) {
    if (!e->current->prev) return;
    e->current = e->current->prev;
    if (e->cursor_col > (int)e->current->len)
        e->cursor_col = (int)e->current->len;
    if (e->row_offset > 0) e->row_offset--;
}

void buffer_move_down(EditorState *e) {
    if (!e->current->next) return;
    e->current = e->current->next;
    if (e->cursor_col > (int)e->current->len)
        e->cursor_col = (int)e->current->len;
}

void buffer_move_left(EditorState *e) {
    if (e->cursor_col > 0) e->cursor_col--;
}

void buffer_move_right(EditorState *e) {
    if (e->cursor_col < (int)e->current->len) e->cursor_col++;
}

void buffer_free(EditorState *e) {
    Line *cur = e->head;
    while (cur) {
        Line *nxt = cur->next;
        free(cur->data);
        free(cur);
        cur = nxt;
    }
    e->head = e->tail = e->current = NULL;
    e->total_lines = 0;
}

char *buffer_serialize(const EditorState *e, size_t *out_size) {
    /* Calcula tamaño total sin '\n' al final de la última línea */
    size_t total = 0;
    for (Line *l = e->head; l; l = l->next)
        total += l->len + (l->next ? 1 : 0);
    if (total == 0) { *out_size = 0; return calloc(1, 1); }
    char *buf = malloc(total + 1);
    if (!buf) return NULL;
    size_t pos = 0;
    for (Line *l = e->head; l; l = l->next) {
        memcpy(&buf[pos], l->data, l->len);
        pos += l->len;
        if (l->next) buf[pos++] = '\n';
    }
    buf[pos] = '\0';
    *out_size = pos;
    return buf;
}

int buffer_deserialize(EditorState *e, const char *data, size_t size) {
    buffer_free(e);
    e->head = e->tail = e->current = NULL;
    e->total_lines = 0;
    if (size == 0) { editor_init(e); return 0; }
    size_t start = 0;
    for (size_t i = 0; i <= size; i++) {
        if (i == size || data[i] == '\n') {
            size_t len = i - start;
            /* Salta línea vacía al final causada por '\n' terminal */
            if (i == size && len == 0 && e->total_lines > 0) break;
            Line *l = buffer_new_line();
            if (!l) return -1;
            if (len > 0) {
                if (line_grow(l, len) != 0) { free(l->data); free(l); return -1; }
                memcpy(l->data, &data[start], len);
            }
            l->data[len] = '\0';
            l->len = len;
            l->prev = e->tail;
            if (e->tail) e->tail->next = l;
            else         e->head = l;
            e->tail = l;
            e->total_lines++;
            start = i + 1;
        }
    }
    if (!e->head) { editor_init(e); return 0; }
    e->current = e->head;
    e->cursor_col = 0;
    return 0;
}
