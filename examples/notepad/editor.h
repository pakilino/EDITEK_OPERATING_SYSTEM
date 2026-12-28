#ifndef EDITEK_NOTEPAD_EDITOR_H
#define EDITEK_NOTEPAD_EDITOR_H

#include <stddef.h>

typedef struct {
    char *data;
    size_t capacity;
    size_t length;
    size_t cursor;
} editek_note_editor_t;

static inline void editek_note_editor_init(editek_note_editor_t *editor,
                                           char *storage, size_t capacity) {
    if (!editor) return;
    editor->data = storage;
    editor->capacity = capacity;
    editor->length = 0;
    editor->cursor = 0;
    if (storage && capacity) storage[0] = 0;
}

static inline int editek_note_insert(editek_note_editor_t *editor, char value) {
    if (!editor || !editor->data || value == 0 ||
        editor->length + 1u >= editor->capacity) return 0;
    for (size_t i = editor->length; i > editor->cursor; --i)
        editor->data[i] = editor->data[i - 1u];
    editor->data[editor->cursor++] = value;
    ++editor->length;
    editor->data[editor->length] = 0;
    return 1;
}

static inline int editek_note_backspace(editek_note_editor_t *editor) {
    if (!editor || !editor->data || !editor->cursor) return 0;
    for (size_t i = editor->cursor - 1u; i < editor->length; ++i)
        editor->data[i] = editor->data[i + 1u];
    --editor->cursor;
    --editor->length;
    return 1;
}

static inline int editek_note_delete(editek_note_editor_t *editor) {
    if (!editor || !editor->data || editor->cursor >= editor->length) return 0;
    for (size_t i = editor->cursor; i < editor->length; ++i)
        editor->data[i] = editor->data[i + 1u];
    --editor->length;
    return 1;
}

static inline void editek_note_move_left(editek_note_editor_t *editor) {
    if (editor && editor->cursor) --editor->cursor;
}

static inline void editek_note_move_right(editek_note_editor_t *editor) {
    if (editor && editor->cursor < editor->length) ++editor->cursor;
}

static inline size_t editek_note_line_start(const editek_note_editor_t *editor,
                                            size_t position) {
    if (!editor || !editor->data) return 0;
    if (position > editor->length) position = editor->length;
    while (position && editor->data[position - 1u] != '\n') --position;
    return position;
}

static inline size_t editek_note_line_end(const editek_note_editor_t *editor,
                                          size_t position) {
    if (!editor || !editor->data) return 0;
    if (position > editor->length) position = editor->length;
    while (position < editor->length && editor->data[position] != '\n')
        ++position;
    return position;
}

static inline void editek_note_move_home(editek_note_editor_t *editor) {
    if (editor) editor->cursor = editek_note_line_start(editor, editor->cursor);
}

static inline void editek_note_move_end(editek_note_editor_t *editor) {
    if (editor) editor->cursor = editek_note_line_end(editor, editor->cursor);
}

static inline void editek_note_move_vertical(editek_note_editor_t *editor,
                                             int direction) {
    if (!editor || !editor->data || !direction) return;
    size_t start = editek_note_line_start(editor, editor->cursor);
    size_t column = editor->cursor - start;
    if (direction < 0) {
        if (!start) return;
        size_t previous_end = start - 1u;
        size_t previous_start =
            editek_note_line_start(editor, previous_end);
        size_t previous_column = column;
        if (previous_column > previous_end - previous_start)
            previous_column = previous_end - previous_start;
        editor->cursor = previous_start + previous_column;
    } else {
        size_t end = editek_note_line_end(editor, editor->cursor);
        if (end == editor->length) return;
        size_t next_start = end + 1u;
        size_t next_end = editek_note_line_end(editor, next_start);
        size_t next_column = column;
        if (next_column > next_end - next_start)
            next_column = next_end - next_start;
        editor->cursor = next_start + next_column;
    }
}

#endif
