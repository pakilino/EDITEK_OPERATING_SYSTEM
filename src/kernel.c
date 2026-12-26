#include <stdint.h>
#include <stddef.h>
#include "limine.h"

/* EDITEK OS framebuffer desktop preview.
 * This is the first graphical shell milestone; input and window management
 * will be added in later kernel milestones.
 */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;
__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[3] = LIMINE_BASE_REVISION(3);
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static void halt_forever(void) {
    for (;;) __asm__ volatile ("cli; hlt");
}

static uint32_t rgb(const struct limine_framebuffer *fb,
                    uint8_t r, uint8_t g, uint8_t b) {
    uint32_t p = 0;
    if (fb->red_mask_size) p |= ((uint32_t)(r >> (8 - fb->red_mask_size))) << fb->red_mask_shift;
    if (fb->green_mask_size) p |= ((uint32_t)(g >> (8 - fb->green_mask_size))) << fb->green_mask_shift;
    if (fb->blue_mask_size) p |= ((uint32_t)(b >> (8 - fb->blue_mask_size))) << fb->blue_mask_shift;
    return p;
}

static void rect(volatile uint32_t *p, uint64_t pitch, uint64_t sw, uint64_t sh,
                 int64_t x, int64_t y, uint64_t w, uint64_t h, uint32_t c) {
    if (x < 0 || y < 0 || (uint64_t)x >= sw || (uint64_t)y >= sh) return;
    if (w > sw - (uint64_t)x) w = sw - (uint64_t)x;
    if (h > sh - (uint64_t)y) h = sh - (uint64_t)y;
    for (uint64_t yy = 0; yy < h; ++yy)
        for (uint64_t xx = 0; xx < w; ++xx)
            p[((uint64_t)y + yy) * pitch + (uint64_t)x + xx] = c;
}

static void desktop(struct limine_framebuffer *fb) {
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    uint32_t navy = rgb(fb, 10, 22, 43);
    uint32_t blue = rgb(fb, 35, 126, 235);
    uint32_t light = rgb(fb, 225, 235, 248);
    uint32_t panel = rgb(fb, 24, 39, 62);
    uint32_t panel2 = rgb(fb, 34, 54, 82);
    uint32_t white = rgb(fb, 245, 248, 252);
    uint32_t muted = rgb(fb, 130, 157, 190);

    rect(p,pitch,w,h,0,0,w,h,navy);

    /* Soft geometric wallpaper motif. */
    rect(p,pitch,w,h,(int64_t)(w*2/3),(int64_t)(h/8),w/3,h/2,rgb(fb,13,39,70));
    rect(p,pitch,w,h,(int64_t)(w*3/4),(int64_t)(h/5),w/4,h/3,rgb(fb,17,51,88));
    rect(p,pitch,w,h,(int64_t)(w/2),(int64_t)(h/3),w/3,h/3,rgb(fb,12,31,57));

    /* Main welcome window. */
    uint64_t ww = w < 640 ? w*4/5 : 600;
    uint64_t wh = h < 420 ? h*2/3 : 330;
    if (ww < 160) ww = w;
    if (wh < 100) wh = h > 32 ? h-32 : h;
    int64_t wx = (int64_t)((w-ww)/2), wy = (int64_t)((h-wh)/2);
    rect(p,pitch,w,h,wx+5,wy+7,ww,wh,rgb(fb,5,12,25));
    rect(p,pitch,w,h,wx,wy,ww,wh,panel);
    rect(p,pitch,w,h,wx,wy,ww,34,blue);
    /* Window controls. */
    rect(p,pitch,w,h,wx+(int64_t)ww-62,wy+13,10,3,white);
    rect(p,pitch,w,h,wx+(int64_t)ww-39,wy+10,9,9,white);
    rect(p,pitch,w,h,wx+(int64_t)ww-17,wy+10,8,8,white);

    /* EDITEK emblem and welcome content, rendered as clear graphic bars. */
    rect(p,pitch,w,h,wx+28,wy+62,54,54,blue);
    rect(p,pitch,w,h,wx+39,wy+73,32,8,white);
    rect(p,pitch,w,h,wx+39,wy+89,8,16,white);
    rect(p,pitch,w,h,wx+53,wy+89,18,8,white);
    rect(p,pitch,w,h,wx+104,wy+70,ww>220?ww-150:70,9,white);
    rect(p,pitch,w,h,wx+104,wy+91,ww>220?ww-190:45,5,muted);
    rect(p,pitch,w,h,wx+28,wy+145,ww>100?ww-56:30,1,panel2);

    /* Three starter tiles. */
    uint64_t gap=12, tile=(ww>400?(ww-80)/3: (ww>180?(ww-68)/2:40));
    if (tile>145) tile=145;
    for (int i=0;i<3;i++) {
        int64_t tx=wx+28+(int64_t)i*(tile+gap);
        rect(p,pitch,w,h,tx,wy+169,tile,70,panel2);
        rect(p,pitch,w,h,tx+14,wy+184,24,24,i==0?blue:(i==1?rgb(fb,24,166,126):rgb(fb,221,155,55)));
        rect(p,pitch,w,h,tx+14,wy+218,tile>50?tile-28:20,4,muted);
    }

    /* Bottom taskbar and centered launcher. */
    uint64_t barh = h < 300 ? 28 : 44;
    rect(p,pitch,w,h,0,(int64_t)(h-barh),w,barh,rgb(fb,18,29,47));
    rect(p,pitch,w,h,(int64_t)(w/2)-14,(int64_t)(h-barh)+(int64_t)(barh/2)-10,20,20,blue);
    rect(p,pitch,w,h,(int64_t)(w/2)-9,(int64_t)(h-barh)+(int64_t)(barh/2)-5,5,5,white);
    rect(p,pitch,w,h,(int64_t)(w/2)-2,(int64_t)(h-barh)+(int64_t)(barh/2)-5,5,5,white);
    rect(p,pitch,w,h,(int64_t)(w/2)-9,(int64_t)(h-barh)+(int64_t)(barh/2)+2,5,5,white);
    rect(p,pitch,w,h,(int64_t)(w/2)-2,(int64_t)(h-barh)+(int64_t)(barh/2)+2,5,5,white);
    rect(p,pitch,w,h,(int64_t)(w/2)+15,(int64_t)(h-barh)+(int64_t)(barh/2)-8,16,16,panel2);
    rect(p,pitch,w,h,(int64_t)(w/2)+38,(int64_t)(h-barh)+(int64_t)(barh/2)-8,16,16,panel2);
    rect(p,pitch,w,h,(int64_t)(w/2)+61,(int64_t)(h-barh)+(int64_t)(barh/2)-8,16,16,panel2);
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision)) halt_forever();
    struct limine_framebuffer_response *r = framebuffer_request.response;
    if (!r || !r->framebuffer_count) halt_forever();
    struct limine_framebuffer *fb = r->framebuffers[0];
    if (!fb || !fb->address || fb->bpp != 32 ||
        fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->width < 64 || fb->height < 64) halt_forever();
    desktop(fb);
    halt_forever();
}
