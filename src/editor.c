#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "editor.h"
#include "buffer.h"

#define ARROW_UP    1000
#define ARROW_DOWN  1001
#define ARROW_RIGHT 1002
#define ARROW_LEFT  1003
#define CTRL_KEY(k) ((k) & 0x1f)

static struct termios orig_termios;

static void disable_raw_mode(void) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}

void editor_enable_raw_mode(void) {
    tcgetattr(STDIN_FILENO, &orig_termios);
    atexit(disable_raw_mode);
    struct termios raw = orig_termios;
    raw.c_iflag &= ~(unsigned)(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
    raw.c_oflag &= ~(unsigned)(OPOST);
    raw.c_cflag |=  (unsigned)(CS8);
    raw.c_lflag &= ~(unsigned)(ECHO | ICANON | ISIG | IEXTEN);
    raw.c_cc[VMIN]  = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

void editor_get_window_size(EditorState *e) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
        e->screen_rows = 24;
        e->screen_cols = 80;
    } else {
        e->screen_rows = ws.ws_row;
        e->screen_cols = ws.ws_col;
    }
}

static int read_key(void) {
    char c;
    while (read(STDIN_FILENO, &c, 1) != 1);
    if (c == '\x1b') {
        char seq[3];
        if (read(STDIN_FILENO, &seq[0], 1) != 1) return '\x1b';
        if (read(STDIN_FILENO, &seq[1], 1) != 1) return '\x1b';
        if (seq[0] == '[') {
            switch (seq[1]) {
                case 'A': return ARROW_UP;
                case 'B': return ARROW_DOWN;
                case 'C': return ARROW_RIGHT;
                case 'D': return ARROW_LEFT;
            }
        }
        return '\x1b';
    }
    return (unsigned char)c;
}

static int current_line_index(const EditorState *e) {
    int idx = 0;
    for (Line *l = e->head; l && l != e->current; l = l->next)
        idx++;
    return idx;
}

static void editor_scroll(EditorState *e) {
    int cur_row = current_line_index(e);
    if (cur_row < e->row_offset)
        e->row_offset = cur_row;
    if (cur_row >= e->row_offset + e->screen_rows - 1)
        e->row_offset = cur_row - (e->screen_rows - 2);
}

void editor_render(const EditorState *e) {
    static char rbuf[131072];
    int rlen = 0;

#define W(s, n) do { \
    int _n = (int)(n); \
    if (rlen + _n < (int)sizeof(rbuf)) { memcpy(rbuf + rlen, s, _n); rlen += _n; } \
} while(0)

    W("\x1b[2J\x1b[H", 7);

    int display_rows = e->screen_rows - 1;
    int row = 0;
    Line *l = e->head;
    for (int i = 0; i < e->row_offset && l; i++) l = l->next;

    while (l && row < display_rows) {
        int len = (int)l->len;
        if (len > e->screen_cols) len = e->screen_cols;
        W(l->data, len);
        W("\r\n", 2);
        l = l->next;
        row++;
    }
    while (row < display_rows) {
        W("~\r\n", 3);
        row++;
    }

    char st[160];
    int slen = snprintf(st, sizeof(st),
        "\x1b[7m %.50s%s  L%d/%d  Col%d \x1b[m",
        e->filename[0] ? e->filename : "[Sin nombre]",
        e->modified ? " [+]" : "",
        current_line_index(e) + 1,
        e->total_lines,
        e->cursor_col + 1);
    if (slen > 0 && slen < (int)sizeof(st))
        W(st, slen);

    int cur_row = current_line_index(e) - e->row_offset + 1;
    char cp[32];
    int cplen = snprintf(cp, sizeof(cp), "\x1b[%d;%dH",
        cur_row, e->cursor_col + 1);
    if (cplen > 0) W(cp, cplen);

    ssize_t __attribute__((unused)) wr = write(STDOUT_FILENO, rbuf, rlen);
#undef W
}

static void process_key(EditorState *e, int key, IoSaveFn io_save) {
    switch (key) {
        case ARROW_UP:    buffer_move_up(e);    break;
        case ARROW_DOWN:  buffer_move_down(e);  break;
        case ARROW_LEFT:  buffer_move_left(e);  break;
        case ARROW_RIGHT: buffer_move_right(e); break;
        case '\r':
            buffer_split_line(e);
            break;
        case 127:
            buffer_delete_char(e);
            break;
        case CTRL_KEY('s'):
            io_save(e);
            ((EditorState *)e)->modified = 0;
            break;
        case CTRL_KEY('q'):
            { ssize_t __attribute__((unused)) wr = write(STDOUT_FILENO, "\x1b[2J\x1b[H", 7); }
            buffer_free((EditorState *)e);
            exit(0);
        default:
            if (key >= 32 && key < 127)
                buffer_insert_char(e, (char)key);
            break;
    }
}

void editor_run(EditorState *e, IoSaveFn io_save) {
    editor_enable_raw_mode();
    editor_get_window_size(e);
    while (1) {
        editor_scroll(e);
        editor_render(e);
        int key = read_key();
        process_key(e, key, io_save);
    }
}
