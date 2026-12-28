#include <editek/syscall.h>
#include <stdlib.h>
#include <string.h>
#include "editor.h"

#define NOTE_CAPACITY 4096u
#define NOTE_VISIBLE_COLUMNS 92u
#define NOTE_VISIBLE_ROWS 14u
#define NOTE_LINE_HEIGHT 15u
#define NOTE_TEXT_X 20u
#define NOTE_TEXT_Y 92u

static char *note_data;
static editek_note_editor_t editor;
static int control_down;
static size_t first_visible_line;
static size_t first_visible_column;
static const char *status_text = "New note";

static size_t line_start(size_t wanted_line) {
    size_t line = 0;
    for (size_t i = 0; i < editor.length; ++i) {
        if (line == wanted_line) break;
        if (editor.data[i] == '\n') ++line;
    }
    if (line < wanted_line) return editor.length;
    size_t start = 0;
    for (size_t i = 0; i < editor.length; ++i) {
        if (editor.data[i] == '\n') {
            if (line == 0) return start;
            --line;
            start = i + 1u;
        }
    }
    return start;
}

static size_t line_end_from(size_t start) {
    size_t end = start;
    while (end < editor.length && editor.data[end] != '\n') ++end;
    return end;
}

static void cursor_position(size_t *line_out, size_t *column_out) {
    size_t line = 0, start = 0;
    for (size_t i = 0; i < editor.cursor; ++i) {
        if (editor.data[i] == '\n') {
            ++line;
            start = i + 1u;
        }
    }
    *line_out = line;
    *column_out = editor.cursor - start;
}

static void redraw(int handle, uint32_t width, uint32_t height) {
    edi_window_rect_t background = {0, 0, width, height, 0x00192332u};
    edi_window_rect_t titlebar = {0, 0, width, 54, 0x002B4666u};
    edi_window_rect_t editor_area = {12, 72,
        width > 24u ? width - 24u : width,
        height > 92u ? height - 104u : 24u, 0x00111A27u};
    (void)editek_window_fill_rect(handle, &background);
    (void)editek_window_fill_rect(handle, &titlebar);
    (void)editek_window_fill_rect(handle, &editor_area);
    (void)editek_window_draw_text(handle, 18, 14, "EDITEK NOTEPAD",
                                  0x00FFFFFFu);
    (void)editek_window_draw_text(handle, 18, 36,
        "Ctrl+S Save  Ctrl+O Open  Ctrl+C Copy  Ctrl+V Paste",
        0x00D6E4F0u);

    size_t cursor_line = 0, cursor_column = 0;
    cursor_position(&cursor_line, &cursor_column);
    if (cursor_line < first_visible_line)
        first_visible_line = cursor_line;
    if (cursor_line >= first_visible_line + NOTE_VISIBLE_ROWS)
        first_visible_line = cursor_line - NOTE_VISIBLE_ROWS + 1u;
    if (cursor_column < first_visible_column)
        first_visible_column = cursor_column;
    if (cursor_column >= first_visible_column + NOTE_VISIBLE_COLUMNS)
        first_visible_column = cursor_column - NOTE_VISIBLE_COLUMNS + 1u;

    size_t total_lines = 1;
    for (size_t i = 0; i < editor.length; ++i)
        if (editor.data[i] == '\n') ++total_lines;

    for (size_t row = 0; row < NOTE_VISIBLE_ROWS; ++row) {
        size_t line_number = first_visible_line + row;
        if (line_number >= total_lines) break;
        size_t start = line_start(line_number);
        size_t end = line_end_from(start);
        char visible[NOTE_VISIBLE_COLUMNS + 1u];
        size_t shown = end > start + first_visible_column
            ? end - start - first_visible_column : 0;
        if (shown > NOTE_VISIBLE_COLUMNS) shown = NOTE_VISIBLE_COLUMNS;
        for (size_t i = 0; i < shown; ++i)
            visible[i] = editor.data[start + first_visible_column + i];
        visible[shown] = 0;
        (void)editek_window_draw_text(handle, NOTE_TEXT_X,
            NOTE_TEXT_Y + (uint32_t)row * NOTE_LINE_HEIGHT,
            visible, 0x00F2F5F8u);
    }

    if (cursor_line >= first_visible_line &&
        cursor_line < first_visible_line + NOTE_VISIBLE_ROWS &&
        cursor_column >= first_visible_column &&
        cursor_column < first_visible_column + NOTE_VISIBLE_COLUMNS) {
        uint32_t cursor_x = NOTE_TEXT_X +
            (uint32_t)(cursor_column - first_visible_column) * 6u;
        uint32_t cursor_y = NOTE_TEXT_Y +
            (uint32_t)(cursor_line - first_visible_line) * NOTE_LINE_HEIGHT;
        edi_window_rect_t caret = {cursor_x, cursor_y, 2u, 10u,
                                    0x00FFFFFFu};
        (void)editek_window_fill_rect(handle, &caret);
    }

    (void)editek_window_draw_text(handle, 18,
        height > 28u ? height - 24u : 4u, status_text, 0x009DB4CCu);
    (void)editek_window_present(handle);
}

static void load_note(void) {
    int descriptor = editek_open("/USER/APPDATA/notepad/NOTES.TXT",
                                 EDI_OPEN_READ);
    if (descriptor < 0) {
        editor.length = 0;
        editor.cursor = 0;
        editor.data[0] = 0;
        first_visible_line = first_visible_column = 0;
        status_text = "New note";
        return;
    }
    int64_t count = editek_read(descriptor, editor.data,
                                editor.capacity - 1u);
    (void)editek_close(descriptor);
    if (count < 0) {
        status_text = "Open failed";
        return;
    }
    editor.length = (size_t)count;
    editor.cursor = editor.length;
    editor.data[editor.length] = 0;
    first_visible_line = first_visible_column = 0;
    status_text = "Opened app note";
}

static void save_note(void) {
    int descriptor = editek_open("/USER/APPDATA/notepad/NOTES.TXT",
        EDI_OPEN_READ_WRITE | EDI_OPEN_CREATE);
    if (descriptor < 0) {
        status_text = "Save failed";
        return;
    }
    int result = editek_truncate(descriptor, 0);
    int64_t written = result < 0 ? -1 :
        editek_write_file(descriptor, editor.data, editor.length);
    (void)editek_close(descriptor);
    status_text = written == (int64_t)editor.length
        ? "Saved app note" : "Save failed";
}

static void copy_note(void) {
    size_t amount = editor.length > EDI_CLIPBOARD_MAX
        ? EDI_CLIPBOARD_MAX : editor.length;
    int64_t copied = editek_clipboard_set(editor.data, amount);
    status_text = copied == (int64_t)amount
        ? (editor.length > amount ? "Copied first 512 bytes" :
           "Copied to system clipboard") : "Clipboard copy failed";
}

static void paste_note(void) {
    char buffer[EDI_CLIPBOARD_MAX];
    int64_t received = editek_clipboard_get(buffer, sizeof(buffer));
    if (received < 0) {
        status_text = "Clipboard paste failed";
        return;
    }
    size_t amount = (size_t)received;
    for (size_t i = 0; i < amount; ++i)
        if (!editek_note_insert(&editor, buffer[i])) break;
    status_text = "Pasted from system clipboard";
}

static void handle_key(const edi_window_event_t *event,
                       int handle, uint32_t width, uint32_t height) {
    if (event->key == 0x1Du) {
        control_down = event->buttons == EDI_KEY_STATE_DOWN;
        return;
    }
    if (event->buttons != EDI_KEY_STATE_DOWN) return;
    if (control_down) {
        if (event->key == 0x1Fu) save_note();
        else if (event->key == 0x18u) load_note();
        else if (event->key == 0x2Eu) copy_note();
        else if (event->key == 0x2Fu) paste_note();
        redraw(handle, width, height);
        return;
    }
    switch (event->key) {
        case 0x4Bu: editek_note_move_left(&editor); break;
        case 0x4Du: editek_note_move_right(&editor); break;
        case 0x48: editek_note_move_vertical(&editor, -1); break;
        case 0x50: editek_note_move_vertical(&editor, 1); break;
        case 0x47: editek_note_move_home(&editor); break;
        case 0x4Fu: editek_note_move_end(&editor); break;
        case 0x53: editek_note_delete(&editor); break;
        default: return;
    }
    redraw(handle, width, height);
}

int main(void) {
    uint32_t width = 640u, height = 360u;
    note_data = (char *)malloc(NOTE_CAPACITY);
    if (!note_data) return 1;
    editek_note_editor_init(&editor, note_data, NOTE_CAPACITY);
    int handle = editek_window_create("EDITEK Notepad", width, height);
    if (handle <= 0) {
        free(note_data);
        return 1;
    }

    load_note();
    redraw(handle, width, height);
    for (;;) {
        edi_window_event_t event;
        int result = editek_window_poll_event(handle, &event);
        if (result < 0) break;
        if (!result) {
            (void)editek_yield();
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_BLUR) {
            control_down = 0;
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_CLOSE) {
            (void)editek_window_close(handle);
            free(note_data);
            return 0;
        }
        if (event.type == EDI_WINDOW_EVENT_RESIZE) {
            if (event.x > 0 && event.y > 0) {
                width = (uint32_t)event.x;
                height = (uint32_t)event.y;
                redraw(handle, width, height);
            }
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_KEY) {
            handle_key(&event, handle, width, height);
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_TEXT) {
            if (control_down) continue;
            if (event.key == 8u) (void)editek_note_backspace(&editor);
            else if (event.key == 10u) (void)editek_note_insert(&editor, '\n');
            else if (event.key >= 32u && event.key <= 126u)
                (void)editek_note_insert(&editor, (char)event.key);
            redraw(handle, width, height);
        }
    }
    (void)editek_window_close(handle);
    free(note_data);
    return 1;
}
