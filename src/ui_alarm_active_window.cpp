#include "ui_alarm_active_window.h"

#include "manager_rtc.h"

#include <cstdio>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;

// Three zones, left to right: time/date, Dismiss ring (near centre), snooze info.
static constexpr int LEFT_W = 192;          // time + date zone
static constexpr int TIME_Y = 30;
static constexpr int AMPM_GAP = 4;          // gap between time digits and AM/PM
static constexpr int AMPM_DY = 8;           // AM/PM drop relative to the time label top
static constexpr int DATE_Y = 90;
static constexpr int CIRCLE_D = 124;
static constexpr int CIRCLE_CX = 250;       // centre x of the Dismiss ring
static constexpr int SNOOZE_MARGIN_R = 4;   // snooze zone runs from the ring's right edge to here

static lv_obj_t *g_screen = nullptr;
static lv_obj_t *g_lbl_time = nullptr;
static lv_obj_t *g_lbl_ampm = nullptr;
static lv_obj_t *g_lbl_date = nullptr;
static lv_obj_t *g_circle = nullptr;
static lv_obj_t *g_arc = nullptr;
static lv_obj_t *g_lbl_hint = nullptr;      // "Hold to Dismiss" inside the ring
static lv_obj_t *g_lbl_snooze = nullptr;    // snooze info, right of the ring
static bool g_colon_visible = true;
static uint32_t g_last_clock_second = 0;
static int32_t g_last_time_w = -1;
static int32_t g_last_ampm_w = -1;

static const char *ordinal(uint8_t d) {
    if (d >= 11 && d <= 13) return "th";
    switch (d % 10) {
        case 1: return "st";
        case 2: return "nd";
        case 3: return "rd";
        default: return "th";
    }
}

static const char *day_name(uint8_t dow) {
    static const char *days[] = {
        "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"
    };
    return (dow < 7) ? days[dow] : "---";
}

static const char *month_name(uint8_t m) {
    static const char *months[] = {
        "","Jan","Feb","Mar","Apr","May","Jun",
        "Jul","Aug","Sep","Oct","Nov","Dec"
    };
    return (m >= 1 && m <= 12) ? months[m] : "---";
}

// Keeps the "12:00 AM" cluster horizontally centred in the left zone. Widths change
// when the hour gains/loses a digit or AM flips to PM, so re-centre only then.
static void layout_time_cluster() {
    if (!g_lbl_time || !g_lbl_ampm) return;

    lv_obj_update_layout(g_lbl_time);
    const int32_t time_w = lv_obj_get_width(g_lbl_time);
    const int32_t ampm_w = lv_obj_get_width(g_lbl_ampm);
    if (time_w == g_last_time_w && ampm_w == g_last_ampm_w) return;

    g_last_time_w = time_w;
    g_last_ampm_w = ampm_w;

    const int32_t total_w = time_w + AMPM_GAP + ampm_w;
    const int32_t x0 = (LEFT_W - total_w) / 2;
    lv_obj_set_pos(g_lbl_time, x0, TIME_Y);
    lv_obj_set_pos(g_lbl_ampm, x0 + time_w + AMPM_GAP, TIME_Y + AMPM_DY);
}

static void update_time_date(const DateTime &now) {
    if (!g_lbl_time || !g_lbl_ampm || !g_lbl_date) return;

    uint8_t h12 = now.hour() % 12;
    if (h12 == 0) h12 = 12;

    char buf[64];
    // Recolor the colon instead of swapping to a space so minute digits never shift.
    std::snprintf(buf, sizeof(buf), g_colon_visible ? "%u#FFFFFF :#%02u" : "%u#000000 :#%02u", h12, (unsigned)now.minute());
    lv_label_set_text(g_lbl_time, buf);
    lv_label_set_text(g_lbl_ampm, (now.hour() >= 12) ? "PM" : "AM");
    layout_time_cluster();

    std::snprintf(buf, sizeof(buf), "%s, %u%s %s",
                  day_name(now.dayOfTheWeek()),
                  (unsigned)now.day(),
                  ordinal((uint8_t)now.day()),
                  month_name((uint8_t)now.month()));
    lv_label_set_text(g_lbl_date, buf);
}

static void update_time_date() {
    DateTime now = rtc_manager_get_time();
    update_time_date(now);
}

} // namespace

void ui_alarm_active_window_init() {
    if (g_screen) return;

    g_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_screen, DISP_W, DISP_H);
    lv_obj_set_style_bg_color(g_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(g_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(g_screen, 0, 0);
    lv_obj_set_style_border_width(g_screen, 0, 0);
    lv_obj_set_scrollable(g_screen, false);

    // Left zone: time + AM/PM (centred as a cluster) with the date underneath.
    // Children sit directly on the zero-padding screen so x/y are absolute.
    g_lbl_time = lv_label_create(g_screen);
    lv_label_set_recolor(g_lbl_time, true);
    lv_label_set_text(g_lbl_time, "12:00");
    lv_obj_set_style_text_font(g_lbl_time, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(g_lbl_time, lv_color_white(), 0);
    lv_obj_set_pos(g_lbl_time, 0, TIME_Y);

    g_lbl_ampm = lv_label_create(g_screen);
    lv_label_set_text(g_lbl_ampm, "AM");
    lv_obj_set_style_text_font(g_lbl_ampm, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(g_lbl_ampm, lv_color_white(), 0);
    lv_obj_set_pos(g_lbl_ampm, 0, TIME_Y + AMPM_DY);

    // Date is one size larger than before (14 -> 16).
    g_lbl_date = lv_label_create(g_screen);
    lv_label_set_text(g_lbl_date, "Monday, 1st Jan");
    lv_obj_set_width(g_lbl_date, LEFT_W);
    lv_obj_set_style_text_font(g_lbl_date, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(g_lbl_date, lv_color_make(0xC0, 0xC0, 0xC0), 0);
    lv_obj_set_style_text_align(g_lbl_date, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(g_lbl_date, 0, DATE_Y);

    // Right zone: snooze info, vertically centred, right of the Dismiss ring.
    const int snooze_x = CIRCLE_CX + (CIRCLE_D / 2);
    g_lbl_snooze = lv_label_create(g_screen);
    lv_label_set_text(g_lbl_snooze, "Tap to snooze\n9 min");
    lv_obj_set_width(g_lbl_snooze, DISP_W - snooze_x - SNOOZE_MARGIN_R);
    lv_obj_set_style_text_font(g_lbl_snooze, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(g_lbl_snooze, lv_color_make(0xC0, 0xC0, 0xC0), 0);
    lv_obj_set_style_text_align(g_lbl_snooze, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(g_lbl_snooze, LV_ALIGN_LEFT_MID, snooze_x, 0);

    // Centre zone: Dismiss ring.
    g_circle = lv_obj_create(g_screen);
    lv_obj_set_size(g_circle, CIRCLE_D, CIRCLE_D);
    lv_obj_set_pos(g_circle, CIRCLE_CX - (CIRCLE_D / 2), (DISP_H - CIRCLE_D) / 2);
    lv_obj_set_style_radius(g_circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(g_circle, lv_color_make(0x18, 0x18, 0x18), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g_circle, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(g_circle, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(g_circle, lv_color_make(0x44, 0x44, 0x44), LV_PART_MAIN);
    lv_obj_set_scrollable(g_circle, false);

    g_arc = lv_arc_create(g_circle);
    lv_obj_set_size(g_arc, 108, 108);
    lv_obj_center(g_arc);
    lv_arc_set_rotation(g_arc, 270);
    lv_arc_set_bg_angles(g_arc, 0, 360);
    lv_arc_set_range(g_arc, 0, 100);
    lv_arc_set_value(g_arc, 0);
    lv_obj_set_style_arc_width(g_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(g_arc, lv_color_make(0x2E, 0x2E, 0x2E), LV_PART_MAIN);
    lv_obj_set_style_arc_width(g_arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g_arc, lv_color_make(0xFF, 0x70, 0x00), LV_PART_INDICATOR);
    lv_obj_remove_style(g_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(g_arc, false);
    lv_obj_set_scrollable(g_arc, false);

    g_lbl_hint = lv_label_create(g_circle);
    lv_label_set_text(g_lbl_hint, "Hold to\nDismiss");
    lv_obj_set_width(g_lbl_hint, 96);
    lv_obj_set_style_text_font(g_lbl_hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(g_lbl_hint, lv_color_white(), 0);
    lv_obj_set_style_text_align(g_lbl_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g_lbl_hint);

    g_last_clock_second = rtc_manager_get_time().unixtime();
    g_colon_visible = true;
    update_time_date();
}

void ui_alarm_active_window_show() {
    if (!g_screen) ui_alarm_active_window_init();
    g_last_clock_second = 0;
    g_colon_visible = true;
    update_time_date();
    lv_screen_load(g_screen);
}

void ui_alarm_active_window_hide() {
    // Router will load desired screen after this; no-op by design.
}

void ui_alarm_active_window_set_snooze(bool snooze_enabled, uint16_t snooze_min) {
    if (!g_lbl_snooze) return;

    if (snooze_enabled) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Tap to snooze\n%u min", (unsigned)snooze_min);
        lv_label_set_text(g_lbl_snooze, buf);
        lv_obj_set_style_text_color(g_lbl_snooze, lv_color_make(0xC0, 0xC0, 0xC0), 0);
    } else {
        lv_label_set_text(g_lbl_snooze, "No snooze");
        lv_obj_set_style_text_color(g_lbl_snooze, lv_color_make(0x88, 0x88, 0x88), 0);
    }
}

void ui_alarm_active_window_set_hold_progress(float progress_0_to_1) {
    if (!g_arc) return;

    if (progress_0_to_1 < 0.0f) progress_0_to_1 = 0.0f;
    if (progress_0_to_1 > 1.0f) progress_0_to_1 = 1.0f;

    const int value = (int)(progress_0_to_1 * 100.0f + 0.5f);
    lv_arc_set_value(g_arc, value);
}

void ui_alarm_active_window_update_clock() {
    if (!g_screen || lv_screen_active() != g_screen) return;

    DateTime now = rtc_manager_get_time();
    const uint32_t now_second = now.unixtime();
    if (now_second == g_last_clock_second) return;

    g_last_clock_second = now_second;
    g_colon_visible = !g_colon_visible;
    update_time_date(now);
}

lv_obj_t *ui_alarm_active_window_get_screen() {
    return g_screen;
}
