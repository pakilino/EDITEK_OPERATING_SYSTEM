#ifndef EDITEK_APPS_H
#define EDITEK_APPS_H
#include <stddef.h>
typedef enum {
    EAPP_FILES=1, EAPP_SETTINGS, EAPP_ABOUT, EAPP_TERMINAL,
    EAPP_TEXT_EDITOR, EAPP_SYSTEM_MONITOR
} editek_app_id_t;
typedef struct { editek_app_id_t id; const char *name; const char *description; } editek_app_info_t;
size_t editek_app_count(void);
const editek_app_info_t *editek_app_at(size_t index);
const editek_app_info_t *editek_app_find(editek_app_id_t id);
#endif
