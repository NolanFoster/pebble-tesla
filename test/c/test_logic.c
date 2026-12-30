// Host-side unit tests for src/c/logic.c (no Pebble SDK required).

#include "unity.h"
#include "logic.h"
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static VehicleState base(void) {
  VehicleState s = { .battery = 84, .range = 240, .inside_temp = 21,
                     .target_temp = 22, .locked = true, .climate_on = true,
                     .online = true, .awake = AWAKE_AWAKE };
  return s;
}

void test_cmd_has_temp_delta(void) {
  TEST_ASSERT_TRUE(cmd_has_temp_delta(CMD_TEMP_UP));
  TEST_ASSERT_TRUE(cmd_has_temp_delta(CMD_TEMP_DOWN));
  TEST_ASSERT_FALSE(cmd_has_temp_delta(CMD_REFRESH));
  TEST_ASSERT_FALSE(cmd_has_temp_delta(CMD_LOCK));
  TEST_ASSERT_FALSE(cmd_has_temp_delta(CMD_CHARGE_PORT));
}

void test_battery_subtitle(void) {
  char buf[40];
  VehicleState s = base();
  fmt_battery_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84%  •  240 mi", buf);

  s.battery = -1;
  fmt_battery_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("—", buf);
}

void test_lock_subtitle(void) {
  char buf[40];
  VehicleState s = base();
  s.locked = true;
  fmt_lock_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Locked", buf);
  s.locked = false;
  fmt_lock_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Unlocked", buf);
}

void test_climate_subtitle(void) {
  char buf[40];
  VehicleState s = base();
  s.climate_on = true;
  fmt_climate_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("On  •  in 21° → 22°", buf);
  s.climate_on = false;
  fmt_climate_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Off  •  in 21°", buf);
}

void test_toggle_labels_and_commands(void) {
  VehicleState s = base();

  s.locked = true;
  TEST_ASSERT_EQUAL_STRING("Unlock", lock_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_UNLOCK, lock_toggle_cmd(&s));
  s.locked = false;
  TEST_ASSERT_EQUAL_STRING("Lock", lock_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_LOCK, lock_toggle_cmd(&s));

  s.climate_on = true;
  TEST_ASSERT_EQUAL_STRING("Climate Off", climate_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_CLIMATE_OFF, climate_toggle_cmd(&s));
  s.climate_on = false;
  TEST_ASSERT_EQUAL_STRING("Climate On", climate_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_CLIMATE_ON, climate_toggle_cmd(&s));
}

void test_battery_pct_and_range(void) {
  char buf[16];
  VehicleState s = base();

  fmt_battery_pct(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84%", buf);
  fmt_range(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("240 mi", buf);

  s.dist_km = true;                 // honor the km/mi preference
  fmt_range(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("240 km", buf);
  s.dist_km = false;

  s.battery = -1;
  fmt_battery_pct(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("—", buf);
  s.range = -1;
  fmt_range(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);
}

void test_battery_num(void) {
  char buf[16];
  VehicleState s = base();

  s.battery = 84;
  fmt_battery_num(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84", buf);
  s.battery = 0;
  fmt_battery_num(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("0", buf);
  s.battery = 100;
  fmt_battery_num(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("100", buf);
  s.battery = -1;
  fmt_battery_num(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("—", buf);
}

void test_battery_level(void) {
  TEST_ASSERT_EQUAL_INT(BATTERY_UNKNOWN, battery_level(-1));
  TEST_ASSERT_EQUAL_INT(BATTERY_LOW,     battery_level(0));
  TEST_ASSERT_EQUAL_INT(BATTERY_LOW,     battery_level(20));
  TEST_ASSERT_EQUAL_INT(BATTERY_MED,     battery_level(21));
  TEST_ASSERT_EQUAL_INT(BATTERY_MED,     battery_level(50));
  TEST_ASSERT_EQUAL_INT(BATTERY_HIGH,    battery_level(51));
  TEST_ASSERT_EQUAL_INT(BATTERY_HIGH,    battery_level(100));
}

void test_toggle_icons(void) {
  VehicleState s = base();

  s.locked = true;
  TEST_ASSERT_EQUAL_INT(ICON_KIND_LOCKED, lock_toggle_icon(&s));
  s.locked = false;
  TEST_ASSERT_EQUAL_INT(ICON_KIND_UNLOCKED, lock_toggle_icon(&s));

  s.climate_on = true;
  TEST_ASSERT_EQUAL_INT(ICON_KIND_CLIMATE_ON, climate_toggle_icon(&s));
  s.climate_on = false;
  TEST_ASSERT_EQUAL_INT(ICON_KIND_CLIMATE_OFF, climate_toggle_icon(&s));
}

void test_awake_label(void) {
  TEST_ASSERT_EQUAL_STRING("Awake", awake_label(AWAKE_AWAKE));
  TEST_ASSERT_EQUAL_STRING("Asleep", awake_label(AWAKE_ASLEEP));
  TEST_ASSERT_EQUAL_STRING("Waiting for sleep", awake_label(AWAKE_WAITING));
  TEST_ASSERT_EQUAL_STRING("—", awake_label(AWAKE_UNKNOWN));
  TEST_ASSERT_EQUAL_STRING("—", awake_label(99));
}

void test_power_subtitle(void) {
  char buf[40];
  VehicleState s = base();
  s.awake = AWAKE_AWAKE;
  fmt_power_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Awake", buf);
  s.awake = AWAKE_WAITING;
  fmt_power_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Waiting for sleep", buf);
}

void test_controls_menu_rows_hides_wake_when_awake(void) {
  ControlsRow rows[CONTROLS_MAX_ROWS];
  VehicleState s = base();  // awake, disconnected (no charge toggle)
  int n = controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS);
  TEST_ASSERT_EQUAL_INT(8, n);                        // 5 head + Limit± + Refresh
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_TEMP_UP, rows[0]);   // no Wake row
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_REFRESH, rows[7]);

  // Same for unknown / waiting-for-sleep: Wake only shows when asleep.
  s.awake = AWAKE_UNKNOWN;
  TEST_ASSERT_EQUAL_INT(8, controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_TEMP_UP, rows[0]);
  s.awake = AWAKE_WAITING;
  TEST_ASSERT_EQUAL_INT(8, controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS));
}

void test_controls_menu_rows_shows_wake_when_asleep(void) {
  ControlsRow rows[CONTROLS_MAX_ROWS];
  VehicleState s = base();
  s.awake = AWAKE_ASLEEP;
  int n = controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS);
  TEST_ASSERT_EQUAL_INT(9, n);                        // Wake + 8
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_WAKE, rows[0]);      // Wake is first
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_TEMP_UP, rows[1]);
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_REFRESH, rows[8]);
}

void test_controls_menu_rows_shows_charge_toggle_when_plugged_in(void) {
  ControlsRow rows[CONTROLS_MAX_ROWS];
  VehicleState s = base();          // awake
  s.charging = CHARGE_CHARGING;     // plugged in -> charge toggle present
  int n = controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS);
  TEST_ASSERT_EQUAL_INT(9, n);                        // 5 head + Charge + Limit± + Refresh
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_CHARGE_PORT, rows[4]);
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_CHARGE, rows[5]);    // right after Charge Port
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_LIMIT_UP, rows[6]);
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_REFRESH, rows[8]);

  // Asleep + plugged in fills every row (Wake + the charge toggle).
  s.awake = AWAKE_ASLEEP;
  TEST_ASSERT_EQUAL_INT(CONTROLS_MAX_ROWS,
                        controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS));

  // Disconnected hides the toggle again.
  s.awake = AWAKE_AWAKE;
  s.charging = CHARGE_DISCONNECTED;
  TEST_ASSERT_EQUAL_INT(8, controls_menu_rows(&s, rows, CONTROLS_MAX_ROWS));
}

void test_charge_toggle_and_connected(void) {
  VehicleState s = base();

  s.charging = CHARGE_CHARGING;
  TEST_ASSERT_TRUE(charge_is_connected(&s));
  TEST_ASSERT_EQUAL_STRING("Stop Charging", charge_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_CHARGE_STOP, charge_toggle_cmd(&s));

  s.charging = CHARGE_STOPPED;
  TEST_ASSERT_TRUE(charge_is_connected(&s));
  TEST_ASSERT_EQUAL_STRING("Start Charging", charge_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_CHARGE_START, charge_toggle_cmd(&s));

  s.charging = CHARGE_COMPLETE;
  TEST_ASSERT_TRUE(charge_is_connected(&s));

  s.charging = CHARGE_DISCONNECTED;
  TEST_ASSERT_FALSE(charge_is_connected(&s));
  s.charging = CHARGE_UNKNOWN;
  TEST_ASSERT_FALSE(charge_is_connected(&s));
}

void test_charge_subtitle(void) {
  char buf[40];
  VehicleState s = base();

  s.charging = CHARGE_CHARGING; s.charge_eta = 80;   // 1h20m
  TEST_ASSERT_TRUE(charge_show_status(&s));
  fmt_charge_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charging · 1h20m", buf);

  s.charge_eta = 45;                                 // under an hour
  fmt_charge_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charging · 45m", buf);

  s.charge_eta = -1;                                 // unknown eta
  fmt_charge_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charging", buf);

  s.charging = CHARGE_COMPLETE;
  TEST_ASSERT_TRUE(charge_show_status(&s));
  fmt_charge_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charge complete", buf);

  s.charging = CHARGE_STOPPED;                       // plugged but idle -> power footer
  TEST_ASSERT_FALSE(charge_show_status(&s));
  fmt_charge_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);

  s.charging = CHARGE_DISCONNECTED;
  TEST_ASSERT_FALSE(charge_show_status(&s));
}

void test_controls_row_label_cmd_limit(void) {
  TEST_ASSERT_EQUAL_STRING("Limit +5%", controls_row_label(CTRL_ROW_LIMIT_UP));
  TEST_ASSERT_EQUAL_STRING("Limit -5%", controls_row_label(CTRL_ROW_LIMIT_DOWN));
  TEST_ASSERT_EQUAL_INT(CMD_LIMIT_UP, controls_row_cmd(CTRL_ROW_LIMIT_UP));
  TEST_ASSERT_EQUAL_INT(CMD_LIMIT_DOWN, controls_row_cmd(CTRL_ROW_LIMIT_DOWN));
  TEST_ASSERT_EQUAL_INT(0, controls_row_temp_delta(CTRL_ROW_LIMIT_UP));
}

void test_status_is_confirmation(void) {
  TEST_ASSERT_TRUE(status_is_confirmation("Locked"));
  TEST_ASSERT_TRUE(status_is_confirmation("Set 22°C"));
  TEST_ASSERT_TRUE(status_is_confirmation("Limit 85%"));
  TEST_ASSERT_FALSE(status_is_confirmation("Waking…"));     // ends with ellipsis
  TEST_ASSERT_FALSE(status_is_confirmation("Locking…"));
  TEST_ASSERT_FALSE(status_is_confirmation(""));
  TEST_ASSERT_FALSE(status_is_confirmation(NULL));
}

void test_controls_row_label_cmd_delta(void) {
  TEST_ASSERT_EQUAL_STRING("Wake", controls_row_label(CTRL_ROW_WAKE));
  TEST_ASSERT_EQUAL_STRING("Temp +1°", controls_row_label(CTRL_ROW_TEMP_UP));
  TEST_ASSERT_EQUAL_STRING("Charge Port", controls_row_label(CTRL_ROW_CHARGE_PORT));

  TEST_ASSERT_EQUAL_INT(CMD_WAKE, controls_row_cmd(CTRL_ROW_WAKE));
  TEST_ASSERT_EQUAL_INT(CMD_TEMP_DOWN, controls_row_cmd(CTRL_ROW_TEMP_DOWN));
  TEST_ASSERT_EQUAL_INT(CMD_REFRESH, controls_row_cmd(CTRL_ROW_REFRESH));

  TEST_ASSERT_EQUAL_INT(1,  controls_row_temp_delta(CTRL_ROW_TEMP_UP));
  TEST_ASSERT_EQUAL_INT(-1, controls_row_temp_delta(CTRL_ROW_TEMP_DOWN));
  TEST_ASSERT_EQUAL_INT(0,  controls_row_temp_delta(CTRL_ROW_WAKE));
  TEST_ASSERT_EQUAL_INT(0,  controls_row_temp_delta(CTRL_ROW_FRUNK));
}

void test_status_header_text(void) {
  TEST_ASSERT_EQUAL_STRING("Status", status_header_text(NULL));
  TEST_ASSERT_EQUAL_STRING("Status", status_header_text(""));
  TEST_ASSERT_EQUAL_STRING("Bumblebee", status_header_text("Bumblebee"));
}

void test_climate_compact(void) {
  char buf[40];
  VehicleState s = base();
  s.climate_on = true;
  fmt_climate_compact(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("AC 21°→22°", buf);
  s.climate_on = false;
  fmt_climate_compact(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("AC Off · 21°", buf);
}

void test_freshness_age(void) {
  char buf[16];
  fmt_freshness_age(-1, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);
  fmt_freshness_age(0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("now", buf);
  fmt_freshness_age(59, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("now", buf);
  fmt_freshness_age(60, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("1m", buf);
  fmt_freshness_age(3599, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("59m", buf);
  fmt_freshness_age(3600, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("1h", buf);
  fmt_freshness_age(86400, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING(">1d", buf);
}

void test_footer_line(void) {
  char buf[40];
  VehicleState s = base();
  s.awake = AWAKE_AWAKE;
  fmt_footer_line(&s, -1, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Awake", buf);
  fmt_footer_line(&s, 15, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Awake · now", buf);
  s.awake = AWAKE_ASLEEP;
  fmt_footer_line(&s, 180, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Asleep · 3m", buf);
  s.awake = AWAKE_WAITING;
  fmt_footer_line(&s, 7200, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Sleep soon · 2h", buf);
}

void test_clamp_display_temp(void) {
  TEST_ASSERT_EQUAL_INT(59, clamp_display_temp(50, true));
  TEST_ASSERT_EQUAL_INT(82, clamp_display_temp(90, true));
  TEST_ASSERT_EQUAL_INT(72, clamp_display_temp(72, true));
  TEST_ASSERT_EQUAL_INT(15, clamp_display_temp(10, false));
  TEST_ASSERT_EQUAL_INT(28, clamp_display_temp(35, false));
  TEST_ASSERT_EQUAL_INT(21, clamp_display_temp(21, false));
}

void test_cmd_requires_hold(void) {
  TEST_ASSERT_TRUE(cmd_requires_hold(CMD_FRUNK, SAFETY_DEFAULT));
  TEST_ASSERT_FALSE(cmd_requires_hold(CMD_UNLOCK, SAFETY_DEFAULT));
  TEST_ASSERT_TRUE(cmd_requires_hold(CMD_UNLOCK, SAFETY_CONFIRM_UNLOCK));
  TEST_ASSERT_FALSE(cmd_requires_hold(CMD_FRUNK, 0));
  TEST_ASSERT_FALSE(cmd_requires_hold(CMD_LOCK, SAFETY_CONFIRM_FRUNK | SAFETY_CONFIRM_UNLOCK));
  TEST_ASSERT_TRUE(cmd_has_temp_delta(CMD_SET_TEMP));
}

void test_fmt_open_alert(void) {
  char buf[32];
  fmt_open_alert(0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);
  fmt_open_alert(EXTRA_WINDOW_OPEN, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("WINDOW OPEN", buf);
  fmt_open_alert(EXTRA_TRUNK_OPEN | EXTRA_WINDOW_OPEN, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("TRUNK OPEN", buf);
  fmt_open_alert(EXTRA_FRUNK_OPEN | EXTRA_TRUNK_OPEN, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("FRUNK OPEN", buf);
  fmt_open_alert(EXTRA_DOOR_OPEN | EXTRA_FRUNK_OPEN, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("DOOR OPEN", buf);
}

void test_phase2_detail_formatters(void) {
  char buf[48];
  VehicleState s = base();

  // Lock detail + Sentry
  s.locked = true; s.extra_flags = 0;
  fmt_lock_detail(&s, false, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Locked", buf);
  s.extra_flags = EXTRA_SENTRY_ON;
  fmt_lock_detail(&s, false, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Locked · Sentry", buf);
  fmt_lock_detail(&s, true, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Locked [S]", buf);

  // Climate detail + Defrost
  s.extra_flags = EXTRA_DEFROST_ON;
  s.target_temp = 72;
  fmt_climate_detail(&s, false, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Defrost · 72°", buf);
  fmt_climate_detail(&s, true, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Defrost · 72°", buf);

  // Charge detail + kW
  s.charging = CHARGE_CHARGING;
  s.charge_kw = 7;
  s.charge_eta = 38;
  fmt_charge_detail(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("7kW · 38m", buf);
  s.charge_eta = 90;
  fmt_charge_detail(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("7kW · 1h30m", buf);
  s.charge_eta = -1;
  fmt_charge_detail(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charging · 7kW", buf);
  s.charge_kw = -1;
  s.charge_eta = 25;
  fmt_charge_detail(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("Charging · 25m", buf);
}

void test_controls_sections_and_toggles(void) {
  TEST_ASSERT_EQUAL_STRING("Access & Security", controls_section_title(0));
  TEST_ASSERT_EQUAL_STRING("Climate", controls_section_title(1));
  TEST_ASSERT_EQUAL_STRING("Charging", controls_section_title(2));
  TEST_ASSERT_EQUAL_STRING("Find & Utility", controls_section_title(3));

  ControlsRow rows[CONTROLS_MAX_ROWS];
  VehicleState s = base();
  s.awake = AWAKE_AWAKE;
  s.charging = CHARGE_DISCONNECTED;
  TEST_ASSERT_EQUAL_INT(4, controls_section_rows(&s, 0, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_FRUNK, rows[0]);
  TEST_ASSERT_EQUAL_INT(2, controls_section_rows(&s, 1, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_SET_TEMP, rows[0]);
  TEST_ASSERT_EQUAL_INT(3, controls_section_rows(&s, 2, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(4, controls_section_rows(&s, 3, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_VOICE, rows[0]);
  TEST_ASSERT_EQUAL_STRING("Voice Command", controls_row_label(CTRL_ROW_VOICE));
  TEST_ASSERT_EQUAL_INT(CMD_VOICE, controls_row_cmd(CTRL_ROW_VOICE));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_FLASH, rows[1]);

  s.awake = AWAKE_ASLEEP;
  s.charging = CHARGE_CHARGING;
  TEST_ASSERT_EQUAL_INT(5, controls_section_rows(&s, 0, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_WAKE, rows[0]);
  TEST_ASSERT_EQUAL_INT(4, controls_section_rows(&s, 2, rows, CONTROLS_MAX_ROWS));
  TEST_ASSERT_EQUAL_INT(CTRL_ROW_CHARGE, rows[1]);

  s.extra_flags = 0;
  TEST_ASSERT_EQUAL_STRING("Sentry On", sentry_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_SENTRY_ON, sentry_toggle_cmd(&s));
  TEST_ASSERT_EQUAL_STRING("Max Defrost", defrost_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_DEFROST_ON, defrost_toggle_cmd(&s));
  TEST_ASSERT_EQUAL_STRING("Vent Windows", windows_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_VENT_WINDOWS, windows_toggle_cmd(&s));

  s.extra_flags = EXTRA_SENTRY_ON | EXTRA_DEFROST_ON | EXTRA_WINDOW_OPEN;
  TEST_ASSERT_EQUAL_STRING("Sentry Off", sentry_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_SENTRY_OFF, sentry_toggle_cmd(&s));
  TEST_ASSERT_EQUAL_STRING("Defrost Off", defrost_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_DEFROST_OFF, defrost_toggle_cmd(&s));
  TEST_ASSERT_EQUAL_STRING("Close Windows", windows_toggle_label(&s));
  TEST_ASSERT_EQUAL_INT(CMD_CLOSE_WINDOWS, windows_toggle_cmd(&s));
}

void test_compute_card_layout(void) {
  // Emery (200x228 rect): uses side-by-side pill tiles (73x44 each, 6px gutter)
  CardLayout em = compute_card_layout(200, 228, 36, true, false);
  TEST_ASSERT_TRUE(em.use_tiles);
  TEST_ASSERT_EQUAL_INT(6, em.lock_target.x);
  TEST_ASSERT_EQUAL_INT(160, em.lock_target.y);
  TEST_ASSERT_EQUAL_INT(73, em.lock_target.w);
  TEST_ASSERT_EQUAL_INT(44, em.lock_target.h);
  TEST_ASSERT_EQUAL_INT(85, em.climate_target.x);
  TEST_ASSERT_EQUAL_INT(160, em.climate_target.y);
  TEST_ASSERT_EQUAL_INT(73, em.climate_target.w);
  TEST_ASSERT_EQUAL_INT(44, em.climate_target.h);
  TEST_ASSERT_TRUE(em.footer_y >= em.lock_target.y + em.lock_target.h);
  TEST_ASSERT_TRUE(em.range_y + 18 <= em.lock_target.y);

  // Gabbro (260x260 round): uses side-by-side pill tiles inside inner bezel
  // radius 117 (130 - 9px outer battery bar - 4px margin)
  CardLayout gb = compute_card_layout(260, 260, 34, true, true);
  TEST_ASSERT_TRUE(gb.use_tiles);
  TEST_ASSERT_TRUE(gb.lock_target.h >= 44);
  TEST_ASSERT_TRUE(gb.lock_target.w >= 80);
  TEST_ASSERT_TRUE(gb.climate_target.x + gb.climate_target.w <= 260 - 34);
  TEST_ASSERT_TRUE(gb.footer_y > gb.lock_target.y + gb.lock_target.h);
  // Check all 4 outer bottom corners lie strictly inside inner bezel radius 117
  int cx = 130, cy = 130;
  int lx = gb.lock_target.x - cx;
  int rx = (gb.climate_target.x + gb.climate_target.w) - cx;
  int by = (gb.lock_target.y + gb.lock_target.h) - cy;
  TEST_ASSERT_TRUE(lx * lx + by * by < 117 * 117);
  TEST_ASSERT_TRUE(rx * rx + by * by < 117 * 117);

  // Basalt (144x168 rect) and Chalk (180x180 round): keep stacked rows
  CardLayout bs = compute_card_layout(144, 168, 36, true, false);
  TEST_ASSERT_FALSE(bs.use_tiles);
  TEST_ASSERT_TRUE(bs.climate_target.y > bs.lock_target.y);

  CardLayout ck = compute_card_layout(180, 180, 34, true, true);
  TEST_ASSERT_FALSE(ck.use_tiles);
  TEST_ASSERT_TRUE(ck.climate_target.y > ck.lock_target.y);
  TEST_ASSERT_TRUE(ck.climate_target.y + ck.climate_target.h <= 160);
}

void test_hit_test_main_card(void) {
  // Out of bounds
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE, hit_test_main_card(-1, 10, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE, hit_test_main_card(200, 10, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE, hit_test_main_card(10, 228, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE, hit_test_main_card(10, 10, 36, 228, 36, true, false));

  // Emery (200x228, ab_w=36, rect, show_clock=true) — 2-column pill tiles
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_UP,     hit_test_main_card(170, 20,  200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_SELECT, hit_test_main_card(170, 100, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_DOWN,   hit_test_main_card(170, 200, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE,          hit_test_main_card(60, 10,   200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_GAUGE,         hit_test_main_card(60, 100,  200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_LOCK_ROW,      hit_test_main_card(40, 180,  200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE,          hit_test_main_card(81, 180,  200, 228, 36, true, false)); // gutter
  TEST_ASSERT_EQUAL_INT(TOUCH_CLIMATE_ROW,   hit_test_main_card(120, 180, 200, 228, 36, true, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE,          hit_test_main_card(60, 215,  200, 228, 36, true, false)); // footer

  // Basalt (144x168, stacked rows)
  CardLayout bs = compute_card_layout(144, 168, 36, false, false);
  TEST_ASSERT_EQUAL_INT(TOUCH_LOCK_ROW,    hit_test_main_card(40, bs.lock_target.y + 4,    144, 168, 36, false, false));
  TEST_ASSERT_EQUAL_INT(TOUCH_CLIMATE_ROW, hit_test_main_card(40, bs.climate_target.y + 4, 144, 168, 36, false, false));

  // Gabbro (260x260, round) — 2-column pill tiles
  CardLayout gb = compute_card_layout(260, 260, 34, true, true);
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_UP,     hit_test_main_card(240, 30,  260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_SELECT, hit_test_main_card(240, 130, 260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_ACTION_DOWN,   hit_test_main_card(240, 230, 260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_NONE,          hit_test_main_card(100, 25,  260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_GAUGE,         hit_test_main_card(100, 110, 260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_LOCK_ROW,      hit_test_main_card(gb.lock_target.x + 20, gb.lock_target.y + 20, 260, 260, 34, true, true));
  TEST_ASSERT_EQUAL_INT(TOUCH_CLIMATE_ROW,   hit_test_main_card(gb.climate_target.x + 20, gb.climate_target.y + 20, 260, 260, 34, true, true));
}

void test_hit_test_temp_and_tile_formatters(void) {
  // Temp stepper (emery 200x228, ab_w=36)
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_UP,      hit_test_temp_window(180, 20,  200, 228, 36));
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_AC,      hit_test_temp_window(180, 114, 200, 228, 36));
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_DOWN,    hit_test_temp_window(180, 200, 200, 228, 36));
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_AC,      hit_test_temp_window(80,  156, 200, 228, 36));
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_DEFROST, hit_test_temp_window(80,  184, 200, 228, 36));
  TEST_ASSERT_EQUAL_INT(TEMP_TOUCH_NONE,    hit_test_temp_window(80,  100, 200, 228, 36));

  // Tile formatters
  char top[24], sub[24];
  VehicleState s = base();
  s.locked = true; s.extra_flags = 0;
  fmt_lock_tile(&s, top, sizeof(top), sub, sizeof(sub));
  TEST_ASSERT_EQUAL_STRING("Locked", top);
  TEST_ASSERT_EQUAL_STRING("Doors", sub);

  s.locked = false; s.extra_flags = EXTRA_SENTRY_ON;
  fmt_lock_tile(&s, top, sizeof(top), sub, sizeof(sub));
  TEST_ASSERT_EQUAL_STRING("Unlocked", top);
  TEST_ASSERT_EQUAL_STRING("Sentry", sub);

  s.climate_on = false; s.inside_temp = 68; s.target_temp = 72; s.extra_flags = 0;
  fmt_climate_tile(&s, top, sizeof(top), sub, sizeof(sub));
  TEST_ASSERT_EQUAL_STRING("68°", top);
  TEST_ASSERT_EQUAL_STRING("AC Off", sub);

  s.climate_on = true;
  fmt_climate_tile(&s, top, sizeof(top), sub, sizeof(sub));
  TEST_ASSERT_EQUAL_STRING("68°→72°", top);
  TEST_ASSERT_EQUAL_STRING("AC On", sub);

  s.extra_flags = EXTRA_DEFROST_ON;
  fmt_climate_tile(&s, top, sizeof(top), sub, sizeof(sub));
  TEST_ASSERT_EQUAL_STRING("68°→72°", top);
  TEST_ASSERT_EQUAL_STRING("Defrost", sub);
}

void test_button_action_helpers(void) {
  TEST_ASSERT_EQUAL_INT(BTN_LOCK, clamp_button_action(-1, BTN_LOCK));
  TEST_ASSERT_EQUAL_INT(BTN_CLIMATE, clamp_button_action(99, BTN_CLIMATE));
  TEST_ASSERT_EQUAL_INT(BTN_VOICE, clamp_button_action(BTN_VOICE, BTN_LOCK));
  TEST_ASSERT_EQUAL_INT(BTN_LOCK, clamp_button_action(0, BTN_CLIMATE));

  VehicleState s = base();
  s.locked = true;
  s.climate_on = false;
  s.extra_flags = 0;

  // Bitmap icons vs badges
  TEST_ASSERT_EQUAL_INT(ICON_KIND_LOCKED,      button_action_icon(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_CLIMATE_OFF, button_action_icon(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_TRUNK,       button_action_icon(BTN_TRUNK, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_FRUNK,       button_action_icon(BTN_FRUNK, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_CHARGE,      button_action_icon(BTN_CHARGE_PORT, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_REFRESH,     button_action_icon(BTN_REFRESH, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_SENTRY,      button_action_icon(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_DEFROST,     button_action_icon(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_WINDOWS,     button_action_icon(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_FLASH,       button_action_icon(BTN_FLASH, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_HONK,        button_action_icon(BTN_HONK, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_VOICE,       button_action_icon(BTN_VOICE, &s));
  TEST_ASSERT_EQUAL_INT(ICON_KIND_NONE,        button_action_icon(BTN_TEMP_STEPPER, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_LOCK, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_TRUNK, &s));

  // Only BTN_TEMP_STEPPER uses a text badge; all other actions have bitmaps
  TEST_ASSERT_NULL(button_action_badge(BTN_SENTRY, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_DEFROST, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_STRING("TMP", button_action_badge(BTN_TEMP_STEPPER, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_FLASH, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_HONK, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_VOICE, &s));

  TEST_ASSERT_EQUAL_INT(CMD_UNLOCK,       button_action_cmd(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_INT(CMD_CLIMATE_ON,   button_action_cmd(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_INT(CMD_TRUNK,        button_action_cmd(BTN_TRUNK, &s));
  TEST_ASSERT_EQUAL_INT(CMD_FRUNK,        button_action_cmd(BTN_FRUNK, &s));
  TEST_ASSERT_EQUAL_INT(CMD_CHARGE_PORT,  button_action_cmd(BTN_CHARGE_PORT, &s));
  TEST_ASSERT_EQUAL_INT(CMD_SENTRY_ON,    button_action_cmd(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_INT(CMD_DEFROST_ON,   button_action_cmd(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_INT(CMD_VENT_WINDOWS, button_action_cmd(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_INT(CMD_FLASH_LIGHTS, button_action_cmd(BTN_FLASH, &s));
  TEST_ASSERT_EQUAL_INT(CMD_HONK_HORN,    button_action_cmd(BTN_HONK, &s));
  TEST_ASSERT_EQUAL_INT(CMD_REFRESH,      button_action_cmd(BTN_REFRESH, &s));
  TEST_ASSERT_EQUAL_INT(-1,               button_action_cmd(BTN_TEMP_STEPPER, &s));
  TEST_ASSERT_EQUAL_INT(-1,               button_action_cmd(BTN_VOICE, &s));

  TEST_ASSERT_EQUAL_STRING("Unlocking…",       button_action_toast(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("Climate on…",      button_action_toast(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_STRING("Opening trunk…",   button_action_toast(BTN_TRUNK, &s));
  TEST_ASSERT_EQUAL_STRING("Venting windows…", button_action_toast(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_STRING("",                 button_action_toast(BTN_TEMP_STEPPER, &s));
  TEST_ASSERT_EQUAL_STRING("",                 button_action_toast(BTN_VOICE, &s));

  s.locked = false;
  s.climate_on = true;
  s.extra_flags = EXTRA_SENTRY_ON | EXTRA_DEFROST_ON | EXTRA_WINDOW_OPEN;
  TEST_ASSERT_NULL(button_action_badge(BTN_SENTRY, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_DEFROST, &s));
  TEST_ASSERT_NULL(button_action_badge(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_INT(CMD_LOCK,          button_action_cmd(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_INT(CMD_CLIMATE_OFF,   button_action_cmd(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_INT(CMD_SENTRY_OFF,    button_action_cmd(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_INT(CMD_DEFROST_OFF,   button_action_cmd(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_INT(CMD_CLOSE_WINDOWS, button_action_cmd(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_STRING("Locking…",         button_action_toast(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("Climate off…",     button_action_toast(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_STRING("Sentry off…",      button_action_toast(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_STRING("Defrost off…",     button_action_toast(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_STRING("Closing windows…", button_action_toast(BTN_WINDOWS, &s));
}

void test_button_slot_safety_guard(void) {
  VehicleState s = base();
  s.locked = true;
  s.climate_on = false;
  s.extra_flags = 0;

  // All 10 vehicle-actuating actions are guardable
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_LOCK));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_CLIMATE));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_TRUNK));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_FRUNK));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_CHARGE_PORT));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_SENTRY));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_DEFROST));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_WINDOWS));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_FLASH));
  TEST_ASSERT_TRUE(button_action_is_guardable(BTN_HONK));

  // Local/read-only actions and out-of-range values are never guardable
  TEST_ASSERT_FALSE(button_action_is_guardable(BTN_REFRESH));
  TEST_ASSERT_FALSE(button_action_is_guardable(BTN_TEMP_STEPPER));
  TEST_ASSERT_FALSE(button_action_is_guardable(BTN_VOICE));
  TEST_ASSERT_FALSE(button_action_is_guardable((ButtonAction)99));

  // Trunk guarded ONLY on the slot with its safety bit set (More Controls stays unguarded)
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TRUNK, &s, true,  0));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TRUNK, &s, false, 0));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_TRUNK, &s, true,  SAFETY_CONFIRM_TOP_BTN));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TRUNK, &s, false, SAFETY_CONFIRM_TOP_BTN));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TRUNK, &s, true,  SAFETY_CONFIRM_BOT_BTN));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_TRUNK, &s, false, SAFETY_CONFIRM_BOT_BTN));
  TEST_ASSERT_FALSE(cmd_requires_hold(CMD_TRUNK, SAFETY_CONFIRM_TOP_BTN | SAFETY_CONFIRM_BOT_BTN));

  // Harmless actions skip hold even when slot flags are enabled
  uint8_t both_slots = SAFETY_CONFIRM_TOP_BTN | SAFETY_CONFIRM_BOT_BTN;
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_REFRESH,      &s, true,  both_slots));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_REFRESH,      &s, false, both_slots));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TEMP_STEPPER, &s, true,  both_slots));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TEMP_STEPPER, &s, false, both_slots));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_VOICE,        &s, true,  both_slots));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_VOICE,        &s, false, both_slots));

  // Existing Frunk & Unlock guards still apply even when slot bits are clear
  TEST_ASSERT_TRUE(button_slot_requires_hold(BTN_FRUNK, &s, true,  SAFETY_CONFIRM_FRUNK));
  TEST_ASSERT_TRUE(button_slot_requires_hold(BTN_FRUNK, &s, false, SAFETY_CONFIRM_FRUNK));
  TEST_ASSERT_TRUE(button_slot_requires_hold(BTN_LOCK,  &s, true,  SAFETY_CONFIRM_UNLOCK));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_LOCK, &s, true,  0));

  // Default flags guard both side-button slots for all car actions, skip harmless ones,
  // and keep More Controls Trunk unguarded.
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_LOCK,         &s, true,  SAFETY_DEFAULT));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_CLIMATE,      &s, false, SAFETY_DEFAULT));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_TRUNK,        &s, true,  SAFETY_DEFAULT));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_TRUNK,        &s, false, SAFETY_DEFAULT));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_REFRESH,      &s, true,  SAFETY_DEFAULT));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_TEMP_STEPPER, &s, false, SAFETY_DEFAULT));
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_VOICE,        &s, true,  SAFETY_DEFAULT));
  TEST_ASSERT_FALSE(cmd_requires_hold(CMD_TRUNK, SAFETY_DEFAULT));

  // Slot guard protects locking too when unlocked
  s.locked = false;
  TEST_ASSERT_FALSE(button_slot_requires_hold(BTN_LOCK, &s, true, SAFETY_CONFIRM_UNLOCK));
  TEST_ASSERT_TRUE( button_slot_requires_hold(BTN_LOCK, &s, true, SAFETY_CONFIRM_TOP_BTN));

  // Hold titles and subtitles (closed / off / locked states)
  s.locked = true;
  s.climate_on = false;
  s.extra_flags = 0;
  TEST_ASSERT_EQUAL_STRING("UNLOCK DOORS",    button_action_hold_title(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("Hold to unlock",  button_action_hold_sub(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("CLIMATE ON",      button_action_hold_title(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_STRING("OPEN TRUNK",      button_action_hold_title(BTN_TRUNK, &s));
  TEST_ASSERT_EQUAL_STRING("Hold to confirm", button_action_hold_sub(BTN_TRUNK, &s));
  TEST_ASSERT_EQUAL_STRING("OPEN FRUNK",      button_action_hold_title(BTN_FRUNK, &s));
  TEST_ASSERT_EQUAL_STRING("No remote close", button_action_hold_sub(BTN_FRUNK, &s));
  TEST_ASSERT_EQUAL_STRING("CHARGE PORT",     button_action_hold_title(BTN_CHARGE_PORT, &s));
  TEST_ASSERT_EQUAL_STRING("SENTRY ON",       button_action_hold_title(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_STRING("MAX DEFROST",     button_action_hold_title(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_STRING("VENT WINDOWS",    button_action_hold_title(BTN_WINDOWS, &s));
  TEST_ASSERT_EQUAL_STRING("FLASH LIGHTS",    button_action_hold_title(BTN_FLASH, &s));
  TEST_ASSERT_EQUAL_STRING("HONK HORN",       button_action_hold_title(BTN_HONK, &s));

  // Hold titles and subtitles (unlocked / on / open states)
  s.locked = false;
  s.climate_on = true;
  s.extra_flags = EXTRA_SENTRY_ON | EXTRA_DEFROST_ON | EXTRA_WINDOW_OPEN;
  TEST_ASSERT_EQUAL_STRING("LOCK DOORS",      button_action_hold_title(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("Hold to confirm", button_action_hold_sub(BTN_LOCK, &s));
  TEST_ASSERT_EQUAL_STRING("CLIMATE OFF",     button_action_hold_title(BTN_CLIMATE, &s));
  TEST_ASSERT_EQUAL_STRING("SENTRY OFF",      button_action_hold_title(BTN_SENTRY, &s));
  TEST_ASSERT_EQUAL_STRING("DEFROST OFF",     button_action_hold_title(BTN_DEFROST, &s));
  TEST_ASSERT_EQUAL_STRING("CLOSE WINDOWS",   button_action_hold_title(BTN_WINDOWS, &s));
}

void test_fmt_glance_subtitle(void) {
  char buf[128];
  VehicleState s = base();

  // Unknown battery -> empty string (don't show bogus glance before first sync)
  s.battery = -1;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("", buf);

  // Typical state in miles
  s = base();
  s.battery = 84;
  s.range = 240;
  s.dist_km = false;
  s.locked = true;
  s.climate_on = false;
  s.charging = CHARGE_DISCONNECTED;
  s.extra_flags = 0;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 240 mi · Locked", buf);

  // km + charging with kW + climate on
  s.dist_km = true;
  s.range = 386;
  s.charging = CHARGE_CHARGING;
  s.charge_kw = 11;
  s.climate_on = true;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Charging 11kW · Locked · Climate on", buf);

  // Charging without kW + unlocked
  s.charge_kw = -1;
  s.locked = false;
  s.climate_on = false;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Charging · Unlocked", buf);

  // Charge complete + defrost overrides climate on
  s.charging = CHARGE_COMPLETE;
  s.locked = true;
  s.climate_on = true;
  s.extra_flags = EXTRA_DEFROST_ON;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Charged · Locked · Defrost", buf);

  // Open alerts priority: door > frunk > trunk > window
  s.charging = CHARGE_DISCONNECTED;
  s.climate_on = false;
  s.extra_flags = EXTRA_DOOR_OPEN | EXTRA_FRUNK_OPEN;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Door open · Locked", buf);

  s.extra_flags = EXTRA_FRUNK_OPEN;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Frunk open · Locked", buf);

  s.extra_flags = EXTRA_TRUNK_OPEN;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Trunk open · Locked", buf);

  s.extra_flags = EXTRA_WINDOW_OPEN;
  fmt_glance_subtitle(&s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("84% · 386 km · Window open · Locked", buf);

  // Small buffer safety
  char tiny[12];
  fmt_glance_subtitle(&s, tiny, sizeof(tiny));
  TEST_ASSERT_EQUAL_CHAR('\0', tiny[sizeof(tiny) - 1]);
}

void test_small_buffer_is_null_terminated(void) {
  char buf[8];
  VehicleState s = base();
  fmt_battery_subtitle(&s, buf, sizeof(buf)); // would overflow without snprintf bound
  TEST_ASSERT_EQUAL_CHAR('\0', buf[sizeof(buf) - 1]);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_cmd_has_temp_delta);
  RUN_TEST(test_battery_subtitle);
  RUN_TEST(test_lock_subtitle);
  RUN_TEST(test_climate_subtitle);
  RUN_TEST(test_climate_compact);
  RUN_TEST(test_freshness_age);
  RUN_TEST(test_footer_line);
  RUN_TEST(test_toggle_labels_and_commands);
  RUN_TEST(test_battery_pct_and_range);
  RUN_TEST(test_battery_num);
  RUN_TEST(test_battery_level);
  RUN_TEST(test_toggle_icons);
  RUN_TEST(test_awake_label);
  RUN_TEST(test_power_subtitle);
  RUN_TEST(test_controls_menu_rows_hides_wake_when_awake);
  RUN_TEST(test_controls_menu_rows_shows_wake_when_asleep);
  RUN_TEST(test_controls_menu_rows_shows_charge_toggle_when_plugged_in);
  RUN_TEST(test_charge_toggle_and_connected);
  RUN_TEST(test_charge_subtitle);
  RUN_TEST(test_controls_row_label_cmd_limit);
  RUN_TEST(test_status_is_confirmation);
  RUN_TEST(test_controls_row_label_cmd_delta);
  RUN_TEST(test_status_header_text);
  RUN_TEST(test_clamp_display_temp);
  RUN_TEST(test_cmd_requires_hold);
  RUN_TEST(test_fmt_open_alert);
  RUN_TEST(test_phase2_detail_formatters);
  RUN_TEST(test_controls_sections_and_toggles);
  RUN_TEST(test_compute_card_layout);
  RUN_TEST(test_hit_test_main_card);
  RUN_TEST(test_hit_test_temp_and_tile_formatters);
  RUN_TEST(test_button_action_helpers);
  RUN_TEST(test_button_slot_safety_guard);
  RUN_TEST(test_fmt_glance_subtitle);
  RUN_TEST(test_small_buffer_is_null_terminated);
  return UNITY_END();
}
