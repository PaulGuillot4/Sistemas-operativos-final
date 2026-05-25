#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include "buffer.h"

static int failed = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); failed++; } \
    else          { printf("PASS: %s\n", msg); } \
} while(0)

int main(void) {
    EditorState e;

    /* --- editor_init crea una línea vacía --- */
    editor_init(&e);
    CHECK(e.head != NULL,            "init: head != NULL");
    CHECK(e.total_lines == 1,        "init: total_lines == 1");
    CHECK(e.head->len == 0,          "init: first line is empty");
    CHECK(e.current == e.head,       "init: current == head");

    /* --- insert_char --- */
    buffer_insert_char(&e, 'H');
    buffer_insert_char(&e, 'i');
    CHECK(e.current->len == 2,       "insert: len == 2");
    CHECK(e.cursor_col == 2,         "insert: cursor_col == 2");
    CHECK(strncmp(e.current->data, "Hi", 2) == 0, "insert: data == 'Hi'");

    /* --- split_line (Enter) --- */
    e.cursor_col = 1; /* cursor después de 'H' */
    buffer_split_line(&e);
    CHECK(e.total_lines == 2,        "split: total_lines == 2");
    CHECK(e.head->len == 1,          "split: head len == 1 ('H')");
    CHECK(strncmp(e.head->data, "H", 1) == 0, "split: head data == 'H'");
    CHECK(e.current->len == 1,       "split: new line len == 1 ('i')");
    CHECK(strncmp(e.current->data, "i", 1) == 0, "split: new line data == 'i'");

    /* --- move_up / move_down --- */
    buffer_move_up(&e);
    CHECK(e.current == e.head,       "move_up: current == head");
    buffer_move_down(&e);
    CHECK(e.current == e.tail,       "move_down: current == tail");

    /* --- serialize / deserialize round-trip --- */
    buffer_free(&e);
    editor_init(&e);
    const char *text = "Hello\nWorld";
    buffer_deserialize(&e, text, strlen(text));
    CHECK(e.total_lines == 2,        "deserialize: 2 lines");
    CHECK(strncmp(e.head->data, "Hello", 5) == 0, "deserialize: line 0 == 'Hello'");
    CHECK(strncmp(e.tail->data, "World", 5) == 0, "deserialize: line 1 == 'World'");

    size_t sz;
    char *out = buffer_serialize(&e, &sz);
    CHECK(out != NULL,               "serialize: not NULL");
    CHECK(sz == 11,                  "serialize: size == 11");
    CHECK(strncmp(out, "Hello\nWorld", 11) == 0, "serialize: round-trip OK");
    free(out);

    /* --- delete_char (backspace al inicio de línea merges) --- */
    e.current = e.tail;
    e.cursor_col = 0;
    buffer_delete_char(&e);
    CHECK(e.total_lines == 1,        "delete_at_bol: merged to 1 line");
    CHECK(strncmp(e.current->data, "HelloWorld", 10) == 0, "delete_at_bol: 'HelloWorld'");

    buffer_free(&e);
    CHECK(e.head == NULL,            "free: head == NULL");
    CHECK(e.total_lines == 0,        "free: total_lines == 0");

    if (failed == 0) printf("\nAll buffer tests PASSED\n");
    else             fprintf(stderr, "\n%d test(s) FAILED\n", failed);
    return failed;
}
