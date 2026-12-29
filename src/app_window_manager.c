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
        windows[i].title[0] = 0;
    }
    windows_lock = 0;
    next_handle = 1;
    redraw_requested = 0;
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
    if (!find_window(owner_pid, handle)) {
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
    size_t current = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        if (!windows[i].used) continue;
        if (current++ != index) continue;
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
