#include <editek/syscall.h>
#include <stdlib.h>

#define NOTE_CAPACITY 512u
#define WINDOW_WIDTH 640u
#define WINDOW_HEIGHT 360u
#define NOTE_LINE_WIDTH 74u

static char *note;
static size_t note_length;
static int window_handle;
static const char *status_text = "New note";

static void load_note(void) {
    int64_t count = editek_file_read("NOTE.TXT", note, NOTE_CAPACITY - 1u);
    if (count < 0) {
        note_length = 0;
        note[0] = 0;
        status_text = "New note - Ctrl+S saves";
        return;
    }
    note_length = (size_t)count;
    note[note_length] = 0;
    status_text = "Loaded NOTE.TXT";
}

static void save_note(void) {
    int64_t count = editek_file_write("NOTE.TXT", note, note_length);
    status_text = count == (int64_t)note_length
        ? "Saved NOTE.TXT" : "Save failed";
}

static void copy_note(void) {
    int64_t count = editek_clipboard_set(note, note_length);
    status_text = count == (int64_t)note_length
        ? "Copied entire note" : "Clipboard copy failed";
}

static void cut_note(void) {
    int64_t count = editek_clipboard_set(note, note_length);
    if (count == (int64_t)note_length) {
        note_length = 0;
        note[0] = 0;
        status_text = "Cut entire note";
    } else {
        status_text = "Clipboard cut failed";
    }
}

static void paste_note(void) {
    int64_t count = editek_clipboard_get(note, NOTE_CAPACITY - 1u);
    if (count < 0) {
        status_text = "Clipboard paste failed";
        return;
    }
    note_length = (size_t)count;
    note[note_length] = 0;
    status_text = "Pasted clipboard";
}

static void draw_note(void) {
    edi_window_rect_t background = {
        .x = 0u, .y = 0u, .width = WINDOW_WIDTH,
        .height = WINDOW_HEIGHT, .color = 0x0018202Au
    };
    (void)editek_window_fill_rect(window_handle, &background);
    (void)editek_window_draw_text(window_handle, 16u, 12u,
                                  "EDITEK NOTEPAD", 0x00FFFFFFu);
    (void)editek_window_draw_text(window_handle, 16u, 30u,
                                  "CTRL+S SAVE   CTRL+C COPY   CTRL+X CUT   CTRL+V PASTE   ESC CLOSE",
                                  0x00A8D8FFu);
    (void)editek_window_draw_text(window_handle, 16u, 48u,
                                  status_text, 0x00FFD080u);

    char line[NOTE_LINE_WIDTH + 1u];
    size_t offset = 0;
    uint32_t y = 76u;
    while (offset < note_length && y < WINDOW_HEIGHT - 16u) {
        size_t length = 0;
        while (offset + length < note_length &&
               note[offset + length] != '\n' &&
               length < NOTE_LINE_WIDTH) {
            line[length] = note[offset + length];
            ++length;
        }
        line[length] = 0;
        (void)editek_window_draw_text(window_handle, 16u, y,
                                      line, 0x00FFFFFFu);
        y += 12u;
        offset += length;
        if (offset < note_length && note[offset] == '\n') ++offset;
    }
    (void)editek_window_present(window_handle);
}

static void close_editor(int result) {
    if (window_handle > 0) (void)editek_window_close(window_handle);
    if (note) free(note);
    note = NULL;
    window_handle = 0;
    editek_exit(result);
}

int main(void) {
    note = (char *)malloc(NOTE_CAPACITY);
    if (!note) return 1;
    note[0] = 0;

    window_handle = editek_window_create(
        "EDITEK Notepad", WINDOW_WIDTH, WINDOW_HEIGHT);
    if (window_handle <= 0) {
        free(note);
        note = NULL;
        return 2;
    }

    load_note();
    draw_note();

    for (;;) {
        edi_window_event_t event;
        int received = editek_window_poll_event(window_handle, &event);
        if (received < 0) close_editor(3);
        if (!received) {
            (void)editek_yield();
            continue;
        }

        if (event.type == EDI_WINDOW_EVENT_CLOSE_REQUEST)
            close_editor(0);
        if (event.type != EDI_WINDOW_EVENT_KEY_DOWN) continue;

        if (event.code == 0x01u) close_editor(0); /* Escape */
        if (event.modifiers & EDI_KEY_MOD_CTRL) {
            if (event.code == 0x1Fu) save_note();       /* Ctrl+S */
            else if (event.code == 0x2Eu) copy_note(); /* Ctrl+C */
            else if (event.code == 0x2Du) cut_note();  /* Ctrl+X */
            else if (event.code == 0x2Fu) paste_note();/* Ctrl+V */
            else continue;
            draw_note();
            continue;
        }

        char character = editek_keycode_to_ascii(event.code,
                                                  event.modifiers);
        if (character == '\b') {
            if (note_length) note[--note_length] = 0;
        } else if (character == '\n') {
            if (note_length < NOTE_CAPACITY - 1u)
                note[note_length++] = '\n';
        } else if (character >= 32 && character <= 126) {
            if (note_length < NOTE_CAPACITY - 1u)
                note[note_length++] = character;
            else
                status_text = "Note limit reached (511 bytes)";
        }
        note[note_length] = 0;
        draw_note();
    }
}
