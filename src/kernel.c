#include <stdint.h>
#include <stddef.h>
#include "limine.h"
#include "vfs.h"
#include "memory.h"
#include "ata_pio.h"
#include "editekfs.h"
#include "partition.h"
#include "scheduler.h"
#include "cpu.h"
#include "fpu.h"
#include "paging.h"
#include "heap.h"
#include "gdt.h"
#include "process.h"
#include "thread.h"
#include "sync.h"
#include "syscall.h"
#include "elf_loader.h"
#include "app_package.h"
#include "executable_format.h"
#include "window_manager.h"
#include "acpi.h"
#include "apic.h"

/* EDITEK OS framebuffer desktop preview.
 * This is the first graphical shell milestone; input and window management
 * will be added in later kernel milestones.
 */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;
__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[3] = LIMINE_BASE_REVISION(4);
__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_tsc_frequency_request tsc_frequency_request = {
    .id = LIMINE_TSC_FREQUENCY_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static vmm_space_t kernel_address_space;
static editek_as_manager_t kernel_address_spaces;
static editek_process_manager_t kernel_process_manager;
static editek_thread_manager_t kernel_thread_manager;

static const void *acpi_phys_map(void *ctx, uint64_t pa, size_t length) {
    uint64_t offset = (uint64_t)(uintptr_t)ctx;
    if (!length || pa > UINT64_MAX - offset || pa + length < pa) return NULL;
    return (const void *)(uintptr_t)(offset + pa);
}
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
static void serial_init(void) {
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x80);
    outb(0x3F8, 0x01);
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x03);
    outb(0x3FA, 0xC7);
    outb(0x3FC, 0x0B);
}
#define DIAG_LOG_LINES 12
#define DIAG_LOG_LENGTH 80
static char diag_log[DIAG_LOG_LINES][DIAG_LOG_LENGTH];
static char diag_pending[DIAG_LOG_LENGTH];
static size_t diag_pending_length;
static unsigned diag_log_next;
static unsigned diag_log_count;

static void diag_capture_char(char ch) {
    if (ch == '\r') return;
    if (ch == '\n' || diag_pending_length + 1 >= DIAG_LOG_LENGTH) {
        if (diag_pending_length) {
            diag_pending[diag_pending_length] = 0;
            size_t i = 0;
            while (i < DIAG_LOG_LENGTH) {
                diag_log[diag_log_next][i] = diag_pending[i];
                if (!diag_pending[i]) break;
                ++i;
            }
            if (i == DIAG_LOG_LENGTH) diag_log[diag_log_next][DIAG_LOG_LENGTH-1] = 0;
            diag_log_next = (diag_log_next + 1) % DIAG_LOG_LINES;
            if (diag_log_count < DIAG_LOG_LINES) ++diag_log_count;
            diag_pending_length = 0;
            diag_pending[0] = 0;
        }
        return;
    }
    diag_pending[diag_pending_length++] = ch;
    diag_pending[diag_pending_length] = 0;
}

static const char *diag_line_at(unsigned index) {
    if (index >= diag_log_count) return "";
    unsigned first = (diag_log_next + DIAG_LOG_LINES - diag_log_count) % DIAG_LOG_LINES;
    return diag_log[(first + index) % DIAG_LOG_LINES];
}

void boot_diag(const char *s) {
    while (*s) {
        diag_capture_char(*s);
        for (unsigned i = 0; i < 100000; ++i)
            if (inb(0x3FD) & 0x20) break;
        outb(0x3F8, (uint8_t)*s++);
    }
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
extern int editek_mouse_read_byte(uint8_t *value);
extern uint64_t editek_mouse_irq_count_read(void);
static int mouse_irq_active;
static int mouse_irq_enable(void) {
    while (inb(0x64) & 1u) (void)inb(0x60);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x20);
    if (!wait_output_full()) return 0;
    uint8_t command = inb(0x60);
    command = (uint8_t)((command | 0x02u) & ~0x20u);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60, command);
    if (!edi_apic_route_isa_irq(12, 0x4C)) {
        if (wait_input_clear()) {
            outb(0x64, 0x60);
            if (wait_input_clear()) outb(0x60, (uint8_t)(command & ~0x02u));
        }
        return 0;
    }
    return 1;
}
static int mouse_read(uint8_t *value) {
    if (mouse_irq_active) return editek_mouse_read_byte(value);
    uint8_t status=inb(0x64);
    if ((status&0x21u)!=0x21u) return 0;
    *value=inb(0x60);
    return 1;
}
extern int editek_keyboard_read_scancode(void);
extern uint64_t editek_keyboard_irq_count_read(void);
static int keyboard_irq_active;
static int keyboard_irq_enable(void) {
    while (inb(0x64) & 1u) (void)inb(0x60);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x20);
    if (!wait_output_full()) return 0;
    uint8_t command = inb(0x60);
    command = (uint8_t)((command | 0x01u) & ~0x10u);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60, command);
    if (!edi_apic_route_isa_irq(1, 0x41)) {
        if (wait_input_clear()) {
            outb(0x64, 0x60);
            if (wait_input_clear()) outb(0x60, (uint8_t)(command & ~0x01u));
        }
        return 0;
    }
    return 1;
}
static int keyboard_read(void) {
    if (keyboard_irq_active) return editek_keyboard_read_scancode();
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
static void draw_start_menu(struct limine_framebuffer *fb) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4, w=fb->width, h=fb->height;
    uint32_t panel=rgb(fb,24,39,62), edge=rgb(fb,55,78,108);
    uint32_t white=rgb(fb,245,248,252), muted=rgb(fb,155,177,204);
    uint64_t mw=w<360?w-16:340, mh=h<410?h-50:360;
    int x=8, y=(int)h-(int)mh-52;
    rect(p,pitch,w,h,x,y,mw,mh,edge);
    rect(p,pitch,w,h,x+2,y+2,mw-4,mh-4,panel);
    draw_text(fb,x+18,y+18,"EDITEK OS",white,2);
    draw_text(fb,x+18,y+55,"START MENU",muted,1);
    draw_text(fb,x+18,y+84,"FILES",white,2);
    draw_text(fb,x+18,y+118,"SETTINGS",white,2);
    draw_text(fb,x+18,y+152,"ABOUT",white,2);
    draw_text(fb,x+18,y+186,"APPLICATIONS",white,1);
    draw_text(fb,x+18,y+220,"INSTALL",white,2);
    draw_text(fb,x+18,y+254,"DIAGNOSTICS",white,1);
    if (mh >= 350u)
        draw_text(fb,x+18,y+288,"TASK MANAGER",white,1);
    draw_text(fb,x+18,y+(int)mh-18,"SPACE CLOSES MENU",muted,1);
}

static void desktop(struct limine_framebuffer *fb);

/* File manager state; VFS can use RAM fallback or a mounted EDITEKFS volume. */
static unsigned desktop_wallpaper;
static unsigned settings_selected;
static const char *settings_status = "CHOOSE A WALLPAPER";
static uint32_t desktop_accent(struct limine_framebuffer *fb) {
    if (desktop_wallpaper == 1u) return rgb(fb, 150, 94, 238);
    if (desktop_wallpaper == 2u) return rgb(fb, 35, 166, 122);
    return rgb(fb, 35, 126, 235);
}

static int files_directory = 0;
static int files_selected = 0;
static int files_preview = -1;
static int files_scroll = 0;
static int files_mode = 0; /* 1 folder, 2 file, 3 rename, 4 edit file */
static char files_input[VFS_CONTENT_MAX];
static size_t files_input_length = 0;
static const char *files_status = "C NEW FOLDER  N NEW FILE  M RENAME  D DELETE  E EDIT";
static int files_clipboard_node = -1;
static int files_clipboard_parent = -1;
static int files_clipboard_move;
static char files_clipboard_name[VFS_NAME_MAX + 1u];

#define EDITEK_MAX_PARTITIONS (ATA_PIO_MAX_DEVICES * MBR_PRIMARY_PARTITIONS)
static partition_blockdev_t storage_partitions[EDITEK_MAX_PARTITIONS];
static uint8_t storage_partition_types[EDITEK_MAX_PARTITIONS];
static size_t storage_partition_count;
#define EDITEK_MAX_EXTERNAL_PACKAGES 32u
typedef struct {
    size_t partition_index;
    fat32_dirent_t file;
} external_package_t;
static external_package_t external_packages[EDITEK_MAX_EXTERNAL_PACKAGES];
static size_t external_package_count;
static int apps_import_mode;
static int disk_vfs_ready;

static void settings_load(void) {
    if (!disk_vfs_ready) return;
    int node = vfs_find_path("/SYSTEM/DESKTOP.CFG");
    const vfs_node_t *entry = vfs_get(node);
    if (entry && entry->content && entry->content[0] >= '0' &&
        entry->content[0] <= '2') {
        desktop_wallpaper = (unsigned)(entry->content[0] - '0');
        settings_selected = desktop_wallpaper;
    }
}

static int settings_save(void) {
    if (!disk_vfs_ready) return 0;
    int system = vfs_find_path("/SYSTEM");
    if (system < 0) system = vfs_create_directory(vfs_root(), "SYSTEM");
    if (system < 0) return 0;
    int node = vfs_find_path("/SYSTEM/DESKTOP.CFG");
    if (node < 0) node = vfs_create_file(system, "DESKTOP.CFG", "0");
    if (node < 0) return 0;
    char value[2] = {(char)('0' + desktop_wallpaper), '\0'};
    return vfs_write_file(node, value);
}

static void settings_apply(void) {
    desktop_wallpaper = settings_selected;
    settings_status = settings_save()
        ? "WALLPAPER APPLIED AND SAVED"
        : "WALLPAPER APPLIED - SESSION ONLY";
}
static int installer_selected;
static int installer_confirm;
static const char *installer_status = "SELECT A TARGET PARTITION";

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
        {0x2C,0x2D,0x2E,0x2F,0x30,0x31,0}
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
    if (save && files_mode == 3 && selected == files_clipboard_node) {
        files_clipboard_node = -1;
        files_clipboard_parent = -1;
        files_clipboard_move = 0;
    }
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
static int files_name_matches(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static void files_copy_selected(int move) {
    if (files_preview >= 0 || files_mode) return;
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry) {
        files_status = "NO FILE OR FOLDER SELECTED";
        return;
    }
    if (!move && entry->type != VFS_FILE) {
        files_status = "COPY SUPPORTS FILES ONLY";
        return;
    }
    files_clipboard_node = node;
    files_clipboard_parent = files_directory;
    files_clipboard_move = move != 0;
    size_t i = 0;
    while (entry->name[i] && i < sizeof(files_clipboard_name) - 1u) {
        files_clipboard_name[i] = entry->name[i];
        ++i;
    }
    files_clipboard_name[i] = 0;
    files_status = move
        ? "ITEM CUT - CHOOSE DESTINATION AND PRESS F10"
        : "ITEM COPIED - CHOOSE DESTINATION AND PRESS F10";
}

static void files_paste_clipboard(void) {
    if (files_clipboard_node < 0) {
        files_status = "CLIPBOARD IS EMPTY";
        return;
    }
    const vfs_node_t *entry = vfs_get(files_clipboard_node);
    if (!entry || vfs_parent(files_clipboard_node) != files_clipboard_parent ||
        !files_name_matches(entry->name, files_clipboard_name)) {
        files_clipboard_node = -1;
        files_clipboard_parent = -1;
        files_clipboard_move = 0;
        files_status = "CLIPBOARD ITEM IS NO LONGER AVAILABLE";
        return;
    }
    if (files_clipboard_move && files_directory == files_clipboard_parent) {
        files_clipboard_node = -1;
        files_clipboard_parent = -1;
        files_clipboard_move = 0;
        files_status = "ITEM ALREADY IN THIS FOLDER";
        return;
    }

    int was_move = files_clipboard_move;
    int pasted_node = -1;
    if (files_clipboard_move) {
        if (vfs_move_rename(files_clipboard_node, files_directory,
                            entry->name))
            pasted_node = files_clipboard_node;
    } else {
        pasted_node = vfs_copy_file(files_clipboard_node, files_directory,
                                    entry->name);
    }
    if (pasted_node < 0) {
        files_status = "PASTE FAILED - CHECK NAME, SPACE OR FOLDER";
        return;
    }

    files_clipboard_node = -1;
    files_clipboard_parent = -1;
    files_clipboard_move = 0;
    files_status = was_move ? "ITEM MOVED SUCCESSFULLY"
                            : "FILE COPIED SUCCESSFULLY";
    size_t count = vfs_child_count(files_directory);
    for (size_t i = 0; i < count; ++i) {
        if (vfs_child_at(files_directory, i) == pasted_node) {
            files_selected = (int)i;
            break;
        }
    }
    files_clamp_selection();
}

#ifdef EDITEK_QEMU_STORAGE_TEST
static partition_blockdev_t qemu_storage_test_partition;
extern uint64_t editek_timer_ticks(void);

static int qemu_string_equal(const char *left, const char *right) {
    if (!left || !right) return 0;
    while (*left && *left == *right) { ++left; ++right; }
    return *left == *right;
}

static int qemu_bytes_equal(const uint8_t *left, const char *right,
                            size_t length) {
    if (!left || !right) return 0;
    for (size_t i = 0; i < length; ++i)
        if (left[i] != (uint8_t)right[i]) return 0;
    return 1;
}

static int qemu_send_scan_code(uint32_t code) {
    return editek_window_dispatch_key(code) &&
           editek_window_dispatch_key(code | 0x80u);
}

static int qemu_send_control_scan_code(uint32_t code) {
    return editek_window_dispatch_key(0x1Du) &&
           editek_window_dispatch_key(code) &&
           editek_window_dispatch_key(code | 0x80u) &&
           editek_window_dispatch_key(0x9Du);
}

static int qemu_wait_window_queue_empty(uint32_t pid, int handle) {
    uint64_t start = editek_timer_ticks();
    while (editek_timer_ticks() - start < 1000u) {
        editek_window_event_t event;
        int result = editek_window_peek_event(pid, handle, &event);
        if (result == 0) return 1;
        if (result < 0) return 0;
        __asm__ volatile("pause");
    }
    return 0;
}

static int qemu_find_notepad_window(uint32_t pid, int *handle_out) {
    if (!pid || !handle_out) return 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        editek_window_snapshot_t snapshot;
        if (editek_window_get_snapshot(i, &snapshot) &&
            snapshot.owner_pid == pid &&
            qemu_string_equal(snapshot.title, "EDITEK Notepad")) {
            *handle_out = snapshot.handle;
            return 1;
        }
    }
    return 0;
}

static int qemu_wait_notepad_window(editek_process_t *process, int *handle_out) {
    if (!process || !handle_out) return 0;
    uint64_t start = editek_timer_ticks();
    while (editek_timer_ticks() - start < 1000u) {
        if (qemu_find_notepad_window(process->pid, handle_out)) return 1;
        if (process->state == EDI_PROCESS_EXITED ||
            process->state == EDI_PROCESS_UNUSED)
            return 0;
        __asm__ volatile("pause");
    }
    return 0;
}

static int qemu_file_contents_match(const char *path,
                                      const char *expected,
                                      size_t expected_length) {
    int node = vfs_find_path(path);
    uint64_t size = 0;
    if (node < 0 || !vfs_file_size(node, &size) ||
        size != expected_length || expected_length > 32u)
        return 0;
    uint8_t bytes[32];
    return vfs_read_binary_file(node, 0, bytes, expected_length) ==
               expected_length &&
           qemu_bytes_equal(bytes, expected, expected_length);
}

static int qemu_wait_file_contents(const char *path, const char *expected,
                                   size_t expected_length) {
    uint64_t start = editek_timer_ticks();
    while (editek_timer_ticks() - start < 1000u) {
        if (qemu_file_contents_match(path, expected, expected_length))
            return 1;
        __asm__ volatile("pause");
    }
    return 0;
}

static int qemu_wait_clipboard_contents(const char *expected,
                                        size_t expected_length) {
    uint64_t start = editek_timer_ticks();
    uint8_t bytes[32];
    while (editek_timer_ticks() - start < 1000u) {
        size_t length = editek_syscall_test_clipboard_snapshot(
            bytes, sizeof(bytes));
        if (length == expected_length &&
            qemu_bytes_equal(bytes, expected, expected_length))
            return 1;
        __asm__ volatile("pause");
    }
    return 0;
}

static int file_manager_clipboard_selftest(void) {
    static const char expected[] = "FILE MANAGER CLIPBOARD TEST";
    int system = vfs_find_path("/SYSTEM");
    if (system < 0 ||
        vfs_find_path("/SYSTEM/FMCLIP.TMP") >= 0 ||
        vfs_find_path("/SYSTEM/FMCLIPDIR") >= 0 ||
        vfs_find_path("/FMCLIP.TMP") >= 0) return 0;

    int old_directory = files_directory;
    int old_selected = files_selected;
    int old_preview = files_preview;
    int old_mode = files_mode;
    int old_scroll = files_scroll;
    int old_clipboard_node = files_clipboard_node;
    int old_clipboard_parent = files_clipboard_parent;
    int old_clipboard_move = files_clipboard_move;
    const char *old_status = files_status;
    char old_clipboard_name[VFS_NAME_MAX + 1u];
    for (size_t i = 0; i < sizeof(old_clipboard_name); ++i)
        old_clipboard_name[i] = files_clipboard_name[i];

    int source = vfs_create_file(system, "FMCLIP.TMP", expected);
    int destination = vfs_create_directory(system, "FMCLIPDIR");
    int passed = source >= 0 && destination >= 0;
    files_preview = -1;
    files_mode = 0;
    if (passed) {
        files_directory = system;
        size_t count = vfs_child_count(system);
        int selected_source = 0;
        for (size_t i = 0; i < count; ++i) {
            if (vfs_child_at(system, i) == source) {
                files_selected = (int)i;
                selected_source = 1;
                break;
            }
        }
        passed = selected_source;
        if (passed) files_copy_selected(0);
        passed = passed && files_clipboard_node == source;
    }
    if (passed) {
        files_directory = destination;
        files_selected = 0;
        files_paste_clipboard();
        int copied = vfs_find_path("/SYSTEM/FMCLIPDIR/FMCLIP.TMP");
        uint64_t copied_size = 0;
        uint8_t actual[sizeof(expected)];
        passed = copied >= 0 &&
            vfs_file_size(copied, &copied_size) &&
            copied_size == sizeof(expected) - 1u &&
            vfs_read_binary_file(copied, 0, actual, sizeof(actual)) ==
                sizeof(expected) - 1u;
        if (passed) {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) passed = 0;
        }
        if (passed) {
            files_selected = 0;
            files_copy_selected(1);
            passed = files_clipboard_node == copied;
        }
    }
    if (passed) {
        files_directory = 0;
        files_selected = 0;
        files_paste_clipboard();
        int moved = vfs_find_path("/FMCLIP.TMP");
        uint64_t moved_size = 0;
        uint8_t actual[sizeof(expected)];
        passed = moved >= 0 &&
            vfs_find_path("/SYSTEM/FMCLIPDIR/FMCLIP.TMP") < 0 &&
            vfs_file_size(moved, &moved_size) &&
            moved_size == sizeof(expected) - 1u &&
            vfs_read_binary_file(moved, 0, actual, sizeof(actual)) ==
                sizeof(expected) - 1u;
        if (passed) {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) passed = 0;
        }
    }

    int moved_file = vfs_find_path("/FMCLIP.TMP");
    if (moved_file >= 0) (void)vfs_delete(moved_file);
    int copied_file = vfs_find_path("/SYSTEM/FMCLIPDIR/FMCLIP.TMP");
    if (copied_file >= 0) (void)vfs_delete(copied_file);
    int source_file = vfs_find_path("/SYSTEM/FMCLIP.TMP");
    if (source_file >= 0) (void)vfs_delete(source_file);
    int destination_directory = vfs_find_path("/SYSTEM/FMCLIPDIR");
    if (destination_directory >= 0) (void)vfs_delete(destination_directory);

    files_directory = old_directory;
    files_selected = old_selected;
    files_preview = old_preview;
    files_mode = old_mode;
    files_scroll = old_scroll;
    files_clipboard_node = old_clipboard_node;
    files_clipboard_parent = old_clipboard_parent;
    files_clipboard_move = old_clipboard_move;
    files_status = old_status;
    for (size_t i = 0; i < sizeof(old_clipboard_name); ++i)
        files_clipboard_name[i] = old_clipboard_name[i];

    boot_diag(passed ? "EDITEK FILE MANAGER CLIPBOARD TEST: PASS\r\n"
                     : "EDITEK FILE MANAGER CLIPBOARD TEST: FAIL\r\n");
    return passed;
}
#endif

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

static int apps_selected = 0;
static int apps_scroll_offset = 0;
static const char *apps_status = "SELECT AN APPLICATION AND PRESS ENTER";
static int apps_uninstall_confirm;
#ifdef EDITEK_QEMU_STORAGE_TEST
static editek_process_t *apps_last_started_process;
#endif

static int app_text_equal(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}
static int package_extension_edp(const char *name) {
    size_t length = 0;
    while (name[length] && length < FAT32_NAME_MAX) ++length;
    if (length < 4u || name[length - 4u] != '.') return 0;
    char e = name[length - 3u], d = name[length - 2u], p = name[length - 1u];
    return (e == 'E' || e == 'e') && (d == 'D' || d == 'd') &&
           (p == 'P' || p == 'p');
}
static void scan_external_packages(void) {
    external_package_count = 0;
    apps_selected = 0;
    apps_scroll_offset = 0;
#ifdef EDITEK_QEMU_STORAGE_TEST
    boot_diag("EDITEK APP SCAN: START\r\n");
    if (!storage_partition_count)
        boot_diag("EDITEK APP SCAN: NO PARTITIONS\r\n");
#endif
    for (size_t partition = 0;
         partition < storage_partition_count &&
         external_package_count < EDITEK_MAX_EXTERNAL_PACKAGES;
         ++partition) {
        fat32_fs_t filesystem = {0};
        if (!fat32_mount(&filesystem, &storage_partitions[partition].device)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
            boot_diag("EDITEK APP SCAN: FAT32 MOUNT FAIL\r\n");
#endif
            continue;
        }
#ifdef EDITEK_QEMU_STORAGE_TEST
        boot_diag("EDITEK APP SCAN: FAT32 MOUNT PASS\r\n");
#endif
        fat32_dirent_t entries[64];
        size_t count = 0;
        if (!fat32_list_root(&filesystem, entries, 64u, &count)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
            boot_diag("EDITEK APP SCAN: ROOT LIST FAIL\r\n");
#endif
            continue;
        }
#ifdef EDITEK_QEMU_STORAGE_TEST
        boot_diag("EDITEK APP SCAN: ROOT LIST PASS\r\n");
#endif
        for (size_t i = 0; i < count &&
             external_package_count < EDITEK_MAX_EXTERNAL_PACKAGES; ++i) {
            if ((entries[i].attributes & 0x10u) ||
                !package_extension_edp(entries[i].name))
                continue;
#ifdef EDITEK_QEMU_STORAGE_TEST
            boot_diag("EDITEK APP SCAN: EDP FILE FOUND\r\n");
#endif
            external_packages[external_package_count].partition_index =
                partition;
            external_packages[external_package_count].file = entries[i];
            ++external_package_count;
        }
    }
#ifdef EDITEK_QEMU_STORAGE_TEST
    boot_diag(external_package_count
                  ? "EDITEK APP SCAN: PACKAGES DISCOVERED\r\n"
                  : "EDITEK APP SCAN: NO EDP FILES\r\n");
#endif
    apps_status = external_package_count
        ? "SELECT A PACKAGE AND PRESS ENTER TO INSTALL"
        : "NO .EDP PACKAGES FOUND ON FAT32 ROOT DIRECTORIES";
}
static void applications_install_selected(void) {
    if (apps_selected < 0 ||
        (size_t)apps_selected >= external_package_count) {
        apps_status = "NO PACKAGE SELECTED";
        return;
    }
    external_package_t *package = &external_packages[apps_selected];
    if (package->partition_index >= storage_partition_count) {
        apps_status = "PACKAGE SOURCE PARTITION IS UNAVAILABLE";
        return;
    }
    fat32_fs_t filesystem = {0};
    if (!fat32_mount(&filesystem,
                     &storage_partitions[package->partition_index].device)) {
        apps_status = "FAT32 PACKAGE SOURCE COULD NOT BE MOUNTED";
        return;
    }
    editek_package_install_result_t installed;
    int updated = editek_package_update_from_fat32(
        &filesystem, &package->file, &installed);
    if (!updated &&
        !editek_package_install_from_fat32(&filesystem, &package->file,
                                           &installed)) {
        apps_status = "PACKAGE INSTALL OR UPDATE FAILED";
        return;
    }
    block_device_t *target = editekfs_get_device();
    if (!target) {
        apps_status = "PACKAGE INSTALLED BUT STORAGE REFRESH FAILED";
        return;
    }
    vfs_init();
    files_clipboard_node = -1;
    files_clipboard_parent = -1;
    if (!vfs_attach_storage(target)) {
        disk_vfs_ready = 0;
        apps_status = "PACKAGE INSTALLED BUT VFS REFRESH FAILED";
        return;
    }
    disk_vfs_ready = 1;
                settings_load();
    files_directory = 0;
    files_selected = 0;
    files_scroll = 0;
    files_preview = -1;
    apps_selected = 0;
    apps_scroll_offset = 0;
    apps_import_mode = 0;
    apps_uninstall_confirm = 0;
    apps_status = updated ? "PACKAGE UPDATED SUCCESSFULLY"
                             : "PACKAGE INSTALLED SUCCESSFULLY";
}

static int applications_vfs_directory(void) {
    size_t count = vfs_child_count(0);
    for (size_t i = 0; i < count; ++i) {
        int node = vfs_child_at(0, i);
        const vfs_node_t *entry = vfs_get(node);
        if (entry && entry->type == VFS_DIRECTORY &&
            app_text_equal(entry->name, "APPLICATIONS"))
            return node;
    }
    return -1;
}
static int applications_selected_node(void) {
    int directory = applications_vfs_directory();
    if (directory < 0) return -1;
    size_t count = vfs_child_count(directory);
    if (!count) return -1;
    if (apps_selected < 0) apps_selected = 0;
    if ((size_t)apps_selected >= count) apps_selected = (int)count - 1;
    if (apps_selected < apps_scroll_offset) apps_scroll_offset = apps_selected;
    if (apps_selected >= apps_scroll_offset + 5)
        apps_scroll_offset = apps_selected - 4;
    return vfs_child_at(directory, (size_t)apps_selected);
}
static void applications_move_selection(int direction) {
    apps_uninstall_confirm = 0;
    if (apps_import_mode) {
        if (!external_package_count) {
            apps_selected = 0;
            apps_scroll_offset = 0;
            return;
        }
        if (direction < 0) {
            if (apps_selected > 0) --apps_selected;
            else apps_selected = (int)external_package_count - 1;
        } else {
            apps_selected = (apps_selected + 1) %
                            (int)external_package_count;
        }
        if (apps_selected < apps_scroll_offset)
            apps_scroll_offset = apps_selected;
        if (apps_selected >= apps_scroll_offset + 5)
            apps_scroll_offset = apps_selected - 4;
        return;
    }
    int directory = applications_vfs_directory();
    if (directory < 0) { apps_selected = 0; apps_scroll_offset = 0; return; }
    size_t count = vfs_child_count(directory);
    if (!count) { apps_selected = 0; apps_scroll_offset = 0; return; }
    if (direction < 0) {
        if (apps_selected > 0) --apps_selected;
        else apps_selected = (int)count - 1;
    } else {
        apps_selected = (apps_selected + 1) % (int)count;
    }
    if (apps_selected < apps_scroll_offset) apps_scroll_offset = apps_selected;
    if (apps_selected >= apps_scroll_offset + 5)
        apps_scroll_offset = apps_selected - 4;
}
static void applications_launch_selected(void) {
    apps_uninstall_confirm = 0;
#ifdef EDITEK_QEMU_STORAGE_TEST
    apps_last_started_process = 0;
#endif
    if (apps_import_mode) {
        applications_install_selected();
        return;
    }
    int node = applications_selected_node();
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_DIRECTORY) {
        apps_status = "SELECT AN INSTALLED APPLICATION FOLDER";
        return;
    }
    editek_process_t *process = 0;
    if (editek_package_start(entry->name, &kernel_process_manager,
                             &kernel_thread_manager, &process)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
        apps_last_started_process = process;
#endif
        apps_status = "APPLICATION STARTED";
    } else {
        apps_status = "APPLICATION COULD NOT START";
    }
}

#ifdef EDITEK_QEMU_STORAGE_TEST
static editek_process_t *qemu_launch_notepad_from_app_manager(void) {
    int directory = applications_vfs_directory();
    if (directory < 0) return 0;
    size_t count = vfs_child_count(directory);
    for (size_t i = 0; i < count; ++i) {
        int node = vfs_child_at(directory, i);
        const vfs_node_t *entry = vfs_get(node);
        if (!entry || entry->type != VFS_DIRECTORY ||
            !qemu_string_equal(entry->name, "notepad"))
            continue;
        apps_selected = (int)i;
        apps_import_mode = 0;
        applications_launch_selected();
        if (apps_last_started_process &&
            qemu_string_equal(apps_status, "APPLICATION STARTED")) {
            boot_diag("EDITEK APPLICATION MANAGER: NOTEPAD LAUNCH PASS\r\n");
            return apps_last_started_process;
        }
        return 0;
    }
    return 0;
}
#endif

#ifdef EDITEK_QEMU_STORAGE_TEST
static int qemu_install_notepad_from_external_fat32(void) {
    scan_external_packages();
    if (!external_package_count) {
        boot_diag("EDITEK APP IMPORT: NO EXTERNAL PACKAGES\r\n");
        return 0;
    }
    for (size_t i = 0; i < external_package_count; ++i) {
        if (!qemu_string_equal(external_packages[i].file.name,
                               "NOTEPAD.EDP"))
            continue;
        boot_diag("EDITEK APP IMPORT: NOTEPAD FILE MATCH\r\n");
        apps_selected = (int)i;
        apps_import_mode = 1;
        applications_install_selected();
        if (qemu_string_equal(apps_status,
                              "PACKAGE INSTALLED SUCCESSFULLY")) {
            boot_diag("EDITEK APPLICATION MANAGER: PACKAGE IMPORT PASS\r\n");
            return 1;
        }
        boot_diag("EDITEK APP IMPORT: INSTALL STATUS: ");
        boot_diag(apps_status);
        boot_diag("\r\n");
        return 0;
    }
    boot_diag("EDITEK APP IMPORT: NOTEPAD FILE NAME NOT FOUND\r\n");
    return 0;
}
#endif

static void applications_uninstall_selected(void) {
    int node = applications_selected_node();
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_DIRECTORY) {
        apps_status = "SELECT AN INSTALLED APPLICATION";
        apps_uninstall_confirm = 0;
        return;
    }
    char app_id[VFS_NAME_MAX + 1u];
    size_t length = 0;
    while (length < VFS_NAME_MAX && entry->name[length]) {
        app_id[length] = entry->name[length];
        ++length;
    }
    app_id[length] = 0;
    if (!editek_package_uninstall(app_id)) {
        apps_status = "APPLICATION UNINSTALL FAILED";
        apps_uninstall_confirm = 0;
        return;
    }
    apps_uninstall_confirm = 0;
    apps_status = "APPLICATION REMOVED; PRIVATE DATA PRESERVED";
    int directory = applications_vfs_directory();
    size_t count = directory >= 0 ? vfs_child_count(directory) : 0;
    if (!count) {
        apps_selected = 0;
        apps_scroll_offset = 0;
    } else {
        if ((size_t)apps_selected >= count) apps_selected = (int)count - 1;
        if (apps_scroll_offset > apps_selected)
            apps_scroll_offset = apps_selected;
    }
}

static void applications_manifest_labels(const vfs_node_t *entry,
                                         char *label, size_t label_size,
                                         char *version, size_t version_size) {
    if (!label || !label_size || !version || !version_size) return;
    const char *fallback = entry ? entry->name : "UNKNOWN";
    size_t n = 0;
    while (fallback[n] && n + 1u < label_size) {
        label[n] = fallback[n];
        ++n;
    }
    label[n] = 0;
    version[0] = 0;
    if (!entry || entry->type != VFS_DIRECTORY) return;

    editek_package_manifest_t manifest;
    if (!editek_package_get_manifest(entry->name, &manifest)) {
        const char *kind = "APP";
        for (n = 0; kind[n] && n + 1u < version_size; ++n)
            version[n] = kind[n];
        version[n] = 0;
        return;
    }
    n = 0;
    while (manifest.display_name[n] && n + 1u < label_size) {
        label[n] = manifest.display_name[n];
        ++n;
    }
    label[n] = 0;
    n = 0;
    while (manifest.version[n] && n + 1u < version_size) {
        version[n] = manifest.version[n];
        ++n;
    }
    version[n] = 0;
}


static int task_selected = 0;
static int task_scroll_offset = 0;
static int task_exit_confirm;
static const char *task_status = "UP DOWN SELECT  E REQUEST EXIT";

static size_t task_process_count(void) {
    size_t count = 0;
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i)
        if (kernel_process_manager.processes[i].state != EDI_PROCESS_UNUSED)
            ++count;
    return count;
}

static editek_process_t *task_process_at(size_t index) {
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i) {
        editek_process_t *process = &kernel_process_manager.processes[i];
        if (process->state == EDI_PROCESS_UNUSED) continue;
        if (!index) return process;
        --index;
    }
    return 0;
}

static void task_move_selection(int direction) {
    task_exit_confirm = 0;
    task_status = "UP DOWN SELECT  E REQUEST EXIT";
    size_t count = task_process_count();
    if (!count) {
        task_selected = 0;
        task_scroll_offset = 0;
        return;
    }
    if (direction < 0)
        task_selected = task_selected > 0 ? task_selected - 1 : (int)count - 1;
    else
        task_selected = (task_selected + 1) % (int)count;
    if (task_selected < task_scroll_offset)
        task_scroll_offset = task_selected;
    if (task_selected >= task_scroll_offset + 4)
        task_scroll_offset = task_selected - 3;
}

static const char *task_state_name(const editek_process_t *process) {
    if (!process) return "UNKNOWN";
    if (process->termination_requested) return "STOPPING";
    switch (process->state) {
        case EDI_PROCESS_CREATED: return "CREATED";
        case EDI_PROCESS_READY: return "READY";
        case EDI_PROCESS_RUNNING: return "RUNNING";
        case EDI_PROCESS_BLOCKED: return "BLOCKED";
        case EDI_PROCESS_EXITED: return "EXITED";
        default: return "UNKNOWN";
    }
}

static void task_request_exit_selected(void) {
    editek_process_t *process =
        task_process_count() ? task_process_at((size_t)task_selected) : 0;
    if (!process) {
        task_status = "NO APPLICATION SELECTED";
        return;
    }
    if (!editek_process_request_exit(process, -1)) {
        task_status = "EXIT REQUEST FAILED";
        return;
    }
    task_status = "EXIT REQUESTED - WAITING FOR NEXT SYSCALL";
}

static void task_format_number(uint64_t value, char *out, size_t capacity) {
    if (!out || !capacity) return;
    char reversed[20];
    size_t length = 0;
    do {
        reversed[length++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && length < sizeof(reversed));
    size_t output = 0;
    while (length && output + 1u < capacity)
        out[output++] = reversed[--length];
    out[output] = 0;
}

static int app_window_x = -1;
static int app_window_y = -1;
static int app_window_width = -1;
static int app_window_height = -1;

static void draw_app_window(struct limine_framebuffer *fb,int app) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4,w=fb->width,h=fb->height;
    uint64_t default_ww=w<520?w-20:500, default_wh=h<360?h-20:300;
    if(default_ww<100) default_ww=w; if(default_wh<80) default_wh=h;
    if(app_window_width<0) app_window_width=(int)default_ww;
    if(app_window_height<0) app_window_height=(int)default_wh;
    int min_ww=w<280?(int)w:260, min_wh=h<200?(int)h:180;
    int max_ww=(int)w, max_wh=(int)h;
    if(app_window_width<min_ww) app_window_width=min_ww;
    if(app_window_height<min_wh) app_window_height=min_wh;
    if(app_window_width>max_ww) app_window_width=max_ww;
    if(app_window_height>max_wh) app_window_height=max_wh;
    uint64_t ww=(uint64_t)app_window_width, wh=(uint64_t)app_window_height;
    if (app_window_x < 0 || app_window_y < 0) {
        app_window_x = (int)((w-ww)/2);
        app_window_y = (int)((h-wh)/2);
    }
    int max_x = w > ww ? (int)(w-ww) : 0;
    int max_y = h > wh ? (int)(h-wh) : 0;
    if (app_window_x > max_x) app_window_x = max_x;
    if (app_window_y > max_y) app_window_y = max_y;
    int x=app_window_x, y=app_window_y;
    uint32_t panel=rgb(fb,24,39,62), edge=rgb(fb,55,78,108);
    uint32_t blue=desktop_accent(fb), white=rgb(fb,245,248,252);
    uint32_t muted=rgb(fb,155,177,204), pale=rgb(fb,34,54,82);
    rect(p,pitch,w,h,x+4,y+6,ww,wh,rgb(fb,5,12,25));
    rect(p,pitch,w,h,x,y,ww,wh,edge);
    rect(p,pitch,w,h,x+2,y+2,ww-4,wh-4,panel);
    rect(p,pitch,w,h,x+2,y+2,ww-4,32,blue);
    draw_text(fb,x+14,y+13,app==1?"FILES":(app==2?"SETTINGS":(app==3?"ABOUT":(app==4?"DIAGNOSTICS":(app==5?"INSTALLER":(app==7?"TASK MANAGER":"APPLICATIONS"))))),white,1);
    rect(p,pitch,w,h,x+(int)ww-28,y+10,14,14,rgb(fb,180,55,65));
    rect(p,pitch,w,h,x+(int)ww-24,y+16,6,2,white);
    rect(p,pitch,w,h,x+(int)ww-12,y+(int)wh-12,8,8,muted);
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
                draw_text(fb,x+20,y+(int)wh-48,"UP DOWN ENTER BACKSPACE E EDIT F8 COPY F9 CUT F10 PASTE",muted,1);
                draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
            }
        }
    } else if(app==2) {
        static const char *const wallpaper_names[3] = {
            "DEEP BLUE", "PURPLE NIGHT", "FOREST GREEN"
        };
        uint32_t swatches[3] = {
            rgb(fb, 35, 126, 235),
            rgb(fb, 150, 94, 238),
            rgb(fb, 35, 166, 122)
        };
        draw_text(fb,x+20,y+58,"SYSTEM SETTINGS",white,2);
        draw_text(fb,x+20,y+92,"DESKTOP WALLPAPER",muted,1);
        if (settings_selected >= 3u) settings_selected = 0u;
        for (unsigned option = 0; option < 3u; ++option) {
            int row_y = y + 112 + (int)option * 38;
            if (option == settings_selected)
                rect(p,pitch,w,h,x+18,row_y-4,ww-36,30,pale);
            rect(p,pitch,w,h,x+28,row_y,18,18,swatches[option]);
            draw_text(fb,x+58,row_y+5,wallpaper_names[option],
                      option == settings_selected ? white : muted,1);
            if (option == desktop_wallpaper)
                draw_text(fb,x+(int)ww-112,row_y+5,"APPLIED",white,1);
        }
        draw_text(fb,x+20,y+(int)wh-48,settings_status,muted,1);
        draw_text(fb,x+20,y+(int)wh-30,"UP DOWN SELECT  ENTER APPLY",muted,1);
    } else if(app==3) {
        draw_text(fb,x+20,y+58,"EDITEK OPERATING SYSTEM",white,2);
        draw_text(fb,x+20,y+104,"INDEPENDENT X86-64 OS PROJECT",muted,1);
        draw_text(fb,x+20,y+140,"GRAPHICAL SHELL PROTOTYPE",muted,1);
        draw_text(fb,x+20,y+176,"VERSION 0.1 DEVELOPMENT BUILD",muted,1);
    } else if(app==6) {
        if (apps_import_mode) {
            draw_text(fb,x+20,y+52,"INSTALL .EDP PACKAGES",white,1);
            if (!external_package_count)
                draw_text(fb,x+20,y+100,"NO FAT32 PACKAGES FOUND",muted,1);
            if (apps_selected < 0) apps_selected = 0;
            if ((size_t)apps_selected >= external_package_count &&
                external_package_count)
                apps_selected = (int)external_package_count - 1;
            if (apps_selected < apps_scroll_offset)
                apps_scroll_offset = apps_selected;
            if (apps_selected >= apps_scroll_offset + 5)
                apps_scroll_offset = apps_selected - 4;
            for (size_t row = 0; row < 5 &&
                 (size_t)(apps_scroll_offset + (int)row) <
                    external_package_count; ++row) {
                int index = apps_scroll_offset + (int)row;
                int row_y = y+96+(int)row*30;
                if (index == apps_selected)
                    rect(p,pitch,w,h,x+18,row_y-3,ww-36,26,pale);
                draw_text(fb,x+30,row_y,
                          external_packages[index].file.name,
                          index == apps_selected ? white : muted,1);
                draw_text(fb,x+(int)ww-92,row_y,"FAT32",muted,1);
            }
            draw_text(fb,x+20,y+(int)wh-48,"UP DOWN  ENTER INSTALL  F6 APPS",muted,1);
        } else {
            draw_text(fb,x+20,y+52,"INSTALLED APPLICATIONS",white,1);
            int directory = applications_vfs_directory();
            if (directory < 0) {
                draw_text(fb,x+20,y+92,"APPLICATIONS FOLDER NOT FOUND",muted,1);
            } else {
                size_t count = vfs_child_count(directory);
                if (!count) draw_text(fb,x+20,y+100,"NO INSTALLED APPLICATIONS",muted,1);
                if (apps_selected < 0) apps_selected = 0;
                if ((size_t)apps_selected >= count && count)
                    apps_selected = (int)count - 1;
                if (apps_selected < apps_scroll_offset)
                    apps_scroll_offset = apps_selected;
                if (apps_selected >= apps_scroll_offset + 5)
                    apps_scroll_offset = apps_selected - 4;
                for (size_t row = 0; row < 5 &&
                     (size_t)(apps_scroll_offset + (int)row) < count; ++row) {
                    int index = apps_scroll_offset + (int)row;
                    int node = vfs_child_at(directory, (size_t)index);
                    const vfs_node_t *entry = vfs_get(node);
                    int row_y = y+96+(int)row*30;
                    if (index == apps_selected)
                        rect(p,pitch,w,h,x+18,row_y-3,ww-36,26,pale);
                    char label[EDI_PACKAGE_DISPLAY_NAME_MAX + 1u];
                    char version[EDI_PACKAGE_VERSION_TEXT_MAX + 1u];
                    applications_manifest_labels(entry, label, sizeof(label),
                                                 version, sizeof(version));
                    draw_text(fb,x+30,row_y,label,
                              index == apps_selected ? white : muted,1);
                    draw_text(fb,x+(int)ww-92,row_y,version,muted,1);
                }
            }
            if (apps_uninstall_confirm) {
                draw_text(fb,x+20,y+(int)wh-70,"REMOVE APPLICATION? DATA WILL BE KEPT",white,1);
                draw_text(fb,x+20,y+(int)wh-48,"ENTER CONFIRM  ESC CANCEL",muted,1);
            } else {
                draw_text(fb,x+20,y+(int)wh-48,"UP DOWN ENTER LAUNCH  D REMOVE  F7 IMPORT",muted,1);
            }
        }
        draw_text(fb,x+20,y+(int)wh-28,apps_status,muted,1);
    } else if(app==7) {
        draw_text(fb,x+20,y+52,"RUNNING APPLICATION PROCESSES",white,1);
        draw_text(fb,x+28,y+80,"PID",muted,1);
        draw_text(fb,x+88,y+80,"APPLICATION",muted,1);
        draw_text(fb,x+300,y+80,"STATE",muted,1);
        draw_text(fb,x+(int)ww-92,y+80,"HEAP KB",muted,1);
        size_t count = task_process_count();
        if (!count) {
            draw_text(fb,x+24,y+120,"NO APPLICATION PROCESSES",muted,1);
            task_selected = 0;
            task_scroll_offset = 0;
        } else {
            if (task_selected < 0) task_selected = 0;
            if ((size_t)task_selected >= count) task_selected = (int)count - 1;
            if (task_selected < task_scroll_offset)
                task_scroll_offset = task_selected;
            if (task_selected >= task_scroll_offset + 5)
                task_scroll_offset = task_selected - 4;
            for (size_t row = 0; row < 4; ++row) {
                size_t index = (size_t)(task_scroll_offset + (int)row);
                if (index >= count) break;
                editek_process_t *process = task_process_at(index);
                if (!process) continue;
                int row_y = y+96+(int)row*14;
                if ((int)index == task_selected)
                    rect(p,pitch,w,h,x+18,row_y-3,ww-36,22,pale);
                char pid_text[12];
                char heap_text[12];
                uint64_t heap_bytes = process->user_heap_break >=
                    process->user_heap_base
                    ? process->user_heap_break - process->user_heap_base : 0;
                task_format_number(process->pid, pid_text, sizeof(pid_text));
                task_format_number(heap_bytes / 1024u, heap_text,
                                   sizeof(heap_text));
                draw_text(fb,x+28,row_y,pid_text,
                          (int)index == task_selected ? white : muted,1);
                draw_text(fb,x+88,row_y,process->name,
                          (int)index == task_selected ? white : muted,1);
                draw_text(fb,x+300,row_y,task_state_name(process),
                          muted,1);
                draw_text(fb,x+(int)ww-92,row_y,heap_text,muted,1);
            }
            editek_process_t *selected =
                task_process_at((size_t)task_selected);
            if (selected && wh >= 270u) {
                draw_text(fb,x+20,y+214,"SELECTED PROCESS",muted,1);
                draw_text(fb,x+20,y+232,selected->name,white,1);
                draw_text(fb,x+20,y+250,"DATA ROOT",muted,1);
                draw_text(fb,x+104,y+250,selected->app_data_root,muted,1);
            }
        }
        draw_text(fb,x+20,y+(int)wh-28,task_status,muted,1);
    } else if(app==5) {
        draw_text(fb,x+20,y+52,"EDITEK OS INSTALLER",white,1);
        if (disk_vfs_ready) {
            draw_text(fb,x+20,y+92,"EDITEK VOLUME ALREADY MOUNTED",muted,1);
            draw_text(fb,x+20,y+126,"FILES ARE USING DISK STORAGE",muted,1);
        } else if (!storage_partition_count) {
            draw_text(fb,x+20,y+92,"NO SUPPORTED PARTITIONS FOUND",muted,1);
            draw_text(fb,x+20,y+126,"CHECK DISK CONNECTION AND DRIVER",muted,1);
        } else if (installer_confirm) {
            draw_text(fb,x+20,y+82,"WARNING: PARTITION WILL BE ERASED",white,1);
            draw_text(fb,x+20,y+112,"TARGET PARTITION",muted,1);
            draw_text(fb,x+20,y+136,"PARTITION",white,2);
            draw_text(fb,x+20,y+172,"ENTER CONFIRM  ESC CANCEL",muted,1);
        } else {
            draw_text(fb,x+20,y+82,"SELECT TARGET PARTITION",muted,1);
            size_t visible = storage_partition_count < 5 ? storage_partition_count : 5;
            for (size_t i=0; i<visible; ++i) {
                int row_y=y+112+(int)i*28;
                if ((int)i==installer_selected)
                    rect(p,pitch,w,h,x+16,row_y-3,ww-32,24,pale);
                draw_text(fb,x+28,row_y,"PARTITION",i==installer_selected?white:muted,1);
                char number[3] = {(char)('0'+(i+1)/10),(char)('0'+(i+1)%10),0};
                draw_text(fb,x+104,row_y,number,i==installer_selected?white:muted,1);
                if (storage_partition_types[i]==0xEEu)
                    draw_text(fb,x+(int)ww-110,row_y,"GPT",muted,1);
                else
                    draw_text(fb,x+(int)ww-110,row_y,"MBR",muted,1);
            }
            draw_text(fb,x+20,y+(int)wh-48,"UP DOWN  ENTER SELECT",muted,1);
        }
        draw_text(fb,x+20,y+(int)wh-28,installer_status,muted,1);
    } else {
        draw_text(fb,x+20,y+52,"RECENT BOOT EVENTS",white,1);
        draw_text(fb,x+20,y+70,"VOLATILE LOG - CLEARED ON REBOOT",muted,1);
        unsigned first = diag_log_count > 8 ? diag_log_count - 8 : 0;
        for (unsigned i=first; i<diag_log_count; ++i)
            draw_text(fb,x+20,y+94+(int)(i-first)*22,diag_line_at(i),muted,1);
        draw_text(fb,x+20,y+(int)wh-28,"F4 OPENS THIS VIEW  ESC CLOSES",white,1);
    }
}
static void draw_user_windows(struct limine_framebuffer *fb) {
    volatile uint32_t *pixels = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4u;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        editek_window_snapshot_t window;
        if (!editek_window_get_snapshot(i, &window) || window.minimized) continue;
        uint64_t frame_width = (uint64_t)window.width + 16u;
        uint64_t frame_height = (uint64_t)window.height + 42u;
        int x = window.x;
        int y = window.y;
        if (frame_width < fb->width &&
            (uint64_t)x + frame_width > fb->width)
            x = (int)(fb->width - frame_width);
        if (frame_height < fb->height &&
            (uint64_t)y + frame_height > fb->height)
            y = (int)(fb->height - frame_height);
        if (x < 0) x = 0;
        if (y < 0) y = 0;

        rect(pixels, pitch, fb->width, fb->height, x + 5, y + 6,
             frame_width, frame_height, rgb(fb, 4, 9, 18));
        rect(pixels, pitch, fb->width, fb->height, x, y,
             frame_width, frame_height, rgb(fb, 86, 112, 145));
        rect(pixels, pitch, fb->width, fb->height, x + 1, y + 1,
             frame_width - 2u, frame_height - 2u,
             rgb(fb, 22, 36, 57));
        rect(pixels, pitch, fb->width, fb->height, x + 2, y + 2,
             frame_width - 4u, 28u, rgb(fb, 35, 108, 190));
        draw_text(fb, x + 10, y + 10, window.title,
                  rgb(fb, 248, 250, 255), 1);
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 72, y + 7, 16, 16,
             rgb(fb, 74, 91, 112));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 68, y + 14, 8, 2,
             rgb(fb, 235, 240, 248));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 48, y + 7, 16, 16,
             rgb(fb, 74, 91, 112));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 44, y + 11, 8, 8,
             rgb(fb, 235, 240, 248));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 24, y + 7, 16, 16,
             rgb(fb, 190, 55, 66));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 20, y + 14, 8, 2,
             rgb(fb, 255, 255, 255));
        rect(pixels, pitch, fb->width, fb->height, x + 8, y + 34,
             window.width, window.height, rgb(fb, 24, 36, 56));

        for (uint32_t row = 0; row < window.height; ++row) {
            uint64_t screen_y = (uint64_t)y + 34u + row;
            if (screen_y >= fb->height) break;
            for (uint32_t col = 0; col < window.width; ++col) {
                uint64_t screen_x = (uint64_t)x + 8u + col;
                if (screen_x >= fb->width) break;
                uint32_t color = window.pixels[(size_t)row *
                                                window.width + col];
                pixels[screen_y * pitch + screen_x] =
                    rgb(fb, (uint8_t)(color >> 16),
                        (uint8_t)(color >> 8), (uint8_t)color);
            }
        }
    }
}

static void draw_user_window_taskbar(struct limine_framebuffer *fb) {
    uint32_t bar_height = fb->height < 300u ? 28u : 44u;
    int bar_top = (int)(fb->height - bar_height);
    int index = 0;
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        editek_window_snapshot_t window;
        if (!editek_window_get_snapshot(i, &window)) break;
        int left = 360 + index * 116;
        if (left + 110 > (int)fb->width - 90) break;
        uint32_t color = window.handle == editek_window_focused_handle()
            ? rgb(fb, 45, 93, 150) : rgb(fb, 34, 54, 82);
        rect((volatile uint32_t *)fb->address, fb->pitch / 4u,
             fb->width, fb->height, left, bar_top + 7, 110,
             bar_height - 14u, color);
        char label[17];
        size_t label_length = 0;
        while (label_length < sizeof(label) - 1u &&
               window.title[label_length]) {
            label[label_length] = window.title[label_length];
            ++label_length;
        }
        label[label_length] = 0;
        draw_text(fb, left + 7, bar_top + (int)(bar_height / 2u) - 3,
                  label, rgb(fb, 245, 248, 252), 1);
        if (window.minimized)
            rect((volatile uint32_t *)fb->address, fb->pitch / 4u,
                 fb->width, fb->height, left + 8, bar_top + (int)bar_height - 10,
                 14, 2, rgb(fb, 130, 157, 190));
        ++index;
    }
}

static void redraw(struct limine_framebuffer *fb,int menu_open,int app,int mx,int my) {
    desktop(fb);
    if(app) draw_app_window(fb,app);
    draw_user_windows(fb);
    draw_user_window_taskbar(fb);
    if(menu_open) draw_start_menu(fb);
    draw_cursor(fb,mx,my);
}
static void desktop(struct limine_framebuffer *fb) {
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    uint32_t navy = desktop_wallpaper == 1u
        ? rgb(fb, 24, 12, 42) : (desktop_wallpaper == 2u
        ? rgb(fb, 7, 35, 30) : rgb(fb, 10, 22, 43));
    uint32_t blue = desktop_accent(fb);
    uint32_t panel = rgb(fb, 24, 39, 62);
    uint32_t panel2 = rgb(fb, 34, 54, 82);
    uint32_t white = rgb(fb, 245, 248, 252);
    uint32_t muted = rgb(fb, 130, 157, 190);
    uint32_t motif_a = desktop_wallpaper == 1u
        ? rgb(fb, 45, 20, 78) : (desktop_wallpaper == 2u
        ? rgb(fb, 10, 55, 42) : rgb(fb, 13, 39, 70));
    uint32_t motif_b = desktop_wallpaper == 1u
        ? rgb(fb, 56, 24, 95) : (desktop_wallpaper == 2u
        ? rgb(fb, 15, 72, 54) : rgb(fb, 17, 51, 88));
    uint32_t motif_c = desktop_wallpaper == 1u
        ? rgb(fb, 32, 14, 64) : (desktop_wallpaper == 2u
        ? rgb(fb, 8, 43, 35) : rgb(fb, 12, 31, 57));

    rect(p,pitch,w,h,0,0,w,h,navy);

    /* Soft geometric wallpaper motif changes with the selected appearance. */
    rect(p,pitch,w,h,(int64_t)(w*2/3),(int64_t)(h/8),w/3,h/2,motif_a);
    rect(p,pitch,w,h,(int64_t)(w*3/4),(int64_t)(h/5),w/4,h/3,motif_b);
    rect(p,pitch,w,h,(int64_t)(w/2),(int64_t)(h/3),w/3,h/3,motif_c);

    draw_text(fb, (int)(w/2)-105, 24, "EDITEK OS", white, 2);
    /* Desktop shortcuts: clickable launch targets. */
    draw_text(fb, 24, 22, "EDITEK OS", white, 2);
    /* Files */
    rect(p,pitch,w,h,24,58,42,42,blue);
    rect(p,pitch,w,h,33,68,24,4,white);
    rect(p,pitch,w,h,33,77,24,4,white);
    rect(p,pitch,w,h,33,86,17,4,white);
    draw_text(fb, 20, 108, "FILES", white, 1);
    /* Settings */
    rect(p,pitch,w,h,24,150,42,42,rgb(fb,24,166,126));
    rect(p,pitch,w,h,33,160,24,5,white);
    rect(p,pitch,w,h,33,170,24,5,white);
    rect(p,pitch,w,h,33,180,24,5,white);
    draw_text(fb, 20, 200, "SETTINGS", white, 1);
    /* About */
    rect(p,pitch,w,h,24,242,42,42,rgb(fb,221,155,55));
    rect(p,pitch,w,h,43,251,5,22,white);
    rect(p,pitch,w,h,43,277,5,5,white);
    draw_text(fb, 20, 292, "ABOUT", white, 1);

    draw_text(fb, 12, (int)h-30, "EDITEK", white, 1);
    /* Bottom taskbar with Start, pinned apps, and system label. */
    uint64_t barh = h < 300 ? 28 : 44;
    int64_t by = (int64_t)(h-barh);
    rect(p,pitch,w,h,0,by,w,barh,rgb(fb,18,29,47));
    rect(p,pitch,w,h,0,by,w,1,rgb(fb,55,78,108));
    rect(p,pitch,w,h,10,by+7,62,barh-14,blue);
    draw_text(fb,19,(int)by+(int)(barh/2)-3,"START",white,1);
    /* Pinned Files, Settings and About shortcuts. */
    rect(p,pitch,w,h,88,by+10,22,22,panel2);
    rect(p,pitch,w,h,93,by+15,12,3,white);
    rect(p,pitch,w,h,93,by+21,12,3,white);
    draw_text(fb,116,(int)by+(int)(barh/2)-3,"FILES",white,1);
    rect(p,pitch,w,h,174,by+10,22,22,rgb(fb,24,166,126));
    rect(p,pitch,w,h,179,by+15,12,3,white);
    rect(p,pitch,w,h,179,by+21,12,3,white);
    draw_text(fb,202,(int)by+(int)(barh/2)-3,"SETTINGS",white,1);
    rect(p,pitch,w,h,278,by+10,22,22,rgb(fb,221,155,55));
    draw_text(fb,306,(int)by+(int)(barh/2)-3,"ABOUT",white,1);
    draw_text(fb,(int)w-78,(int)by+(int)(barh/2)-3,"EDITEK",muted,1);
}

#ifdef EDITEK_QEMU_STORAGE_TEST
/* Writes only to LBA 100 of the disposable disk attached by the QEMU CI job. */
static int qemu_storage_selftest(block_device_t *device) {
    static uint8_t expected[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    static uint8_t actual[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    for (unsigned i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        expected[i] = (uint8_t)(i * 37u + 11u);
    boot_diag("EDITEK STORAGE TEST: WRITE BEGIN\r\n");
    if (!blockdev_write(device, 100, 1, expected)) {
        boot_diag("EDITEK STORAGE TEST: WRITE FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: WRITE COMPLETE\r\n");
    if (!blockdev_flush(device)) {
        boot_diag("EDITEK STORAGE TEST: FLUSH FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: FLUSH COMPLETE\r\n");
    if (!blockdev_read(device, 100, 1, actual)) {
        boot_diag("EDITEK STORAGE TEST: READ FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: READ COMPLETE\r\n");
    for (unsigned i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        if (actual[i] != expected[i]) return 0;
    return 1;
}

static int qemu_text_equal(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static void qemu_put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}
static void qemu_put_le64(uint8_t *p, uint64_t value) {
    qemu_put_le32(p, (uint32_t)value);
    qemu_put_le32(p + 4, (uint32_t)(value >> 32));
}
static uint32_t qemu_crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

/* CI creates and uses a GPT partition only on its disposable test disk. */
static int qemu_create_gpt_partition(block_device_t *disk) {
    uint8_t entries[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};
    uint8_t header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};
    uint8_t mbr[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};

    entries[0] = 0x7Fu;       /* non-empty partition type GUID */
    entries[16] = 0x31u;      /* unique partition GUID */
    qemu_put_le64(&entries[32], 2048u);
    qemu_put_le64(&entries[40], 6143u);

    for (size_t i = 0; i < 8; ++i) header[i] = "EFI PART"[i];
    qemu_put_le32(&header[8], 0x00010000u);
    qemu_put_le32(&header[12], 92u);
    qemu_put_le64(&header[24], 1u);
    qemu_put_le64(&header[32], disk->sector_count - 1u);
    qemu_put_le64(&header[40], 34u);
    qemu_put_le64(&header[48], disk->sector_count - 34u);
    header[56] = 0x42u;
    qemu_put_le64(&header[72], 2u);
    qemu_put_le32(&header[80], 4u);
    qemu_put_le32(&header[84], 128u);
    qemu_put_le32(&header[88], qemu_crc32(entries, sizeof(entries)));
    qemu_put_le32(&header[16], qemu_crc32(header, 92u));

    mbr[446u + 4u] = 0xEEu;
    qemu_put_le32(&mbr[446u + 8u], 1u);
    qemu_put_le32(&mbr[446u + 12u],
                  disk->sector_count > 1u ? (uint32_t)(disk->sector_count - 1u) : 0u);
    mbr[510] = 0x55u;
    mbr[511] = 0xAAu;

    if (!blockdev_write(disk, 2u, 1u, entries) ||
        !blockdev_write(disk, 1u, 1u, header) ||
        !blockdev_write(disk, 0u, 1u, mbr) ||
        !blockdev_flush(disk)) return 0;
    return 1;
}

static int qemu_editekfs_persistence_test(block_device_t *disk,
                                           partition_blockdev_t *view) {
    mbr_partition_t partitions[MBR_PRIMARY_PARTITIONS];
    size_t count = partition_scan(disk, partitions, MBR_PRIMARY_PARTITIONS);
    if (!count) {
        if (!qemu_create_gpt_partition(disk)) return 0;
        count = partition_scan(disk, partitions, MBR_PRIMARY_PARTITIONS);
    }
    if (!count || !partition_view_init(view, disk, partitions[0].start_lba,
                                        partitions[0].sector_count)) {
        boot_diag("EDITEK PERSISTENCE TEST: GPT PARTITION FAIL\r\n");
        return 0;
    }

    editekfs_node_t node = {0};
    if (editekfs_mount(&view->device)) {
        if (!editekfs_read_node(7, &node) || node.type != 2u ||
            node.parent != 0 || !qemu_text_equal(node.name, "PERSIST.TXT") ||
            !qemu_text_equal(node.content, "DATA SURVIVES REBOOT")) {
            boot_diag("EDITEK PERSISTENCE TEST: SECOND BOOT FAIL\r\n");
            return 0;
        }
        boot_diag("EDITEK PERSISTENCE TEST: SECOND BOOT PASS\r\n");
        vfs_init();
        if (!vfs_attach_storage(&view->device)) {
            boot_diag("EDITEK PERSISTENCE TEST: VFS REMOUNT FAIL\r\n");
            return 0;
        }
        disk_vfs_ready = 1;
                settings_load();
        return 1;
    }
    if (!editekfs_install(&view->device)) {
        boot_diag("EDITEK PERSISTENCE TEST: INSTALL FAIL\r\n");
        return 0;
    }
    node = (editekfs_node_t){0};
    node.type = 2u;
    node.parent = 0;
    for (size_t i = 0; i < sizeof("PERSIST.TXT"); ++i) node.name[i] = "PERSIST.TXT"[i];
    for (size_t i = 0; i < sizeof("DATA SURVIVES REBOOT"); ++i)
        node.content[i] = "DATA SURVIVES REBOOT"[i];
    if (!editekfs_write_node(7, &node)) return 0;
    boot_diag("EDITEK PERSISTENCE TEST: FIRST BOOT DATA WRITTEN\r\n");
    vfs_init();
    if (!vfs_attach_storage(&view->device)) {
        boot_diag("EDITEK PERSISTENCE TEST: VFS MOUNT FAIL\r\n");
        return 0;
    }
    disk_vfs_ready = 1;
                settings_load();
    return 1;
}
#endif

extern void editek_idt_init(void);
extern void editek_timer_init(void);
extern uint64_t editek_timer_ticks(void);
static volatile uint32_t preempt_test_a;
static volatile uint32_t preempt_test_b;
static volatile uint32_t preempt_test_failed;
static void preempt_test_worker_a(void *argument) {
    (void)argument;
    while (!preempt_test_b) ++preempt_test_a;
}
static void preempt_test_worker_b(void *argument) {
    (void)argument;
    if (!preempt_test_a) preempt_test_failed=1;
    preempt_test_b=1;
}
static int preemptive_scheduler_selftest(void) {
    if (!scheduler_init()) return 0;
    preempt_test_a=preempt_test_b=preempt_test_failed=0;
    if (!scheduler_create(preempt_test_worker_a,0) ||
        !scheduler_create(preempt_test_worker_b,0)) return 0;
    if (!scheduler_start_preemptive()) return 0;
    return preempt_test_a>0 && preempt_test_b==1 && !preempt_test_failed &&
           scheduler_all_done();
}
static volatile uint32_t managed_preempt_test_a;
static volatile uint32_t managed_preempt_test_b;
static volatile uint32_t managed_preempt_test_failed;
static volatile uint32_t managed_preempt_waiter_done;
static volatile uint64_t managed_preempt_tick_target;
static volatile uint32_t managed_quantum_count;
static editek_semaphore_t managed_preempt_sem;
static void managed_quantum_worker(void *argument) {
    (void)argument;
    ++managed_quantum_count;
    uint64_t target = editek_timer_ticks() + 3u;
    while (editek_timer_ticks() < target) __asm__ volatile("pause");
    ++managed_quantum_count;
}
static void managed_preempt_worker_a(void *argument) {
    (void)argument;
    while(!managed_preempt_test_b) ++managed_preempt_test_a;
}
static void managed_preempt_worker_b(void *argument) {
    (void)argument;
    if(!managed_preempt_test_a) managed_preempt_test_failed=1;
    managed_preempt_test_b=1;
}
static void managed_preempt_waiter(void *argument) {
    (void)argument;
    if(editek_semaphore_wait(&managed_preempt_sem)) ++managed_preempt_waiter_done;
    else managed_preempt_test_failed=1;
}
static void managed_preempt_producer(void *argument) {
    (void)argument;
    while(editek_timer_ticks()<managed_preempt_tick_target)
        ++managed_preempt_test_a;
    if(!editek_semaphore_post(&managed_preempt_sem))
        managed_preempt_test_failed=1;
}
static volatile uint32_t managed_fpu_a_done;
static volatile uint32_t managed_fpu_b_done;
static volatile uint32_t managed_fpu_failed;
static const uint64_t managed_fpu_pattern_a[2] __attribute__((aligned(16))) = {
    0x13579BDF2468ACE0ULL, 0x1029384756ABCDEFULL
};
static const uint64_t managed_fpu_pattern_b[2] __attribute__((aligned(16))) = {
    0xFEDCBA6547382910ULL, 0x0ECA8642FDB97531ULL
};
static void managed_fpu_worker_a(void *argument) {
    (void)argument;
    __asm__ volatile ("movdqu %0, %%xmm0"
                      :: "m"(managed_fpu_pattern_a) : "xmm0");
    while (!managed_fpu_b_done) __asm__ volatile ("pause");
    uint64_t observed[2];
    __asm__ volatile ("movdqu %%xmm0, %0"
                      : "=m"(observed) :: "memory");
    if (observed[0] != managed_fpu_pattern_a[0] ||
        observed[1] != managed_fpu_pattern_a[1])
        managed_fpu_failed = 1u;
    managed_fpu_a_done = 1u;
}
static void managed_fpu_worker_b(void *argument) {
    (void)argument;
    __asm__ volatile ("movdqu %0, %%xmm0"
                      :: "m"(managed_fpu_pattern_b) : "xmm0");
    managed_fpu_b_done = 1u;
    while (!managed_fpu_a_done) __asm__ volatile ("pause");
    uint64_t observed[2];
    __asm__ volatile ("movdqu %%xmm0, %0"
                      : "=m"(observed) :: "memory");
    if (observed[0] != managed_fpu_pattern_b[0] ||
        observed[1] != managed_fpu_pattern_b[1])
        managed_fpu_failed = 1u;
}

static int managed_preemptive_scheduler_selftest(void) {
    if(!scheduler_init()) return 0;
    managed_preempt_test_a=managed_preempt_test_b=managed_preempt_test_failed=0;
    editek_process_t *process=editek_process_create(&kernel_process_manager,0,"managed-preempt-test");
    if(!process || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    if(!scheduler_create_thread(process->pid,"managed-preempt-a",managed_preempt_worker_a,0) ||
       !scheduler_create_thread(process->pid,"managed-preempt-b",managed_preempt_worker_b,0)) return 0;
    if(!scheduler_start_preemptive()) return 0;
    int ok=managed_preempt_test_a>0 && managed_preempt_test_b==1 &&
           !managed_preempt_test_failed && editek_thread_count(&kernel_thread_manager)==0;
    if(!editek_semaphore_init(&managed_preempt_sem,0,1)) ok=0;
    managed_preempt_test_failed=0;
    managed_preempt_test_a=0;
    managed_preempt_waiter_done=0;
    managed_preempt_tick_target=editek_timer_ticks()+3;
    if(!scheduler_create_thread(process->pid,"managed-waiter",managed_preempt_waiter,0) ||
       !scheduler_create_thread(process->pid,"managed-producer",managed_preempt_producer,0))
        ok=0;
    else if(!scheduler_start_preemptive()) ok=0;
    if(managed_preempt_waiter_done!=1 || managed_preempt_test_failed ||
       editek_thread_count(&kernel_thread_manager)!=0) ok=0;
    managed_quantum_count = 0;
    if (!scheduler_create_thread(process->pid, "managed-quantum",
                                 managed_quantum_worker, 0) ||
        !scheduler_start_preemptive())
        ok = 0;
    if (managed_quantum_count != 2u ||
        editek_thread_count(&kernel_thread_manager) != 0)
        ok = 0;

    /* Timer-driven switches must retain each thread's independent XMM state. */
    managed_fpu_a_done = managed_fpu_b_done = managed_fpu_failed = 0u;
    if (!scheduler_create_thread(process->pid, "managed-fpu-a",
                                 managed_fpu_worker_a, 0) ||
        !scheduler_create_thread(process->pid, "managed-fpu-b",
                                 managed_fpu_worker_b, 0) ||
        !scheduler_start_preemptive())
        ok = 0;
    if (!managed_fpu_a_done || !managed_fpu_b_done ||
        managed_fpu_failed ||
        editek_thread_count(&kernel_thread_manager) != 0)
        ok = 0;

    if(process->state!=EDI_PROCESS_EXITED && !editek_process_exit(process,0)) ok=0;
    if(!editek_process_reap(&kernel_process_manager,process->pid)) ok=0;
    return ok;
}




static uint8_t user_test_elf_image[8192] __attribute__((aligned(4096)));
static uint64_t user_test_elf_entry,user_test_elf_stack;
static void user_mode_test_entry(void *argument){(void)argument;editek_enter_user_mode(user_test_elf_entry,user_test_elf_stack);}
static int build_user_test_elf(editek_process_t *process, int file_test_enabled,
                               int create_test_enabled,
                               int directory_test_enabled,
                               int mkdir_test_enabled,
                               int remove_test_enabled,
                               int rename_test_enabled,
                               int copy_test_enabled,
                               int window_test_enabled){
 typedef struct __attribute__((packed)){uint8_t ident[16];uint16_t type,machine;uint32_t version;uint64_t entry,phoff,shoff;uint32_t flags;uint16_t ehsize,phentsize,phnum,shentsize,shnum,shstrndx;} eh_t;
 typedef struct __attribute__((packed)){uint32_t type,flags;uint64_t offset,vaddr,paddr,filesz,memsz,align;} ph_t;
 extern const uint8_t editek_user_test_start[],editek_user_test_end[];
 extern const uint8_t editek_user_test_file_test_enabled[];
 extern const uint8_t editek_user_test_create_test_enabled[];
 extern const uint8_t editek_user_test_directory_test_enabled[];
 extern const uint8_t editek_user_test_mkdir_test_enabled[];
 extern const uint8_t editek_user_test_remove_test_enabled[];
 extern const uint8_t editek_user_test_rename_test_enabled[];
 extern const uint8_t editek_user_test_copy_test_enabled[];
 extern const uint8_t editek_user_test_window_test_enabled[];
 size_t n=(size_t)(editek_user_test_end-editek_user_test_start);if(!n||n>4096)return 0;
 for(size_t i=0;i<sizeof(user_test_elf_image);i++)user_test_elf_image[i]=0;
 eh_t*e=(eh_t*)user_test_elf_image;e->ident[0]=127;e->ident[1]='E';e->ident[2]='L';e->ident[3]='F';e->ident[4]=2;e->ident[5]=1;e->ident[6]=1;e->type=2;e->machine=62;e->version=1;e->entry=0x400000;e->phoff=sizeof(*e);e->ehsize=sizeof(*e);e->phentsize=sizeof(ph_t);e->phnum=1;
 ph_t*p=(ph_t*)(user_test_elf_image+e->phoff);p->type=1;p->flags=5;p->offset=4096;p->vaddr=0x400000;p->filesz=n;p->memsz=4096;p->align=4096;
 for(size_t i=0;i<n;i++)user_test_elf_image[4096+i]=editek_user_test_start[i];
 size_t file_flag_offset=(size_t)(editek_user_test_file_test_enabled-editek_user_test_start);
 if(file_flag_offset>=n)return 0;
 user_test_elf_image[4096+file_flag_offset]=(uint8_t)(file_test_enabled?1u:0u);
 size_t create_flag_offset=(size_t)(editek_user_test_create_test_enabled-editek_user_test_start);
 if(create_flag_offset>=n)return 0;
 user_test_elf_image[4096+create_flag_offset]=(uint8_t)(create_test_enabled?1u:0u);
 size_t directory_flag_offset=(size_t)(editek_user_test_directory_test_enabled-editek_user_test_start);
 if(directory_flag_offset>=n)return 0;
 user_test_elf_image[4096+directory_flag_offset]=(uint8_t)(directory_test_enabled?1u:0u);
 size_t mkdir_flag_offset=(size_t)(editek_user_test_mkdir_test_enabled-editek_user_test_start);
 if(mkdir_flag_offset>=n)return 0;
 user_test_elf_image[4096+mkdir_flag_offset]=(uint8_t)(mkdir_test_enabled?1u:0u);
 size_t remove_flag_offset=(size_t)(editek_user_test_remove_test_enabled-editek_user_test_start);
 if(remove_flag_offset>=n)return 0;
 user_test_elf_image[4096+remove_flag_offset]=(uint8_t)(remove_test_enabled?1u:0u);
 size_t rename_flag_offset=(size_t)(editek_user_test_rename_test_enabled-editek_user_test_start);
 if(rename_flag_offset>=n)return 0;
 user_test_elf_image[4096+rename_flag_offset]=(uint8_t)(rename_test_enabled?1u:0u);
 size_t copy_flag_offset=(size_t)(editek_user_test_copy_test_enabled-editek_user_test_start);
 if(copy_flag_offset>=n)return 0;
 user_test_elf_image[4096+copy_flag_offset]=(uint8_t)(copy_test_enabled?1u:0u);
 size_t window_flag_offset=(size_t)(editek_user_test_window_test_enabled-editek_user_test_start);
 if(window_flag_offset>=n)return 0;
 user_test_elf_image[4096+window_flag_offset]=(uint8_t)(window_test_enabled?1u:0u);
 editek_elf_loaded_image_t loaded;if(!editek_elf_load(process,user_test_elf_image,4096+n,0x410000,&loaded))return 0;
 user_test_elf_entry=loaded.entry;user_test_elf_stack=loaded.stack_top;return 1;
}
static int user_mode_syscall_selftest(void) {
    int system_directory = vfs_find_path("/SYSTEM");
    int created_system_directory = 0;
    int test_file = -1;
    int created_test_file = 0;
    int file_test_enabled = 0;
    int create_test_enabled = 0;
    int directory_test_enabled = 0;
    int mkdir_test_enabled = 0;
    int remove_test_enabled = 0;
    int rename_test_enabled = 0;
    int copy_test_enabled = 0;
    int window_test_enabled = 1;
    int ok = 0;
    if (system_directory < 0) {
        system_directory = vfs_create_directory(0, "SYSTEM");
        created_system_directory = system_directory >= 0;
    }
    if (system_directory >= 0) {
        test_file = vfs_find_path("/SYSTEM/SYSREAD.TMP");
        if (test_file < 0) {
            test_file = vfs_create_file(system_directory, "SYSREAD.TMP", "");
            created_test_file = test_file >= 0;
        }
        if (created_test_file && test_file >= 0 &&
            vfs_write_file(test_file, "EDITEK USER FILE SYSCALL PASS\r\n"))
            file_test_enabled = 1;
        create_test_enabled =
            vfs_find_path("/SYSTEM/SYSCREATE.TMP") < 0;
        directory_test_enabled = vfs_child_count(system_directory) > 0;
        mkdir_test_enabled =
            vfs_find_path("/SYSTEM/USERDIR.TMP") < 0;
        rename_test_enabled = mkdir_test_enabled &&
            vfs_find_path("/SYSTEM/USERDIR.TMP/OLD.TXT") < 0 &&
            vfs_find_path("/SYSTEM/RENAMED.TMP") < 0;
        copy_test_enabled = rename_test_enabled &&
            vfs_find_path("/SYSTEM/COPIED.TMP") < 0;
        remove_test_enabled = copy_test_enabled &&
            vfs_find_path("/SYSTEM/SYSREMOVE.TMP") < 0;
    }

    if (!scheduler_init()) goto cleanup;
    editek_syscall_test_reset();
    editek_syscall_test_require_file(file_test_enabled);
    editek_syscall_test_require_create(create_test_enabled);
    editek_syscall_test_require_directory(directory_test_enabled);
    editek_syscall_test_require_mkdir(mkdir_test_enabled);
    editek_syscall_test_require_remove(remove_test_enabled);
    editek_syscall_test_require_rename(rename_test_enabled);
    editek_syscall_test_require_copy(copy_test_enabled);
    editek_syscall_test_require_window(window_test_enabled);
    editek_process_t *process = editek_process_create(
        &kernel_process_manager, 0, "user-syscall-test");
    if (!process || !scheduler_bind_thread_manager(&kernel_thread_manager))
        goto cleanup;
    process->capabilities = EDI_PROCESS_CAP_ALL;
    if (!build_user_test_elf(process, file_test_enabled,
                             create_test_enabled,
                             directory_test_enabled,
                             mkdir_test_enabled,
                             remove_test_enabled,
                             rename_test_enabled,
                             copy_test_enabled,
                             window_test_enabled) ||
        !scheduler_create_thread(process->pid, "user-mode-test",
                                 user_mode_test_entry, 0)) {
        if (process->state != EDI_PROCESS_EXITED)
            (void)editek_process_exit(process, 1);
        (void)editek_process_reap(&kernel_process_manager, process->pid);
        goto cleanup;
    }
    if (!scheduler_start_preemptive()) {
        if (process->state != EDI_PROCESS_EXITED)
            (void)editek_process_exit(process, 1);
        (void)editek_process_reap(&kernel_process_manager, process->pid);
        goto cleanup;
    }
    uint32_t syscall_status = editek_syscall_test_status();
    if (syscall_status & 0x1000u)
        boot_diag("EDITEK SELFTEST: WINDOW PRESENT MISSING\r\n");
    if (syscall_status & 0x2000u)
        boot_diag("EDITEK SELFTEST: WINDOW COPY-FAULT CHECK MISSING\r\n");
    if (syscall_status & 0x4000u)
        boot_diag("EDITEK SELFTEST: WINDOW EVENT MISSING\r\n");
    if (syscall_status & 0x8000u)
        boot_diag("EDITEK SELFTEST: CLIPBOARD SET MISSING\r\n");
    if (syscall_status & 0x10000u)
        boot_diag("EDITEK SELFTEST: CLIPBOARD GET MISSING\r\n");
    ok = syscall_status == 0 &&
         editek_thread_count(&kernel_thread_manager) == 0;
    if (file_test_enabled) {
        static const char expected[] = "EDITEK USER TRUNCATE SYSCALL PASS\r\n";
        uint8_t actual[sizeof(expected)];
        uint64_t actual_size = 0;
        int file = vfs_find_path("/SYSTEM/SYSREAD.TMP");
        if (file < 0 || !vfs_file_size(file, &actual_size) ||
            actual_size != sizeof(expected) - 1u ||
            vfs_read_binary_file(file, 0, actual, sizeof(actual)) !=
                sizeof(expected) - 1u) {
            ok = 0;
        } else {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) ok = 0;
        }
    }
    if (mkdir_test_enabled) {
        int created_directory = vfs_find_path("/SYSTEM/USERDIR.TMP");
        const vfs_node_t *directory = vfs_get(created_directory);
        if (!directory || directory->type != VFS_DIRECTORY ||
            vfs_child_count(created_directory) != 0) ok = 0;
    }
    if (remove_test_enabled &&
        vfs_find_path("/SYSTEM/SYSREMOVE.TMP") >= 0) ok = 0;
    if (rename_test_enabled) {
        static const char expected[] = "EDITEK USER RENAME SYSCALL PASS\r\n";
        uint8_t actual[sizeof(expected)];
        int renamed = vfs_find_path("/SYSTEM/RENAMED.TMP");
        const vfs_node_t *renamed_node = vfs_get(renamed);
        if (!renamed_node || renamed_node->type != VFS_FILE ||
            vfs_find_path("/SYSTEM/USERDIR.TMP/OLD.TXT") >= 0 ||
            vfs_read_binary_file(renamed, 0, actual, sizeof(actual)) !=
                sizeof(expected) - 1u) {
            ok = 0;
        } else {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) ok = 0;
        }
    }
    if (copy_test_enabled) {
        static const char expected[] = "EDITEK USER RENAME SYSCALL PASS\r\n";
        uint8_t actual[sizeof(expected)];
        int copied = vfs_find_path("/SYSTEM/COPIED.TMP");
        const vfs_node_t *copied_node = vfs_get(copied);
        if (!copied_node || copied_node->type != VFS_FILE ||
            vfs_read_binary_file(copied, 0, actual, sizeof(actual)) !=
                sizeof(expected) - 1u) {
            ok = 0;
        } else {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) ok = 0;
        }
    }
    if (create_test_enabled) {
        static const char expected[] = "EDITEK USER CREATE SYSCALL PASS\r\n";
        uint8_t actual[sizeof(expected)];
        int created = vfs_find_path("/SYSTEM/SYSCREATE.TMP");
        size_t actual_size = created >= 0
            ? vfs_read_binary_file(created, 0, actual, sizeof(actual)) : 0;
        if (actual_size != sizeof(expected) - 1u) {
            ok = 0;
        } else {
            for (size_t i = 0; i < sizeof(expected) - 1u; ++i)
                if (actual[i] != (uint8_t)expected[i]) ok = 0;
        }
    }
    if (process->state != EDI_PROCESS_EXITED &&
        !editek_process_exit(process, 0)) ok = 0;
    if (!editek_process_reap(&kernel_process_manager, process->pid)) ok = 0;

cleanup:
    if (remove_test_enabled) {
        int removed_file = vfs_find_path("/SYSTEM/SYSREMOVE.TMP");
        if (removed_file >= 0) (void)vfs_delete(removed_file);
    }
    if (copy_test_enabled) {
        int copied_file = vfs_find_path("/SYSTEM/COPIED.TMP");
        if (copied_file >= 0) (void)vfs_delete(copied_file);
    }
    if (rename_test_enabled) {
        int old_file = vfs_find_path("/SYSTEM/USERDIR.TMP/OLD.TXT");
        if (old_file >= 0) (void)vfs_delete(old_file);
        int renamed_file = vfs_find_path("/SYSTEM/RENAMED.TMP");
        if (renamed_file >= 0) (void)vfs_delete(renamed_file);
    }
    if (mkdir_test_enabled) {
        int created_directory = vfs_find_path("/SYSTEM/USERDIR.TMP");
        if (created_directory >= 0) (void)vfs_delete(created_directory);
    }
    if (create_test_enabled) {
        int created = vfs_find_path("/SYSTEM/SYSCREATE.TMP");
        if (created >= 0) (void)vfs_delete(created);
    }
    if (created_test_file && test_file >= 0) (void)vfs_delete(test_file);
    if (created_system_directory) (void)vfs_delete(system_directory);
    if (ok) {
        boot_diag(file_test_enabled
            ? "EDITEK USER FILE SYSCALL TEST: PASS\r\n"
            : "EDITEK USER FILE SYSCALL TEST: SKIPPED\r\n");
        if (file_test_enabled)
            boot_diag("EDITEK USER FILE TRUNCATE TEST: PASS\r\n");
        if (create_test_enabled)
            boot_diag("EDITEK USER FILE CREATE TEST: PASS\r\n");
        if (directory_test_enabled)
            boot_diag("EDITEK USER DIRECTORY SYSCALL TEST: PASS\r\n");
        if (mkdir_test_enabled)
            boot_diag("EDITEK USER MKDIR TEST: PASS\r\n");
        if (remove_test_enabled)
            boot_diag("EDITEK USER REMOVE TEST: PASS\r\n");
        if (rename_test_enabled)
            boot_diag("EDITEK USER RENAME TEST: PASS\r\n");
        if (copy_test_enabled)
            boot_diag("EDITEK USER COPY TEST: PASS\r\n");
        if (window_test_enabled)
            boot_diag("EDITEK USER WINDOW TEST: PASS\r\n");
        if (window_test_enabled)
            boot_diag("EDITEK USER CLIPBOARD TEST: PASS\r\n");
        boot_diag("EDITEK USER YIELD TEST: PASS\r\n");
        boot_diag("EDITEK USER HEAP TEST: PASS\r\n");
    }
    return ok;
}

#ifdef EDITEK_QEMU_STORAGE_TEST
static void qemu_smoke_zero(void *buffer, size_t length) {
    uint8_t *bytes = (uint8_t *)buffer;
    for (size_t i = 0; i < length; ++i) bytes[i] = 0;
}

static void qemu_smoke_copy_text(char *destination, size_t capacity,
                                 const char *source) {
    size_t i = 0;
    if (!capacity) return;
    while (i + 1u < capacity && source[i]) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = 0;
}

static uint64_t qemu_smoke_package_hash(const uint8_t *manifest,
                                       size_t manifest_size,
                                       const uint8_t *executable,
                                       size_t executable_size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < manifest_size; ++i) {
        hash ^= manifest[i];
        hash *= 1099511628211ULL;
    }
    for (size_t i = 0; i < executable_size; ++i) {
        hash ^= executable[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static int qemu_package_launch_selftest(void) {
    static const char message[] =
        "EDITEK INSTALLED PACKAGE EXECUTION: PASS\r\n";
    if (!editekfs_is_mounted()) {
        boot_diag("EDITEK PACKAGE SMOKE: EDITEKFS NOT MOUNTED\r\n");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: STORAGE READY\r\n");

    if (vfs_find_path("/APPLICATIONS/qemu-smoke") >= 0 &&
        !editek_package_uninstall("qemu-smoke")) {
        boot_diag("EDITEK PACKAGE SMOKE: OLD PACKAGE CLEANUP FAIL\r\n");
        return 0;
    }

    const size_t message_size = sizeof(message) - 1u;
    const size_t payload_offset =
        (sizeof(editek_executable_header_t) +
         sizeof(editek_executable_segment_t) + 15u) & ~15u;
    const size_t executable_size = payload_offset + 64u + message_size;
    const size_t package_size = sizeof(editek_package_header_t) +
        sizeof(editek_package_manifest_t) + executable_size;
    uint8_t *package = (uint8_t *)kmalloc(package_size);
    if (!package) {
        boot_diag("EDITEK PACKAGE SMOKE: ALLOCATION FAIL\r\n");
        return 0;
    }
    qemu_smoke_zero(package, package_size);

    editek_package_header_t *package_header =
        (editek_package_header_t *)package;
    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + sizeof(*package_header));
    uint8_t *executable = package + sizeof(*package_header) +
                          sizeof(*manifest);
    static const char package_magic[8] = {
        'E', 'D', 'I', 'T', 'E', 'K', 'P', '1'
    };
    for (size_t i = 0; i < sizeof(package_magic); ++i)
        package_header->magic[i] = (uint8_t)package_magic[i];
    package_header->version = EDI_PACKAGE_VERSION;
    package_header->architecture = EDI_PACKAGE_ARCH_X86_64;
    package_header->header_size = sizeof(*package_header);
    package_header->manifest_size = sizeof(*manifest);
    package_header->manifest_offset = sizeof(*package_header);
    package_header->executable_offset =
        sizeof(*package_header) + sizeof(*manifest);
    package_header->executable_size = executable_size;
    package_header->package_size = package_size;

    qemu_smoke_copy_text(manifest->app_id, sizeof(manifest->app_id),
                         "qemu-smoke");
    qemu_smoke_copy_text(manifest->display_name,
                         sizeof(manifest->display_name),
                         "EDITEK QEMU Smoke");
    qemu_smoke_copy_text(manifest->version, sizeof(manifest->version),
                         "1.0.0");
    qemu_smoke_copy_text(manifest->executable_name,
                         sizeof(manifest->executable_name), "SMOKE.EDX");

    editek_executable_header_t *native =
        (editek_executable_header_t *)executable;
    for (size_t i = 0; i < 8u; ++i)
        native->magic[i] = (uint8_t)EDI_EXECUTABLE_MAGIC[i];
    native->version = EDI_EXECUTABLE_VERSION;
    native->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    native->header_size = sizeof(*native);
    native->segment_count = 1u;
    native->entry = 0x400000u;
    native->image_size = executable_size;
    native->segment_table_offset = sizeof(*native);
    native->payload_offset = payload_offset;

    editek_executable_segment_t *segment =
        (editek_executable_segment_t *)(executable +
            native->segment_table_offset);
    segment->virtual_address = 0x400000u;
    segment->file_offset = payload_offset;
    segment->file_size = 64u + message_size;
    segment->memory_size = 4096u;
    segment->flags = EDI_EXECUTABLE_FLAG_READ |
                     EDI_EXECUTABLE_FLAG_EXEC;
    segment->alignment = EDI_EXECUTABLE_PAGE_SIZE;

    uint8_t code[64];
    qemu_smoke_zero(code, sizeof(code));
    size_t cursor = 0;
    code[cursor++] = 0x48u; code[cursor++] = 0xC7u;
    code[cursor++] = 0xC0u; code[cursor++] = 1u;
    code[cursor++] = 0; code[cursor++] = 0; code[cursor++] = 0;
    code[cursor++] = 0x48u; code[cursor++] = 0xBFu;
    const uint64_t message_address = 0x400040u;
    for (unsigned i = 0; i < 8u; ++i)
        code[cursor++] = (uint8_t)(message_address >> (i * 8u));
    code[cursor++] = 0x48u; code[cursor++] = 0xC7u;
    code[cursor++] = 0xC6u; code[cursor++] = (uint8_t)message_size;
    code[cursor++] = 0; code[cursor++] = 0; code[cursor++] = 0;
    code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
    code[cursor++] = 0x48u; code[cursor++] = 0xC7u;
    code[cursor++] = 0xC0u; code[cursor++] = 2u;
    code[cursor++] = 0; code[cursor++] = 0; code[cursor++] = 0;
    code[cursor++] = 0x48u; code[cursor++] = 0x31u;
    code[cursor++] = 0xFFu;
    code[cursor++] = 0xCDu; code[cursor++] = 0x80u;
    if (cursor > sizeof(code) || message_size > 255u) {
        kfree(package);
        return 0;
    }
    uint8_t *code_destination = executable + payload_offset;
    for (size_t i = 0; i < sizeof(code); ++i)
        code_destination[i] = code[i];
    for (size_t i = 0; i < message_size; ++i)
        code_destination[64u + i] = (uint8_t)message[i];

    native->checksum = editek_executable_checksum(executable,
                                                   executable_size);
    package_header->checksum = qemu_smoke_package_hash(
        (const uint8_t *)manifest, sizeof(*manifest),
        executable, executable_size);

    editek_package_install_result_t installed;
    int install_ok = editek_package_install(package, package_size,
                                            &installed);
    kfree(package);
    if (!install_ok) {
        boot_diag("EDITEK PACKAGE SMOKE: INSTALL FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: INSTALLED\r\n");

    editek_process_t *process = 0;
    if (!editek_package_start("qemu-smoke", &kernel_process_manager,
                              &kernel_thread_manager, &process) ||
        !process) {
        boot_diag("EDITEK PACKAGE SMOKE: START FAIL\r\n");
        (void)editek_package_uninstall("qemu-smoke");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: STARTED\r\n");

    uint64_t start_ticks = editek_timer_ticks();
    while (process->state != EDI_PROCESS_EXITED &&
           process->state != EDI_PROCESS_UNUSED &&
           editek_timer_ticks() - start_ticks < 500u)
        __asm__ volatile("pause");
    int completed = process->state == EDI_PROCESS_UNUSED ||
        (process->state == EDI_PROCESS_EXITED && process->exit_code == 0);
    scheduler_reap_exited_processes();
    if (!completed) {
        boot_diag("EDITEK PACKAGE SMOKE: PROCESS EXIT FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: PROCESS EXITED\r\n");

    editek_process_t *request_process = 0;
    __asm__ volatile("cli" ::: "memory");
    int request_started = editek_package_start(
        "qemu-smoke", &kernel_process_manager, &kernel_thread_manager,
        &request_process);
    int request_set = request_started && request_process &&
        editek_process_request_exit(request_process, -7);
    __asm__ volatile("sti" ::: "memory");
    if (!request_set) {
        boot_diag("EDITEK PACKAGE SMOKE: EXIT REQUEST SET FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: EXIT REQUESTED\r\n");
    start_ticks = editek_timer_ticks();
    while (request_process->state != EDI_PROCESS_EXITED &&
           request_process->state != EDI_PROCESS_UNUSED &&
           editek_timer_ticks() - start_ticks < 500u)
        __asm__ volatile("pause");
    int request_completed =
        request_process->state == EDI_PROCESS_EXITED &&
        request_process->exit_code == -7;
    scheduler_reap_exited_processes();
    if (!request_completed ||
        request_process->state != EDI_PROCESS_UNUSED) {
        boot_diag("EDITEK PACKAGE SMOKE: COOPERATIVE EXIT FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK COOPERATIVE EXIT TEST: PASS\r\n");

    int uninstall_ok = editek_package_uninstall("qemu-smoke");
    if (!uninstall_ok) {
        boot_diag("EDITEK PACKAGE SMOKE: UNINSTALL FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK PACKAGE SMOKE: UNINSTALLED\r\n");
    if (vfs_find_path("/APPLICATIONS/notepad") >= 0 &&
        !editek_package_uninstall("notepad")) {
        boot_diag("EDITEK NOTEPAD RUNTIME: OLD PACKAGE CLEANUP FAIL\r\n");
        return 0;
    }
    if (!qemu_install_notepad_from_external_fat32()) {
        boot_diag("EDITEK APPLICATION MANAGER: PACKAGE IMPORT FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: PACKAGE INSTALLED\r\n");

    static const char notepad_path[] =
        "/USER/APPDATA/notepad/NOTES.TXT";
    static const char note_text[] = "hello";
    editek_process_t *notepad_process = 0;
    __asm__ volatile("cli" ::: "memory");
    notepad_process = qemu_launch_notepad_from_app_manager();
    int notepad_started = notepad_process != 0;
    int old_note_removed = 1;
    if (notepad_started) {
        int old_note = vfs_find_path(notepad_path);
        if (old_note >= 0) {
            if (!qemu_file_contents_match(notepad_path, note_text,
                                          sizeof(note_text) - 1u)) {
                boot_diag("EDITEK NOTEPAD RUNTIME: REBOOT PERSISTENCE FAIL\r\n");
                old_note_removed = 0;
            } else {
                boot_diag("EDITEK NOTEPAD RUNTIME: REBOOT PERSISTENCE PASS\r\n");
                old_note_removed = vfs_delete(old_note);
            }
        }
    }
    __asm__ volatile("sti" ::: "memory");
    if (!notepad_started || !notepad_process || !old_note_removed) {
        boot_diag("EDITEK NOTEPAD RUNTIME: LAUNCH FAIL\r\n");
        return 0;
    }

    uint32_t notepad_pid = notepad_process->pid;
    int notepad_handle = -1;
    if (!qemu_wait_notepad_window(notepad_process, &notepad_handle) ||
        !editek_window_focus(notepad_handle)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: WINDOW CREATE FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: WINDOW CREATED\r\n");

    if (!qemu_send_scan_code(0x23u) ||  /* h */
        !qemu_send_scan_code(0x12u) ||  /* e */
        !qemu_send_scan_code(0x26u) ||  /* l */
        !qemu_send_scan_code(0x26u) ||  /* l */
        !qemu_send_scan_code(0x18u) ||  /* o */
        !qemu_wait_window_queue_empty(notepad_pid, notepad_handle) ||
        !qemu_send_control_scan_code(0x1Fu) ||
        !qemu_wait_window_queue_empty(notepad_pid, notepad_handle) ||
        !qemu_wait_file_contents(notepad_path, note_text,
                                 sizeof(note_text) - 1u)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: FILE SAVE FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: FILE SAVE PASS\r\n");

    if (!editek_process_request_exit(notepad_process, -9)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: FIRST EXIT REQUEST FAIL\r\n");
        return 0;
    }
    start_ticks = editek_timer_ticks();
    while (notepad_process->state != EDI_PROCESS_EXITED &&
           notepad_process->state != EDI_PROCESS_UNUSED &&
           editek_timer_ticks() - start_ticks < 1000u)
        __asm__ volatile("pause");
    int first_notepad_exited =
        notepad_process->state == EDI_PROCESS_EXITED &&
        notepad_process->exit_code == -9;
    size_t first_windows = editek_window_count_for_process(notepad_pid);
    scheduler_reap_exited_processes();
    if (!first_notepad_exited ||
        notepad_process->state != EDI_PROCESS_UNUSED || first_windows) {
        boot_diag("EDITEK NOTEPAD RUNTIME: FIRST CLEAN EXIT FAIL\r\n");
        return 0;
    }

    notepad_process = qemu_launch_notepad_from_app_manager();
    if (!notepad_process) {
        boot_diag("EDITEK NOTEPAD RUNTIME: RELOAD LAUNCH FAIL\r\n");
        return 0;
    }
    uint32_t reload_pid = notepad_process->pid;
    int reload_handle = -1;
    if (!qemu_wait_notepad_window(notepad_process, &reload_handle) ||
        !editek_window_focus(reload_handle) ||
        !qemu_send_control_scan_code(0x2Eu) ||
        !qemu_wait_window_queue_empty(reload_pid, reload_handle) ||
        !qemu_wait_clipboard_contents(note_text, sizeof(note_text) - 1u)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: FILE LOAD FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: FILE LOAD PASS\r\n");

    if (!editek_window_request_close(reload_handle)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: SECOND WINDOW CLOSE REQUEST FAIL\r\n");
        return 0;
    }
    start_ticks = editek_timer_ticks();
    while (notepad_process->state != EDI_PROCESS_EXITED &&
           notepad_process->state != EDI_PROCESS_UNUSED &&
           editek_timer_ticks() - start_ticks < 1000u)
        __asm__ volatile("pause");
    int second_notepad_exited =
        notepad_process->state == EDI_PROCESS_EXITED &&
        notepad_process->exit_code == 0;
    size_t second_windows = editek_window_count_for_process(reload_pid);
    if (!second_notepad_exited) {
        boot_diag("EDITEK NOTEPAD RUNTIME: SECOND PROCESS DID NOT EXIT\r\n");
        return 0;
    }
    scheduler_reap_exited_processes();
    if (notepad_process->state != EDI_PROCESS_UNUSED) {
        boot_diag("EDITEK NOTEPAD RUNTIME: SECOND PROCESS REAP FAIL\r\n");
        return 0;
    }
    if (second_windows) {
        boot_diag("EDITEK NOTEPAD RUNTIME: SECOND WINDOW LEAK\r\n");
        return 0;
    }

    boot_diag("EDITEK NOTEPAD RUNTIME TEST: PASS\r\n");
    if (!editek_package_uninstall("notepad")) {
        boot_diag("EDITEK NOTEPAD RUNTIME: UNINSTALL FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: UNINSTALLED\r\n");
    if (!qemu_file_contents_match(notepad_path, note_text,
                                  sizeof(note_text) - 1u)) {
        boot_diag("EDITEK NOTEPAD RUNTIME: PRIVATE DATA PRESERVATION FAIL\r\n");
        return 0;
    }
    boot_diag("EDITEK NOTEPAD RUNTIME: PRIVATE DATA PRESERVED\r\n");
    boot_diag("EDITEK INSTALLED PACKAGE TEST: PASS\r\n");
    return 1;
}
#endif

static volatile uint32_t scheduler_test_a;
static volatile uint32_t scheduler_test_b;

static void scheduler_test_worker_a(void *argument) {
    (void)argument;
    for (unsigned i = 0; i < 5; ++i) {
        ++scheduler_test_a;
        scheduler_yield();
    }
}

static void scheduler_test_worker_b(void *argument) {
    (void)argument;
    for (unsigned i = 0; i < 5; ++i) {
        ++scheduler_test_b;
        scheduler_yield();
    }
}

static int scheduler_selftest(void) {
    scheduler_test_a = 0;
    scheduler_test_b = 0;
    if (!scheduler_init() ||
        !scheduler_create(scheduler_test_worker_a, 0) ||
        !scheduler_create(scheduler_test_worker_b, 0))
        return 0;
    unsigned guard = 0;
    while (!scheduler_all_done() && guard++ < 1000)
        scheduler_yield();
    scheduler_yield();
    return scheduler_all_done() &&
           scheduler_test_a == 5 && scheduler_test_b == 5 &&
           scheduler_task_count() == 2;
}


/* The address-space manager uses this only when a process address space is
   explicitly activated. The kernel root remains active during boot. */
static int kernel_activate_address_space(void *context, uint64_t root_physical) {
    (void)context;
    if (!root_physical || (root_physical & 4095u) ||
        (root_physical & ~0x000ffffffffff000ULL)) return 0;
    __asm__ volatile ("mov %0, %%cr3" :: "r"(root_physical) : "memory");
    return 1;
}

static volatile uint32_t managed_thread_test_a, managed_thread_test_b;
static uint32_t managed_thread_test_a_tid;
static volatile uint32_t managed_thread_test_order;
static void managed_thread_worker_a(void *argument) {
    (void)argument;
    ++managed_thread_test_a;
    managed_thread_test_order=1;
    if(!scheduler_block_current()) managed_thread_test_order=99;
    if(managed_thread_test_order==2) ++managed_thread_test_a;
}
static void managed_thread_worker_b(void *argument) {
    (void)argument;
    ++managed_thread_test_b;
    if(managed_thread_test_order!=1 || !scheduler_wake_thread(managed_thread_test_a_tid))
        managed_thread_test_order=99;
    else managed_thread_test_order=2;
}
static int managed_thread_selftest(void) {
    if(!scheduler_init()) return 0;
    managed_thread_test_a=0; managed_thread_test_b=0;
    managed_thread_test_order=0;
    editek_process_t *p=editek_process_create(&kernel_process_manager,0,"thread-test");
    if(!p || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    editek_thread_t *a=scheduler_create_thread(p->pid,"managed-a",managed_thread_worker_a,0);
    if(!a) return 0;
    managed_thread_test_a_tid=a->tid;
    if(!scheduler_create_thread(p->pid,"managed-b",managed_thread_worker_b,0)) return 0;
    unsigned guard=0;
    while(!scheduler_all_done() && guard++<1000) scheduler_yield();
    scheduler_yield(); /* reap the final thread after returning to the bootstrap stack */
    if(!scheduler_all_done() || managed_thread_test_a!=2 ||
       managed_thread_test_b!=1 || editek_thread_count(&kernel_thread_manager)!=0)
        return 0;
    if(p->state!=EDI_PROCESS_EXITED && !editek_process_exit(p,0)) return 0;
    return editek_process_reap(&kernel_process_manager,p->pid);
}


static editek_semaphore_t managed_sync_sem;
static editek_ipc_queue_t managed_sync_queue;
static volatile uint32_t managed_sync_result_a, managed_sync_result_b;
static const char managed_sync_payload[] = "EDITEK IPC WAKE TEST";

static void managed_sync_sem_waiter(void *argument) {
    (void)argument;
    if (editek_semaphore_wait(&managed_sync_sem)) ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_sem_poster(void *argument) {
    (void)argument;
    if (editek_semaphore_post(&managed_sync_sem)) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_ipc_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (!editek_ipc_receive_wait(&managed_sync_queue, &message) ||
        message.sender != 71 || message.length != sizeof(managed_sync_payload)) {
        managed_sync_result_a = 99;
        return;
    }
    for (size_t i=0; i<sizeof(managed_sync_payload); ++i)
        if (message.bytes[i] != (uint8_t)managed_sync_payload[i]) {
            managed_sync_result_a = 99;
            return;
        }
    ++managed_sync_result_a;
}
static void managed_sync_ipc_sender(void *argument) {
    (void)argument;
    if (editek_ipc_send_wait(&managed_sync_queue, 71, managed_sync_payload,
                             sizeof(managed_sync_payload))) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_full_sender(void *argument) {
    (void)argument;
    if (editek_ipc_send_wait(&managed_sync_queue, 72, managed_sync_payload,
                             sizeof(managed_sync_payload))) ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_one_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (editek_ipc_receive_wait(&managed_sync_queue, &message) &&
        message.sender == 1) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_close_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (!editek_ipc_receive_wait(&managed_sync_queue, &message))
        ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_close_sender(void *argument) {
    (void)argument;
    if (!editek_ipc_send_wait(&managed_sync_queue, 73, managed_sync_payload,
                              sizeof(managed_sync_payload)))
        ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_closer(void *argument) {
    (void)argument;
    if (editek_ipc_close(&managed_sync_queue)) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static int managed_sync_run_pair(const char *name,
                                 editek_task_entry_t first,
                                 editek_task_entry_t second) {
    if (!scheduler_init()) return 0;
    editek_process_t *process=editek_process_create(&kernel_process_manager,0,name);
    if (!process || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    if (!scheduler_create_thread(process->pid,"sync-first",first,0) ||
        !scheduler_create_thread(process->pid,"sync-second",second,0)) return 0;
    unsigned guard=0;
    while (!scheduler_all_done() && guard++<2000) scheduler_yield();
    scheduler_yield();
    int ok=scheduler_all_done() && editek_thread_count(&kernel_thread_manager)==0;
    if (process->state!=EDI_PROCESS_EXITED && !editek_process_exit(process,0)) ok=0;
    if (!editek_process_reap(&kernel_process_manager,process->pid)) ok=0;
    return ok;
}
static int managed_sync_selftest(void) {
    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_semaphore_init(&managed_sync_sem,0,1) ||
        !managed_sync_run_pair("sem-block-wake",managed_sync_sem_waiter,
                               managed_sync_sem_poster) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue) ||
        !managed_sync_run_pair("ipc-recv-wake",managed_sync_ipc_receiver,
                               managed_sync_ipc_sender) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue)) return 0;
    for (uint32_t i=0;i<EDI_IPC_CAPACITY;i++)
        if (!editek_ipc_send(&managed_sync_queue,i+1,managed_sync_payload,
                             sizeof(managed_sync_payload))) return 0;
    if (!managed_sync_run_pair("ipc-send-wake",managed_sync_full_sender,
                               managed_sync_one_receiver) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue) ||
        !managed_sync_run_pair("ipc-close-recv",managed_sync_close_receiver,
                               managed_sync_closer) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue)) return 0;
    for (uint32_t i=0;i<EDI_IPC_CAPACITY;i++)
        if (!editek_ipc_send(&managed_sync_queue,i+1,managed_sync_payload,
                             sizeof(managed_sync_payload))) return 0;
    if (!managed_sync_run_pair("ipc-close-send",managed_sync_close_sender,
                               managed_sync_closer) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;
    return 1;
}

static uint64_t kernel_vmm_alloc(void *context) { (void)context; return pmm_alloc_page(); }
static void kernel_vmm_free(void *context, uint64_t physical) { (void)context; (void)pmm_free_page(physical); }
static void *kernel_vmm_phys_to_virt(void *context, uint64_t physical) { (void)context; return pmm_phys_to_virt(physical); }
static void kernel_vmm_invalidate(void *context, uint64_t address) {
    (void)context;
    __asm__ volatile ("invlpg (%0)" :: "r"((void *)(uintptr_t)address) : "memory");
}
static int kernel_vmm_init(void) {
    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    cr3 &= 0x000ffffffffff000ULL;
    return vmm_space_init(&kernel_address_space, cr3, 0,
                          kernel_vmm_alloc, kernel_vmm_free,
                          kernel_vmm_phys_to_virt, kernel_vmm_invalidate);
}

void kmain(void) {
    /* Keep legacy PIC IRQs masked until the kernel installs a timer source. */
    __asm__ volatile ("cli" ::: "memory");
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    serial_init();
    boot_diag("EDITEK BOOT: KMAIN ENTERED\r\n");
    if (!editek_gdt_init()) {
        boot_diag("EDITEK BOOT ERROR: GDT/TSS INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK CPU: EDITEK GDT AND TSS LOADED\r\n");
    editek_idt_init();
    boot_diag("EDITEK CPU: IDT EXCEPTION GATES READY\r\n");
    editek_cpu_info_t cpu_info;
    if (!editek_cpu_detect(&cpu_info)) {
        boot_diag("EDITEK BOOT ERROR: REQUIRED X86_64 CPU FEATURES NOT PRESENT\r\n");
        halt_forever();
    }
    editek_cpu_report(&cpu_info);
    if (!editek_fpu_enable(&cpu_info)) {
        boot_diag("EDITEK BOOT ERROR: FXSAVE/FXRSTOR STATE SUPPORT REQUIRED\\r\\n");
        halt_forever();
    }
    boot_diag("EDITEK CPU: X87/SSE CONTEXT MANAGEMENT ENABLED\\r\\n");
    if (cpu_info.has_nx) {
        if (!editek_cpu_enable_nx(&cpu_info)) {
            boot_diag("EDITEK BOOT ERROR: FAILED TO ENABLE CPU NX PROTECTION\r\n");
            halt_forever();
        }
        boot_diag("EDITEK MEMORY: NX PAGE PROTECTION ENABLED\r\n");
    } else {
        vmm_set_nx_enabled(0);
        boot_diag("EDITEK MEMORY WARNING: CPU DOES NOT SUPPORT NX\r\n");
    }
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision)) {
        boot_diag("EDITEK BOOT ERROR: LIMINE BASE REVISION UNSUPPORTED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BOOT: LIMINE REVISION OK\r\n");
    struct limine_framebuffer_response *r = framebuffer_request.response;
    if (!r || !r->framebuffer_count) {
        boot_diag("EDITEK BOOT ERROR: NO FRAMEBUFFER RESPONSE\r\n");
        halt_forever();
    }
    struct limine_framebuffer *fb = r->framebuffers[0];
    if (!fb || !fb->address || fb->bpp != 32 ||
        fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->width < 64 || fb->height < 64) {
        boot_diag("EDITEK BOOT ERROR: INVALID FRAMEBUFFER\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BOOT: FRAMEBUFFER OK\r\n");
    struct limine_memmap_response *memory_map = memmap_request.response;
    struct limine_hhdm_response *hhdm = hhdm_request.response;
    if (!hhdm || !hhdm->offset || !pmm_init(memory_map, hhdm->offset)) {
        boot_diag("EDITEK BOOT ERROR: PHYSICAL MEMORY MANAGER FAILED\r\n");
        halt_forever();
    }
    if (!kernel_vmm_init()) {
        boot_diag("EDITEK BOOT ERROR: VIRTUAL MEMORY MANAGER FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK VMM: EXISTING FOUR-LEVEL ADDRESS SPACE ATTACHED\r\n");
    if (rsdp_request.response && rsdp_request.response->address) {
        edi_acpi_info_t acpi;
        /* Limine base revision 4 returns the RSDP as an HHDM virtual
           address. Only addresses inside ACPI tables (XSDT/RSDT entries)
           are physical and are translated by acpi_phys_map(). */
        const void *rsdp = rsdp_request.response->address;
        if (rsdp && edi_acpi_discover(rsdp, acpi_phys_map,
                                      (void *)(uintptr_t)hhdm->offset, &acpi)) {
            boot_diag(acpi.used_xsdt ? "EDITEK ACPI: XSDT VALIDATED\r\n" : "EDITEK ACPI: RSDT VALIDATED\r\n");
            boot_diag("EDITEK ACPI: MADT DISCOVERED\r\n");
            boot_diag(acpi.has_fadt ? "EDITEK ACPI: FADT DISCOVERED\r\n" : "EDITEK ACPI: FADT NOT PRESENT\r\n");
            uint64_t tsc_hz = tsc_frequency_request.response
                ? tsc_frequency_request.response->frequency : 0;
            if (cpu_info.has_apic && edi_apic_init(&acpi, &kernel_address_space, tsc_hz)) {
                boot_diag("EDITEK APIC: LOCAL APIC ENABLED; IOAPIC INPUTS MASKED\r\n");
                boot_diag("EDITEK APIC: PIC EXTINT FALLBACK READY; APIC TIMER CALIBRATION DEFERRED\r\n");
            } else {
                boot_diag("EDITEK APIC: INITIALIZATION UNAVAILABLE - PIC/PIT FALLBACK\r\n");
            }
        } else boot_diag("EDITEK ACPI: INVALID OR UNSUPPORTED TABLES - PIC FALLBACK\r\n");
    } else boot_diag("EDITEK ACPI: RSDP NOT PROVIDED - PIC FALLBACK\r\n");
    if (!kernel_heap_init(&kernel_address_space)) {
        boot_diag("EDITEK BOOT ERROR: KERNEL HEAP INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    editek_window_manager_init();
    boot_diag("EDITEK HEAP: PAGE-BACKED KERNEL ALLOCATOR READY\r\n");
    if (!editek_as_manager_init(&kernel_address_spaces, &kernel_address_space,
                                kernel_activate_address_space, 0) ||
        !editek_process_manager_init(&kernel_process_manager, &kernel_address_spaces) ||
        !editek_thread_manager_init(&kernel_thread_manager, &kernel_process_manager)) {
        boot_diag("EDITEK BOOT ERROR: PROCESS/ADDRESS-SPACE MANAGER INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK PROCESS: ADDRESS-SPACE AND PROCESS MANAGERS READY\r\n");
    vfs_init();
    boot_diag("EDITEK BOOT: RAM FILESYSTEM READY\r\n");
    static block_device_t storage_devices[ATA_PIO_MAX_DEVICES];
    size_t storage_count = ata_pio_init(storage_devices, ATA_PIO_MAX_DEVICES);
    if (storage_count) boot_diag("EDITEK STORAGE: ATA PIO DEVICE DETECTED\r\n");
    else boot_diag("EDITEK STORAGE: NO LEGACY ATA DISK DETECTED\r\n");
    if (storage_count > 1u)
        boot_diag("EDITEK STORAGE: MULTIPLE ATA DEVICES DETECTED\r\n");
    disk_vfs_ready = 0;
    storage_partition_count = 0;
    for (size_t i = 0; i < storage_count; ++i) {
        mbr_partition_t entries[MBR_PRIMARY_PARTITIONS];
        size_t entry_count = partition_scan(&storage_devices[i], entries,
                                                  MBR_PRIMARY_PARTITIONS);
        for (size_t j = 0; j < entry_count; ++j) {
            if (storage_partition_count >= EDITEK_MAX_PARTITIONS)
                break;
            partition_blockdev_t *view = &storage_partitions[storage_partition_count];
            if (!partition_view_init(view, &storage_devices[i], entries[j].start_lba,
                                     entries[j].sector_count)) continue;
            storage_partition_types[storage_partition_count] = entries[j].type;
            ++storage_partition_count;
            if (!disk_vfs_ready && vfs_attach_storage(&view->device)) {
                disk_vfs_ready = 1;
                settings_load();
                if (entries[j].type == 0xEEu)
                    boot_diag("EDITEK PARTITION: GPT FOUND\r\n");
                else
                    boot_diag("EDITEK PARTITION: MBR FOUND\r\n");
                boot_diag("EDITEK VFS: DISK FILESYSTEM MOUNTED\r\n");
            }
        }
    }
    if (!disk_vfs_ready)
        boot_diag("EDITEK VFS: USING RAM FILESYSTEM - NO VALID EDITEKFS PARTITION\r\n");
#ifdef EDITEK_QEMU_STORAGE_TEST
    if (storage_count && qemu_storage_selftest(&storage_devices[0])) {
        boot_diag("EDITEK STORAGE TEST: PASS\r\n");
    } else {
        boot_diag("EDITEK STORAGE TEST: FAIL\r\n");
        halt_forever();
    }
    if (!storage_count || !qemu_editekfs_persistence_test(&storage_devices[0], &qemu_storage_test_partition))
        halt_forever();
#endif
    boot_diag("EDITEK SCHEDULER TEST: BEGIN (TIMER DISABLED)\r\n");
    if (scheduler_selftest())
        boot_diag("EDITEK SCHEDULER TEST: PASS\r\n");
    else {
        boot_diag("EDITEK SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK THREAD SCHEDULER TEST: BEGIN\r\n");
    if (!managed_thread_selftest()) {
        boot_diag("EDITEK THREAD SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK THREAD SCHEDULER TEST: PASS\r\n");
    boot_diag("EDITEK BLOCKING SYNC TEST: BEGIN\r\n");
    if (!managed_sync_selftest()) {
        boot_diag("EDITEK BLOCKING SYNC TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BLOCKING SYNC TEST: PASS\r\n");
    editek_timer_init();
    boot_diag("EDITEK TIMER: CLOCK SOURCE INITIALIZED\r\n");
    for (unsigned wait = 0; editek_timer_ticks() < 5 && wait < 50000000u; ++wait)
        __asm__ volatile ("pause");
    if (editek_timer_ticks() >= 5) boot_diag("EDITEK TIMER TEST: PASS\r\n");
    else { boot_diag("EDITEK TIMER TEST: FAIL\r\n"); halt_forever(); }
    boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: BEGIN\r\n");
    if (!preemptive_scheduler_selftest()) {
        boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: PASS\r\n");
    boot_diag("EDITEK MANAGED PREEMPTION TEST: BEGIN\r\n");
    if (!managed_preemptive_scheduler_selftest()) {
        boot_diag("EDITEK MANAGED PREEMPTION TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK MANAGED PREEMPTION TEST: PASS\r\n");
    boot_diag("EDITEK USER MODE SYSCALL TEST: BEGIN\r\n");
    if (!user_mode_syscall_selftest()) {
        boot_diag("EDITEK USER MODE SYSCALL TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK USER MODE SYSCALL TEST: PASS\r\n");
#ifdef EDITEK_QEMU_STORAGE_TEST
    if (!file_manager_clipboard_selftest()) {
        boot_diag("EDITEK FILE MANAGER CLIPBOARD TEST: FAILED\r\n");
        halt_forever();
    }
    if (!qemu_package_launch_selftest()) {
        boot_diag("EDITEK INSTALLED PACKAGE TEST: FAIL\r\n");
        halt_forever();
    }
#endif

    boot_diag("EDITEK BOOT: RAM FILESYSTEM READY\r\n");
    int mouse_x=(int)(fb->width/2), mouse_y=(int)(fb->height/2);
    int menu_open=0, active_app=0, mouse_available=mouse_init(), packet_index=0;
    keyboard_irq_active = keyboard_irq_enable();
    boot_diag(keyboard_irq_active
        ? "EDITEK IOAPIC: ISA IRQ1 KEYBOARD ROUTED TO VECTOR 0x41\r\n"
        : "EDITEK IOAPIC: KEYBOARD IRQ ROUTING UNAVAILABLE - POLLING FALLBACK\r\n");
    mouse_irq_active = mouse_available && mouse_irq_enable();
    boot_diag(mouse_irq_active
        ? "EDITEK IOAPIC: ISA IRQ12 MOUSE ROUTED TO VECTOR 0x4C\r\n"
        : "EDITEK IOAPIC: MOUSE IRQ ROUTING UNAVAILABLE - POLLING FALLBACK\r\n");
    uint64_t keyboard_irq_reported = 0, mouse_irq_reported = 0;
    int window_dragging=0, drag_offset_x=0, drag_offset_y=0;
    int user_window_dragging=0, user_drag_offset_x=0, user_drag_offset_y=0;
    int user_window_resizing=0, user_resize_start_x=0, user_resize_start_y=0;
    int user_resize_start_width=0, user_resize_start_height=0;
    uint8_t packet[3]={0,0,0}, previous_buttons=0;
    settings_load();
    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
    boot_diag("EDITEK_KERNEL_READY\r\n");
    for (;;) {
        if (keyboard_irq_active && !keyboard_irq_reported &&
            editek_keyboard_irq_count_read()) {
            keyboard_irq_reported = 1;
            boot_diag("EDITEK IOAPIC: KEYBOARD INTERRUPT DELIVERED\r\n");
        }
        if (mouse_irq_active && !mouse_irq_reported &&
            editek_mouse_irq_count_read()) {
            mouse_irq_reported = 1;
            boot_diag("EDITEK IOAPIC: MOUSE INTERRUPT DELIVERED\r\n");
        }
        uint8_t byte;
        if(mouse_available && mouse_read(&byte)) {
            if(packet_index==0 && !(byte&0x08u)) continue;
            packet[packet_index++]=byte;
            if(packet_index==3) {
                packet_index=0;
                if(!(packet[0]&0xC0u)) {
                    int dx=(int)(int8_t)packet[1], dy=(int)(int8_t)packet[2];
                    mouse_x+=dx; mouse_y-=dy;
                    if(mouse_x<0) mouse_x=0;
                    if(mouse_y<0) mouse_y=0;
                    if(mouse_x>=(int)fb->width) mouse_x=(int)fb->width-1;
                    if(mouse_y>=(int)fb->height) mouse_y=(int)fb->height-1;
                    uint8_t buttons=packet[0]&7u;
                    int user_window_handled = 0;
                    if (user_window_resizing && (buttons & 1u)) {
                        int new_width = user_resize_start_width +
                                        mouse_x - user_resize_start_x;
                        int new_height = user_resize_start_height +
                                         mouse_y - user_resize_start_y;
                        if (new_width < 80) new_width = 80;
                        if (new_width > 640) new_width = 640;
                        if (new_height < 60) new_height = 60;
                        if (new_height > 480) new_height = 480;
                        (void)editek_window_resize(user_window_resizing,
                                                   (uint32_t)new_width,
                                                   (uint32_t)new_height);
                        user_window_handled = 1;
                    }
                    if (user_window_dragging && (buttons & 1u)) {
                        int new_x = mouse_x - user_drag_offset_x;
                        int new_y = mouse_y - user_drag_offset_y;
                        for (size_t wi = 0; wi < EDITEK_WINDOW_MAX; ++wi) {
                            editek_window_snapshot_t window;
                            if (!editek_window_get_snapshot(wi, &window) ||
                                window.handle != user_window_dragging) continue;
                            int max_x = fb->width > (uint64_t)window.width + 16u
                                ? (int)(fb->width - window.width - 16u) : 0;
                            int max_y = fb->height > (uint64_t)window.height + 42u
                                ? (int)(fb->height - window.height - 42u) : 0;
                            if (new_x < 0) new_x = 0;
                            if (new_y < 0) new_y = 0;
                            if (new_x > max_x) new_x = max_x;
                            if (new_y > max_y) new_y = max_y;
                            (void)editek_window_move(user_window_dragging,
                                                     new_x, new_y);
                            break;
                        }
                        user_window_handled = 1;
                    }
                    if (!(buttons & 1u)) {
                        user_window_dragging = 0;
                        user_window_resizing = 0;
                    }
                    if ((buttons & 1u) && !(previous_buttons & 1u)) {
                        int taskbar_handle = editek_window_taskbar_hit_test(
                            mouse_x, mouse_y, (uint32_t)fb->width,
                            (uint32_t)fb->height);
                        if (taskbar_handle > 0) {
                            (void)editek_window_restore(taskbar_handle);
                            user_window_handled = 1;
                            window_dragging = 0;
                        } else if (mouse_y < (int)fb->height -
                                   (fb->height < 300u ? 28 : 44)) {
                            int part = 0, window_x = 0, window_y = 0;
                            int handle = editek_window_hit_test(mouse_x, mouse_y,
                                                                &part,
                                                                &window_x,
                                                                &window_y);
                            if (handle > 0) {
                            (void)editek_window_focus(handle);
                            user_window_handled = 1;
                            window_dragging = 0;
                            if (part == 1) {
                                (void)editek_window_request_close(handle);
                            } else if (part == 6) {
                                (void)editek_window_minimize(handle);
                            } else if (part == 5) {
                                (void)editek_window_toggle_maximize(
                                    handle, (uint32_t)fb->width,
                                    (uint32_t)fb->height);
                            } else if (part == 2) {
                                user_window_dragging = handle;
                                user_drag_offset_x = mouse_x - window_x;
                                user_drag_offset_y = mouse_y - window_y;
                            } else if (part == 4) {
                                user_window_resizing = handle;
                                user_resize_start_x = mouse_x;
                                user_resize_start_y = mouse_y;
                                for (size_t wi = 0; wi < EDITEK_WINDOW_MAX; ++wi) {
                                    editek_window_snapshot_t window;
                                    if (!editek_window_get_snapshot(wi, &window) ||
                                        window.handle != handle) continue;
                                    user_resize_start_width = (int)window.width;
                                    user_resize_start_height = (int)window.height;
                                    break;
                                }
                            }
                            } else {
                                editek_window_clear_focus();
                            }
                        }
                    }
                    if (!user_window_dragging && !user_window_resizing)
                        (void)editek_window_dispatch_mouse(mouse_x, mouse_y,
                                                           buttons);
                    if (!user_window_handled && window_dragging &&
                        (buttons&1u) && active_app) {
                        if(window_dragging==1) {
                            int max_x=fb->width>(uint64_t)app_window_width?(int)(fb->width-(uint64_t)app_window_width):0;
                            int max_y=fb->height>(uint64_t)app_window_height?(int)(fb->height-(uint64_t)app_window_height):0;
                            app_window_x=mouse_x-drag_offset_x;
                            app_window_y=mouse_y-drag_offset_y;
                            if(app_window_x<0) app_window_x=0;
                            if(app_window_y<0) app_window_y=0;
                            if(app_window_x>max_x) app_window_x=max_x;
                            if(app_window_y>max_y) app_window_y=max_y;
                        } else {
                            int nw=mouse_x-app_window_x, nh=mouse_y-app_window_y;
                            int min_ww=fb->width<280?(int)fb->width:260;
                            int min_wh=fb->height<200?(int)fb->height:180;
                            int max_w=(int)fb->width-app_window_x, max_h=(int)fb->height-app_window_y;
                            if(nw<min_ww) nw=min_ww;
                            if(nh<min_wh) nh=min_wh;
                            if(nw>max_w) nw=max_w;
                            if(nh>max_h) nh=max_h;
                            app_window_width=nw; app_window_height=nh;
                        }
                    }
                    if (!(buttons&1u)) window_dragging=0;
                    if((buttons&1u) && !(previous_buttons&1u) &&
                       !user_window_handled) {
                        if(active_app) {
                            int ww=app_window_width, wh=app_window_height;
                            int wx=app_window_x, wy=app_window_y;
                            if(mouse_x>=wx+ww-34 && mouse_x<=wx+ww-10 &&
                               mouse_y>=wy+5 && mouse_y<=wy+30) {
                                if (active_app==7) { task_exit_confirm=0; task_status="UP DOWN SELECT  E REQUEST EXIT"; }
                                active_app=0;
                                window_dragging=0;
                            }
                            else if(mouse_x>=wx+ww-18 && mouse_x<=wx+ww-2 &&
                                    mouse_y>=wy+wh-18 && mouse_y<=wy+wh-2) {
                                window_dragging=2;
                            }
                            else if(mouse_x>=wx+4 && mouse_x<wx+ww-34 &&
                                    mouse_y>=wy+2 && mouse_y<=wy+34) {
                                window_dragging=1;
                                drag_offset_x=mouse_x-wx;
                                drag_offset_y=mouse_y-wy;
                            }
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
                            } else if(active_app==2 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+108 && mouse_y<wy+222) {
                                int row=(mouse_y-(wy+108))/38;
                                if(row>=0 && row<3) {
                                    settings_selected=(unsigned)row;
                                    settings_apply();
                                }
                            } else if(active_app==7 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+94 && mouse_y<wy+150) {
                                int row=(mouse_y-(wy+96))/14;
                                size_t count=task_process_count();
                                int index=task_scroll_offset+row;
                                if(row>=0 && row<4 && (size_t)index<count)
                                    task_selected=index;
                            } else if(active_app==6 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+92 && mouse_y<wy+245) {
                                int row=(mouse_y-(wy+96))/30;
                                int directory=applications_vfs_directory();
                                if(directory>=0 && row>=0 && row<5) {
                                    int index=apps_scroll_offset+row;
                                    if((size_t)index<vfs_child_count(directory)) {
                                        apps_selected=index;
                                        applications_launch_selected();
                                    }
                                }
                            }
                        } else if(menu_open) {
                            uint64_t mh=fb->height<410?fb->height-50:360;
                            int my0=(int)fb->height-(int)mh-52;
                            if(mouse_x>=8 && mouse_x<=348) {
                                if(mouse_y>=my0+80 && mouse_y<=my0+110) active_app=1;
                                else if(mouse_y>=my0+114 && mouse_y<=my0+144) active_app=2;
                                else if(mouse_y>=my0+148 && mouse_y<=my0+178) active_app=3;
                                else if(mouse_y>=my0+182 && mouse_y<=my0+212) { active_app=6; apps_import_mode=0; }
                                else if(mouse_y>=my0+216 && mouse_y<=my0+246) active_app=5;
                                else if(mouse_y>=my0+250 && mouse_y<=my0+280) active_app=4;
                                else if(mh>=350u && mouse_y>=my0+284 &&
                                        mouse_y<=my0+314) active_app=7;
                                if(active_app) menu_open=0;
                            }
                        } else {
                            uint64_t barh=fb->height<300?28:44;
                            if(mouse_y >= (int)fb->height-(int)barh) {
                                if(mouse_x>=8 && mouse_x<=76) menu_open=1;
                                else if(mouse_x>=86 && mouse_x<=164) active_app=1;
                                else if(mouse_x>=170 && mouse_x<=270) active_app=2;
                                else if(mouse_x>=274 && mouse_x<=370) active_app=3;
                            } else if(mouse_x>=12 && mouse_x<=112) {
                                if(mouse_y>=48 && mouse_y<=126) active_app=1;
                                else if(mouse_y>=140 && mouse_y<=218) active_app=2;
                                else if(mouse_y>=232 && mouse_y<=310) active_app=3;
                            }
                        }
                    }
                    previous_buttons=buttons;
                    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
                }
            }
        }
        int key=keyboard_read();
        int user_window_focused = editek_window_focused_handle() > 0;
        if (user_window_focused) {
            if (key >= 0) (void)editek_window_dispatch_key((uint32_t)key);
        } else {
        if (key==0x39 && !active_app) menu_open=!menu_open;
        if (key==0x01) {
            if (active_app==1 && files_mode) files_finish_input(0);
            else if (active_app==5 && installer_confirm) {
                installer_confirm=0;
                installer_status="INSTALLATION CANCELLED";
            } else if (active_app==6 && apps_uninstall_confirm) {
                apps_uninstall_confirm=0;
                apps_status="UNINSTALL CANCELLED";
            } else if (active_app==7 && task_exit_confirm) {
                task_exit_confirm=0;
                task_status="EXIT REQUEST CANCELLED";
            } else if(menu_open) menu_open=0;
            else if(active_app) { if(active_app==7) { task_exit_confirm=0; task_status="UP DOWN SELECT  E REQUEST EXIT"; } active_app=0; }
        }
        if (active_app==5 && !disk_vfs_ready && storage_partition_count) {
            if (key==0x48 && !installer_confirm) {
                if (installer_selected > 0) --installer_selected;
                installer_status="PARTITION SELECTED";
            }
            if (key==0x50 && !installer_confirm) {
                if ((size_t)(installer_selected+1) < storage_partition_count) ++installer_selected;
                installer_status="PARTITION SELECTED";
            }
            if (key==0x1C) {
                if (!installer_confirm) {
                    installer_confirm=1;
                    installer_status="CONFIRM TO FORMAT SELECTED PARTITION";
                } else if ((size_t)installer_selected < storage_partition_count) {
                    installer_status="INSTALLING EDITEK OS";
                    if (editekfs_install(&storage_partitions[installer_selected].device)) {
                        vfs_init();
                        files_clipboard_node = -1;
                        files_clipboard_parent = -1;
                        if (vfs_attach_storage(&storage_partitions[installer_selected].device)) {
                            disk_vfs_ready=1;
                            files_directory=0;
                            files_selected=0;
                            files_preview=-1;
                            files_status="INSTALLATION COMPLETE - DISK STORAGE READY";
                            installer_status="INSTALLATION COMPLETE";
                            installer_confirm=0;
                            active_app=1;
                        } else {
                            installer_status="INSTALL FAILED - FILESYSTEM VERIFY ERROR";
                            installer_confirm=0;
                        }
                    } else {
                        installer_status="INSTALL FAILED - DISK WRITE ERROR";
                        installer_confirm=0;
                    }
                }
            }
        }
        if(active_app==2) {
            if (key==0x48) {
                settings_selected = settings_selected ? settings_selected - 1u : 2u;
                settings_status = "SELECTED - ENTER TO APPLY";
            }
            if (key==0x50) {
                settings_selected = (settings_selected + 1u) % 3u;
                settings_status = "WALLPAPER SELECTED - PRESS ENTER TO APPLY";
            }
            if (key==0x1C) {
                settings_apply();
            }
        }
        if(active_app==7) {
            if (key==0x48) task_move_selection(-1);
            if (key==0x50) task_move_selection(1);
            if (key==0x12) {
                if (!task_process_count()) task_status="NO APPLICATION SELECTED";
                else if (task_exit_confirm) task_status="PRESS ENTER TO CONFIRM EXIT";
                else {
                    task_exit_confirm=1;
                    task_status="ENTER CONFIRM EXIT  ESC CANCEL";
                }
            }
            if (key==0x1C && task_exit_confirm) {
                task_request_exit_selected();
                task_exit_confirm=0;
            }
        }
        if(active_app==6) {
            if (key==0x48) applications_move_selection(-1);
            if (key==0x50) applications_move_selection(1);
            if (!apps_import_mode && key==0x20 && !apps_uninstall_confirm) {
                int selected = applications_selected_node();
                const vfs_node_t *entry = vfs_get(selected);
                if (entry && entry->type == VFS_DIRECTORY) {
                    apps_uninstall_confirm=1;
                    apps_status="PRESS ENTER TO CONFIRM UNINSTALL";
                } else {
                    apps_status="NO APPLICATION SELECTED";
                }
            } else if (key==0x1C) {
                if (apps_uninstall_confirm) applications_uninstall_selected();
                else applications_launch_selected();
            }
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
                    if (id == files_clipboard_node) {
                        files_clipboard_node = -1;
                        files_clipboard_parent = -1;
                        files_clipboard_move = 0;
                    }
                    files_status=vfs_delete(id) ? "ITEM DELETED" : "CANNOT DELETE - FOLDER MUST BE EMPTY";
                    files_clamp_selection();
                }
                if(files_preview<0 && key==0x42) files_copy_selected(0); /* F8 */
                if(files_preview<0 && key==0x43) files_copy_selected(1); /* F9 */
                if(files_preview<0 && key==0x44) files_paste_clipboard(); /* F10 */
                if(files_preview>=0 && key==0x12) {
                    const vfs_node_t *entry=vfs_get(files_preview);
                    if(entry && entry->type==VFS_FILE) files_begin_input(4,entry->content);
                }
            }
        }
        if(key==0x3B) { active_app=1; menu_open=0; } /* F1 opens Files */
        if(key==0x3C) { active_app=2; menu_open=0; } /* F2 opens Settings */
        if(key==0x3D) { active_app=3; menu_open=0; } /* F3 opens About */
        if(key==0x3E) { active_app=4; menu_open=0; } /* F4 opens Diagnostics */
        if(key==0x3F) { active_app=5; menu_open=0; installer_confirm=0; } /* F5 opens Installer */
        if(key==0x40) { active_app=6; apps_import_mode=0; apps_uninstall_confirm=0; menu_open=0; } /* F6 opens Applications */
        if(key==0x41) { active_app=6; apps_import_mode=1; apps_uninstall_confirm=0; menu_open=0; scan_external_packages(); } /* F7 imports .edp */
        if(key==0x42) { active_app=7; menu_open=0; } /* F8 opens Task Manager */
        }
        int window_redraw = editek_window_take_redraw_request();
        if(key>=0 || window_redraw)
            redraw(fb,menu_open,active_app,mouse_x,mouse_y);
        scheduler_yield();
        (void)scheduler_reap_exited_processes();
    }
}
