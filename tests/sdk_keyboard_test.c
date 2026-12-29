#include <assert.h>
#include <editek/syscall.h>

int main(void) {
    assert(editek_keycode_to_ascii(0x1Eu, 0) == 'a');
    assert(editek_keycode_to_ascii(0x1Eu, EDI_KEY_MOD_SHIFT) == 'A');
    assert(editek_keycode_to_ascii(0x1Eu, EDI_KEY_MOD_CAPS_LOCK) == 'A');
    assert(editek_keycode_to_ascii(0x1Eu,
        EDI_KEY_MOD_SHIFT | EDI_KEY_MOD_CAPS_LOCK) == 'a');
    assert(editek_keycode_to_ascii(0x1Eu, EDI_KEY_MOD_CTRL) == 1);
    assert(editek_keycode_to_ascii(0x02u, 0) == '1');
    assert(editek_keycode_to_ascii(0x02u, EDI_KEY_MOD_SHIFT) == '!');
    assert(editek_keycode_to_ascii(0x0Cu, EDI_KEY_MOD_SHIFT) == '_');
    assert(editek_keycode_to_ascii(0x28u, EDI_KEY_MOD_SHIFT) == '"');
    assert(editek_keycode_to_ascii(0x39u, 0) == ' ');
    assert(editek_keycode_to_ascii(0x11Cu, 0) == 0);
    return 0;
}
