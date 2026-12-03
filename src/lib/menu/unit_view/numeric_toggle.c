/* Starting or stopping the numeric panel thread. */

#include "fft/menu/menu_list.h"
#include "fft/party/unit_panel.h"
#include "fft/sys/thread.h"
#include "psx/types.h"

/* Starts unit_panel_numbers_thread in the numeric panel slot (parameter
 * g_unit_panel_numeric_panel_params) when `enable` is set and the slot
 * is idle; requests it to stop otherwise. */
void unit_panel_toggle_numbers_thread(s32 enable) {
    if (enable != 0) {
        if (!thread_is_running(THREAD_SCREEN_SLOT_NUMERIC_PANEL)) {
            thread_start(THREAD_SCREEN_SLOT_NUMERIC_PANEL, unit_panel_numbers_thread);
            thread_set_parameters(THREAD_SCREEN_SLOT_NUMERIC_PANEL, (s32)&g_unit_panel_numeric_panel_params, 0, 0);
        }
    } else {
        menu_thread_request_stop(THREAD_SCREEN_SLOT_NUMERIC_PANEL);
    }
}
