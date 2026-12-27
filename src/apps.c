#include "apps.h"
static const editek_app_info_t apps[] = {
    {EAPP_FILES,"FILES","Browse the in-memory file system"},
    {EAPP_SETTINGS,"SETTINGS","Configure desktop session"},
    {EAPP_ABOUT,"ABOUT","EDITEK OS information"},
    {EAPP_TERMINAL,"TERMINAL","Command interface (foundation)"},
    {EAPP_TEXT_EDITOR,"TEXT EDITOR","Text editing service (foundation)"},
    {EAPP_SYSTEM_MONITOR,"SYSTEM MONITOR","System telemetry (foundation)"}
};
size_t editek_app_count(void) { return sizeof(apps)/sizeof(apps[0]); }
const editek_app_info_t *editek_app_at(size_t i) {
    return i<editek_app_count() ? &apps[i] : 0;
}
const editek_app_info_t *editek_app_find(editek_app_id_t id) {
    for (size_t i=0;i<editek_app_count();++i) if(apps[i].id==id) return &apps[i];
    return 0;
}
