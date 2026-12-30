#include "installer_flow.h"

#include <assert.h>
#include <stdio.h>

static void test_source_requires_a_valid_v1_partition(void) {
    edi_installer_flow_t flow;
    edi_installer_flow_reset(&flow);
    edi_installer_flow_begin(&flow);
    edi_installer_flow_move(&flow, 5, 1);
    assert(flow.selected == 1);
    assert(!edi_installer_flow_select_source(&flow, 5, 0));
    assert(flow.mode == EDI_INSTALLER_FLOW_SOURCE);
    assert(edi_installer_flow_select_source(&flow, 5, 1));
    assert(flow.mode == EDI_INSTALLER_FLOW_DESTINATION);
    assert(flow.source == 1 && flow.selected == 0);
    assert(!edi_installer_flow_can_confirm(&flow, 5));
}

static void test_destination_must_be_distinct_and_confirmation_gated(void) {
    edi_installer_flow_t flow;
    edi_installer_flow_begin(&flow);
    assert(edi_installer_flow_select_source(&flow, 4, 1));
    assert(!edi_installer_flow_select_destination(&flow, 4));
    assert(flow.mode == EDI_INSTALLER_FLOW_DESTINATION);
    edi_installer_flow_move(&flow, 4, 1);
    assert(flow.selected == 1);
    assert(edi_installer_flow_select_destination(&flow, 4));
    assert(flow.selected == 1);
    assert(flow.mode == EDI_INSTALLER_FLOW_CONFIRM);
    assert(edi_installer_flow_can_confirm(&flow, 4));
    edi_installer_flow_move(&flow, 4, 1);
    assert(flow.selected == 1);
}

static void test_scroll_tracks_selection_for_long_partition_lists(void) {
    edi_installer_flow_t flow;
    edi_installer_flow_reset(&flow);
    for (int i = 0; i < 6; ++i)
        edi_installer_flow_move(&flow, 8, 1);
    assert(flow.selected == 6);
    assert(flow.scroll == 4);
    assert(edi_installer_flow_first_visible(&flow, 8) == 4);
    edi_installer_flow_move(&flow, 8, -1);
    assert(flow.selected == 5 && flow.scroll == 4);
    edi_installer_flow_move(&flow, 8, -1);
    assert(flow.selected == 4 && flow.scroll == 4);
    edi_installer_flow_move(&flow, 8, -1);
    assert(flow.selected == 3 && flow.scroll == 3);
    assert(edi_installer_flow_first_visible(&flow, 8) == 3);
}

static void test_navigation_supports_all_kernel_partition_slots(void) {
    edi_installer_flow_t flow;
    edi_installer_flow_begin(&flow);
    for (size_t i = 0; i < 511u; ++i)
        edi_installer_flow_move(&flow, 512u, 1);
    assert(flow.selected == 511);
    assert(flow.scroll == 506);
    assert(edi_installer_flow_first_visible(&flow, 512u) == 506u);
    edi_installer_flow_move(&flow, 512u, 1);
    assert(flow.selected == 511);
    edi_installer_flow_move(&flow, 512u, -1);
    assert(flow.selected == 510);
    assert(flow.scroll == 506);
}

static void test_cancel_resets_unconfirmed_destructive_selection(void) {
    edi_installer_flow_t flow;
    edi_installer_flow_begin(&flow);
    assert(edi_installer_flow_select_source(&flow, 3, 1));
    edi_installer_flow_move(&flow, 3, 1);
    assert(edi_installer_flow_select_destination(&flow, 3));
    assert(edi_installer_flow_can_confirm(&flow, 3));
    edi_installer_flow_cancel(&flow);
    assert(flow.mode == EDI_INSTALLER_FLOW_NORMAL);
    assert(flow.source == -1 && flow.destination == -1);
    assert(flow.selected == 0 && flow.scroll == 0);
    assert(!edi_installer_flow_can_confirm(&flow, 3));
}

int main(void) {
    test_source_requires_a_valid_v1_partition();
    test_destination_must_be_distinct_and_confirmation_gated();
    test_scroll_tracks_selection_for_long_partition_lists();
    test_navigation_supports_all_kernel_partition_slots();
    test_cancel_resets_unconfirmed_destructive_selection();
    puts("installer flow tests: PASS");
    return 0;
}
