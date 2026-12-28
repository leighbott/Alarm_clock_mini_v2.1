#include "ui_home_page_menu.h"

#include "manager_storage.h"
#include "ui_main_screen.h"

#include <lvgl.h>
#include <stdio.h>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
static constexpr int HEADER_H = 34;
static constexpr int CONTENT_Y = 36;
static constexpr int CONTENT_H = DISP_H - CONTENT_Y;
static constexpr int ROW_H = 24; // matches main Settings list (22 px box + 2 px gap)
static constexpr int POS_STEP = 2; // px per encoder detent
static constexpr int POS_LIMIT_X = 800; // allow moving elements off the visible display
static constexpr int POS_LIMIT_Y = 400;

// Element 5 is the Nap Timer label, reusing the retired "Time Until" NVS slot.
static constexpr uint8_t NAP_ELEMENT_INDEX = 5;
static constexpr uint8_t ELEMENT_ROW_COUNT = UI_HOME_ELEMENT_COUNT_MAIN;
static constexpr uint8_t BACKGROUND_ROW_INDEX = ELEMENT_ROW_COUNT;
static constexpr uint8_t ROW_COUNT = BACKGROUND_ROW_INDEX + 1; // 11 elements + Background

static constexpr uint8_t CARD_COUNT = 4;
enum class ItemCard : uint8_t { MOVE = 0, COLOUR = 1, FONT_SIZE = 2, ON_OFF = 3 };

// Four-card geometry: 4 x 98 px + 3 x 7 px gaps = 413 px, centred with ~7 px margins.
static constexpr int CARD_W = 98;
static constexpr int CARD_GAP = 7;
static constexpr int CARDS_START_X = 7;
static constexpr int CARD_TITLE_H = 20;
static constexpr int CARD_Y = 24;
static constexpr int CARD_H = 78;

// Colour editor geometry mirrors ui_led_color_menu.cpp.
static constexpr int COLOR_TITLE_H = 20;
static constexpr int COLOR_FIELD_W = 84;
static constexpr int COLOR_FIELD_H = 70;
static constexpr int COLOR_FIELD_Y = COLOR_TITLE_H + 4;
static constexpr int COLOR_COL_W = 150;
static constexpr int COLOR_COL_GAP = 20;
static constexpr int COLOR_COLS_START_X = (DISP_W - (2 * COLOR_COL_W + COLOR_COL_GAP)) / 2;
static constexpr int HUE_CIRCLE_SIZE = 58;
static constexpr int SAT_ARC_SIZE = 58;

// List display order for the movable elements (storage/element index values).
// "Weekday" (element 10) is shown above "Day/Month" (element 3) in the list,
// while NVS storage indices stay unchanged to avoid reshuffling saved configs.
static const uint8_t ELEMENT_ROW_ORDER[ELEMENT_ROW_COUNT] = {0, 1, 2, 10, 3, 4, 5, 6, 7, 8, 9};

static const uint8_t FONT_SIZES[] = {16, 24, 32, 48, 64, 80};
static constexpr uint8_t FONT_SIZES_COUNT = sizeof(FONT_SIZES) / sizeof(FONT_SIZES[0]);

enum class HpState {
    LIST = 0,
    ITEM_MENU,
    MOVE,
    COLOR,
};

enum class ColorField : uint8_t { HUE = 0, SAT = 1 };

enum class DeferredAction : uint8_t {
    NONE = 0,
    ITEM_RETURN,     // back to main list after item-menu flash
    COLOR_RETURN,    // back to item menu or main list after colour flash
    SESSION_CANCEL,  // finish session -> UiHomePageAction::CANCEL
    SESSION_ACCEPT,  // finish session -> UiHomePageAction::ACCEPT
};

struct HeaderRefs {
    lv_obj_t *cancel_bg;
    lv_obj_t *accept_bg;
    lv_obj_t *title;
};

static lv_obj_t *g_list_screen = nullptr;
static lv_obj_t *g_item_screen = nullptr;
static lv_obj_t *g_color_screen = nullptr;

static lv_obj_t *g_rows[ROW_COUNT] = {nullptr};
static lv_obj_t *g_row_labels[ROW_COUNT] = {nullptr};
static lv_obj_t *g_row_swatches[ROW_COUNT] = {nullptr};
static lv_obj_t *g_row_status[ROW_COUNT] = {nullptr};

static lv_obj_t *g_item_cards[CARD_COUNT] = {nullptr};
static lv_obj_t *g_move_summary_label = nullptr;
static lv_obj_t *g_item_color_swatch = nullptr;
static lv_obj_t *g_font_arc = nullptr;
static lv_obj_t *g_font_num_label = nullptr;
static lv_obj_t *g_onoff_label = nullptr;

static lv_obj_t *g_hue_shell = nullptr;
static lv_obj_t *g_hue_circle = nullptr;
static lv_obj_t *g_sat_shell = nullptr;
static lv_obj_t *g_sat_arc = nullptr;
static lv_obj_t *g_sat_value_label = nullptr;

static HeaderRefs g_list_header = {nullptr, nullptr, nullptr};
static HeaderRefs g_item_header = {nullptr, nullptr, nullptr};
static HeaderRefs g_color_header = {nullptr, nullptr, nullptr};
static HeaderRefs *g_active_header = &g_list_header;

static HpState g_state = HpState::LIST;
static bool g_session_active = false;
static uint8_t g_selected_row = 0;
static uint8_t g_item_card = 0;
static uint8_t g_editing_element = 0; // explicit element index for submenus/flash timers

// Session baseline (from NVS) and editable draft; neither touches NVS until Save.
static UiElementConfig g_baseline[UI_HOME_ELEMENT_COUNT_MAIN];
static UiElementConfig g_draft[UI_HOME_ELEMENT_COUNT_MAIN];
static uint16_t g_baseline_bg = 0x0000;
static uint16_t g_draft_bg = 0x0000;

// Per-submenu snapshots for Cancel restore.
static UiElementConfig g_item_entry;
static int16_t g_move_entry_x = 0;
static int16_t g_move_entry_y = 0;

static bool g_color_is_background = false;
static bool g_color_return_to_item = false;
static ColorField g_color_field = ColorField::HUE;
static uint16_t g_hue = 0;          // 0-359
static uint8_t g_sat = 100;         // 0-100
static uint16_t g_color_live_rgb565 = 0;   // exact entry colour until adjusted, then HSV V=100
static uint16_t g_color_entry_rgb565 = 0;  // element draft colour at Colour editor entry
static bool g_color_entry_customized = false;
static uint16_t g_color_entry_bg = 0;      // background draft colour at Colour editor entry

static lv_timer_t *g_flash_timer = nullptr;
static bool g_flash_on = true;

static lv_timer_t *g_header_flash_timer = nullptr;
static lv_timer_t *g_pending_action_timer = nullptr;
static DeferredAction g_deferred_action = DeferredAction::NONE;
static DeferredAction g_pending_action = DeferredAction::NONE;

static int16_t clamp_i16(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return (int16_t)v;
}

static lv_color_t unpack_rgb565(uint16_t v) {
    uint8_t r = (uint8_t)((v >> 8) & 0xF8); r |= (uint8_t)(r >> 5);
    uint8_t g = (uint8_t)((v >> 3) & 0xFC); g |= (uint8_t)(g >> 6);
    uint8_t b = (uint8_t)((v << 3) & 0xF8); b |= (uint8_t)(b >> 5);
    return lv_color_make(r, g, b);
}

static uint16_t pack_rgb565(lv_color_t c) {
    return (uint16_t)(((c.red & 0xF8) << 8) | ((c.green & 0xFC) << 3) | (c.blue >> 3));
}

static uint16_t hsv_to_rgb565(uint16_t h, uint8_t s) {
    return pack_rgb565(lv_color_hsv_to_rgb(h, s, 100));
}

static bool configs_equal(const UiElementConfig &a, const UiElementConfig &b) {
    return a.font_size == b.font_size &&
           a.x == b.x &&
           a.y == b.y &&
           ((a.visible != 0) == (b.visible != 0)) &&
           a.color_rgb565 == b.color_rgb565 &&
           ((a.color_customized != 0) == (b.color_customized != 0));
}

// Maps a list row position to its underlying element/storage index. The Background
// row maps to 0xFF so ui_main_screen_get_element() rejects it.
static uint8_t element_index_for_row(uint8_t row) {
    if (row < ELEMENT_ROW_COUNT) return ELEMENT_ROW_ORDER[row];
    return 0xFF;
}

static void apply_header_base(lv_obj_t *screen, const char *title,
                              const char *accept_text, HeaderRefs *out) {
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    lv_obj_t *header = lv_obj_create(screen);
    lv_obj_set_size(header, DISP_W, HEADER_H);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_pad_top(header, 2, 0);
    lv_obj_set_style_pad_left(header, 2, 0);
    lv_obj_set_style_pad_right(header, 2, 0);
    lv_obj_set_scrollable(header, false);

    lv_obj_t *cancel_bg = lv_obj_create(header);
    lv_obj_set_size(cancel_bg, 96, 24);
    lv_obj_align(cancel_bg, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(cancel_bg, lv_color_make(0xB0, 0x20, 0x20), 0);
    lv_obj_set_style_bg_opa(cancel_bg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(cancel_bg, 4, 0);
    lv_obj_set_style_border_width(cancel_bg, 0, 0);
    lv_obj_set_style_pad_all(cancel_bg, 0, 0);
    lv_obj_set_scrollable(cancel_bg, false);

    lv_obj_t *lbl_cancel = lv_label_create(cancel_bg);
    lv_label_set_text(lbl_cancel, "Cancel");
    lv_obj_set_style_text_font(lbl_cancel, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_cancel, lv_color_white(), 0);
    lv_obj_center(lbl_cancel);
    lv_obj_set_clickable(lbl_cancel, false);
    lv_obj_set_click_focusable(lbl_cancel, false);

    lv_obj_t *lbl_title = lv_label_create(header);
    lv_label_set_text(lbl_title, title);
    lv_obj_set_style_text_font(lbl_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_title, lv_color_white(), 0);
    lv_obj_align(lbl_title, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_clickable(lbl_title, false);
    lv_obj_set_click_focusable(lbl_title, false);

    lv_obj_t *accept_bg = nullptr;
    if (accept_text) {
        accept_bg = lv_obj_create(header);
        lv_obj_set_size(accept_bg, 96, 24);
        lv_obj_align(accept_bg, LV_ALIGN_RIGHT_MID, -6, 0);
        lv_obj_set_style_bg_color(accept_bg, lv_color_make(0x00, 0x9A, 0x3A), 0);
        lv_obj_set_style_bg_opa(accept_bg, LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(accept_bg, 4, 0);
        lv_obj_set_style_border_width(accept_bg, 0, 0);
        lv_obj_set_style_pad_all(accept_bg, 0, 0);
        lv_obj_set_scrollable(accept_bg, false);

        lv_obj_t *lbl_accept = lv_label_create(accept_bg);
        lv_label_set_text(lbl_accept, accept_text);
        lv_obj_set_style_text_font(lbl_accept, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(lbl_accept, lv_color_white(), 0);
        lv_obj_center(lbl_accept);
        lv_obj_set_clickable(lbl_accept, false);
        lv_obj_set_click_focusable(lbl_accept, false);
    }

    out->cancel_bg = cancel_bg;
    out->accept_bg = accept_bg;
    out->title = lbl_title;
}

static void restore_all_element_opacities() {
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT_MAIN; ++i) {
        lv_obj_t *el = ui_main_screen_get_element(i);
        if (el) lv_obj_set_style_opa(el, LV_OPA_COVER, 0);
    }
}

static void flash_timer_cb(lv_timer_t *timer) {
    (void)timer;
    lv_obj_t *el = ui_main_screen_get_element(g_editing_element);
    if (el) {
        g_flash_on = !g_flash_on;
        lv_obj_set_style_opa(el, g_flash_on ? LV_OPA_COVER : LV_OPA_50, 0);
    }
}

static void stop_flash() {
    if (g_flash_timer) {
        lv_timer_del(g_flash_timer);
        g_flash_timer = nullptr;
    }
    restore_all_element_opacities();
}

static void start_flash() {
    stop_flash();
    g_flash_on = true;
    g_flash_timer = lv_timer_create(flash_timer_cb, 200, nullptr);
}

static void apply_element_config(uint8_t index, const UiElementConfig &e) {
    if (index >= UI_HOME_ELEMENT_COUNT_MAIN) return;
    if (e.font_size != 0 && e.x >= 0 && e.y >= 0) {
        ui_main_screen_set_element_font_size(index, e.font_size);
        ui_main_screen_set_element_pos(index, e.x, e.y);
    } else {
        ui_main_screen_set_element_font_size(index, ui_main_screen_get_element_default_font_size(index));
        int16_t dx = 0, dy = 0;
        ui_main_screen_get_element_default_pos(index, &dx, &dy);
        ui_main_screen_set_element_pos(index, dx, dy);
    }
    ui_main_screen_set_element_color(index, e.color_rgb565, e.color_customized != 0);
    ui_main_screen_set_element_visible(index, e.visible != 0);
}

static void apply_draft_to_live() {
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT_MAIN; ++i) {
        apply_element_config(i, g_draft[i]);
    }
    ui_main_screen_set_background_color(g_draft_bg);
}

static void restore_baseline_live() {
    ui_main_screen_set_nap_preview(false);
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT_MAIN; ++i) {
        apply_element_config(i, g_baseline[i]);
    }
    ui_main_screen_set_background_color(g_baseline_bg);
    ui_main_screen_refresh_nap();
}

static void cleanup_preview_state() {
    stop_flash();
    restore_all_element_opacities();
    ui_main_screen_set_nap_preview(false);
    ui_main_screen_refresh_nap();
}

static void hide_header_flash() {
    HeaderRefs *headers[3] = {&g_list_header, &g_item_header, &g_color_header};
    for (uint8_t i = 0; i < 3; ++i) {
        if (headers[i]->cancel_bg) lv_obj_set_style_bg_opa(headers[i]->cancel_bg, LV_OPA_TRANSP, 0);
        if (headers[i]->accept_bg) lv_obj_set_style_bg_opa(headers[i]->accept_bg, LV_OPA_TRANSP, 0);
    }
}

static void header_flash_timer_cb(lv_timer_t *timer) {
    (void)timer;
    hide_header_flash();
    g_header_flash_timer = nullptr;
}

static void trigger_header_flash(bool accept) {
    hide_header_flash();
    if (accept) {
        if (g_active_header && g_active_header->accept_bg) {
            lv_obj_set_style_bg_opa(g_active_header->accept_bg, LV_OPA_COVER, 0);
        }
    } else {
        if (g_active_header && g_active_header->cancel_bg) {
            lv_obj_set_style_bg_opa(g_active_header->cancel_bg, LV_OPA_COVER, 0);
        }
    }

    if (g_header_flash_timer) lv_timer_del(g_header_flash_timer);
    g_header_flash_timer = lv_timer_create(header_flash_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_header_flash_timer, 1);
}

static void pending_action_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_pending_action_timer = nullptr;
    g_pending_action = g_deferred_action;
    g_deferred_action = DeferredAction::NONE;
}

static void queue_action_after_flash(DeferredAction action) {
    g_deferred_action = action;
    if (g_pending_action_timer) lv_timer_del(g_pending_action_timer);
    g_pending_action_timer = lv_timer_create(pending_action_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_pending_action_timer, 1);
}

static void cancel_all_timers() {
    if (g_flash_timer) { lv_timer_del(g_flash_timer); g_flash_timer = nullptr; }
    if (g_header_flash_timer) { lv_timer_del(g_header_flash_timer); g_header_flash_timer = nullptr; }
    if (g_pending_action_timer) { lv_timer_del(g_pending_action_timer); g_pending_action_timer = nullptr; }
    g_pending_action = DeferredAction::NONE;
    g_deferred_action = DeferredAction::NONE;
    g_flash_on = true;
    hide_header_flash();
}

static void update_row(uint8_t i) {
    if (i >= ROW_COUNT || !g_row_labels[i]) return;

    if (i == BACKGROUND_ROW_INDEX) {
        lv_label_set_text(g_row_labels[i], "Background");
        if (g_row_swatches[i]) {
            lv_obj_set_hidden(g_row_swatches[i], false);
            lv_obj_set_style_bg_color(g_row_swatches[i],
                                      unpack_rgb565(g_draft_bg), 0);
        }
        if (g_row_status[i]) lv_label_set_text(g_row_status[i], "");
        return;
    }

    const uint8_t element_index = element_index_for_row(i);
    lv_label_set_text(g_row_labels[i], ui_main_screen_get_element_name(element_index));
    if (g_row_swatches[i]) {
        lv_obj_set_hidden(g_row_swatches[i], false);
        lv_obj_set_style_bg_color(g_row_swatches[i],
                                  unpack_rgb565(ui_main_screen_get_element_color(element_index)), 0);
    }
    if (g_row_status[i]) {
        lv_label_set_text(g_row_status[i], g_draft[element_index].visible ? "ON" : "OFF");
    }
}

static void update_row_focus() {
    for (uint8_t i = 0; i < ROW_COUNT; ++i) {
        if (!g_rows[i]) continue;
        if (i == g_selected_row) {
            lv_obj_add_state(g_rows[i], LV_STATE_FOCUSED);
            lv_obj_scroll_to_view(g_rows[i], LV_ANIM_OFF);
        } else {
            lv_obj_clear_state(g_rows[i], LV_STATE_FOCUSED);
        }
    }
}

static void show_list() {
    g_state = HpState::LIST;
    g_active_header = &g_list_header;
    for (uint8_t i = 0; i < ROW_COUNT; ++i) update_row(i);
    update_row_focus();
    lv_screen_load(g_list_screen);
}

static void refresh_item_cards() {
    if (g_move_summary_label) {
        int16_t x = 0, y = 0;
        ui_main_screen_get_element_pos(g_editing_element, &x, &y);
        char buf[32];
        snprintf(buf, sizeof(buf), "X:%d\nY:%d", (int)x, (int)y);
        lv_label_set_text(g_move_summary_label, buf);
    }
    if (g_item_color_swatch) {
        lv_obj_set_style_bg_color(g_item_color_swatch,
                                  unpack_rgb565(ui_main_screen_get_element_color(g_editing_element)), 0);
    }
    const uint8_t cur_font_size = ui_main_screen_get_element_font_size(g_editing_element);
    if (g_font_num_label) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%u", (unsigned)cur_font_size);
        lv_label_set_text(g_font_num_label, buf);
    }
    if (g_font_arc) {
        uint8_t idx = 0;
        for (uint8_t i = 0; i < FONT_SIZES_COUNT; ++i) {
            if (FONT_SIZES[i] == cur_font_size) { idx = i; break; }
        }
        lv_arc_set_value(g_font_arc, (int32_t)idx + 1);
    }
    if (g_onoff_label) {
        const bool on = g_draft[g_editing_element].visible != 0;
        lv_label_set_text(g_onoff_label, on ? "ON" : "OFF");
        lv_obj_set_style_text_color(g_onoff_label,
                                    on ? lv_color_make(0x40, 0xD0, 0x60)
                                       : lv_color_make(0xD0, 0x60, 0x60), 0);
    }
    for (uint8_t i = 0; i < CARD_COUNT; ++i) {
        if (!g_item_cards[i]) continue;
        if (i == g_item_card) lv_obj_add_state(g_item_cards[i], LV_STATE_FOCUSED);
        else lv_obj_clear_state(g_item_cards[i], LV_STATE_FOCUSED);
    }
}

static void show_item_menu() {
    g_state = HpState::ITEM_MENU;
    g_active_header = &g_item_header;
    if (g_item_header.title) {
        lv_label_set_text(g_item_header.title, ui_main_screen_get_element_name(g_editing_element));
    }
    refresh_item_cards();
    lv_screen_load(g_item_screen);
}

static void update_color_field_focus() {
    if (g_hue_shell) {
        if (g_color_field == ColorField::HUE) lv_obj_add_state(g_hue_shell, LV_STATE_FOCUSED);
        else lv_obj_clear_state(g_hue_shell, LV_STATE_FOCUSED);
    }
    if (g_sat_shell) {
        if (g_color_field == ColorField::SAT) lv_obj_add_state(g_sat_shell, LV_STATE_FOCUSED);
        else lv_obj_clear_state(g_sat_shell, LV_STATE_FOCUSED);
    }
}

static void update_sat_arc() {
    if (g_sat_arc) lv_arc_set_value(g_sat_arc, g_sat);
    if (g_sat_value_label) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%u", (unsigned)g_sat);
        lv_label_set_text(g_sat_value_label, buf);
    }
}

static void apply_live_colour_preview(uint16_t rgb565) {
    g_color_live_rgb565 = rgb565;
    if (g_color_is_background) {
        ui_main_screen_set_background_color(rgb565);
    } else {
        ui_main_screen_set_element_color(g_editing_element, rgb565, true);
    }
    if (g_hue_circle) lv_obj_set_style_bg_color(g_hue_circle, unpack_rgb565(rgb565), 0);
}

static void enter_color_editor(bool is_background, bool return_to_item) {
    g_color_is_background = is_background;
    g_color_return_to_item = return_to_item;
    g_color_field = ColorField::HUE;

    uint16_t initial_rgb565;
    if (is_background) {
        g_color_entry_bg = g_draft_bg;
        initial_rgb565 = g_draft_bg;
        if (g_color_header.title) lv_label_set_text(g_color_header.title, "Background");
    } else {
        UiElementConfig &d = g_draft[g_editing_element];
        g_color_entry_rgb565 = d.color_rgb565;
        g_color_entry_customized = d.color_customized != 0;
        // Live Home screen already reflects the draft; its resolved colour is exact.
        initial_rgb565 = ui_main_screen_get_element_color(g_editing_element);
        if (g_color_header.title) {
            lv_label_set_text(g_color_header.title, ui_main_screen_get_element_name(g_editing_element));
        }
    }

    uint8_t r = (uint8_t)((initial_rgb565 >> 8) & 0xF8); r |= (uint8_t)(r >> 5);
    uint8_t g = (uint8_t)((initial_rgb565 >> 3) & 0xFC); g |= (uint8_t)(g >> 6);
    uint8_t b = (uint8_t)((initial_rgb565 << 3) & 0xF8); b |= (uint8_t)(b >> 5);
    lv_color_hsv_t hsv = lv_color_rgb_to_hsv(r, g, b);
    g_hue = (uint16_t)(hsv.h % 360);
    g_sat = hsv.s > 100 ? 100 : (uint8_t)hsv.s;

    g_color_live_rgb565 = initial_rgb565;
    if (g_hue_circle) lv_obj_set_style_bg_color(g_hue_circle, unpack_rgb565(initial_rgb565), 0);
    update_sat_arc();
    update_color_field_focus();

    g_state = HpState::COLOR;
    g_active_header = &g_color_header;
    lv_screen_load(g_color_screen);
}

static void restore_color_editor_entry() {
    if (g_color_is_background) {
        g_draft_bg = g_color_entry_bg;
        ui_main_screen_set_background_color(g_draft_bg);
    } else {
        UiElementConfig &d = g_draft[g_editing_element];
        d.color_rgb565 = g_color_entry_rgb565;
        d.color_customized = g_color_entry_customized ? 1 : 0;
        ui_main_screen_set_element_color(g_editing_element, d.color_rgb565, d.color_customized != 0);
    }
}

static void commit_color_editor_to_draft() {
    if (g_color_is_background) {
        g_draft_bg = g_color_live_rgb565;
        ui_main_screen_set_background_color(g_draft_bg);
    } else {
        UiElementConfig &d = g_draft[g_editing_element];
        d.color_rgb565 = g_color_live_rgb565;
        d.color_customized = 1;
        ui_main_screen_set_element_color(g_editing_element, d.color_rgb565, true);
    }
}

static void commit_session_to_storage() {
    AppSettings &s = storage_manager_get();
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT_MAIN; ++i) {
        if (!configs_equal(s.home_elements[i], g_draft[i])) {
            g_draft[i].color_customized = g_draft[i].color_customized ? 1 : 0;
            g_draft[i].visible = g_draft[i].visible ? 1 : 0;
            s.home_elements[i] = g_draft[i];
            storage_manager_save_home_element(i);
        }
    }
    if (s.home_background_color_rgb565 != g_draft_bg) {
        s.home_background_color_rgb565 = g_draft_bg;
        storage_manager_save_home_background();
    }
}

} // namespace

namespace {

lv_obj_t *create_value_shell(lv_obj_t *parent, int x, int y, int w, int h) {
    lv_obj_t *widget = lv_obj_create(parent);
    lv_obj_set_size(widget, w, h);
    lv_obj_set_pos(widget, x, y);
    lv_obj_set_style_bg_color(widget, lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(widget, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(widget, 12, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(widget, lv_color_make(0x3A, 0x3A, 0x3A), LV_PART_MAIN);
    lv_obj_set_style_outline_width(widget, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(widget, false);
    lv_obj_set_clickable(widget, false);

    lv_obj_set_style_border_width(widget, 3, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(widget, 1, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_opa(widget, LV_OPA_70, LV_PART_MAIN | LV_STATE_FOCUSED);
    return widget;
}

lv_obj_t *create_screen_base() {
    lv_obj_t *scr = lv_obj_create(nullptr);
    lv_obj_set_size(scr, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
    lv_obj_set_scrollable(scr, false);
    return scr;
}

lv_obj_t *create_content_base(lv_obj_t *parent, bool scrollable_ver) {
    lv_obj_t *content = lv_obj_create(parent);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    if (scrollable_ver) {
        lv_obj_set_style_pad_all(content, 2, 0);
        lv_obj_set_scroll_dir(content, LV_DIR_VER);
    } else {
        lv_obj_set_scrollable(content, false);
    }
    return content;
}

void build_list_screen() {
    g_list_screen = create_screen_base();
    apply_header_base(g_list_screen, "Home Page", "Save", &g_list_header);
    lv_obj_t *content = create_content_base(g_list_screen, true);

    for (uint8_t i = 0; i < ROW_COUNT; ++i) {
        lv_obj_t *row = lv_obj_create(content);
        lv_obj_set_size(row, DISP_W - 8, ROW_H - 2);
        lv_obj_set_pos(row, 0, i * ROW_H);
        lv_obj_set_style_bg_color(row, lv_color_make(0x22, 0x22, 0x22), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(row, 3, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
        lv_obj_set_scrollable(row, false);
        lv_obj_set_clickable(row, false);

        lv_obj_set_style_border_width(row, 2, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_set_style_border_color(row, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);

        // Column 1: element name, left-aligned, no divider lines.
        lv_obj_t *label = lv_label_create(row);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_set_clickable(label, false);
        lv_obj_set_click_focusable(label, false);

        // Column 2: circular colour swatch centred in the middle column.
        lv_obj_t *swatch = lv_obj_create(row);
        lv_obj_set_size(swatch, 16, 16);
        lv_obj_align(swatch, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(swatch, 1, 0);
        lv_obj_set_style_border_color(swatch, lv_color_make(0x90, 0x90, 0x90), 0);
        lv_obj_set_style_pad_all(swatch, 0, 0);
        lv_obj_set_scrollable(swatch, false);
        lv_obj_set_clickable(swatch, false);
        lv_obj_set_click_focusable(swatch, false);

        // Column 3: ON / OFF text right-aligned (blank for Background row).
        lv_obj_t *status = lv_label_create(row);
        lv_obj_set_width(status, 80);
        lv_obj_set_style_text_font(status, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(status, lv_color_white(), 0);
        lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(status, LV_ALIGN_RIGHT_MID, -12, 0);
        lv_obj_set_clickable(status, false);
        lv_obj_set_click_focusable(status, false);

        g_rows[i] = row;
        g_row_labels[i] = label;
        g_row_swatches[i] = swatch;
        g_row_status[i] = status;
    }
}

} // namespace

namespace {

void build_item_screen() {
    g_item_screen = create_screen_base();
    apply_header_base(g_item_screen, "", "Accept", &g_item_header);
    lv_obj_t *content = create_content_base(g_item_screen, false);
    static const char *titles[CARD_COUNT] = {"Move", "Colour", "Font size", "On/Off"};
    for (uint8_t i = 0; i < CARD_COUNT; ++i) {
        const int col_x = CARDS_START_X + i * (CARD_W + CARD_GAP);
        lv_obj_t *title = lv_label_create(content);
        lv_label_set_text(title, titles[i]);
        lv_obj_set_size(title, CARD_W, CARD_TITLE_H);
        lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(title, lv_color_make(0xD0, 0xD0, 0xD0), 0);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(title, col_x, 0);
        lv_obj_set_clickable(title, false);
        lv_obj_set_click_focusable(title, false);
        g_item_cards[i] = create_value_shell(content, col_x, CARD_Y, CARD_W, CARD_H);
    }

    // Move card: x, y summary.
    g_move_summary_label = lv_label_create(g_item_cards[0]);
    lv_obj_set_width(g_move_summary_label, CARD_W - 8);
    lv_obj_set_style_text_font(g_move_summary_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(g_move_summary_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(g_move_summary_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g_move_summary_label);

    // Colour card: large swatch.
    g_item_color_swatch = lv_obj_create(g_item_cards[1]);
    lv_obj_set_size(g_item_color_swatch, 48, 48);
    lv_obj_set_style_radius(g_item_color_swatch, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(g_item_color_swatch, 1, 0);
    lv_obj_set_style_border_color(g_item_color_swatch, lv_color_white(), 0);
    lv_obj_set_style_pad_all(g_item_color_swatch, 0, 0);
    lv_obj_set_scrollable(g_item_color_swatch, false);
    lv_obj_set_clickable(g_item_color_swatch, false);
    lv_obj_center(g_item_color_swatch);

    // Font size card: arc ring fill in the same style as the Saturation arc,
    // with the current pt number centred inside.
    g_font_arc = lv_arc_create(g_item_cards[2]);
    lv_obj_set_size(g_font_arc, HUE_CIRCLE_SIZE, HUE_CIRCLE_SIZE);
    lv_obj_center(g_font_arc);
    lv_arc_set_rotation(g_font_arc, 270);
    lv_arc_set_bg_angles(g_font_arc, 0, 360);
    lv_arc_set_range(g_font_arc, 0, (int32_t)FONT_SIZES_COUNT);
    lv_arc_set_mode(g_font_arc, LV_ARC_MODE_NORMAL);
    lv_obj_set_style_arc_width(g_font_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(g_font_arc, lv_color_make(0x34, 0x34, 0x34), LV_PART_MAIN);
    lv_obj_set_style_arc_width(g_font_arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g_font_arc, lv_color_make(0x4D, 0xB1, 0xFF), LV_PART_INDICATOR);
    lv_obj_remove_style(g_font_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(g_font_arc, false);
    lv_obj_set_scrollable(g_font_arc, false);

    g_font_num_label = lv_label_create(g_item_cards[2]);
    lv_obj_set_style_text_font(g_font_num_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(g_font_num_label, lv_color_white(), 0);
    lv_obj_set_width(g_font_num_label, CARD_W - 8);
    lv_obj_set_style_text_align(g_font_num_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g_font_num_label);

    // On/Off card.
    g_onoff_label = lv_label_create(g_item_cards[3]);
    lv_obj_set_style_text_font(g_onoff_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(g_onoff_label, lv_color_white(), 0);
    lv_obj_center(g_onoff_label);
}

} // namespace

namespace {

void build_color_screen() {
    g_color_screen = create_screen_base();
    apply_header_base(g_color_screen, "", "Accept", &g_color_header);
    lv_obj_t *content = create_content_base(g_color_screen, false);
    const int hue_col_x = COLOR_COLS_START_X;
    const int sat_col_x = COLOR_COLS_START_X + COLOR_COL_W + COLOR_COL_GAP;

    auto make_title = [&](int col_x, const char *text) {
        lv_obj_t *title = lv_label_create(content);
        lv_label_set_text(title, text);
        lv_obj_set_size(title, COLOR_COL_W, COLOR_TITLE_H);
        lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(title, lv_color_make(0xD0, 0xD0, 0xD0), 0);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(title, col_x, 0);
        lv_obj_set_clickable(title, false);
        lv_obj_set_click_focusable(title, false);
    };

    make_title(hue_col_x, "Hue");
    g_hue_shell = create_value_shell(content, hue_col_x + ((COLOR_COL_W - COLOR_FIELD_W) / 2),
                                     COLOR_FIELD_Y, COLOR_FIELD_W, COLOR_FIELD_H);
    g_hue_circle = lv_obj_create(g_hue_shell);
    lv_obj_set_size(g_hue_circle, HUE_CIRCLE_SIZE, HUE_CIRCLE_SIZE);
    lv_obj_set_style_radius(g_hue_circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(g_hue_circle, 1, 0);
    lv_obj_set_style_border_color(g_hue_circle, lv_color_white(), 0);
    lv_obj_set_style_pad_all(g_hue_circle, 0, 0);
    lv_obj_set_scrollable(g_hue_circle, false);
    lv_obj_set_clickable(g_hue_circle, false);
    lv_obj_center(g_hue_circle);

    make_title(sat_col_x, "Saturation");
    g_sat_shell = create_value_shell(content, sat_col_x + ((COLOR_COL_W - COLOR_FIELD_W) / 2),
                                     COLOR_FIELD_Y, COLOR_FIELD_W, COLOR_FIELD_H);
    g_sat_arc = lv_arc_create(g_sat_shell);
    lv_obj_set_size(g_sat_arc, SAT_ARC_SIZE, SAT_ARC_SIZE);
    lv_obj_center(g_sat_arc);
    lv_arc_set_rotation(g_sat_arc, 270);
    lv_arc_set_bg_angles(g_sat_arc, 0, 360);
    lv_arc_set_range(g_sat_arc, 0, 100);
    lv_arc_set_mode(g_sat_arc, LV_ARC_MODE_NORMAL);
    lv_obj_set_style_arc_width(g_sat_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(g_sat_arc, lv_color_make(0x34, 0x34, 0x34), LV_PART_MAIN);
    lv_obj_set_style_arc_width(g_sat_arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g_sat_arc, lv_color_make(0x4D, 0xB1, 0xFF), LV_PART_INDICATOR);
    lv_obj_remove_style(g_sat_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(g_sat_arc, false);
    lv_obj_set_scrollable(g_sat_arc, false);

    g_sat_value_label = lv_label_create(g_sat_shell);
    lv_label_set_text(g_sat_value_label, "-");
    lv_obj_set_style_text_font(g_sat_value_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(g_sat_value_label, lv_color_white(), 0);
    lv_obj_set_width(g_sat_value_label, COLOR_FIELD_W - 8);
    lv_obj_set_style_text_align(g_sat_value_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g_sat_value_label);
}

} // namespace

void ui_home_page_menu_init() {
    if (g_list_screen) return;
    build_list_screen();
    build_item_screen();
    build_color_screen();
    g_selected_row = 0;
    g_state = HpState::LIST;
    g_active_header = &g_list_header;
    update_row_focus();
}

lv_obj_t *ui_home_page_menu_get_screen() {
    return g_list_screen;
}

void ui_home_page_menu_on_enter() {
    cancel_all_timers();
    cleanup_preview_state();

    AppSettings &s = storage_manager_get();
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT_MAIN; ++i) {
        g_baseline[i] = s.home_elements[i];
        g_draft[i] = s.home_elements[i];
    }
    g_baseline_bg = s.home_background_color_rgb565;
    g_draft_bg = s.home_background_color_rgb565;

    // Live preview of the session draft (RAM only — no NVS writes).
    ui_main_screen_set_nap_preview(false);
    apply_draft_to_live();
    ui_main_screen_refresh_nap();

    g_session_active = true;
    g_selected_row = 0;
    g_item_card = 0;
    g_state = HpState::LIST;
    g_active_header = &g_list_header;
    for (uint8_t i = 0; i < ROW_COUNT; ++i) update_row(i);
    update_row_focus();
}

bool ui_home_page_menu_is_editing() {
    return g_state == HpState::MOVE;
}

void ui_home_page_menu_abort_session() {
    cancel_all_timers();
    if (g_session_active) {
        restore_baseline_live();
        g_session_active = false;
    }
    cleanup_preview_state();
    g_state = HpState::LIST;
    g_active_header = &g_list_header;
}

UiHomePageAction ui_home_page_menu_handle_inputs(int32_t enc1_delta,
                                                 int32_t enc2_delta,
                                                 bool enc1_pressed,
                                                 bool enc2_pressed) {
    // Deliver deferred actions once the 120 ms header flash has completed.
    if (g_pending_action != DeferredAction::NONE) {
        const DeferredAction action = g_pending_action;
        g_pending_action = DeferredAction::NONE;
        switch (action) {
            case DeferredAction::ITEM_RETURN:
                show_list();
                return UiHomePageAction::NONE;
            case DeferredAction::COLOR_RETURN:
                if (g_color_return_to_item) show_item_menu();
                else show_list();
                return UiHomePageAction::NONE;
            case DeferredAction::SESSION_CANCEL:
                g_session_active = false;
                g_state = HpState::LIST;
                return UiHomePageAction::CANCEL;
            case DeferredAction::SESSION_ACCEPT:
                g_session_active = false;
                g_state = HpState::LIST;
                return UiHomePageAction::ACCEPT;
            default:
                return UiHomePageAction::NONE;
        }
    }
    if (g_pending_action_timer) return UiHomePageAction::NONE; // flash in progress

    switch (g_state) {
        case HpState::LIST: {
            if (enc1_pressed) {
                // Cancel whole session: restore baseline, write nothing to NVS.
                cleanup_preview_state();
                restore_baseline_live();
                trigger_header_flash(false);
                queue_action_after_flash(DeferredAction::SESSION_CANCEL);
                return UiHomePageAction::NONE;
            }
            if (enc2_pressed) {
                // Save session: persist only changed draft entries / background.
                commit_session_to_storage();
                cleanup_preview_state();
                apply_draft_to_live();
                trigger_header_flash(true);
                queue_action_after_flash(DeferredAction::SESSION_ACCEPT);
                return UiHomePageAction::NONE;
            }
            if (enc1_delta != 0) {
                const int direction = (enc1_delta > 0) ? 1 : -1;
                int32_t steps = (enc1_delta > 0) ? enc1_delta : -enc1_delta;
                int32_t sel = (int32_t)g_selected_row;
                while (steps-- > 0) {
                    sel = (sel + direction + (int32_t)ROW_COUNT) % (int32_t)ROW_COUNT;
                }
                g_selected_row = (uint8_t)sel;
                update_row_focus();
            }
            if (enc2_delta != 0) {
                // Right rotation opens the highlighted row's editor/menu.
                if (g_selected_row == BACKGROUND_ROW_INDEX) {
                    enter_color_editor(true, false);
                } else {
                    g_editing_element = element_index_for_row(g_selected_row);
                    g_item_entry = g_draft[g_editing_element];
                    g_item_card = 0;
                    show_item_menu();
                }
                return UiHomePageAction::NONE;
            }
            return UiHomePageAction::NONE;
        }

        case HpState::ITEM_MENU: {
            if (enc1_pressed) {
                // Cancel item visit: restore draft + live element to item-menu entry.
                g_draft[g_editing_element] = g_item_entry;
                apply_element_config(g_editing_element, g_item_entry);
                trigger_header_flash(false);
                queue_action_after_flash(DeferredAction::ITEM_RETURN);
                return UiHomePageAction::NONE;
            }
            if (enc2_pressed) {
                // Save/Accept item: keep draft changes (live preview already applied).
                trigger_header_flash(true);
                queue_action_after_flash(DeferredAction::ITEM_RETURN);
                return UiHomePageAction::NONE;
            }
            if (enc1_delta != 0) {
                const int direction = (enc1_delta > 0) ? 1 : -1;
                int32_t steps = (enc1_delta > 0) ? enc1_delta : -enc1_delta;
                int32_t card = (int32_t)g_item_card;
                while (steps-- > 0) {
                    card = (card + direction + (int32_t)CARD_COUNT) % (int32_t)CARD_COUNT;
                }
                g_item_card = (uint8_t)card;
                refresh_item_cards();
            }
            if (enc2_delta != 0) {
                switch ((ItemCard)g_item_card) {
                    case ItemCard::MOVE: {
                        // Open unobstructed Move editor on the Home screen.
                        ui_main_screen_get_element_pos(g_editing_element, &g_move_entry_x, &g_move_entry_y);
                        ui_main_screen_set_nap_preview(g_editing_element == NAP_ELEMENT_INDEX);
                        g_state = HpState::MOVE;
                        lv_screen_load(ui_main_screen_get_screen());
                        start_flash();
                        break;
                    }
                    case ItemCard::COLOUR:
                        enter_color_editor(false, true);
                        break;
                    case ItemCard::FONT_SIZE: {
                        const uint8_t cur_size = ui_main_screen_get_element_font_size(g_editing_element);
                        int found = -1;
                        for (uint8_t i = 0; i < FONT_SIZES_COUNT; ++i) {
                            if (FONT_SIZES[i] == cur_size) { found = (int)i; break; }
                        }
                        const int direction = (enc2_delta > 0) ? 1 : -1;
                        int32_t steps = (enc2_delta > 0) ? enc2_delta : -enc2_delta;
                        int next = (found >= 0) ? found : (direction > 0 ? -1 : 0);
                        while (steps-- > 0) {
                            next = (next + direction + (int)FONT_SIZES_COUNT) % (int)FONT_SIZES_COUNT;
                        }
                        UiElementConfig &d = g_draft[g_editing_element];
                        d.font_size = FONT_SIZES[next];
                        ui_main_screen_set_element_font_size(g_editing_element, d.font_size);
                        // Keep concrete x/y paired with non-zero font size for NVS restore.
                        ui_main_screen_get_element_pos(g_editing_element, &d.x, &d.y);
                        refresh_item_cards();
                        break;
                    }
                    case ItemCard::ON_OFF: {
                        const bool on = enc2_delta > 0; // CW = ON, CCW = OFF
                        g_draft[g_editing_element].visible = on ? 1 : 0;
                        ui_main_screen_set_element_visible(g_editing_element, on);
                        refresh_item_cards();
                        break;
                    }
                }
            }
            return UiHomePageAction::NONE;
        }

        case HpState::MOVE: {
            if (enc1_pressed) {
                // Cancel move: restore position from entry, clean up preview, back to cards.
                ui_main_screen_set_element_pos(g_editing_element, g_move_entry_x, g_move_entry_y);
                cleanup_preview_state();
                show_item_menu();
                return UiHomePageAction::NONE;
            }
            if (enc2_pressed) {
                // Accept move: commit only position (and concrete font size) to draft.
                UiElementConfig &d = g_draft[g_editing_element];
                ui_main_screen_get_element_pos(g_editing_element, &d.x, &d.y);
                if (d.font_size == 0) d.font_size = ui_main_screen_get_element_font_size(g_editing_element);
                cleanup_preview_state();
                show_item_menu();
                return UiHomePageAction::NONE;
            }
            if (enc1_delta != 0) {
                int16_t x = 0, y = 0;
                ui_main_screen_get_element_pos(g_editing_element, &x, &y);
                lv_obj_t *el = ui_main_screen_get_element(g_editing_element);
                int32_t h = el ? lv_obj_get_height(el) : 0;
                int16_t ny = clamp_i16((int32_t)y + enc1_delta * POS_STEP, 0, POS_LIMIT_Y - h);
                ui_main_screen_set_element_pos(g_editing_element, x, ny);
            }
            if (enc2_delta != 0) {
                int16_t x = 0, y = 0;
                ui_main_screen_get_element_pos(g_editing_element, &x, &y);
                lv_obj_t *el = ui_main_screen_get_element(g_editing_element);
                int32_t w = el ? lv_obj_get_width(el) : 0;
                int16_t nx = clamp_i16((int32_t)x + enc2_delta * POS_STEP, 0, POS_LIMIT_X - w);
                ui_main_screen_set_element_pos(g_editing_element, nx, y);
            }
            return UiHomePageAction::NONE;
        }

        case HpState::COLOR: {
            if (enc1_pressed) {
                restore_color_editor_entry();
                trigger_header_flash(false);
                queue_action_after_flash(DeferredAction::COLOR_RETURN);
                return UiHomePageAction::NONE;
            }
            if (enc2_pressed) {
                commit_color_editor_to_draft();
                trigger_header_flash(true);
                queue_action_after_flash(DeferredAction::COLOR_RETURN);
                return UiHomePageAction::NONE;
            }
            if (enc1_delta != 0) {
                // Exact LED Colour menu behaviour: left rotation switches field.
                g_color_field = (g_color_field == ColorField::HUE) ? ColorField::SAT : ColorField::HUE;
                update_color_field_focus();
            }
            if (enc2_delta != 0) {
                if (g_color_field == ColorField::HUE) {
                    int32_t next = (int32_t)g_hue + enc2_delta * 4;
                    next %= 360;
                    if (next < 0) next += 360;
                    g_hue = (uint16_t)next;
                } else {
                    int32_t next = (int32_t)g_sat + enc2_delta * 2;
                    if (next < 0) next = 0;
                    if (next > 100) next = 100;
                    g_sat = (uint8_t)next;
                    update_sat_arc();
                }
                apply_live_colour_preview(hsv_to_rgb565(g_hue, g_sat));
            }
            return UiHomePageAction::NONE;
        }
    }

    return UiHomePageAction::NONE;
}

