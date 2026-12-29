#include "taskbar.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_capacity_and_reserved_status_area(void) {
    assert(edi_taskbar_capacity(320) == 0);
    assert(edi_taskbar_capacity(460) == 0);
    assert(edi_taskbar_capacity(496) == 1);
    assert(edi_taskbar_capacity(640) == 5);
    assert(edi_taskbar_capacity(820) == 10);
}

static void test_taskbar_maps_open_and_minimized_windows(void) {
    edi_window_manager_t manager;
    uint32_t ids[7] = {0};
    edi_wm_init(&manager, 800, 600);
    assert(edi_wm_create(&manager, 10, 10, 300, 200, &ids[1]));
    assert(edi_wm_create(&manager, 30, 30, 300, 200, &ids[2]));
    assert(edi_wm_create(&manager, 50, 50, 300, 200, &ids[4]));
    assert(edi_wm_create(&manager, 70, 70, 300, 200, &ids[6]));
    assert(edi_wm_minimize(&manager, ids[2]));

    assert(edi_taskbar_app_at(&manager, ids, 640, 380) == 1);
    assert(edi_taskbar_app_at(&manager, ids, 640, 411) == 1);
    assert(edi_taskbar_app_at(&manager, ids, 640, 412) == 0);
    assert(edi_taskbar_app_at(&manager, ids, 640, 416) == 2);
    assert(edi_taskbar_app_at(&manager, ids, 640, 452) == 4);
    assert(edi_taskbar_app_at(&manager, ids, 640, 488) == 6);
    assert(edi_taskbar_app_at(&manager, ids, 640, 524) == 0);
    assert(edi_taskbar_app_at(&manager, ids, 640, 379) == 0);
    assert(edi_taskbar_app_at(&manager, ids, 640, 640) == 0);
}


static void test_focus_recovery_skips_minimized_and_closed_windows(void) {
    edi_window_manager_t manager;
    uint32_t ids[7] = {0};
    edi_wm_init(&manager, 800, 600);
    assert(edi_wm_create(&manager, 10, 10, 300, 200, &ids[1]));
    assert(edi_wm_create(&manager, 30, 30, 300, 200, &ids[2]));
    assert(edi_wm_create(&manager, 50, 50, 300, 200, &ids[4]));

    assert(edi_wm_minimize(&manager, ids[4]));
    assert(edi_taskbar_focus_topmost_app(&manager, ids) == 2);
    const edi_window_t *files = edi_wm_get(&manager, ids[1]);
    const edi_window_t *settings = edi_wm_get(&manager, ids[2]);
    assert(files && settings && settings->z_order > files->z_order);

    assert(edi_wm_minimize(&manager, ids[2]));
    assert(edi_taskbar_focus_topmost_app(&manager, ids) == 1);
    assert(edi_wm_destroy(&manager, ids[1]));
    ids[1] = 0;
    assert(edi_taskbar_focus_topmost_app(&manager, ids) == 0);
}

static void test_closed_windows_disappear_from_taskbar(void) {
    edi_window_manager_t manager;
    uint32_t ids[7] = {0};
    edi_wm_init(&manager, 800, 600);
    assert(edi_wm_create(&manager, 10, 10, 300, 200, &ids[1]));
    assert(edi_wm_create(&manager, 30, 30, 300, 200, &ids[2]));
    assert(edi_wm_destroy(&manager, ids[1]));
    ids[1] = 0;
    assert(edi_taskbar_app_at(&manager, ids, 640, 380) == 2);
    assert(edi_taskbar_app_at(&manager, ids, 640, 416) == 0);
}

int main(void) {
    test_capacity_and_reserved_status_area();
    test_taskbar_maps_open_and_minimized_windows();
    test_focus_recovery_skips_minimized_and_closed_windows();
    test_closed_windows_disappear_from_taskbar();
    puts("desktop taskbar tests: PASS");
    return 0;
}
