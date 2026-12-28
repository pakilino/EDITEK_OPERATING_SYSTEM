#include "window_manager.h"
#include "heap.h"

#define WINDOW_MIN_WIDTH 80u
#define WINDOW_MIN_HEIGHT 60u
#define WINDOW_MAX_WIDTH 1920u
#define WINDOW_MAX_HEIGHT 1080u
#define WINDOW_DEFAULT_COLOR 0x00182438u

typedef struct {
    int used;
    int handle;
    uint32_t owner_pid;
    int x;
    int y;
    uint32_t width;
    uint32_t height;
    char title[EDITEK_WINDOW_TITLE_MAX];
    uint32_t *pixels;
    uint64_t z_order;
    editek_window_event_t events[EDITEK_WINDOW_EVENT_CAPACITY];
    uint32_t event_head;
    uint32_t event_count;
    int maximized;
    int minimized;
    int restore_x;
    int restore_y;
    uint32_t restore_width;
    uint32_t restore_height;
} window_entry_t;

static window_entry_t windows[EDITEK_WINDOW_MAX];
static int next_handle = 1;
static uint64_t next_z_order = 1;
static int focused_handle;
static int redraw_requested;
static uint32_t keyboard_shift_mask;
static int keyboard_caps_lock;
static int keyboard_caps_down;
static int keyboard_ctrl_down;
static int keyboard_alt_down;

static const uint8_t *window_glyph(char ch) {
    static const uint8_t blank[7] = {0,0,0,0,0,0,0};
    static const uint8_t font[36][7] = {
      {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
      {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
      {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
      {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
      {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
      {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
      {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
      {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
      {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
      {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
      {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
      {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
      {14,17,17,15,1,1,14}
    };
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return font[ch - 'A'];
    if (ch >= '0' && ch <= '9') return font[26 + ch - '0'];
    if (ch == '-') {
        static const uint8_t g[7] = {0,0,0,31,0,0,0};
        return g;
    }
    if (ch == ':') {
        static const uint8_t g[7] = {0,4,4,0,4,4,0};
        return g;
    }
    if (ch == '.') {
        static const uint8_t g[7] = {0,0,0,0,0,6,6};
        return g;
    }
    return blank;
}

static window_entry_t *find_window(uint32_t owner_pid, int handle) {
    if (!owner_pid || handle <= 0) return 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == handle &&
            windows[i].owner_pid == owner_pid) return &windows[i];
    return 0;
}

static window_entry_t *find_handle(int handle) {
    if (handle <= 0) return 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == handle)
            return &windows[i];
    return 0;
}

static int push_event(window_entry_t *window,
                      const editek_window_event_t *event) {
    if (!window || !event) return 0;
    if (window->event_count == EDITEK_WINDOW_EVENT_CAPACITY) {
        window->event_head = (window->event_head + 1u) %
                             EDITEK_WINDOW_EVENT_CAPACITY;
        --window->event_count;
    }
    uint32_t tail = (window->event_head + window->event_count) %
                    EDITEK_WINDOW_EVENT_CAPACITY;
    window->events[tail] = *event;
    ++window->event_count;
    return 1;
}

void editek_window_manager_init(void) {
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        if (windows[i].pixels) kfree(windows[i].pixels);
        windows[i].used = 0;
        windows[i].handle = 0;
        windows[i].owner_pid = 0;
        windows[i].pixels = 0;
        windows[i].width = 0;
        windows[i].height = 0;
        windows[i].title[0] = 0;
        windows[i].maximized = 0;
        windows[i].minimized = 0;
        windows[i].restore_x = 0;
        windows[i].restore_y = 0;
        windows[i].restore_width = 0;
        windows[i].restore_height = 0;
        windows[i].z_order = 0;
        windows[i].event_head = 0;
        windows[i].event_count = 0;
    }
    next_handle = 1;
    next_z_order = 1;
    focused_handle = 0;
    redraw_requested = 0;
    keyboard_shift_mask = 0;
    keyboard_caps_lock = 0;
    keyboard_caps_down = 0;
    keyboard_ctrl_down = 0;
    keyboard_alt_down = 0;
}

int editek_window_create(uint32_t owner_pid, const char *title,
                         uint32_t width, uint32_t height) {
    if (!owner_pid || !title || !title[0] ||
        width < WINDOW_MIN_WIDTH || width > WINDOW_MAX_WIDTH ||
        height < WINDOW_MIN_HEIGHT || height > WINDOW_MAX_HEIGHT)
        return -1;
    size_t title_length = 0;
    while (title[title_length] && title_length < EDITEK_WINDOW_TITLE_MAX)
        ++title_length;
    if (!title_length || title_length >= EDITEK_WINDOW_TITLE_MAX) return -1;
    for (size_t i = 0; i < title_length; ++i)
        if ((unsigned char)title[i] < 32u ||
            (unsigned char)title[i] > 126u) return -1;

    size_t pixels_count = (size_t)width * (size_t)height;
    if (pixels_count > (SIZE_MAX / sizeof(uint32_t))) return -1;
    uint32_t *pixels = (uint32_t *)kmalloc(pixels_count * sizeof(uint32_t));
    if (!pixels) return -1;
    for (size_t i = 0; i < pixels_count; ++i)
        pixels[i] = WINDOW_DEFAULT_COLOR;

    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        if (windows[i].used) continue;
        int handle = next_handle++;
        if (next_handle <= 0) next_handle = 1;
        windows[i].used = 1;
        windows[i].handle = handle;
        windows[i].owner_pid = owner_pid;
        windows[i].x = 70 + (int)i * 24;
        windows[i].y = 64 + (int)i * 24;
        windows[i].width = width;
        windows[i].height = height;
        windows[i].pixels = pixels;
        windows[i].z_order = 0;
        windows[i].event_head = 0;
        windows[i].event_count = 0;
        windows[i].maximized = 0;
        windows[i].minimized = 0;
        windows[i].restore_x = 0;
        windows[i].restore_y = 0;
        windows[i].restore_width = 0;
        windows[i].restore_height = 0;
        for (size_t j = 0; j < EDITEK_WINDOW_TITLE_MAX; ++j)
            windows[i].title[j] = j < title_length ? title[j] : 0;
        (void)editek_window_focus(handle);
        redraw_requested = 1;
        return handle;
    }
    kfree(pixels);
    return -1;
}

int editek_window_fill_rect(uint32_t owner_pid, int handle,
                            const editek_window_rect_t *rect) {
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window || !rect || !rect->width || !rect->height ||
        rect->x >= window->width || rect->y >= window->height)
        return 0;
    uint32_t width = rect->width;
    uint32_t height = rect->height;
    if (width > window->width - rect->x) width = window->width - rect->x;
    if (height > window->height - rect->y) height = window->height - rect->y;
    uint32_t color = rect->color & 0x00FFFFFFu;
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x)
            window->pixels[(size_t)(rect->y + y) * window->width +
                           rect->x + x] = color;
    return 1;
}

int editek_window_draw_text(uint32_t owner_pid, int handle,
                            uint32_t x, uint32_t y, const char *text,
                            uint32_t color) {
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window || !text || x >= window->width || y >= window->height)
        return 0;
    color &= 0x00FFFFFFu;
    for (size_t index = 0; text[index] && index < EDITEK_WINDOW_TEXT_MAX;
         ++index) {
        uint64_t left = (uint64_t)x + index * 6u;
        if (left + 5u > window->width) break;
        const uint8_t *glyph = window_glyph(text[index]);
        for (uint32_t row = 0; row < 7u && y + row < window->height; ++row)
            for (uint32_t col = 0; col < 5u; ++col)
                if (glyph[row] & (1u << (4u - col)))
                    window->pixels[(size_t)(y + row) * window->width +
                                   (size_t)left + col] = color;
    }
    return 1;
}

int editek_window_present(uint32_t owner_pid, int handle) {
    if (!find_window(owner_pid, handle)) return 0;
    redraw_requested = 1;
    return 1;
}

int editek_window_close(uint32_t owner_pid, int handle) {
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window) return 0;
    int was_focused = focused_handle == handle;
    kfree(window->pixels);
    window->pixels = 0;
    window->used = 0;
    window->handle = 0;
    window->owner_pid = 0;
    window->width = 0;
    window->height = 0;
    window->title[0] = 0;
    window->z_order = 0;
    window->event_head = 0;
    window->event_count = 0;
    window->maximized = 0;
    window->minimized = 0;
    if (was_focused) {
        focused_handle = 0;
        uint64_t highest = 0;
        int next = 0;
        for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
            if (windows[i].used && !windows[i].minimized &&
                windows[i].z_order > highest) {
                highest = windows[i].z_order;
                next = windows[i].handle;
            }
        if (next) (void)editek_window_focus(next);
    }
    redraw_requested = 1;
    return 1;
}

void editek_window_close_process(uint32_t owner_pid) {
    if (!owner_pid) return;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].owner_pid == owner_pid)
            (void)editek_window_close(owner_pid, windows[i].handle);
}
size_t editek_window_count_for_process(uint32_t owner_pid) {
    if (!owner_pid) return 0;
    size_t count = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].owner_pid == owner_pid)
            ++count;
    return count;
}

int editek_window_get_snapshot(size_t index,
                               editek_window_snapshot_t *snapshot) {
    if (!snapshot) return 0;
    size_t order[EDITEK_WINDOW_MAX];
    size_t count = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used) order[count++] = i;
    for (size_t i = 1; i < count; ++i) {
        size_t current = order[i];
        size_t j = i;
        while (j > 0 &&
               windows[order[j - 1u]].z_order > windows[current].z_order) {
            order[j] = order[j - 1u];
            --j;
        }
        order[j] = current;
    }
    if (index >= count) return 0;
    window_entry_t *window = &windows[order[index]];
    snapshot->handle = window->handle;
    snapshot->owner_pid = window->owner_pid;
    snapshot->x = window->x;
    snapshot->y = window->y;
    snapshot->width = window->width;
    snapshot->height = window->height;
    snapshot->pixels = window->pixels;
    snapshot->minimized = window->minimized;
    snapshot->maximized = window->maximized;
    for (size_t j = 0; j < EDITEK_WINDOW_TITLE_MAX; ++j)
        snapshot->title[j] = window->title[j];
    return 1;
}

int editek_window_peek_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event) {
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window || !event) return -1;
    if (!window->event_count) return 0;
    *event = window->events[window->event_head];
    return 1;
}

int editek_window_consume_event(uint32_t owner_pid, int handle) {
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window) return 0;
    if (!window->event_count) return 0;
    window->event_head = (window->event_head + 1u) %
                         EDITEK_WINDOW_EVENT_CAPACITY;
    --window->event_count;
    return 1;
}

int editek_window_poll_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event) {
    int result = editek_window_peek_event(owner_pid, handle, event);
    if (result != 1) return result;
    return editek_window_consume_event(owner_pid, handle) ? 1 : -1;
}

int editek_window_focus(int handle) {
    window_entry_t *window = find_handle(handle);
    if (!window || window->minimized) return 0;
    if (focused_handle == handle) return 1;
    keyboard_shift_mask = 0;
    keyboard_caps_down = 0;
    keyboard_ctrl_down = 0;
    keyboard_alt_down = 0;
    window_entry_t *old = find_handle(focused_handle);
    if (old) {
        editek_window_event_t blur = {EDITEK_WINDOW_EVENT_BLUR, 0, 0, 0, 0};
        (void)push_event(old, &blur);
    }
    focused_handle = handle;
    window->z_order = next_z_order++;
    if (!next_z_order) next_z_order = 1;
    editek_window_event_t focus = {EDITEK_WINDOW_EVENT_FOCUS, 0, 0, 0, 0};
    (void)push_event(window, &focus);
    redraw_requested = 1;
    return 1;
}

void editek_window_clear_focus(void) {
    keyboard_shift_mask = 0;
    keyboard_caps_down = 0;
    keyboard_ctrl_down = 0;
    keyboard_alt_down = 0;
    window_entry_t *old = find_handle(focused_handle);
    if (old) {
        editek_window_event_t blur = {EDITEK_WINDOW_EVENT_BLUR, 0, 0, 0, 0};
        (void)push_event(old, &blur);
    }
    focused_handle = 0;
    redraw_requested = 1;
}

int editek_window_focused_handle(void) {
    return focused_handle;
}

int editek_window_cycle_focus(void) {
    size_t current = EDITEK_WINDOW_MAX;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == focused_handle) {
            current = i;
            break;
        }
    for (size_t step = 1; step <= EDITEK_WINDOW_MAX; ++step) {
        size_t index = current == EDITEK_WINDOW_MAX
            ? step - 1u : (current + step) % EDITEK_WINDOW_MAX;
        if (!windows[index].used || windows[index].minimized ||
            windows[index].handle == focused_handle) continue;
        return editek_window_focus(windows[index].handle);
    }
    return 0;
}

int editek_window_hit_test(int x, int y, int *part,
                           int *window_x, int *window_y) {
    window_entry_t *best = 0;
    int best_part = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        window_entry_t *window = &windows[i];
        if (!window->used || window->minimized) continue;
        int frame_width = (int)window->width + 16;
        int frame_height = (int)window->height + 42;
        if (x < window->x || y < window->y ||
            x >= window->x + frame_width ||
            y >= window->y + frame_height) continue;
        if (!best || window->z_order > best->z_order) {
            best = window;
            if (x >= window->x + frame_width - 16 &&
                y >= window->y + frame_height - 16)
                best_part = 4;
            else if (x >= window->x + frame_width - 72 &&
                     x < window->x + frame_width - 56 &&
                     y >= window->y + 7 && y < window->y + 23)
                best_part = 6;
            else if (x >= window->x + frame_width - 48 &&
                     x < window->x + frame_width - 32 &&
                     y >= window->y + 7 && y < window->y + 23)
                best_part = 5;
            else if (x >= window->x + frame_width - 24 &&
                     x < window->x + frame_width - 8 &&
                     y >= window->y + 7 && y < window->y + 23)
                best_part = 1;
            else if (y < window->y + 32)
                best_part = 2;
            else
                best_part = 3;
        }
    }
    if (!best) return 0;
    if (part) *part = best_part;
    if (window_x) *window_x = best->x;
    if (window_y) *window_y = best->y;
    return best->handle;
}

int editek_window_move(int handle, int x, int y) {
    window_entry_t *window = find_handle(handle);
    if (!window) return 0;
    window->x = x;
    window->y = y;
    redraw_requested = 1;
    return 1;
}

int editek_window_minimize(int handle) {
    window_entry_t *window = find_handle(handle);
    if (!window || window->minimized) return 0;
    window->minimized = 1;
    if (focused_handle == handle) {
        uint64_t highest = 0;
        int next = 0;
        for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
            if (!windows[i].used || windows[i].minimized ||
                windows[i].z_order <= highest) continue;
            highest = windows[i].z_order;
            next = windows[i].handle;
        }
        if (next) (void)editek_window_focus(next);
        else editek_window_clear_focus();
    }
    redraw_requested = 1;
    return 1;
}

int editek_window_restore(int handle) {
    window_entry_t *window = find_handle(handle);
    if (!window) return 0;
    window->minimized = 0;
    if (!editek_window_focus(handle)) return 0;
    redraw_requested = 1;
    return 1;
}

int editek_window_taskbar_hit_test(int x, int y,
                                   uint32_t screen_width,
                                   uint32_t screen_height) {
    uint32_t bar_height = screen_height < 300u ? 28u : 44u;
    if (screen_width <= 450u || screen_height < bar_height) return 0;
    int bar_top = (int)(screen_height - bar_height);
    if (y < bar_top + 7 || y >= (int)screen_height - 7) return 0;
    const int start_x = 360;
    const int button_width = 110;
    const int button_step = 116;
    size_t index = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        editek_window_snapshot_t snapshot;
        if (!editek_window_get_snapshot(index, &snapshot)) break;
        int left = start_x + (int)index * button_step;
        if (left + button_width > (int)screen_width - 90) break;
        if (x >= left && x < left + button_width) return snapshot.handle;
        ++index;
    }
    return 0;
}

int editek_window_toggle_maximize(int handle, uint32_t screen_width,
                                  uint32_t screen_height) {
    window_entry_t *window = find_handle(handle);
    if (!window || screen_width <= 16u || screen_height <= 42u) return 0;

    if (window->maximized) {
        int restore_x = window->restore_x;
        int restore_y = window->restore_y;
        uint32_t restore_width = window->restore_width;
        uint32_t restore_height = window->restore_height;
        if (!editek_window_resize(handle, restore_width, restore_height))
            return 0;
        window = find_handle(handle);
        if (!window) return 0;
        window->x = restore_x;
        window->y = restore_y;
        window->maximized = 0;
        redraw_requested = 1;
        return 1;
    }

    uint32_t width = screen_width - 16u;
    uint32_t height = screen_height - 42u;
    if (width > WINDOW_MAX_WIDTH) width = WINDOW_MAX_WIDTH;
    if (height > WINDOW_MAX_HEIGHT) height = WINDOW_MAX_HEIGHT;
    if (width < WINDOW_MIN_WIDTH || height < WINDOW_MIN_HEIGHT) return 0;

    window->restore_x = window->x;
    window->restore_y = window->y;
    window->restore_width = window->width;
    window->restore_height = window->height;
    if (!editek_window_resize(handle, width, height)) return 0;
    window = find_handle(handle);
    if (!window) return 0;
    window->x = 0;
    window->y = 0;
    window->maximized = 1;
    redraw_requested = 1;
    return 1;
}

int editek_window_resize(int handle, uint32_t width, uint32_t height) {
    window_entry_t *window = find_handle(handle);
    if (!window || width < WINDOW_MIN_WIDTH || width > WINDOW_MAX_WIDTH ||
        height < WINDOW_MIN_HEIGHT || height > WINDOW_MAX_HEIGHT)
        return 0;
    if (window->width == width && window->height == height) return 1;

    size_t pixel_count = (size_t)width * (size_t)height;
    if (pixel_count > SIZE_MAX / sizeof(uint32_t)) return 0;
    uint32_t *pixels = (uint32_t *)kmalloc(pixel_count * sizeof(uint32_t));
    if (!pixels) return 0;
    for (size_t i = 0; i < pixel_count; ++i)
        pixels[i] = WINDOW_DEFAULT_COLOR;

    uint32_t copy_width = width < window->width ? width : window->width;
    uint32_t copy_height = height < window->height ? height : window->height;
    for (uint32_t y = 0; y < copy_height; ++y)
        for (uint32_t x = 0; x < copy_width; ++x)
            pixels[(size_t)y * width + x] =
                window->pixels[(size_t)y * window->width + x];

    kfree(window->pixels);
    window->pixels = pixels;
    window->width = width;
    window->height = height;
    window->maximized = 0;
    editek_window_event_t event = {
        EDITEK_WINDOW_EVENT_RESIZE, (int32_t)width, (int32_t)height, 0, 0
    };
    (void)push_event(window, &event);
    redraw_requested = 1;
    return 1;
}

int editek_window_request_close(int handle) {
    window_entry_t *window = find_handle(handle);
    if (!window) return 0;
    editek_window_event_t event = {EDITEK_WINDOW_EVENT_CLOSE, 0, 0, 0, 0};
    return push_event(window, &event);
}

static char key_to_ascii(uint32_t code) {
    static const char normal[128] = {
        [0x02]='1',[0x03]='2',[0x04]='3',[0x05]='4',[0x06]='5',
        [0x07]='6',[0x08]='7',[0x09]='8',[0x0A]='9',[0x0B]='0',
        [0x0C]='-',[0x0D]='=',[0x0E]=8,[0x0F]=9,
        [0x10]='q',[0x11]='w',[0x12]='e',[0x13]='r',[0x14]='t',
        [0x15]='y',[0x16]='u',[0x17]='i',[0x18]='o',[0x19]='p',
        [0x1A]='[',[0x1B]=']',[0x1C]=10,
        [0x1E]='a',[0x1F]='s',[0x20]='d',[0x21]='f',[0x22]='g',
        [0x23]='h',[0x24]='j',[0x25]='k',[0x26]='l',
        [0x27]=';',[0x28]=39,[0x29]=96,[0x2B]=92,
        [0x2C]='z',[0x2D]='x',[0x2E]='c',[0x2F]='v',[0x30]='b',
        [0x31]='n',[0x32]='m',[0x33]=44,[0x34]=46,[0x35]=47,
        [0x39]=' '
    };
    static const char shifted[128] = {
        [0x02]='!',[0x03]='@',[0x04]='#',[0x05]=36,[0x06]=37,
        [0x07]='^',[0x08]='&',[0x09]='*',[0x0A]='(',[0x0B]=')',
        [0x0C]='_',[0x0D]='+',[0x0E]=8,[0x0F]=9,
        [0x10]='Q',[0x11]='W',[0x12]='E',[0x13]='R',[0x14]='T',
        [0x15]='Y',[0x16]='U',[0x17]='I',[0x18]='O',[0x19]='P',
        [0x1A]='{',[0x1B]='}',[0x1C]=10,
        [0x1E]='A',[0x1F]='S',[0x20]='D',[0x21]='F',[0x22]='G',
        [0x23]='H',[0x24]='J',[0x25]='K',[0x26]='L',
        [0x27]=':',[0x28]=34,[0x29]='~',[0x2B]='|',
        [0x2C]='Z',[0x2D]='X',[0x2E]='C',[0x2F]='V',[0x30]='B',
        [0x31]='N',[0x32]='M',[0x33]='<',[0x34]='>',[0x35]='?',
        [0x39]=' '
    };
    if (code >= 128u) return 0;
    char value = keyboard_shift_mask ? shifted[code] : normal[code];
    if (value >= 'a' && value <= 'z' && keyboard_caps_lock)
        value = (char)(value - 'a' + 'A');
    else if (value >= 'A' && value <= 'Z' && keyboard_caps_lock)
        value = (char)(value - 'A' + 'a');
    return value;
}

int editek_window_dispatch_key(uint32_t key) {
    window_entry_t *window = find_handle(focused_handle);
    if (!window || window->minimized) return 0;
    uint32_t code = key & 0x7Fu;
    int released = (key & 0x80u) != 0;
    if (code == 0x2Au) {
        if (released) keyboard_shift_mask &= ~1u;
        else keyboard_shift_mask |= 1u;
    } else if (code == 0x36u) {
        if (released) keyboard_shift_mask &= ~2u;
        else keyboard_shift_mask |= 2u;
    }
    if (code == 0x3Au) {
        if (released) keyboard_caps_down = 0;
        else if (!keyboard_caps_down) {
            keyboard_caps_lock = !keyboard_caps_lock;
            keyboard_caps_down = 1;
        }
    }
    if (code == 0x1Du) keyboard_ctrl_down = !released;
    if (code == 0x38u) keyboard_alt_down = !released;
    if (!released && keyboard_alt_down && code == 0x0Fu) {
        (void)editek_window_cycle_focus();
        return 1;
    }
    if (!released && keyboard_alt_down && code == 0x3Eu) {
        (void)editek_window_request_close(focused_handle);
        return 1;
    }
    if (!released && keyboard_ctrl_down && code == 0x11u) {
        (void)editek_window_request_close(focused_handle);
        return 1;
    }

    editek_window_event_t event = {
        EDITEK_WINDOW_EVENT_KEY, 0, 0, code, released ? 0u : 1u
    };
    int queued = push_event(window, &event);
    if (!released) {
        char character = key_to_ascii(code);
        if (character) {
            editek_window_event_t text = {
                EDITEK_WINDOW_EVENT_TEXT, 0, 0,
                (uint32_t)(uint8_t)character, 0
            };
            (void)push_event(window, &text);
        }
    }
    return queued;
}

int editek_window_dispatch_mouse(int x, int y, uint32_t buttons) {
    window_entry_t *window = find_handle(focused_handle);
    if (!window) return 0;
    int local_x = x - (window->x + 8);
    int local_y = y - (window->y + 34);
    if (local_x < 0 || local_y < 0 ||
        (uint32_t)local_x >= window->width ||
        (uint32_t)local_y >= window->height) return 0;
    editek_window_event_t event = {
        EDITEK_WINDOW_EVENT_MOUSE, local_x, local_y, 0, buttons
    };
    return push_event(window, &event);
}

int editek_window_take_redraw_request(void) {
    int requested = redraw_requested;
    redraw_requested = 0;
    return requested;
}
