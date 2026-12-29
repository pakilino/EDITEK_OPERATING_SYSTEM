#include "installer_flow.h"

void edi_installer_flow_reset(edi_installer_flow_t *flow) {
    if (!flow) return;
    flow->mode = EDI_INSTALLER_FLOW_NORMAL;
    flow->selected = 0;
    flow->scroll = 0;
    flow->source = -1;
    flow->destination = -1;
}

void edi_installer_flow_begin(edi_installer_flow_t *flow) {
    if (!flow) return;
    flow->mode = EDI_INSTALLER_FLOW_SOURCE;
    flow->selected = 0;
    flow->scroll = 0;
    flow->source = -1;
    flow->destination = -1;
}

void edi_installer_flow_cancel(edi_installer_flow_t *flow) {
    edi_installer_flow_reset(flow);
}

void edi_installer_flow_move(edi_installer_flow_t *flow,
                             size_t partition_count, int direction) {
    if (!flow || flow->mode == EDI_INSTALLER_FLOW_CONFIRM ||
        !partition_count || !direction) return;
    if (direction < 0) {
        if (flow->selected > 0) --flow->selected;
    } else if ((size_t)(flow->selected + 1) < partition_count) {
        ++flow->selected;
    }
    if (flow->selected < flow->scroll)
        flow->scroll = flow->selected;
    if (flow->selected >= flow->scroll +
                          (int)EDI_INSTALLER_FLOW_VISIBLE_ROWS)
        flow->scroll = flow->selected -
                       (int)EDI_INSTALLER_FLOW_VISIBLE_ROWS + 1;
}

int edi_installer_flow_select_source(edi_installer_flow_t *flow,
                                     size_t partition_count, int is_v1) {
    if (!flow || flow->mode != EDI_INSTALLER_FLOW_SOURCE ||
        flow->selected < 0 || (size_t)flow->selected >= partition_count ||
        !is_v1) return 0;
    flow->source = flow->selected;
    flow->destination = -1;
    flow->mode = EDI_INSTALLER_FLOW_DESTINATION;
    flow->selected = 0;
    flow->scroll = 0;
    return 1;
}

int edi_installer_flow_select_destination(edi_installer_flow_t *flow,
                                          size_t partition_count) {
    if (!flow || flow->mode != EDI_INSTALLER_FLOW_DESTINATION ||
        flow->selected < 0 || (size_t)flow->selected >= partition_count ||
        flow->selected == flow->source) return 0;
    flow->destination = flow->selected;
    flow->mode = EDI_INSTALLER_FLOW_CONFIRM;
    return 1;
}

int edi_installer_flow_can_confirm(const edi_installer_flow_t *flow,
                                   size_t partition_count) {
    return flow &&
           flow->mode == EDI_INSTALLER_FLOW_CONFIRM &&
           flow->source >= 0 && flow->destination >= 0 &&
           (size_t)flow->source < partition_count &&
           (size_t)flow->destination < partition_count &&
           flow->source != flow->destination;
}

size_t edi_installer_flow_first_visible(const edi_installer_flow_t *flow,
                                        size_t partition_count) {
    if (!flow || !partition_count) return 0;
    size_t visible = partition_count < EDI_INSTALLER_FLOW_VISIBLE_ROWS
        ? partition_count : EDI_INSTALLER_FLOW_VISIBLE_ROWS;
    size_t first = flow->scroll < 0 ? 0u : (size_t)flow->scroll;
    if (first + visible > partition_count)
        first = partition_count > visible ? partition_count - visible : 0u;
    return first;
}
