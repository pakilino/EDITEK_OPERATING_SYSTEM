#ifndef EDITEK_APP_WINDOW_MANAGER_H
#define EDITEK_APP_WINDOW_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#define EDITEK_WINDOW_MAX 8u
#define EDITEK_WINDOW_TITLE_MAX 32u
#define EDITEK_WINDOW_TEXT_MAX 128u
#define EDITEK_WINDOW_EVENT_CAPACITY 16u
#define EDITEK_WINDOW_EVENT_KEY_DOWN 1u
#define EDITEK_WINDOW_EVENT_KEY_UP 2u
#define EDITEK_WINDOW_EVENT_MOUSE_MOVE 3u
#define EDITEK_WINDOW_EVENT_MOUSE_BUTTON 4u
#define EDITEK_WINDOW_EVENT_CLOSE_REQUEST 5u
#define EDITEK_KEY_MOD_SHIFT 1u
#define EDITEK_KEY_MOD_CTRL 2u
#define EDITEK_KEY_MOD_ALT 4u
#define EDITEK_KEY_MOD_CAPS_LOCK 8u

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
    uint32_t code;
    int32_t x;
    int32_t y;
    uint32_t buttons;
    uint32_t modifiers;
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
} editek_window_snapshot_t;

void editek_window_manager_init(void);
void editek_window_manager_set_screen_size(uint32_t width, uint32_t height);
uint64_t editek_window_snapshot_lock(void);
void editek_window_snapshot_unlock(uint64_t irq_flags);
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
int editek_window_get_snapshot(size_t index,
                               editek_window_snapshot_t *snapshot);
void editek_window_release_snapshot(int handle);
int editek_window_focus_at(int screen_x, int screen_y);
int editek_window_post_key_event(uint32_t key, int released,
                                 uint32_t modifiers);
int editek_window_post_mouse_event(int screen_x, int screen_y,
                                   uint32_t buttons, int button_changed);
int editek_window_poll_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event);
int editek_window_take_redraw_request(void);

#endif
