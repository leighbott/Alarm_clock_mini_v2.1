#pragma once

#include <lvgl.h>

enum class UiHomePageAction {
    NONE = 0,
    CANCEL,
    ACCEPT,
};

void ui_home_page_menu_init();

// The main 3-column list screen shown when the session is first entered.
// Controls on this list: left-rotate moves highlight, right-rotate opens the
// selected item/Background editor, right-press saves the session to NVS and exits,
// left-press cancels the session. Submenus load their own screens internally while
// the router stays in SETTINGS_HOME_PAGE.
lv_obj_t *ui_home_page_menu_get_screen();

// Captures the NVS baseline and in-memory draft for a new Home Page edit session.
void ui_home_page_menu_on_enter();

// While positioning in the Move editor, the actual Home screen is displayed with
// a live flash preview; reports whether that is currently the case.
bool ui_home_page_menu_is_editing();

// External forced exit (e.g. alarm event calling settings_menu_return_home()):
// stops flash/preview timers, discards any uncommitted draft preview back to the
// session baseline, and writes nothing to NVS. Safe to call at any time.
void ui_home_page_menu_abort_session();

UiHomePageAction ui_home_page_menu_handle_inputs(int32_t enc1_delta,
                                                 int32_t enc2_delta,
                                                 bool enc1_pressed,
                                                 bool enc2_pressed);
