#include "editor.h"
#include <assert.h>
#include <string.h>

static void type_text(editek_note_editor_t *editor, const char *text) {
    while (*text) assert(editek_note_insert(editor, *text++));
}

int main(void) {
    char storage[64];
    editek_note_editor_t editor;
    editek_note_editor_init(&editor, storage, sizeof(storage));
    assert(editor.length == 0 && editor.cursor == 0);

    type_text(&editor, "abcd");
    assert(strcmp(storage, "abcd") == 0 && editor.cursor == 4);
    editek_note_move_left(&editor);
    editek_note_move_left(&editor);
    assert(editor.cursor == 2);
    assert(editek_note_insert(&editor, 'X'));
    assert(strcmp(storage, "abXcd") == 0 && editor.cursor == 3);
    assert(editek_note_backspace(&editor));
    assert(strcmp(storage, "abcd") == 0 && editor.cursor == 2);
    assert(editek_note_delete(&editor));
    assert(strcmp(storage, "abd") == 0 && editor.cursor == 2);

    editek_note_editor_init(&editor, storage, sizeof(storage));
    type_text(&editor, "first\nsecond\nx");
    assert(editor.length == strlen("first\nsecond\nx"));
    editek_note_move_home(&editor);
    assert(editor.cursor == 13u);
    editek_note_move_vertical(&editor, -1);
    assert(editor.cursor == 6u);
    editek_note_move_end(&editor);
    assert(editor.cursor == 12u);
    editek_note_move_vertical(&editor, 1);
    assert(editor.cursor == 14u);
    editek_note_move_home(&editor);
    assert(editor.cursor == 13u);
    assert(editek_note_backspace(&editor));
    assert(strcmp(storage, "first\nsecondx") == 0);

    char small[4];
    editek_note_editor_init(&editor, small, sizeof(small));
    type_text(&editor, "abc");
    assert(!editek_note_insert(&editor, 'd'));
    assert(editor.length == 3u && strcmp(small, "abc") == 0);
    return 0;
}
