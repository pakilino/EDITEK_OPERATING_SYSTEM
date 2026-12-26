#include <stdint.h>
#include <stddef.h>
#include "limine.h"

/*
 * EDITEK OS kernel bring-up prototype.
 * This code is freestanding and does not depend on a host operating system.
 */

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[3] = LIMINE_BASE_REVISION(3);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static void halt_forever(void) {
    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}

static uint32_t pack_rgb(const struct limine_framebuffer *fb,
                         uint8_t red, uint8_t green, uint8_t blue) {
    uint32_t pixel = 0;
    pixel |= ((uint32_t)(red >> (8 - fb->red_mask_size))) << fb->red_mask_shift;
    pixel |= ((uint32_t)(green >> (8 - fb->green_mask_size))) << fb->green_mask_shift;
    pixel |= ((uint32_t)(blue >> (8 - fb->blue_mask_size))) << fb->blue_mask_shift;
    return pixel;
}

static void fill_rect(volatile uint32_t *pixels,
                      uint64_t pitch_pixels,
                      uint64_t x, uint64_t y,
                      uint64_t width, uint64_t height,
                      uint32_t color) {
    for (uint64_t row = 0; row < height; ++row) {
        for (uint64_t col = 0; col < width; ++col) {
            pixels[(y + row) * pitch_pixels + (x + col)] = color;
        }
    }
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision)) {
        halt_forever();
    }

    struct limine_framebuffer_response *response = framebuffer_request.response;
    if (response == NULL || response->framebuffer_count == 0) {
        halt_forever();
    }

    struct limine_framebuffer *fb = response->framebuffers[0];
    if (fb == NULL || fb->address == NULL || fb->bpp != 32 ||
        fb->memory_model != LIMINE_FRAMEBUFFER_RGB) {
        halt_forever();
    }

    volatile uint32_t *pixels = (volatile uint32_t *)fb->address;
    const uint64_t pitch_pixels = fb->pitch / sizeof(uint32_t);

    const uint32_t background = pack_rgb(fb, 12, 19, 34);
    const uint32_t accent = pack_rgb(fb, 35, 126, 235);
    const uint32_t panel = pack_rgb(fb, 22, 34, 54);

    fill_rect(pixels, pitch_pixels, 0, 0, fb->width, fb->height, background);
    fill_rect(pixels, pitch_pixels, 0, 0, fb->width, 8, accent);

    /* A simple visual heartbeat confirms kernel entry and framebuffer access. */
    const uint64_t panel_width = fb->width < 720 ? fb->width / 2 : 560;
    const uint64_t panel_height = fb->height < 240 ? fb->height / 3 : 180;
    const uint64_t panel_x = (fb->width - panel_width) / 2;
    const uint64_t panel_y = (fb->height - panel_height) / 2;
    fill_rect(pixels, pitch_pixels, panel_x, panel_y,
              panel_width, panel_height, panel);

    const uint64_t mark = panel_width < 80 ? panel_width : 80;
    fill_rect(pixels, pitch_pixels, panel_x + 24, panel_y + 24,
              mark, 6, accent);

    halt_forever();
}
