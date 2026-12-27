#include <stdint.h>
#include <stddef.h>
#include "limine.h"
#include "vfs.h"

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


/* Small built-in 5x7 uppercase font for the first interactive shell. */
static const uint8_t *glyph(char ch) {
    static const uint8_t blank[7]={0,0,0,0,0,0,0};
    static const uint8_t font[36][7]={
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
    if(ch>='a'&&ch<='z') ch=(char)(ch-'a'+'A');
    if(ch>='A'&&ch<='Z') return font[ch-'A'];
    if(ch>='0'&&ch<='9') return font[26+ch-'0'];
    if(ch=='-') { static const uint8_t g[7]={0,0,0,31,0,0,0}; return g; }
    if(ch==':') { static const uint8_t g[7]={0,4,4,0,4,4,0}; return g; }
    if(ch=='.') { static const uint8_t g[7]={0,0,0,0,0,6,6}; return g; }
    return blank;
}
static void draw_text(struct limine_framebuffer *fb, int x, int y,
                      const char *s, uint32_t color, unsigned scale) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4;
    for(;*s;s++,x+=(int)(6*scale)) {
        const uint8_t *g=glyph(*s);
        for(unsigned row=0;row<7;row++) for(unsigned col=0;col<5;col++)
            if(g[row] & (1u<<(4-col)))
                rect(p,pitch,fb->width,fb->height,x+(int)(col*scale),
                     y+(int)(row*scale),scale,scale,color);
    }
}
static inline uint8_t inb(uint16_t port) {
    uint8_t value; __asm__ volatile ("inb %1, %0":"=a"(value):"Nd"(port)); return value;
}
static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1"::"a"(value),"Nd"(port));
}
static int wait_input_clear(void) {
    for (unsigned i=0;i<100000;i++) if (!(inb(0x64)&2)) return 1;
    return 0;
}
static int wait_output_full(void) {
    for (unsigned i=0;i<100000;i++) if (inb(0x64)&1) return 1;
    return 0;
}
static int mouse_command(uint8_t command) {
    if (!wait_input_clear()) return 0;
    outb(0x64,0xD4);
    if (!wait_input_clear()) return 0;
    outb(0x60,command);
    if (!wait_output_full()) return 0;
    return inb(0x60)==0xFA;
}
static int mouse_init(void) {
    if (!wait_input_clear()) return 0;
    outb(0x64,0xA8);                 /* enable auxiliary device */
    if (!wait_input_clear()) return 0;
    outb(0x64,0x20);                 /* read controller command byte */
    if (!wait_output_full()) return 0;
    uint8_t command_byte=inb(0x60);
    command_byte=(uint8_t)(command_byte & ~0x20u); /* enable mouse clock */
    command_byte=(uint8_t)(command_byte & ~0x02u); /* polling, no IRQ needed */
    if (!wait_input_clear()) return 0;
    outb(0x64,0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60,command_byte);
    return mouse_command(0xF4);      /* enable mouse data reporting */
}
static int mouse_read(uint8_t *value) {
    uint8_t status=inb(0x64);
    if ((status&0x21u)!=0x21u) return 0; /* output full and auxiliary byte */
    *value=inb(0x60);
    return 1;
}
static int keyboard_read(void) {
    uint8_t status=inb(0x64);
    if (!(status&1) || (status&0x20u)) return -1;
    return inb(0x60);
}
static void draw_cursor(struct limine_framebuffer *fb,int x,int y) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4,w=fb->width,h=fb->height;
    uint32_t white=rgb(fb,255,255,255), black=rgb(fb,8,12,20);
    for(int row=0;row<14;row++) {
        int width=(row<9)?(row/2+1):2;
        for(int col=0;col<width;col++) {
            rect(p,pitch,w,h,x+col,y+row,1,1,black);
            if(col==0 || col==width-1 || row==0 || row==13)
                rect(p,pitch,w,h,x+col,y+row,1,1,white);
        }
    }
}
static uint32_t ui_panel(struct limine_framebuffer *fb);
static uint32_t ui_edge(struct limine_framebuffer *fb);
static uint32_t ui_text(struct limine_framebuffer *fb);
static uint32_t ui_muted(struct limine_framebuffer *fb);

static void draw_start_menu(struct limine_framebuffer *fb) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4, w=fb->width, h=fb->height;
    uint32_t panel=ui_panel(fb), edge=ui_edge(fb);
    uint32_t white=ui_text(fb), muted=ui_muted(fb);
    uint64_t mw=w<360?w-16:340, mh=h<300?h-70:250;
    int x=8, y=(int)h-(int)mh-52;
    rect(p,pitch,w,h,x,y,mw,mh,edge);
    rect(p,pitch,w,h,x+2,y+2,mw-4,mh-4,panel);
    draw_text(fb,x+18,y+18,"EDITEK OS",white,2);
    draw_text(fb,x+18,y+55,"START MENU",muted,1);
    draw_text(fb,x+18,y+92,"FILES",white,2);
    draw_text(fb,x+18,y+130,"SETTINGS",white,2);
    draw_text(fb,x+18,y+168,"ABOUT",white,2);
    draw_text(fb,x+18,y+(int)mh-28,"SPACE CLOSES MENU",muted,1);
}

static void desktop(struct limine_framebuffer *fb);

/* Runtime desktop settings; session-only until persistent storage exists. */
static int settings_theme=0, settings_accent=0, settings_mouse_speed=1, settings_cursor_visible=1;
static uint32_t ui_accent(struct limine_framebuffer *fb) {
    if(settings_accent==1) return rgb(fb,20,166,126);
    if(settings_accent==2) return rgb(fb,139,92,246);
    return rgb(fb,35,126,235);
}
static uint32_t ui_background(struct limine_framebuffer *fb) {
    return settings_theme ? rgb(fb,235,240,247) : rgb(fb,10,22,43);
}
static uint32_t ui_panel(struct limine_framebuffer *fb) {
    return settings_theme ? rgb(fb,250,252,255) : rgb(fb,24,39,62);
}
static uint32_t ui_edge(struct limine_framebuffer *fb) {
    return settings_theme ? rgb(fb,170,185,204) : rgb(fb,55,78,108);
}
static uint32_t ui_text(struct limine_framebuffer *fb) {
    return settings_theme ? rgb(fb,25,39,58) : rgb(fb,245,248,252);
}
static uint32_t ui_muted(struct limine_framebuffer *fb) {
    return settings_theme ? rgb(fb,85,101,122) : rgb(fb,155,177,204);
}


/* File manager state: the VFS is volatile RAM storage for this milestone. */
static int files_directory = 0;
static int files_selected = 0;
static int files_preview = -1;
static int files_scroll = 0;
static int files_mode = 0; /* 1 folder, 2 file, 3 rename, 4 edit file */
static char files_input[VFS_CONTENT_MAX];
static size_t files_input_length = 0;
static const char *files_status = "C NEW FOLDER  N NEW FILE  M RENAME  D DELETE  E EDIT";

static void files_clamp_selection(void);
static void files_begin_input(int mode, const char *initial) {
    files_mode = mode;
    files_input_length = 0;
    files_input[0] = 0;
    if (initial) {
        while (initial[files_input_length] && files_input_length < sizeof(files_input)-1) {
            files_input[files_input_length] = initial[files_input_length];
            ++files_input_length;
        }
        files_input[files_input_length] = 0;
    }
}
static char files_key_char(int key) {
    static const char *const rows[] = {
        "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"
    };
    static const uint8_t codes[][10] = {
        {0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B},
        {0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19},
        {0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0},
        {0x2C,0x2D,0x2E,0x2F,0x30,0x31,0x32}
    };
    for (size_t r=0; r<4; ++r) {
        size_t n = r==0 ? 10 : (r==1 ? 10 : (r==2 ? 9 : 7));
        for (size_t i=0; i<n; ++i) if (codes[r][i] == key) return rows[r][i];
    }
    if (key == 0x34) return '.';
    if (key == 0x39) return ' ';
    if (key == 0x0C) return '-';
    return 0;
}
static void files_finish_input(int save) {
    int selected = vfs_child_at(files_directory, (size_t)files_selected);
    int result = 0;
    int created_node = -1;
    if (save && files_mode == 1) {
        created_node = vfs_create_directory(files_directory, files_input);
        result = created_node >= 0;
    } else if (save && files_mode == 2) {
        created_node = vfs_create_file(files_directory, files_input, "NEW EDITEK TEXT FILE.");
        result = created_node >= 0;
    } else if (save && files_mode == 3) {
        result = vfs_rename(selected, files_input);
    } else if (save && files_mode == 4) {
        result = vfs_write_file(files_preview, files_input);
    }
    files_status = !save ? "INPUT CANCELLED" :
                   result ? "CHANGES SAVED" : "OPERATION FAILED - CHECK NAME OR CAPACITY";
    files_mode = 0;
    files_input_length = 0;
    files_input[0] = 0;
    if (created_node >= 0) {
        size_t count = vfs_child_count(files_directory);
        for (size_t i=0; i<count; ++i)
            if (vfs_child_at(files_directory, i) == created_node) {
                files_selected = (int)i;
                break;
            }
    }
    files_clamp_selection();
}
static void files_append_key(int key) {
    char ch = files_key_char(key);
    if (!ch || files_input_length + 1 >= sizeof(files_input)) return;
    files_input[files_input_length++] = ch;
    files_input[files_input_length] = 0;
}
static void files_clamp_selection(void) {
    size_t count = vfs_child_count(files_directory);
    if (count == 0) files_selected = 0;
    else if ((size_t)files_selected >= count) files_selected = (int)count - 1;
}
static void files_open_selected(void) {
    if (files_preview >= 0) { files_preview = -1; return; }
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry) return;
    if (entry->type == VFS_DIRECTORY) {
        files_directory = node;
        files_selected = 0;
    } else {
        files_preview = node;
    }
}
static void files_go_parent(void) {
    if (files_preview >= 0) { files_preview = -1; return; }
    int parent = vfs_parent(files_directory);
    if (parent >= 0) {
        files_directory = parent;
        files_selected = 0;
    }
}
static void files_move_selection(int direction) {
    size_t count = vfs_child_count(files_directory);
    if (count == 0) { files_selected = 0; return; }
    if (direction < 0) {
        if (files_selected > 0) --files_selected;
        else files_selected = (int)count - 1;
    } else {
        files_selected = (files_selected + 1) % (int)count;
    }
}

static void draw_app_window(struct limine_framebuffer *fb,int app) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4,w=fb->width,h=fb->height;
    uint64_t ww=w<520?w-20:500, wh=h<360?h-20:300;
    if(ww<100) ww=w; if(wh<80) wh=h;
    int x=(int)((w-ww)/2), y=(int)((h-wh)/2);
    uint32_t panel=rgb(fb,24,39,62), edge=rgb(fb,55,78,108);
    uint32_t blue=ui_accent(fb), white=ui_text(fb);
    uint32_t muted=ui_muted(fb), pale=settings_theme?rgb(fb,220,230,242):rgb(fb,34,54,82);
    rect(p,pitch,w,h,x+4,y+6,ww,wh,rgb(fb,5,12,25));
    rect(p,pitch,w,h,x,y,ww,wh,edge);
    rect(p,pitch,w,h,x+2,y+2,ww-4,wh-4,panel);
    rect(p,pitch,w,h,x+2,y+2,ww-4,32,blue);
    draw_text(fb,x+14,y+13,app==1?"FILES":(app==2?"SETTINGS":"ABOUT"),white,1);
    rect(p,pitch,w,h,x+(int)ww-28,y+10,14,14,rgb(fb,180,55,65));
    rect(p,pitch,w,h,x+(int)ww-24,y+16,6,2,white);
    if(app==1) {
        draw_text(fb,x+20,y+52,"FILE MANAGER",white,1);
        if (files_preview >= 0) {
            const vfs_node_t *entry = vfs_get(files_preview);
            draw_text(fb,x+20,y+82,entry ? entry->name : "FILE",muted,1);
            draw_text(fb,x+20,y+112,"BACKSPACE RETURNS  E EDIT FILE",muted,1);
            if (entry && entry->content) {
                draw_text(fb,x+20,y+148,entry->content,white,1);
            } else {
                draw_text(fb,x+20,y+148,"EMPTY FILE",muted,1);
            }
        } else {
            const vfs_node_t *directory = vfs_get(files_directory);
            draw_text(fb,x+20,y+82,directory ? directory->name : "EDITEK",muted,1);
            size_t count = vfs_child_count(files_directory);
            if (count == 0) {
                draw_text(fb,x+28,y+126,"THIS FOLDER IS EMPTY",muted,1);
            }
            if ((size_t)files_selected < (size_t)files_scroll) files_scroll = files_selected;
            if (files_selected >= files_scroll + 5) files_scroll = files_selected - 4;
            for (size_t row=0; row<5 && (size_t)files_scroll+row<count; ++row) {
                size_t i=(size_t)files_scroll+row;
                int node = vfs_child_at(files_directory,i);
                const vfs_node_t *entry = vfs_get(node);
                int row_y = y+108+(int)row*30;
                if ((int)i == files_selected)
                    rect(p,pitch,w,h,x+18,row_y-3,ww-36,26,pale);
                draw_text(fb,x+30,row_y,entry ? entry->name : "UNKNOWN",
                          (int)i==files_selected ? white : muted,1);
                if (entry && entry->type == VFS_DIRECTORY)
                    draw_text(fb,x+(int)ww-92,row_y,"FOLDER",muted,1);
                else
                    draw_text(fb,x+(int)ww-92,row_y,"FILE",muted,1);
            }
            if (files_mode) {
                draw_text(fb,x+20,y+(int)wh-78,
                    files_mode==1?"NEW FOLDER NAME":files_mode==2?"NEW FILE NAME":
                    files_mode==3?"RENAME TO": "EDIT FILE TEXT",white,1);
                draw_text(fb,x+20,y+(int)wh-60,files_input,muted,1);
                draw_text(fb,x+20,y+(int)wh-42,"ENTER SAVE  ESC CANCEL  BACKSPACE EDIT",muted,1);
            } else {
                draw_text(fb,x+20,y+(int)wh-48,"UP DOWN ENTER BACKSPACE  E EDIT",muted,1);
                draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
            }
        }
    } else if(app==2) {
        draw_text(fb,x+20,y+52,"SYSTEM SETTINGS",white,2);
        draw_text(fb,x+20,y+91,settings_theme?"THEME: LIGHT  [T]":"THEME: DARK  [T]",muted,1);
        draw_text(fb,x+20,y+119,settings_accent==0?"ACCENT: BLUE  [A]":settings_accent==1?"ACCENT: TEAL  [A]":"ACCENT: PURPLE  [A]",muted,1);
        draw_text(fb,x+20,y+147,settings_mouse_speed==1?"MOUSE SPEED: 1X  [M]":settings_mouse_speed==2?"MOUSE SPEED: 2X  [M]":"MOUSE SPEED: 3X  [M]",muted,1);
        draw_text(fb,x+20,y+175,settings_cursor_visible?"CURSOR: VISIBLE  [C]":"CURSOR: HIDDEN  [C]",muted,1);
        rect(p,pitch,w,h,x+20,y+198,ww-40,2,pale);
        draw_text(fb,x+20,y+216,"CHANGES APPLY IMMEDIATELY",muted,1);
        draw_text(fb,x+20,y+244,"SESSION ONLY - NOT YET SAVED",muted,1);
    } else {
        draw_text(fb,x+20,y+58,"EDITEK OPERATING SYSTEM",white,2);
        draw_text(fb,x+20,y+104,"INDEPENDENT X86-64 OS PROJECT",muted,1);
        draw_text(fb,x+20,y+140,"GRAPHICAL SHELL PROTOTYPE",muted,1);
        draw_text(fb,x+20,y+176,"VERSION 0.1 DEVELOPMENT BUILD",muted,1);
    }
}
static void redraw(struct limine_framebuffer *fb,int menu_open,int app,int mx,int my) {
    desktop(fb);
    if(app) draw_app_window(fb,app);
    if(menu_open) draw_start_menu(fb);
    if(settings_cursor_visible) draw_cursor(fb,mx,my);
}
static void desktop(struct limine_framebuffer *fb) {
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    uint32_t navy = ui_background(fb);
    uint32_t blue = ui_accent(fb);
    uint32_t light = ui_text(fb);
    uint32_t panel = ui_panel(fb);
    uint32_t panel2 = settings_theme ? rgb(fb,220,230,242) : rgb(fb,34,54,82);
    uint32_t white = ui_text(fb);
    uint32_t muted = ui_muted(fb);

    rect(p,pitch,w,h,0,0,w,h,navy);

    /* Soft geometric wallpaper motif. */
    rect(p,pitch,w,h,(int64_t)(w*2/3),(int64_t)(h/8),w/3,h/2,rgb(fb,13,39,70));
    rect(p,pitch,w,h,(int64_t)(w*3/4),(int64_t)(h/5),w/4,h/3,rgb(fb,17,51,88));
    rect(p,pitch,w,h,(int64_t)(w/2),(int64_t)(h/3),w/3,h/3,rgb(fb,12,31,57));

    draw_text(fb, (int)(w/2)-105, 24, "EDITEK OS", white, 2);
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

    draw_text(fb, wx+104, wy+70, "WELCOME", white, 1);
    draw_text(fb, wx+104, wy+91, "YOUR DESKTOP", muted, 1);
    /* Three starter tiles. */
    uint64_t gap=12, tile=(ww>400?(ww-80)/3: (ww>180?(ww-68)/2:40));
    if (tile>145) tile=145;
    for (int i=0;i<3;i++) {
        int64_t tx=wx+28+(int64_t)i*(tile+gap);
        rect(p,pitch,w,h,tx,wy+169,tile,70,panel2);
        rect(p,pitch,w,h,tx+14,wy+184,24,24,i==0?blue:(i==1?rgb(fb,24,166,126):rgb(fb,221,155,55)));
        rect(p,pitch,w,h,tx+14,wy+218,tile>50?tile-28:20,4,muted);
    }

    draw_text(fb, 12, (int)h-30, "EDITEK", white, 1);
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
    int mouse_x=(int)(fb->width/2), mouse_y=(int)(fb->height/2);
    int menu_open=0, active_app=0, mouse_available=mouse_init(), packet_index=0;
    uint8_t packet[3]={0,0,0}, previous_buttons=0;
    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
    for (;;) {
        uint8_t byte;
        if(mouse_available && mouse_read(&byte)) {
            if(packet_index==0 && !(byte&0x08u)) continue;
            packet[packet_index++]=byte;
            if(packet_index==3) {
                packet_index=0;
                if(!(packet[0]&0xC0u)) {
                    int dx=(int)(int8_t)packet[1]*settings_mouse_speed, dy=(int)(int8_t)packet[2]*settings_mouse_speed;
                    mouse_x+=dx; mouse_y-=dy;
                    if(mouse_x<0) mouse_x=0;
                    if(mouse_y<0) mouse_y=0;
                    if(mouse_x>=(int)fb->width) mouse_x=(int)fb->width-1;
                    if(mouse_y>=(int)fb->height) mouse_y=(int)fb->height-1;
                    uint8_t buttons=packet[0]&7u;
                    if((buttons&1u) && !(previous_buttons&1u)) {
                        if(active_app) {
                            uint64_t ww=fb->width<520?fb->width-20:500;
                            uint64_t wh=fb->height<360?fb->height-20:300;
                            int wx=(int)((fb->width-ww)/2), wy=(int)((fb->height-wh)/2);
                            if(mouse_x>=wx+(int)ww-34 && mouse_x<=wx+(int)ww-10 &&
                               mouse_y>=wy+5 && mouse_y<=wy+30) active_app=0;
                            else if(active_app==1 && files_preview<0 &&
                                    mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                    mouse_y>=wy+105 && mouse_y<wy+255) {
                                int row=(mouse_y-(wy+108))/30;
                                size_t count=vfs_child_count(files_directory);
                                if(row>=0 && (size_t)row<count && row<5) {
                                    files_selected=files_scroll+row;
                                    files_open_selected();
                                }
                            } else if(active_app==1 && files_preview>=0 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+75 && mouse_y<wy+140) {
                                files_preview=-1;
                            }
                        } else if(menu_open) {
                            uint64_t mh=fb->height<300?fb->height-70:250;
                            int my0=(int)fb->height-(int)mh-52;
                            if(mouse_x>=8 && mouse_x<=348) {
                                if(mouse_y>=my0+82 && mouse_y<=my0+116) active_app=1;
                                else if(mouse_y>=my0+120 && mouse_y<=my0+154) active_app=2;
                                else if(mouse_y>=my0+158 && mouse_y<=my0+192) active_app=3;
                                if(active_app) menu_open=0;
                            }
                        }
                    }
                    previous_buttons=buttons;
                    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
                }
            }
        }
        int key=keyboard_read();
        if (key==0x39 && !active_app) menu_open=!menu_open;
        if (key==0x01) {
            if (active_app==1 && files_mode) files_finish_input(0);
            else if(menu_open) menu_open=0;
            else if(active_app) active_app=0;
        }
        if(active_app==1) {
            if (files_mode) {
                if (key==0x1C) files_finish_input(1);
                else if (key==0x0E) {
                    if (files_input_length) files_input[--files_input_length]=0;
                } else files_append_key(key);
            } else {
                if(key==0x48 && files_preview<0) files_move_selection(-1);
                if(key==0x50 && files_preview<0) files_move_selection(1);
                if(key==0x1C) files_open_selected();
                if(key==0x0E) files_go_parent();
                if(files_preview<0 && key==0x2E) files_begin_input(1,0); /* C */
                if(files_preview<0 && key==0x31) files_begin_input(2,0); /* N */
                if(files_preview<0 && key==0x32) {
                    int id=vfs_child_at(files_directory,(size_t)files_selected);
                    const vfs_node_t *entry=vfs_get(id);
                    if(entry) files_begin_input(3,entry->name);
                }
                if(files_preview<0 && key==0x20) {
                    int id=vfs_child_at(files_directory,(size_t)files_selected);
                    files_status=vfs_delete(id) ? "ITEM DELETED" : "CANNOT DELETE - FOLDER MUST BE EMPTY";
                    files_clamp_selection();
                }
                if(files_preview>=0 && key==0x12) {
                    const vfs_node_t *entry=vfs_get(files_preview);
                    if(entry && entry->type==VFS_FILE) files_begin_input(4,entry->content);
                }
            }
        }
        if(key==0x3B) { active_app=1; menu_open=0; } /* F1 opens Files */
        if(key==0x3C) { active_app=2; menu_open=0; } /* F2 opens Settings */
        if(key==0x3D) { active_app=3; menu_open=0; } /* F3 opens About */
        if(active_app==2) {
            if(key==0x14) settings_theme=!settings_theme;       /* T */
            if(key==0x1E) settings_accent=(settings_accent+1)%3; /* A */
            if(key==0x32) settings_mouse_speed=settings_mouse_speed%3+1; /* M */
            if(key==0x2E) settings_cursor_visible=!settings_cursor_visible; /* C */
        }
        if(key>=0) redraw(fb,menu_open,active_app,mouse_x,mouse_y);
    }
}
