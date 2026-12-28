#include <editek/syscall.h>
#include <editek/stdlib.h>

#define NOTE_CAPACITY 4096u
#define NOTE_VISIBLE 64u

static char *note;
static size_t note_length;
static int control_down;
static const char *status_text = "New note";

static void redraw(int handle, uint32_t width, uint32_t height) {
    edi_window_rect_t background = {0, 0, width, height, 0x00192332u};
    edi_window_rect_t titlebar = {0, 0, width, 54, 0x002B4666u};
    edi_window_rect_t editor = {12, 72, width > 24u ? width - 24u : width,
                                height > 92u ? height - 104u : 24u,
                                0x00111A27u};
    (void)editek_window_fill_rect(handle, &background);
    (void)editek_window_fill_rect(handle, &titlebar);
    (void)editek_window_fill_rect(handle, &editor);
    (void)editek_window_draw_text(handle, 18, 14, "EDITEK NOTEPAD",
                                  0x00FFFFFFu);
    (void)editek_window_draw_text(handle, 18, 36,
        "Ctrl+S Save   Ctrl+O Open   Ctrl+C Copy   Ctrl+V Paste   Alt+F4 Close",
        0x00D6E4F0u);

    char visible[NOTE_VISIBLE + 1u];
    size_t shown = note_length < NOTE_VISIBLE ? note_length : NOTE_VISIBLE;
    for (size_t i = 0; i < shown; ++i)
        visible[i] = note[i] == '\n' ? ' ' : note[i];
    visible[shown] = 0;
    (void)editek_window_draw_text(handle, 20, 92, visible, 0x00F2F5F8u);
    (void)editek_window_draw_text(handle, 18, height > 28u ? height - 24u : 4u,
                                  status_text, 0x009DB4CCu);
    (void)editek_window_present(handle);
}

static void load_note(void) {
    int descriptor = editek_open("/NOTES.TXT", EDI_OPEN_READ);
    if (descriptor < 0) {
        note_length = 0;
        note[0] = 0;
        status_text = "New note";
        return;
    }
    int64_t count = editek_read(descriptor, note, NOTE_CAPACITY - 1u);
    (void)editek_close(descriptor);
    if (count < 0) {
        status_text = "Open failed";
        return;
    }
    note_length = (size_t)count;
    note[note_length] = 0;
    status_text = "Opened /NOTES.TXT";
}

static void save_note(void) {
    int descriptor = editek_open("/NOTES.TXT",
                                 EDI_OPEN_READ_WRITE | EDI_OPEN_CREATE);
    if (descriptor < 0) {
        status_text = "Save failed";
        return;
    }
    int result = editek_truncate(descriptor, 0);
    int64_t written = result < 0 ? -1 :
        editek_write_file(descriptor, note, note_length);
    (void)editek_close(descriptor);
    status_text = written == (int64_t)note_length
        ? "Saved /NOTES.TXT" : "Save failed";
}

static void copy_note(void) {
    size_t amount = note_length > EDI_CLIPBOARD_MAX
        ? EDI_CLIPBOARD_MAX : note_length;
    int64_t copied = editek_clipboard_set(note, amount);
    status_text = copied == (int64_t)amount
        ? (note_length > amount ? "Copied first 512 bytes" :
           "Copied to system clipboard") : "Clipboard copy failed";
}

static void paste_note(void) {
    char buffer[EDI_CLIPBOARD_MAX];
    int64_t received = editek_clipboard_get(buffer, sizeof(buffer));
    if (received < 0) {
        status_text = "Clipboard paste failed";
        return;
    }
    size_t available = NOTE_CAPACITY - 1u - note_length;
    size_t amount = (size_t)received < available
        ? (size_t)received : available;
    for (size_t i = 0; i < amount; ++i)
        note[note_length + i] = buffer[i];
    note_length += amount;
    note[note_length] = 0;
    status_text = "Pasted from system clipboard";
}

int main(void) {
    uint32_t width = 640u;
    uint32_t height = 360u;
    note = (char *)editek_malloc(NOTE_CAPACITY);
    if (!note) return 1;
    note[0] = 0;
    int handle = editek_window_create("EDITEK Notepad", width, height);
    if (handle <= 0) {
        editek_free(note);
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
            editek_free(note);
            note = NULL;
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
            if (event.key == 0x1Du) {
                control_down = event.buttons == EDI_KEY_STATE_DOWN;
                continue;
            }
            if (control_down && event.buttons == EDI_KEY_STATE_DOWN) {
                if (event.key == 0x1Fu) save_note();
                else if (event.key == 0x18u) load_note();
                else if (event.key == 0x2Eu) copy_note();
                else if (event.key == 0x2Fu) paste_note();
                redraw(handle, width, height);
            }
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_TEXT) {
            if (control_down) continue;
            if (event.key == 8u) {
                if (note_length) note[--note_length] = 0;
            } else if (event.key == 10u) {
                if (note_length < NOTE_CAPACITY - 1u)
                    note[note_length++] = '\n';
                note[note_length] = 0;
            } else if (event.key >= 32u && event.key <= 126u &&
                       note_length < NOTE_CAPACITY - 1u) {
                note[note_length++] = (char)event.key;
                note[note_length] = 0;
            }
            redraw(handle, width, height);
        }
    }

    (void)editek_window_close(handle);
    editek_free(note);
    note = NULL;
    return 1;
}
