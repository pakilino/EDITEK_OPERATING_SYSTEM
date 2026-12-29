#include "app_window_manager.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

int main(void) {
    editek_window_manager_init();
    editek_window_manager_set_screen_size(640u, 480u);
    assert(editek_window_create(0, "Invalid", 120, 80) < 0);
    assert(editek_window_create(1, "Invalid", 40, 40) < 0);

    int handle = editek_window_create(1, "Test Window", 120, 80);
    assert(handle > 0);
    editek_window_snapshot_t snapshot;
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.handle == handle);
    assert(snapshot.owner_pid == 1);
    assert(snapshot.width == 120 && snapshot.height == 80);
    assert(snapshot.pixels != 0);
    editek_window_release_snapshot(handle);

    editek_window_rect_t background = {0, 0, 120, 80, 0x00112233u};
    assert(editek_window_fill_rect(1, handle, &background));
    editek_window_rect_t clipped = {110, 70, 30, 30, 0x00AA5500u};
    assert(editek_window_fill_rect(1, handle, &clipped));
    assert(!editek_window_fill_rect(2, handle, &background));
    assert(editek_window_draw_text(1, handle, 4, 4, "E", 0x00FFFFFFu));
    assert(!editek_window_draw_text(2, handle, 4, 4, "E", 0x00FFFFFFu));
    assert(editek_window_present(1, handle));
    assert(!editek_window_present(2, handle));
    assert(editek_window_take_redraw_request());
    assert(!editek_window_take_redraw_request());

    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.pixels[0] == 0x00112233u);
    assert(snapshot.pixels[4u * snapshot.width + 4u] == 0x00FFFFFFu);
    assert(snapshot.pixels[79u * snapshot.width + 119u] == 0x00AA5500u);
    editek_window_release_snapshot(handle);

    assert(editek_window_focus_at(80, 80) == handle);
    assert(editek_window_focus_at(5, 5) == 0);
    assert(editek_window_focus_at(80, 80) == handle);
    assert(editek_window_post_mouse_event(80, 70, 1u, 1));
    assert(editek_window_post_mouse_event(200, 150, 1u, 0));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.x == 190 && snapshot.y == 144);
    editek_window_release_snapshot(handle);
    assert(editek_window_post_mouse_event(2000, 2000, 1u, 0));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.x == 504 && snapshot.y == 358);
    editek_window_release_snapshot(handle);
    assert(editek_window_post_mouse_event(200, 150, 1u, 0));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.x == 190 && snapshot.y == 144);
    editek_window_release_snapshot(handle);
    assert(editek_window_post_mouse_event(200, 150, 0u, 1));

    for (uint32_t key = 0; key < 20u; ++key)
        assert(editek_window_post_key_event(key, 0, 0));
    for (uint32_t key = 4u; key < 20u; ++key) {
        editek_window_event_t event;
        assert(editek_window_poll_event(1, handle, &event) == 1);
        assert(event.type == EDITEK_WINDOW_EVENT_KEY_DOWN);
        assert(event.code == key);
    }
    editek_window_event_t event;
    assert(editek_window_poll_event(1, handle, &event) == 0);

    assert(editek_window_focus_at(320, 260) == handle);
    assert(editek_window_post_mouse_event(320, 260, 1u, 1));
    assert(editek_window_post_mouse_event(400, 350, 1u, 0));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.width == 202 && snapshot.height == 172);
    assert(snapshot.pixels[79u * snapshot.width + 119u] == 0x00AA5500u);
    assert(snapshot.pixels[171u * snapshot.width + 201u] == 0x00182438u);
    editek_window_release_snapshot(handle);
    assert(editek_window_post_mouse_event(400, 350, 0u, 1));
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_MOUSE_BUTTON);
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_MOUSE_MOVE);
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_MOUSE_BUTTON);

    assert(editek_window_focus_at(200, 150) == handle);
    assert(editek_window_post_mouse_event(392, 160, 1u, 1));
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_CLOSE_REQUEST);

    assert(!editek_window_close(2, handle));
    assert(editek_window_close(1, handle));
    assert(editek_window_take_redraw_request());
    assert(!editek_window_get_snapshot(0, &snapshot));

    int first = editek_window_create(7, "One", 100, 70);
    int second = editek_window_create(7, "Two", 100, 70);
    assert(first > 0 && second > 0 && first != second);
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.handle == first);
    editek_window_release_snapshot(first);
    assert(editek_window_get_snapshot(1, &snapshot));
    assert(snapshot.handle == second);
    editek_window_release_snapshot(second);
    assert(editek_window_focus_at(100, 100) == second);
    editek_window_close_process(7);
    assert(!editek_window_get_snapshot(0, &snapshot));
    assert(editek_window_take_redraw_request());
    assert(!editek_window_take_redraw_request());

    int deferred = editek_window_create(9, "Deferred close", 100, 70);
    assert(deferred > 0);
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.handle == deferred);
    assert(editek_window_close(9, deferred));
    assert(snapshot.pixels[0] == 0x00182438u);
    editek_window_release_snapshot(deferred);
    assert(!editek_window_get_snapshot(0, &snapshot));

    editek_window_manager_init();
    assert(!editek_window_get_snapshot(0, &snapshot));
    return 0;
}
