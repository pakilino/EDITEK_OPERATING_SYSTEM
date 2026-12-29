#ifndef EDITEK_INSTALLER_FLOW_H
#define EDITEK_INSTALLER_FLOW_H

#include <stddef.h>

#define EDI_INSTALLER_FLOW_VISIBLE_ROWS 3u

enum {
    EDI_INSTALLER_FLOW_NORMAL = 0,
    EDI_INSTALLER_FLOW_SOURCE = 1,
    EDI_INSTALLER_FLOW_DESTINATION = 2,
    EDI_INSTALLER_FLOW_CONFIRM = 3
};

typedef struct {
    int mode;
    int selected;
    int scroll;
    int source;
    int destination;
} edi_installer_flow_t;

void edi_installer_flow_reset(edi_installer_flow_t *flow);
void edi_installer_flow_begin(edi_installer_flow_t *flow);
void edi_installer_flow_cancel(edi_installer_flow_t *flow);
void edi_installer_flow_move(edi_installer_flow_t *flow,
                             size_t partition_count, int direction);
int edi_installer_flow_select_source(edi_installer_flow_t *flow,
                                     size_t partition_count, int is_v1);
int edi_installer_flow_select_destination(edi_installer_flow_t *flow,
                                          size_t partition_count);
int edi_installer_flow_can_confirm(const edi_installer_flow_t *flow,
                                   size_t partition_count);
size_t edi_installer_flow_first_visible(const edi_installer_flow_t *flow,
                                        size_t partition_count);

#endif
