#include "app_package.h"
#include "process.h"
#include "executable_format.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EDIPACK_MAX_EXECUTABLE (64u * 1024u * 1024u)
#define EDIPACK_USER_TOP 0x0000800000000000ULL

_Static_assert(sizeof(editek_package_header_t) == 64u, "package header ABI");
_Static_assert(sizeof(editek_package_manifest_t) == 136u, "package manifest ABI");
_Static_assert(sizeof(editek_executable_header_t) == 64u, "EDX header ABI");
_Static_assert(sizeof(editek_executable_segment_t) == 40u, "EDX segment ABI");

static void usage(const char *program) {
    fprintf(stderr,
        "Usage: %s --id APP_ID --name DISPLAY_NAME --version VERSION "
        "--executable FILE.EDX --output FILE.EDP [--executable-name NAME.EDX] "
        "[--permissions window,file-read,file-write,clipboard-read,clipboard-write]\n",
        program);
}

static int parse_permissions(const char *text, uint32_t *flags) {
    if (!flags) return 0;
    if (!text || !*text || !strcmp(text, "none")) {
        *flags = 0;
        return 1;
    }
    uint32_t result = 0;
    const char *start = text;
    for (const char *cursor = text;; ++cursor) {
        if (*cursor != ',' && *cursor != 0) continue;
        size_t length = (size_t)(cursor - start);
        uint32_t bit = 0;
        if (length == 6u && !memcmp(start, "window", 6u))
            bit = EDI_PROCESS_CAP_WINDOW;
        else if (length == 9u && !memcmp(start, "file-read", 9u))
            bit = EDI_PROCESS_CAP_FILE_READ;
        else if (length == 10u && !memcmp(start, "file-write", 10u))
            bit = EDI_PROCESS_CAP_FILE_WRITE;
        else if (length == 14u && !memcmp(start, "clipboard-read", 14u))
            bit = EDI_PROCESS_CAP_CLIPBOARD_READ;
        else if (length == 15u && !memcmp(start, "clipboard-write", 15u))
            bit = EDI_PROCESS_CAP_CLIPBOARD_WRITE;
        else
            return 0;
        result |= bit;
        if (!*cursor) break;
        start = cursor + 1;
        if (!*start) return 0;
    }
    *flags = result;
    return 1;
}

static int safe_component(const char *text, size_t maximum, int dots) {
    size_t length = strlen(text);
    if (!length || length > maximum ||
        (length == 1u && text[0] == '.') ||
        (length == 2u && text[0] == '.' && text[1] == '.'))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              (dots && c == '.')))
            return 0;
    }
    return 1;
}

static int safe_display_name(const char *text) {
    size_t length = strlen(text);
    if (!length || length > EDI_PACKAGE_DISPLAY_NAME_MAX) return 0;
    for (size_t i = 0; i < length; ++i)
        if ((unsigned char)text[i] < 32u || (unsigned char)text[i] > 126u)
            return 0;
    return 1;
}

static int valid_executable_name(const char *name) {
    size_t length = strlen(name);
    if (length < 5u || length > EDI_PACKAGE_EXECUTABLE_NAME_MAX ||
        name[length - 4u] != '.' ||
        name[length - 3u] != 'E' ||
        name[length - 2u] != 'D' ||
        name[length - 1u] != 'X')
        return 0;
    return safe_component(name, EDI_PACKAGE_EXECUTABLE_NAME_MAX, 1);
}

static uint64_t payload_hash(const uint8_t *manifest, size_t manifest_size,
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

static int range_valid(uint64_t offset, uint64_t length, size_t size) {
    return offset <= size && length <= (uint64_t)size - offset;
}

static uint64_t executable_checksum(const uint8_t *image, size_t size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = sizeof(editek_executable_header_t); i < size; ++i) {
        hash ^= image[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static int validate_executable(const uint8_t *image, size_t image_size) {
    if (!image || image_size < sizeof(editek_executable_header_t) ||
        image_size > EDIPACK_MAX_EXECUTABLE)
        return 0;
    const editek_executable_header_t *header =
        (const editek_executable_header_t *)image;
    if (memcmp(header->magic, EDI_EXECUTABLE_MAGIC, 8) != 0 ||
        header->version != EDI_EXECUTABLE_VERSION ||
        header->architecture != EDI_EXECUTABLE_ARCH_X86_64 ||
        header->header_size != sizeof(*header) ||
        header->image_size != image_size ||
        !header->segment_count ||
        header->segment_count > EDI_EXECUTABLE_MAX_SEGMENTS ||
        header->segment_table_offset != sizeof(*header) ||
        (header->payload_offset & 15u) ||
        header->payload_offset > image_size ||
        !range_valid(header->segment_table_offset,
            (uint64_t)header->segment_count *
                sizeof(editek_executable_segment_t), image_size) ||
        header->segment_table_offset +
            (uint64_t)header->segment_count *
                sizeof(editek_executable_segment_t) > header->payload_offset ||
        header->entry < 0x10000u || header->entry >= EDIPACK_USER_TOP ||
        header->checksum != executable_checksum(image, image_size))
        return 0;

    const editek_executable_segment_t *segments =
        (const editek_executable_segment_t *)(image +
            header->segment_table_offset);
    int entry_executable = 0;
    for (uint32_t i = 0; i < header->segment_count; ++i) {
        const editek_executable_segment_t *segment = &segments[i];
        if (!segment->memory_size ||
            segment->file_size > segment->memory_size ||
            segment->file_offset < header->payload_offset ||
            !range_valid(segment->file_offset, segment->file_size,
                         image_size) ||
            segment->virtual_address < 0x10000u ||
            segment->virtual_address >= EDIPACK_USER_TOP ||
            (segment->virtual_address & (EDI_EXECUTABLE_PAGE_SIZE - 1u)) ||
            segment->memory_size >
                EDIPACK_USER_TOP - segment->virtual_address ||
            (segment->flags & ~7u) ||
            ((segment->flags & 3u) == 3u) ||
            segment->alignment != EDI_EXECUTABLE_PAGE_SIZE)
            return 0;
        uint64_t end = segment->virtual_address + segment->memory_size;
        uint64_t rounded = (end + EDI_EXECUTABLE_PAGE_SIZE - 1u) &
                           ~(uint64_t)(EDI_EXECUTABLE_PAGE_SIZE - 1u);
        if (rounded < end || rounded > EDIPACK_USER_TOP) return 0;
        if ((segment->flags & EDI_EXECUTABLE_FLAG_EXEC) &&
            header->entry >= segment->virtual_address &&
            header->entry < end)
            entry_executable = 1;

        for (uint32_t j = 0; j < i; ++j) {
            const editek_executable_segment_t *previous = &segments[j];
            uint64_t previous_end =
                previous->virtual_address + previous->memory_size;
            uint64_t previous_rounded =
                (previous_end + EDI_EXECUTABLE_PAGE_SIZE - 1u) &
                ~(uint64_t)(EDI_EXECUTABLE_PAGE_SIZE - 1u);
            if (segment->virtual_address < previous_rounded &&
                rounded > previous->virtual_address)
                return 0;
            if (segment->file_size && previous->file_size &&
                segment->file_offset < previous->file_offset +
                    previous->file_size &&
                segment->file_offset + segment->file_size >
                    previous->file_offset)
                return 0;
        }
    }
    return entry_executable;
}

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return 0; }
    long length = ftell(file);
    if (length <= 0 || (uint64_t)length > EDIPACK_MAX_EXECUTABLE) {
        fclose(file);
        return 0;
    }
    if (fseek(file, 0, SEEK_SET) != 0) { fclose(file); return 0; }
    uint8_t *data = malloc((size_t)length);
    if (!data) { fclose(file); return 0; }
    if (fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return 0;
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

int main(int argc, char **argv) {
    const char *app_id = 0, *display_name = 0, *version = 0;
    const char *executable_path = 0, *output_path = 0;
    const char *executable_name_arg = 0;
    const char *permissions_arg = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--help")) { usage(argv[0]); return 0; }
        if (i + 1 >= argc) { usage(argv[0]); return 2; }
        const char *value = argv[++i];
        if (!strcmp(argv[i - 1], "--id")) app_id = value;
        else if (!strcmp(argv[i - 1], "--name")) display_name = value;
        else if (!strcmp(argv[i - 1], "--version")) version = value;
        else if (!strcmp(argv[i - 1], "--executable")) executable_path = value;
        else if (!strcmp(argv[i - 1], "--output")) output_path = value;
        else if (!strcmp(argv[i - 1], "--executable-name"))
            executable_name_arg = value;
        else if (!strcmp(argv[i - 1], "--permissions"))
            permissions_arg = value;
        else { usage(argv[0]); return 2; }
    }

    if (!app_id || !display_name || !version || !executable_path ||
        !output_path ||
        !safe_component(app_id, EDI_PACKAGE_APP_ID_MAX, 1) ||
        !safe_display_name(display_name) ||
        !safe_component(version, EDI_PACKAGE_VERSION_TEXT_MAX, 1)) {
        usage(argv[0]);
        return 2;
    }
    uint32_t permission_flags = 0;
    if (!parse_permissions(permissions_arg, &permission_flags)) {
        fprintf(stderr, "Invalid application permissions.\n");
        return 2;
    }

    char executable_name[EDI_PACKAGE_EXECUTABLE_NAME_MAX + 1u] = {0};
    if (executable_name_arg) {
        if (!valid_executable_name(executable_name_arg)) {
            fprintf(stderr, "Invalid executable name (expected NAME.EDX).\n");
            return 2;
        }
        memcpy(executable_name, executable_name_arg,
               strlen(executable_name_arg) + 1u);
    } else {
        size_t id_length = strlen(app_id);
        if (id_length > EDI_PACKAGE_EXECUTABLE_NAME_MAX - 4u) {
            fprintf(stderr, "App ID is too long; provide --executable-name.\n");
            return 2;
        }
        for (size_t i = 0; i < id_length; ++i)
            executable_name[i] = (char)toupper((unsigned char)app_id[i]);
        memcpy(executable_name + id_length, ".EDX", 5u);
    }

    size_t executable_size = 0;
    uint8_t *executable = read_file(executable_path, &executable_size);
    if (!executable) {
        fprintf(stderr, "Could not read executable or file exceeds 64 MiB.\n");
        return 1;
    }
    if (!validate_executable(executable, executable_size)) {
        fprintf(stderr, "Executable is not a valid native EDITEK x86-64 image.\n");
        free(executable);
        return 1;
    }

    size_t package_size = sizeof(editek_package_header_t) +
                          sizeof(editek_package_manifest_t) +
                          executable_size;
    uint8_t *package = calloc(1, package_size);
    if (!package) { free(executable); return 1; }

    editek_package_header_t *header =
        (editek_package_header_t *)package;
    memcpy(header->magic, "EDITEKP1", 8);
    header->version = EDI_PACKAGE_VERSION;
    header->architecture = EDI_PACKAGE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->manifest_size = sizeof(editek_package_manifest_t);
    header->manifest_offset = sizeof(*header);
    header->executable_offset = sizeof(*header) +
                                sizeof(editek_package_manifest_t);
    header->executable_size = executable_size;
    header->package_size = package_size;

    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + header->manifest_offset);
    memcpy(manifest->app_id, app_id, strlen(app_id));
    memcpy(manifest->display_name, display_name, strlen(display_name));
    memcpy(manifest->version, version, strlen(version));
    memcpy(manifest->executable_name, executable_name,
           strlen(executable_name));
    manifest->flags = permission_flags;
    memcpy(package + header->executable_offset, executable, executable_size);
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    executable_size);

    FILE *output = fopen(output_path, "wb");
    if (!output) {
        fprintf(stderr, "Could not create output package.\n");
        free(package); free(executable); return 1;
    }
    size_t written = fwrite(package, 1, package_size, output);
    int close_status = fclose(output);
    int success = written == package_size && close_status == 0;
    if (!success) {
        fprintf(stderr, "Failed while writing package.\n");
        free(package); free(executable); return 1;
    }
    printf("Created %s (%zu bytes) for %s.\n",
           output_path, package_size, app_id);
    free(package);
    free(executable);
    return 0;
}
