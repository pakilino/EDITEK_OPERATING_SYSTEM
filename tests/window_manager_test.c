#include "window_manager.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>


static void test_invalid_arguments_and_empty_screen(void) {
    edi_window_manager_t wm;
    uint32_t id = 0;
    edi_wm_init(NULL, 800, 600);
    assert(!edi_wm_create(NULL, 0, 0, 100, 100, &id));
    assert(!edi_wm_create(NULL, 0, 0, 100, 100, NULL));
    edi_wm_init(&wm, 0, 600);
    assert(!edi_wm_create(&wm, 0, 0, 100, 100, &id));
    edi_wm_init(&wm, 800, 600);
    assert(!edi_wm_create(&wm, 0, 0, 0, 100, &id));
    assert(!edi_wm_create(&wm, 0, 0, 100, 0, &id));
    assert(!edi_wm_create(&wm, 0, 0, 100, 100, NULL));
    assert(!edi_wm_move(&wm, 999, 0, 0));
    assert(!edi_wm_resize(&wm, 999, 100, 100));
    assert(!edi_wm_minimize(&wm, 999));
    assert(!edi_wm_maximize(&wm, 999));
    assert(!edi_wm_restore(&wm, 999));
    assert(edi_wm_hit_test(NULL, 0, 0) == -1);
}

static void test_lifecycle_and_capacity(void) {
    edi_window_manager_t wm;
    uint32_t ids[EDI_WM_MAX_WINDOWS], extra = 0;
    edi_wm_init(&wm, 800, 600);
    for (uint32_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i)
        assert(edi_wm_create(&wm, i * 5, i * 5, 300, 200, &ids[i]));
    assert(!edi_wm_create(&wm, 0, 0, 100, 100, &extra));
    assert(edi_wm_destroy(&wm, ids[4]));
    assert(!edi_wm_get(&wm, ids[4]));
    assert(edi_wm_create(&wm, 0, 0, 100, 100, &extra));
    assert(extra != ids[4]);
    assert(!edi_wm_destroy(&wm, 0));
}

static void test_bounds_and_resize(void) {
    edi_window_manager_t wm;
    uint32_t id;
    const edi_window_t *window;
    edi_wm_init(&wm, 640, 480);
    assert(edi_wm_create(&wm, 900, 900, 900, 900, &id));
    window = edi_wm_get(&wm, id);
    assert(window && window->x == 0 && window->y == 0);
    assert(window->width == 640 && window->height == 480);
    assert(edi_wm_resize(&wm, id, 1, 1));
    window = edi_wm_get(&wm, id);
    assert(window->width == 120 && window->height == 80);
    assert(edi_wm_move(&wm, id, 999, 999));
    window = edi_wm_get(&wm, id);
    assert(window->x == 520 && window->y == 400);
    assert(edi_wm_resize(&wm, id, 500, 400));
    window = edi_wm_get(&wm, id);
    assert(window->width == 120 && window->height == 80);
}

static void test_z_order_and_hit_testing(void) {
    edi_window_manager_t wm;
    uint32_t back, front;
    edi_wm_init(&wm, 800, 600);
    assert(edi_wm_create(&wm, 10, 10, 300, 200, &back));
    assert(edi_wm_create(&wm, 100, 80, 300, 200, &front));
    assert(edi_wm_hit_test(&wm, 150, 100) == (int32_t)front);
    assert(edi_wm_focus(&wm, back));
    assert(edi_wm_hit_test(&wm, 150, 100) == (int32_t)back);
    assert(edi_wm_hit_test(&wm, 700, 500) == -1);
    assert(!edi_wm_focus(&wm, 9999));
}


static void test_z_order_rollover(void) {
    edi_window_manager_t wm;
    uint32_t back, front;
    edi_wm_init(&wm, 800, 600);
    assert(edi_wm_create(&wm, 10, 10, 300, 200, &back));
    assert(edi_wm_create(&wm, 100, 80, 300, 200, &front));
    wm.next_z_order = UINT32_MAX;
    assert(edi_wm_focus(&wm, back));
    assert(wm.next_z_order == 4);
    assert(edi_wm_hit_test(&wm, 150, 100) == (int32_t)back);
}


static void test_minimized_window_reveals_underlying_window(void) {
    edi_window_manager_t wm;
    uint32_t back, front;
    edi_wm_init(&wm, 800, 600);
    assert(edi_wm_create(&wm, 20, 20, 400, 300, &back));
    assert(edi_wm_create(&wm, 80, 60, 400, 300, &front));
    assert(edi_wm_hit_test(&wm, 100, 100) == (int32_t)front);
    assert(edi_wm_minimize(&wm, front));
    assert(edi_wm_hit_test(&wm, 100, 100) == (int32_t)back);
    assert(edi_wm_restore(&wm, front));
    assert(edi_wm_hit_test(&wm, 100, 100) == (int32_t)front);
    assert(edi_wm_destroy(&wm, front));
    assert(edi_wm_hit_test(&wm, 100, 100) == (int32_t)back);
}

static void test_minimize_maximize_restore(void) {
    edi_window_manager_t wm;
    uint32_t id;
    const edi_window_t *window;
    edi_wm_init(&wm, 1024, 768);
    assert(edi_wm_create(&wm, 40, 50, 400, 300, &id));
    assert(edi_wm_minimize(&wm, id));
    assert(edi_wm_hit_test(&wm, 50, 60) == -1);
    assert(!edi_wm_focus(&wm, id));
    assert(edi_wm_restore(&wm, id));
    window = edi_wm_get(&wm, id);
    assert(window && window->visible && !window->minimized);
    assert(edi_wm_maximize(&wm, id));
    window = edi_wm_get(&wm, id);
    assert(window && window->maximized && window->x == 0 && window->y == 0);
    assert(window->width == 1024 && window->height == 768);
    assert(!edi_wm_move(&wm, id, 10, 10));
    assert(!edi_wm_resize(&wm, id, 200, 200));
    assert(edi_wm_restore(&wm, id));
    window = edi_wm_get(&wm, id);
    assert(window && !window->maximized);
    assert(window->x == 40 && window->y == 50);
    assert(window->width == 400 && window->height == 300);
}

int main(void) {
    test_invalid_arguments_and_empty_screen();
    test_lifecycle_and_capacity();
    test_bounds_and_resize();
    test_z_order_and_hit_testing();
    test_z_order_rollover();
    test_minimized_window_reveals_underlying_window();
    test_minimize_maximize_restore();
    puts("window manager tests: PASS");
    return 0;
}
