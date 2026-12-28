#ifndef EDITEK_WINDOW_MANAGER_H
#define EDITEK_WINDOW_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#define EDITEK_WINDOW_MAX 8u
#define EDITEK_WINDOW_TITLE_MAX 32u
#define EDITEK_WINDOW_TEXT_MAX 128u
#define EDITEK_WINDOW_EVENT_CAPACITY 32u

#define EDITEK_WINDOW_EVENT_FOCUS 1u
#define EDITEK_WINDOW_EVENT_BLUR 2u
#define EDITEK_WINDOW_EVENT_KEY 3u
#define EDITEK_WINDOW_EVENT_MOUSE 4u
#define EDITEK_WINDOW_EVENT_CLOSE 5u
#define EDITEK_WINDOW_EVENT_RESIZE 6u
#define EDITEK_WINDOW_EVENT_TEXT 7u

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t color;
} editek_window_rect_t;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t color;
    uint32_t reserved;
    const char *text;
} editek_window_text_t;

typedef struct {
    uint32_t type;
    int32_t x;
    int32_t y;
    uint32_t key;
    uint32_t buttons;
} editek_window_event_t;

typedef struct {
    int handle;
    uint32_t owner_pid;
    int x;
    int y;
    uint32_t width;
    uint32_t height;
    char title[EDITEK_WINDOW_TITLE_MAX];
    const uint32_t *pixels;
    int minimized;
    int maximized;
} editek_window_snapshot_t;

void editek_window_manager_init(void);
int editek_window_create(uint32_t owner_pid, const char *title,
                         uint32_t width, uint32_t height);
int editek_window_fill_rect(uint32_t owner_pid, int handle,
                            const editek_window_rect_t *rect);
int editek_window_draw_text(uint32_t owner_pid, int handle,
                            uint32_t x, uint32_t y, const char *text,
                            uint32_t color);
int editek_window_present(uint32_t owner_pid, int handle);
int editek_window_close(uint32_t owner_pid, int handle);
void editek_window_close_process(uint32_t owner_pid);
size_t editek_window_count_for_process(uint32_t owner_pid);
int editek_window_peek_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event);
int editek_window_consume_event(uint32_t owner_pid, int handle);
int editek_window_poll_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event);
int editek_window_dispatch_key(uint32_t key);
int editek_window_dispatch_mouse(int x, int y, uint32_t buttons);
int editek_window_focus(int handle);
void editek_window_clear_focus(void);
int editek_window_hit_test(int x, int y, int *part,
                           int *window_x, int *window_y);
int editek_window_move(int handle, int x, int y);
int editek_window_minimize(int handle);
int editek_window_restore(int handle);
int editek_window_taskbar_hit_test(int x, int y,
                                   uint32_t screen_width,
                                   uint32_t screen_height);
int editek_window_resize(int handle, uint32_t width, uint32_t height);
int editek_window_toggle_maximize(int handle, uint32_t screen_width,
                                  uint32_t screen_height);
int editek_window_request_close(int handle);
int editek_window_focused_handle(void);
int editek_window_cycle_focus(void);
int editek_window_get_snapshot(size_t index,
                               editek_window_snapshot_t *snapshot);
int editek_window_take_redraw_request(void);

#endif
