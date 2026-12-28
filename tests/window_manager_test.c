#include "window_manager.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

int main(void) {
    editek_window_manager_init();
    assert(editek_window_create(0, "Invalid", 120, 80) < 0);
    assert(editek_window_create(1, "Invalid", 40, 40) < 0);

    int handle = editek_window_create(1, "Test Window", 120, 80);
    assert(handle > 0);
    assert(editek_window_count_for_process(1) == 1u);
    assert(editek_window_count_for_process(2) == 0u);
    editek_window_snapshot_t snapshot;
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.handle == handle);
    assert(snapshot.owner_pid == 1);
    assert(snapshot.width == 120 && snapshot.height == 80);
    assert(snapshot.pixels != 0);
    editek_window_event_t event;
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_FOCUS);
    assert(editek_window_poll_event(1, handle, &event) == 0);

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
    assert(editek_window_resize(handle, 140, 90));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.width == 140 && snapshot.height == 90);
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_RESIZE);
    assert(event.x == 140 && event.y == 90);
    assert(snapshot.pixels[4u * snapshot.width + 4u] == 0x00FFFFFFu);
    assert(snapshot.pixels[79u * snapshot.width + 119u] == 0x00AA5500u);
    assert(snapshot.pixels[89u * snapshot.width + 139u] == 0x00182438u);
    assert(!editek_window_resize(handle, 40, 40));
    assert(!editek_window_resize(handle, 1921, 90));
    assert(editek_window_resize(handle, 100, 70));
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_RESIZE);
    assert(event.x == 100 && event.y == 70);
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.width == 100 && snapshot.height == 70);
    assert(snapshot.pixels[4u * snapshot.width + 4u] == 0x00FFFFFFu);
    assert(editek_window_toggle_maximize(handle, 800, 600));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.x == 0 && snapshot.y == 0);
    assert(snapshot.width == 784 && snapshot.height == 558);
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_RESIZE);
    assert(event.x == 784 && event.y == 558);
    assert(editek_window_toggle_maximize(handle, 800, 600));
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(snapshot.x == 70 && snapshot.y == 64);
    assert(snapshot.width == 100 && snapshot.height == 70);
    assert(editek_window_poll_event(1, handle, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_RESIZE);
    assert(event.x == 100 && event.y == 70);

    assert(!editek_window_close(2, handle));
    assert(editek_window_close(1, handle));
    assert(editek_window_count_for_process(1) == 0u);
    assert(editek_window_take_redraw_request());
    assert(!editek_window_get_snapshot(0, &snapshot));

    int first = editek_window_create(7, "One", 100, 70);
    int second = editek_window_create(7, "Two", 100, 70);
    assert(first > 0 && second > 0 && first != second);
    assert(editek_window_count_for_process(7) == 2u);
    assert(editek_window_focused_handle() == second);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_FOCUS);
    assert(editek_window_dispatch_key(0x1Eu));
    assert(editek_window_dispatch_mouse(110, 130, 1u));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x1Eu);
    assert(event.buttons == 1u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_TEXT && event.key == (uint32_t)'a');
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_MOUSE);
    assert(event.x == 8 && event.y == 8 && event.buttons == 1u);
    assert(editek_window_dispatch_key(0x2Au));
    assert(editek_window_dispatch_key(0x1Eu));
    assert(editek_window_dispatch_key(0xAAu));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x2Au);
    assert(event.buttons == 1u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x1Eu);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_TEXT && event.key == (uint32_t)'A');
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x2Au);
    assert(event.buttons == 0u);
    assert(editek_window_dispatch_key(0x3Au));
    assert(editek_window_dispatch_key(0x1Eu));
    assert(editek_window_dispatch_key(0xBAu));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x3Au);
    assert(event.buttons == 1u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x1Eu);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_TEXT && event.key == (uint32_t)'A');
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x3Au);
    assert(event.buttons == 0u);
    assert(editek_window_dispatch_key(0x38u));
    assert(editek_window_dispatch_key(0x0Fu));
    assert(editek_window_focused_handle() == first);
    assert(editek_window_dispatch_key(0xB8u));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x38u);
    assert(event.buttons == 1u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_BLUR);
    int part = 0, window_x = 0, window_y = 0;
    assert(editek_window_hit_test(200, 150, &part, &window_x, &window_y) == second);
    assert(part == 3 && window_x == 94 && window_y == 88);
    assert(editek_window_move(second, 300, 200));
    assert(editek_window_hit_test(316, 242, &part, &window_x, &window_y) == second);
    assert(window_x == 300 && window_y == 200);
    assert(editek_window_hit_test(411, 301, &part, &window_x, &window_y) == second);
    assert(part == 4);
    assert(editek_window_hit_test(375, 215, &part, &window_x, &window_y) == second);
    assert(part == 5);
    assert(editek_window_hit_test(351, 215, &part, &window_x, &window_y) == second);
    assert(part == 6);
    assert(editek_window_minimize(second));
    assert(editek_window_focused_handle() == first);
    int minimized_found = 0;
    for (size_t wi = 0; wi < EDITEK_WINDOW_MAX; ++wi) {
        if (!editek_window_get_snapshot(wi, &snapshot)) break;
        if (snapshot.handle == second) minimized_found = snapshot.minimized;
    }
    assert(minimized_found);
    assert(editek_window_hit_test(200, 190, &part, &window_x, &window_y) == 0);
    assert(editek_window_get_snapshot(0, &snapshot));
    assert(editek_window_taskbar_hit_test(370, 570, 800, 600) == snapshot.handle);
    assert(editek_window_get_snapshot(1, &snapshot));
    assert(editek_window_taskbar_hit_test(480, 570, 800, 600) == snapshot.handle);
    assert(editek_window_restore(second));
    assert(editek_window_focused_handle() == second);
    int restored_found = 0;
    for (size_t wi = 0; wi < EDITEK_WINDOW_MAX; ++wi) {
        if (!editek_window_get_snapshot(wi, &snapshot)) break;
        if (snapshot.handle == second) restored_found = !snapshot.minimized;
    }
    assert(restored_found);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_FOCUS);
    assert(editek_window_dispatch_key(0x1Du));
    assert(editek_window_dispatch_key(0x11u));
    assert(editek_window_dispatch_key(0x9Du));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x1Du);
    assert(event.buttons == 1u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_CLOSE);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x1Du);
    assert(event.buttons == 0u);
    assert(editek_window_dispatch_key(0x38u));
    assert(editek_window_dispatch_key(0x3Eu));
    assert(editek_window_dispatch_key(0xB8u));
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x38u);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_CLOSE);
    assert(editek_window_poll_event(7, second, &event) == 1);
    assert(event.type == EDITEK_WINDOW_EVENT_KEY && event.key == 0x38u);
    assert(event.buttons == 0u);
    editek_window_clear_focus();
    assert(editek_window_focused_handle() == 0);
    assert(!editek_window_dispatch_key(0x1Eu));
    editek_window_close_process(7);
    assert(editek_window_count_for_process(7) == 0u);
    assert(!editek_window_get_snapshot(0, &snapshot));
    assert(editek_window_take_redraw_request());
    assert(!editek_window_take_redraw_request());

    editek_window_manager_init();
    assert(!editek_window_get_snapshot(0, &snapshot));
    return 0;
}
