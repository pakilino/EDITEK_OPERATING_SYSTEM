#ifndef EDITEK_APP_DATA_H
#define EDITEK_APP_DATA_H

#include <stddef.h>
#include <stdint.h>

#define EDI_APP_DATA_NAME_MAX 24u
#define EDI_APP_FILE_LIST_MAX 64u

typedef struct {
    char name[EDI_APP_DATA_NAME_MAX + 1u];
    uint64_t size;
} editek_app_file_entry_t;

int editek_app_data_root_ensure(const char *application_id);
int editek_app_file_read(const char *application_id, const char *name,
                         void *buffer, size_t capacity, size_t *bytes_read);
int editek_app_file_write(const char *application_id, const char *name,
                          const void *data, size_t size);
int editek_app_file_delete(const char *application_id, const char *name);
int editek_app_file_list(const char *application_id,
                         editek_app_file_entry_t *entries,
                         size_t capacity, size_t *entry_count);

#endif
