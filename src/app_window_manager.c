#include "app_window_manager.h"
#include "heap.h"

#define WINDOW_MIN_WIDTH 80u
#define WINDOW_MIN_HEIGHT 60u
#define WINDOW_MAX_WIDTH 640u
#define WINDOW_MAX_HEIGHT 480u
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
    uint32_t readers;
    int closing;
    uint64_t z_order;
    editek_window_event_t events[EDITEK_WINDOW_EVENT_CAPACITY];
    uint32_t event_head;
    uint32_t event_count;
} window_entry_t;

static volatile uint32_t windows_lock;

static uint64_t lock_windows(void) {
    uint64_t flags = 0;
#ifdef EDI_KERNEL_BUILD
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
#endif
    while (__atomic_exchange_n(&windows_lock, 1u, __ATOMIC_ACQUIRE))
        __asm__ volatile("pause");
    return flags;
}

static void unlock_windows(uint64_t flags) {
    __atomic_store_n(&windows_lock, 0u, __ATOMIC_RELEASE);
#ifdef EDI_KERNEL_BUILD
    if (flags & (1ULL << 9)) __asm__ volatile("sti" ::: "memory");
#else
    (void)flags;
#endif
}

uint64_t editek_window_snapshot_lock(void) { return lock_windows(); }
void editek_window_snapshot_unlock(uint64_t flags) { unlock_windows(flags); }

static window_entry_t windows[EDITEK_WINDOW_MAX];
static int next_handle = 1;
static uint64_t next_z_order = 1;
static int focused_handle;
static int dragging_handle;
static int resizing_handle;
static int drag_offset_x, drag_offset_y;
static uint32_t screen_width, screen_height;
static int redraw_requested;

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

static void raise_window_locked(window_entry_t *window) {
    if (next_z_order == UINT64_MAX) {
        uint64_t order = 1;
        for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
            if (windows[i].used) windows[i].z_order = order++;
        next_z_order = order;
    }
    window->z_order = next_z_order++;
}

static void push_event_locked(window_entry_t *window,
                               const editek_window_event_t *event) {
    if (!window || !event) return;
    if (window->event_count == EDITEK_WINDOW_EVENT_CAPACITY) {
        window->event_head = (window->event_head + 1u) %
                             EDITEK_WINDOW_EVENT_CAPACITY;
        --window->event_count;
    }
    uint32_t index = (window->event_head + window->event_count) %
                     EDITEK_WINDOW_EVENT_CAPACITY;
    window->events[index].type = event->type;
    window->events[index].code = event->code;
    window->events[index].x = event->x;
    window->events[index].y = event->y;
    window->events[index].buttons = event->buttons;
    window->events[index].modifiers = event->modifiers;
    ++window->event_count;
}

static window_entry_t *find_window(uint32_t owner_pid, int handle) {
    if (!owner_pid || handle <= 0) return 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == handle &&
            windows[i].owner_pid == owner_pid) return &windows[i];
    return 0;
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
        windows[i].readers = 0;
        windows[i].closing = 0;
        windows[i].z_order = 0;
        windows[i].event_head = 0;
        windows[i].event_count = 0;
        windows[i].title[0] = 0;
    }
    windows_lock = 0;
    next_handle = 1;
    next_z_order = 1;
    focused_handle = 0;
    dragging_handle = 0;
    resizing_handle = 0;
    drag_offset_x = drag_offset_y = 0;
    screen_width = screen_height = 0;
    redraw_requested = 0;
}

void editek_window_manager_set_screen_size(uint32_t width,
                                               uint32_t height) {
    uint64_t flags = lock_windows();
    screen_width = width;
    screen_height = height;
    unlock_windows(flags);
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

    uint64_t flags = lock_windows();
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        if (windows[i].used || windows[i].closing) continue;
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
        windows[i].readers = 0;
        windows[i].closing = 0;
        windows[i].event_head = 0;
        windows[i].event_count = 0;
        raise_window_locked(&windows[i]);
        focused_handle = handle;
        dragging_handle = 0;
        resizing_handle = 0;
        for (size_t j = 0; j < EDITEK_WINDOW_TITLE_MAX; ++j)
            windows[i].title[j] = j < title_length ? title[j] : 0;
        redraw_requested = 1;
        unlock_windows(flags);
        return handle;
    }
    unlock_windows(flags);
    kfree(pixels);
    return -1;
}
int editek_window_fill_rect(uint32_t owner_pid, int handle,
                            const editek_window_rect_t *rect) {
    uint64_t flags = lock_windows();
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window || !rect || !rect->width || !rect->height ||
        rect->x >= window->width || rect->y >= window->height) {
        unlock_windows(flags);
        return 0;
    }
    uint32_t width = rect->width;
    uint32_t height = rect->height;
    if (width > window->width - rect->x) width = window->width - rect->x;
    if (height > window->height - rect->y) height = window->height - rect->y;
    uint32_t color = rect->color & 0x00FFFFFFu;
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x)
            window->pixels[(size_t)(rect->y + y) * window->width +
                           rect->x + x] = color;
    unlock_windows(flags);
    return 1;
}
int editek_window_draw_text(uint32_t owner_pid, int handle,
                            uint32_t x, uint32_t y, const char *text,
                            uint32_t color) {
    uint64_t flags = lock_windows();
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window || !text || x >= window->width || y >= window->height) {
        unlock_windows(flags);
        return 0;
    }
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
    unlock_windows(flags);
    return 1;
}
int editek_window_present(uint32_t owner_pid, int handle) {
    uint64_t flags = lock_windows();
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window) {
        unlock_windows(flags);
        return 0;
    }
    redraw_requested = 1;
    unlock_windows(flags);
    return 1;
}
int editek_window_close(uint32_t owner_pid, int handle) {
    uint64_t flags = lock_windows();
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window) {
        unlock_windows(flags);
        return 0;
    }
    window->used = 0;
    window->closing = 1;
    window->event_count = 0;
    if (focused_handle == handle) focused_handle = 0;
    if (dragging_handle == handle) dragging_handle = 0;
    if (resizing_handle == handle) resizing_handle = 0;
    redraw_requested = 1;
    uint32_t *pixels = 0;
    if (!window->readers) {
        pixels = window->pixels;
        window->pixels = 0;
        window->handle = 0;
        window->owner_pid = 0;
        window->width = 0;
        window->height = 0;
        window->title[0] = 0;
        window->closing = 0;
    }
    unlock_windows(flags);
    if (pixels) kfree(pixels);
    return 1;
}
void editek_window_close_process(uint32_t owner_pid) {
    if (!owner_pid) return;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        uint64_t flags = lock_windows();
        int handle = windows[i].used && windows[i].owner_pid == owner_pid
            ? windows[i].handle : 0;
        unlock_windows(flags);
        if (handle > 0) (void)editek_window_close(owner_pid, handle);
    }
}

int editek_window_get_snapshot(size_t index,
                               editek_window_snapshot_t *snapshot) {
    if (!snapshot) return 0;
    uint64_t flags = lock_windows();
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        if (!windows[i].used) continue;
        size_t rank = 0;
        for (size_t j = 0; j < EDITEK_WINDOW_MAX; ++j)
            if (windows[j].used && windows[j].z_order < windows[i].z_order)
                ++rank;
        if (rank != index) continue;
        if (windows[i].readers == UINT32_MAX) {
            unlock_windows(flags);
            return 0;
        }
        ++windows[i].readers;
        snapshot->handle = windows[i].handle;
        snapshot->owner_pid = windows[i].owner_pid;
        snapshot->x = windows[i].x;
        snapshot->y = windows[i].y;
        snapshot->width = windows[i].width;
        snapshot->height = windows[i].height;
        snapshot->pixels = windows[i].pixels;
        for (size_t j = 0; j < EDITEK_WINDOW_TITLE_MAX; ++j)
            snapshot->title[j] = windows[i].title[j];
        unlock_windows(flags);
        return 1;
    }
    unlock_windows(flags);
    return 0;
}

void editek_window_release_snapshot(int handle) {
    uint32_t *pixels = 0;
    uint64_t flags = lock_windows();
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        window_entry_t *window = &windows[i];
        if (window->handle != handle || !window->readers) continue;
        --window->readers;
        if (window->closing && !window->readers) {
            pixels = window->pixels;
            window->pixels = 0;
            window->handle = 0;
            window->owner_pid = 0;
            window->width = 0;
            window->height = 0;
            window->title[0] = 0;
            window->closing = 0;
        }
        break;
    }
    unlock_windows(flags);
    if (pixels) kfree(pixels);
}
int editek_window_take_redraw_request(void) {
    uint64_t flags = lock_windows();
    int requested = redraw_requested;
    redraw_requested = 0;
    unlock_windows(flags);
    return requested;
}

int editek_window_focus_at(int screen_x, int screen_y) {
    uint64_t flags = lock_windows();
    window_entry_t *best = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        window_entry_t *window = &windows[i];
        if (!window->used) continue;
        int64_t right = (int64_t)window->x + window->width + 16;
        int64_t bottom = (int64_t)window->y + window->height + 42;
        if (screen_x < window->x || screen_y < window->y ||
            (int64_t)screen_x >= right || (int64_t)screen_y >= bottom)
            continue;
        if (!best || window->z_order > best->z_order) best = window;
    }
    if (best) {
        if (focused_handle != best->handle) {
            dragging_handle = 0;
            resizing_handle = 0;
        }
        raise_window_locked(best);
        focused_handle = best->handle;
        redraw_requested = 1;
    } else {
        focused_handle = 0;
        dragging_handle = 0;
        resizing_handle = 0;
    }
    int handle = best ? best->handle : 0;
    unlock_windows(flags);
    return handle;
}

int editek_window_post_key_event(uint32_t key, int released,
                                 uint32_t modifiers) {
    uint64_t flags = lock_windows();
    window_entry_t *window = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == focused_handle) {
            window = &windows[i];
            break;
        }
    if (!window) {
        unlock_windows(flags);
        return 0;
    }
    editek_window_event_t event = {
        released ? EDITEK_WINDOW_EVENT_KEY_UP :
                    EDITEK_WINDOW_EVENT_KEY_DOWN,
        key, 0, 0, 0, modifiers
    };
    push_event_locked(window, &event);
    unlock_windows(flags);
    return 1;
}

static int resize_window_surface(int handle, uint32_t width,
                                  uint32_t height) {
    if (width < WINDOW_MIN_WIDTH || width > WINDOW_MAX_WIDTH ||
        height < WINDOW_MIN_HEIGHT || height > WINDOW_MAX_HEIGHT)
        return 0;
    size_t pixel_count = (size_t)width * height;
    if (pixel_count > SIZE_MAX / sizeof(uint32_t)) return 0;
    uint32_t *new_pixels = (uint32_t *)kmalloc(pixel_count * sizeof(uint32_t));
    if (!new_pixels) return 0;

    uint64_t flags = lock_windows();
    window_entry_t *window = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == handle) {
            window = &windows[i];
            break;
        }
    if (!window || window->readers) {
        unlock_windows(flags);
        kfree(new_pixels);
        return 0;
    }

    for (size_t i = 0; i < pixel_count; ++i)
        new_pixels[i] = WINDOW_DEFAULT_COLOR;
    uint32_t copy_width = window->width < width ? window->width : width;
    uint32_t copy_height = window->height < height ? window->height : height;
    for (uint32_t y = 0; y < copy_height; ++y)
        for (uint32_t x = 0; x < copy_width; ++x)
            new_pixels[(size_t)y * width + x] =
                window->pixels[(size_t)y * window->width + x];

    uint32_t *old_pixels = window->pixels;
    window->pixels = new_pixels;
    window->width = width;
    window->height = height;
    redraw_requested = 1;
    unlock_windows(flags);
    if (old_pixels) kfree(old_pixels);
    return 1;
}

int editek_window_post_mouse_event(int screen_x, int screen_y,
                                   uint32_t buttons, int button_changed) {
    uint64_t flags = lock_windows();
    window_entry_t *window = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i)
        if (windows[i].used && windows[i].handle == focused_handle) {
            window = &windows[i];
            break;
        }
    if (!window) {
        unlock_windows(flags);
        return 0;
    }
    int close_hit = button_changed && (buttons & 1u) &&
        screen_x >= window->x + (int)window->width - 8 &&
        screen_x <= window->x + (int)window->width + 8 &&
        screen_y >= window->y + 7 && screen_y <= window->y + 23;
    int resize_hit = button_changed && (buttons & 1u) &&
        screen_x >= window->x + (int)window->width &&
        screen_x <= window->x + (int)window->width + 16 &&
        screen_y >= window->y + (int)window->height + 26 &&
        screen_y <= window->y + (int)window->height + 42;
    int resize_requested = 0;
    int resize_handle = 0;
    uint32_t requested_width = window->width;
    uint32_t requested_height = window->height;

    if (close_hit) {
        dragging_handle = 0;
        resizing_handle = 0;
    } else if (resize_hit) {
        dragging_handle = 0;
        resizing_handle = window->handle;
    } else if (button_changed && (buttons & 1u)) {
        if (screen_y >= window->y + 2 && screen_y <= window->y + 30) {
            dragging_handle = window->handle;
            resizing_handle = 0;
            drag_offset_x = screen_x - window->x;
            drag_offset_y = screen_y - window->y;
        } else {
            dragging_handle = 0;
            resizing_handle = 0;
        }
    } else if (button_changed && !(buttons & 1u)) {
        if (dragging_handle == window->handle) dragging_handle = 0;
        if (resizing_handle == window->handle) resizing_handle = 0;
    } else if (!button_changed && (buttons & 1u) &&
               dragging_handle == window->handle) {
        int new_x = screen_x - drag_offset_x;
        int new_y = screen_y - drag_offset_y;
        uint32_t frame_width = window->width + 16u;
        uint32_t frame_height = window->height + 42u;
        int max_x = screen_width > frame_width
            ? (int)(screen_width - frame_width) : 0;
        int max_y = screen_height > frame_height
            ? (int)(screen_height - frame_height) : 0;
        if (new_x < 0) new_x = 0;
        if (new_y < 0) new_y = 0;
        if (new_x > max_x) new_x = max_x;
        if (new_y > max_y) new_y = max_y;
        if (new_x != window->x || new_y != window->y) {
            window->x = new_x;
            window->y = new_y;
            redraw_requested = 1;
        }
    } else if (!button_changed && (buttons & 1u) &&
               resizing_handle == window->handle) {
        int width = screen_x - (window->x + 8);
        int height = screen_y - (window->y + 34);
        if (width < (int)WINDOW_MIN_WIDTH) width = (int)WINDOW_MIN_WIDTH;
        if (height < (int)WINDOW_MIN_HEIGHT) height = (int)WINDOW_MIN_HEIGHT;
        if (width > (int)WINDOW_MAX_WIDTH) width = (int)WINDOW_MAX_WIDTH;
        if (height > (int)WINDOW_MAX_HEIGHT) height = (int)WINDOW_MAX_HEIGHT;
        uint32_t max_width = screen_width > (uint32_t)window->x + 16u
            ? screen_width - (uint32_t)window->x - 16u
            : WINDOW_MIN_WIDTH;
        uint32_t max_height = screen_height > (uint32_t)window->y + 42u
            ? screen_height - (uint32_t)window->y - 42u
            : WINDOW_MIN_HEIGHT;
        if (max_width < WINDOW_MIN_WIDTH) max_width = WINDOW_MIN_WIDTH;
        if (max_height < WINDOW_MIN_HEIGHT) max_height = WINDOW_MIN_HEIGHT;
        if ((uint32_t)width > max_width) width = (int)max_width;
        if ((uint32_t)height > max_height) height = (int)max_height;
        requested_width = (uint32_t)width;
        requested_height = (uint32_t)height;
        resize_requested = requested_width != window->width ||
                           requested_height != window->height;
        resize_handle = window->handle;
    }

    editek_window_event_t event = {
        close_hit ? EDITEK_WINDOW_EVENT_CLOSE_REQUEST :
        (button_changed ? EDITEK_WINDOW_EVENT_MOUSE_BUTTON :
                          EDITEK_WINDOW_EVENT_MOUSE_MOVE),
        buttons,
        screen_x - (window->x + 8),
        screen_y - (window->y + 34),
        buttons, 0
    };
    push_event_locked(window, &event);
    unlock_windows(flags);
    if (resize_requested)
        (void)resize_window_surface(resize_handle, requested_width,
                                    requested_height);
    return 1;
}

int editek_window_poll_event(uint32_t owner_pid, int handle,
                             editek_window_event_t *event) {
    if (!event) return -1;
    uint64_t flags = lock_windows();
    window_entry_t *window = find_window(owner_pid, handle);
    if (!window) {
        unlock_windows(flags);
        return -1;
    }
    if (!window->event_count) {
        unlock_windows(flags);
        return 0;
    }
    const editek_window_event_t *queued =
        &window->events[window->event_head];
    event->type = queued->type;
    event->code = queued->code;
    event->x = queued->x;
    event->y = queued->y;
    event->buttons = queued->buttons;
    event->modifiers = queued->modifiers;
    window->event_head = (window->event_head + 1u) %
                         EDITEK_WINDOW_EVENT_CAPACITY;
    --window->event_count;
    unlock_windows(flags);
    return 1;
}
