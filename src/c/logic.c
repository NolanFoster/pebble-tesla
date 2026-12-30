// Pure logic for the Tesla Control watchapp — no Pebble SDK dependency.
// Format strings here must stay byte-identical to the originals in main.c.

#include "logic.h"
#include <stdio.h>
#include <string.h>

bool cmd_has_temp_delta(int cmd) {
  return cmd == CMD_TEMP_UP || cmd == CMD_TEMP_DOWN || cmd == CMD_SET_TEMP;
}

int controls_menu_rows(const VehicleState *s, ControlsRow *rows, int max) {
  int n = 0;
  // Wake only makes sense (and is only offered) when the car is asleep.
  if (s->awake == AWAKE_ASLEEP && n < max) rows[n++] = CTRL_ROW_WAKE;
  static const ControlsRow head[] = {
    CTRL_ROW_TEMP_UP, CTRL_ROW_TEMP_DOWN, CTRL_ROW_FRUNK,
    CTRL_ROW_TRUNK, CTRL_ROW_CHARGE_PORT,
  };
  for (size_t i = 0; i < sizeof(head) / sizeof(head[0]) && n < max; i++)
    rows[n++] = head[i];
  // Charging group, kept next to Charge Port. Start/Stop only when plugged in;
  // the limit can be nudged whenever (it just won't take effect until plugged).
  if (charge_is_connected(s) && n < max) rows[n++] = CTRL_ROW_CHARGE;
  if (n < max) rows[n++] = CTRL_ROW_LIMIT_UP;
  if (n < max) rows[n++] = CTRL_ROW_LIMIT_DOWN;
  if (n < max) rows[n++] = CTRL_ROW_REFRESH;
  return n;
}

const char *controls_section_title(int section) {
  switch (section) {
    case 0: return "Access & Security";
    case 1: return "Climate";
    case 2: return "Charging";
    case 3: return "Find & Utility";
    default: return "";
  }
}

int controls_section_rows(const VehicleState *s, int section, ControlsRow *rows, int max) {
  int n = 0;
  switch (section) {
    case 0: // Access & Security
      if (s->awake == AWAKE_ASLEEP && n < max) rows[n++] = CTRL_ROW_WAKE;
      if (n < max) rows[n++] = CTRL_ROW_FRUNK;
      if (n < max) rows[n++] = CTRL_ROW_TRUNK;
      if (n < max) rows[n++] = CTRL_ROW_SENTRY;
      if (n < max) rows[n++] = CTRL_ROW_WINDOWS;
      break;
    case 1: // Climate
      if (n < max) rows[n++] = CTRL_ROW_SET_TEMP;
      if (n < max) rows[n++] = CTRL_ROW_DEFROST;
      break;
    case 2: // Charging
      if (n < max) rows[n++] = CTRL_ROW_CHARGE_PORT;
      if (charge_is_connected(s) && n < max) rows[n++] = CTRL_ROW_CHARGE;
      if (n < max) rows[n++] = CTRL_ROW_LIMIT_UP;
      if (n < max) rows[n++] = CTRL_ROW_LIMIT_DOWN;
      break;
    case 3: // Find & Utility
      if (n < max) rows[n++] = CTRL_ROW_VOICE;
      if (n < max) rows[n++] = CTRL_ROW_FLASH;
      if (n < max) rows[n++] = CTRL_ROW_HONK;
      if (n < max) rows[n++] = CTRL_ROW_REFRESH;
      break;
  }
  return n;
}

const char *controls_row_label(ControlsRow row) {
  switch (row) {
    case CTRL_ROW_WAKE:        return "Wake";
    case CTRL_ROW_TEMP_UP:     return "Temp +1°";
    case CTRL_ROW_TEMP_DOWN:   return "Temp -1°";
    case CTRL_ROW_FRUNK:       return "Open Frunk";
    case CTRL_ROW_TRUNK:       return "Open Trunk";
    case CTRL_ROW_CHARGE_PORT: return "Charge Port";
    case CTRL_ROW_CHARGE:      return "Start Charging"; // dynamic; see charge_toggle_label
    case CTRL_ROW_LIMIT_UP:    return "Limit +5%";
    case CTRL_ROW_LIMIT_DOWN:  return "Limit -5%";
    case CTRL_ROW_REFRESH:     return "Refresh";
    case CTRL_ROW_SET_TEMP:    return "Set Temp";
    case CTRL_ROW_SENTRY:      return "Sentry Mode";    // dynamic; see sentry_toggle_label
    case CTRL_ROW_DEFROST:     return "Max Defrost";    // dynamic; see defrost_toggle_label
    case CTRL_ROW_WINDOWS:     return "Vent Windows";   // dynamic; see windows_toggle_label
    case CTRL_ROW_FLASH:       return "Flash Lights";
    case CTRL_ROW_HONK:        return "Honk Horn";
    case CTRL_ROW_VOICE:       return "Voice Command";
  }
  return "";
}

int controls_row_cmd(ControlsRow row) {
  switch (row) {
    case CTRL_ROW_WAKE:        return CMD_WAKE;
    case CTRL_ROW_TEMP_UP:     return CMD_TEMP_UP;
    case CTRL_ROW_TEMP_DOWN:   return CMD_TEMP_DOWN;
    case CTRL_ROW_FRUNK:       return CMD_FRUNK;
    case CTRL_ROW_TRUNK:       return CMD_TRUNK;
    case CTRL_ROW_CHARGE_PORT: return CMD_CHARGE_PORT;
    case CTRL_ROW_CHARGE:      return CMD_CHARGE_START; // dynamic; see charge_toggle_cmd
    case CTRL_ROW_LIMIT_UP:    return CMD_LIMIT_UP;
    case CTRL_ROW_LIMIT_DOWN:  return CMD_LIMIT_DOWN;
    case CTRL_ROW_REFRESH:     return CMD_REFRESH;
    case CTRL_ROW_SET_TEMP:    return CMD_SET_TEMP;
    case CTRL_ROW_SENTRY:      return CMD_SENTRY_ON;    // dynamic; see sentry_toggle_cmd
    case CTRL_ROW_DEFROST:     return CMD_DEFROST_ON;   // dynamic; see defrost_toggle_cmd
    case CTRL_ROW_WINDOWS:     return CMD_VENT_WINDOWS; // dynamic; see windows_toggle_cmd
    case CTRL_ROW_FLASH:       return CMD_FLASH_LIGHTS;
    case CTRL_ROW_HONK:        return CMD_HONK_HORN;
    case CTRL_ROW_VOICE:       return CMD_VOICE;
  }
  return CMD_REFRESH;
}

CardLayout compute_card_layout(int w, int h, int ab_w, bool show_clock, bool is_round) {
  CardLayout lay;
  memset(&lay, 0, sizeof(lay));

  if (is_round) {
    // Round displays hug the battery gauge arc around the outer bezel so the
    // center has plenty of vertical breathing room and all 3 side-bar buttons
    // stay unobstructed.
    int content_x = (w >= 240) ? 20 : 14;
    int content_w = w - ab_w - 4 - content_x;
    lay.content_x = (int16_t)content_x;
    lay.content_w = (int16_t)content_w;
    lay.show_ornament = false;

    if (content_w >= 140) {
      // Gabbro (260x260 round): 2-column pill tiles + compact footer inside
      // inner bezel radius (130 - 9px arc - 4px gap = 117px).
      lay.use_tiles = true;
      int y0 = 20;
      int clock_slot = show_clock ? 20 : 0;
      int tiles_h = 46;
      int tiles_gap = 6;
      lay.clock_y = (int16_t)y0;
      lay.name_y = (int16_t)(y0 + clock_slot);
      lay.gauge = (CardRect){ (int16_t)content_x, (int16_t)(lay.name_y + 28), (int16_t)content_w, 46 };
      lay.range_y = (int16_t)(lay.gauge.y + lay.gauge.h + 2);
      int tiles_y = lay.range_y + 24;
      int tx = 34;
      int right_edge = w - ab_w - 10;
      int tile_w = (right_edge - tx - tiles_gap) / 2;
      lay.lock_target = (CardRect){ (int16_t)tx, (int16_t)tiles_y, (int16_t)tile_w, (int16_t)tiles_h };
      lay.climate_target = (CardRect){ (int16_t)(tx + tile_w + tiles_gap), (int16_t)tiles_y, (int16_t)tile_w, (int16_t)tiles_h };
      lay.row_h = (int16_t)tiles_h;
      lay.footer_y = (int16_t)(tiles_y + tiles_h + 8);
      return lay;
    }

    // Chalk (180x180 round): compact stacked rows safely inside inner bezel.
    lay.use_tiles = false;
    int y0 = 16;
    int clock_slot = show_clock ? 18 : 0;
    lay.clock_y = (int16_t)y0;
    lay.name_y = (int16_t)(y0 + clock_slot);
    lay.gauge = (CardRect){ (int16_t)content_x, (int16_t)(lay.name_y + 26), (int16_t)content_w, 38 };
    lay.range_y = (int16_t)(lay.gauge.y + lay.gauge.h + 2);
    int rows_top = lay.range_y + 22;
    int pitch = 18;
    lay.row_h = (int16_t)pitch;
    lay.lock_target = (CardRect){ (int16_t)content_x, (int16_t)rows_top, (int16_t)content_w, (int16_t)pitch };
    lay.climate_target = (CardRect){ (int16_t)content_x, (int16_t)(rows_top + pitch), (int16_t)content_w, (int16_t)pitch };
    return lay;
  }

  int content_x = 6;
  int content_w = w - ab_w - 12;
  lay.content_x = (int16_t)content_x;
  lay.content_w = (int16_t)content_w;

  if (content_w >= 140) {
    // Large touch-capable rectangular displays (emery 152px): side-by-side
    // rounded pill tiles give ~73 x 44 px horizontal touch targets.
    lay.use_tiles = true;
    int y0 = 6;
    int bot = 4;
    int avail = h - bot;
    int clock_slot = show_clock ? 20 : 0;
    int name_slot = 26;
    int range_slot = 18;
    int tiles_h = 44;
    int tiles_gap = 6;
    int footer_h = 16;
    int footer_gap = 4;
    int tiles_y = avail - footer_h - footer_gap - tiles_h;

    int diam = tiles_y - tiles_gap - (y0 + clock_slot + name_slot) - 2 - range_slot;
    if (diam > content_w - 8) diam = content_w - 8;
    if (diam > 96) diam = 96;
    if (diam < 54) diam = 54;

    lay.clock_y = (int16_t)y0;
    lay.name_y = (int16_t)(y0 + clock_slot);
    lay.gauge = (CardRect){
      (int16_t)(content_x + (content_w - diam) / 2),
      (int16_t)(y0 + clock_slot + name_slot),
      (int16_t)diam,
      (int16_t)diam
    };
    lay.range_y = (int16_t)(lay.gauge.y + lay.gauge.h + 2);
    lay.show_ornament = false;
    lay.footer_y = (int16_t)(tiles_y + tiles_h + footer_gap);

    int tile_w = (content_w - tiles_gap) / 2;
    lay.lock_target = (CardRect){ (int16_t)content_x, (int16_t)tiles_y, (int16_t)tile_w, (int16_t)tiles_h };
    lay.climate_target = (CardRect){ (int16_t)(content_x + tile_w + tiles_gap), (int16_t)tiles_y, (int16_t)tile_w, (int16_t)tiles_h };
    lay.row_h = (int16_t)tiles_h;
    return lay;
  }

  // Compact rectangular displays (basalt/diorite/flint 96px).
  lay.use_tiles = false;
  int y0 = 6;
  int bot = 4;
  int avail = h - bot;
  int name_slot = 28;
  int range_slot = 18;
  int clock_slot = show_clock ? 20 : 0;
  int orn_slot = show_clock ? 0 : 8;
  int rows_reserve = 56;
  int n_rows = 3;
  int diam = avail - y0 - clock_slot - name_slot - range_slot - orn_slot - rows_reserve;
  if (diam > content_w - 8) diam = content_w - 8;
  if (diam > 110) diam = 110;
  if (diam < 54) diam = 54;

  lay.clock_y = (int16_t)y0;
  lay.name_y = (int16_t)(y0 + clock_slot);
  lay.gauge = (CardRect){
    (int16_t)(content_x + (content_w - diam) / 2),
    (int16_t)(y0 + clock_slot + name_slot),
    (int16_t)diam,
    (int16_t)diam
  };
  lay.range_y = (int16_t)(lay.gauge.y + lay.gauge.h + 2);
  lay.orn_y = (int16_t)(lay.range_y + range_slot);
  lay.show_ornament = !show_clock;

  int rows_top = lay.orn_y + orn_slot;
  int pitch = (avail - rows_top) / n_rows;
  if (pitch < 0) pitch = 0;
  lay.row_h = (int16_t)(pitch < 22 ? pitch : 22);
  lay.lock_target = (CardRect){ (int16_t)content_x, (int16_t)rows_top, (int16_t)content_w, (int16_t)pitch };
  lay.climate_target = (CardRect){ (int16_t)content_x, (int16_t)(rows_top + pitch), (int16_t)content_w, (int16_t)pitch };
  lay.footer_y = (int16_t)(rows_top + 2 * pitch);
  return lay;
}

static bool point_in_rect(int x, int y, CardRect r) {
  return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

TouchZone hit_test_main_card(int x, int y, int w, int h, int ab_w,
                             bool show_clock, bool is_round) {
  if (x < 0 || y < 0 || x >= w || y >= h || w <= ab_w || h <= 0)
    return TOUCH_NONE;

  if (x >= w - ab_w) {
    if (y < h / 3)           return TOUCH_ACTION_UP;
    if (y < (2 * h) / 3)     return TOUCH_ACTION_SELECT;
    return TOUCH_ACTION_DOWN;
  }

  CardLayout lay = compute_card_layout(w, h, ab_w, show_clock, is_round);
  if (point_in_rect(x, y, lay.lock_target))    return TOUCH_LOCK_ROW;
  if (point_in_rect(x, y, lay.climate_target)) return TOUCH_CLIMATE_ROW;
  if (y >= lay.gauge.y && y < lay.range_y + 18) return TOUCH_GAUGE;
  return TOUCH_NONE;
}

TempTouchZone hit_test_temp_window(int x, int y, int w, int h, int ab_w) {
  if (x < 0 || y < 0 || x >= w || y >= h || w <= ab_w || h <= 0)
    return TEMP_TOUCH_NONE;

  if (x >= w - ab_w) {
    if (y < h / 3)       return TEMP_TOUCH_UP;
    if (y < (2 * h) / 3) return TEMP_TOUCH_AC;
    return TEMP_TOUCH_DOWN;
  }

  int cy = h / 2;
  bool is_large = (h >= 200);
  if (y >= cy + (is_large ? 30 : 28) && y < cy + (is_large ? 56 : 52))
    return TEMP_TOUCH_AC;
  if (y >= cy + (is_large ? 56 : 52) && y < cy + (is_large ? 90 : 78))
    return TEMP_TOUCH_DEFROST;
  return TEMP_TOUCH_NONE;
}

int clamp_display_temp(int temp, bool use_f) {
  int lo = use_f ? 59 : 15;
  int hi = use_f ? 82 : 28;
  if (temp < lo) return lo;
  if (temp > hi) return hi;
  return temp;
}

bool cmd_requires_hold(int cmd, uint8_t safety_flags) {
  if (cmd == CMD_FRUNK  && (safety_flags & SAFETY_CONFIRM_FRUNK))  return true;
  if (cmd == CMD_UNLOCK && (safety_flags & SAFETY_CONFIRM_UNLOCK)) return true;
  return false;
}

void fmt_open_alert(uint8_t extra_flags, char *out, size_t n) {
  if      (extra_flags & EXTRA_DOOR_OPEN)   snprintf(out, n, "DOOR OPEN");
  else if (extra_flags & EXTRA_FRUNK_OPEN)  snprintf(out, n, "FRUNK OPEN");
  else if (extra_flags & EXTRA_TRUNK_OPEN)  snprintf(out, n, "TRUNK OPEN");
  else if (extra_flags & EXTRA_WINDOW_OPEN) snprintf(out, n, "WINDOW OPEN");
  else                                      snprintf(out, n, "%s", "");
}

void fmt_lock_detail(const VehicleState *s, bool compact, char *out, size_t n) {
  const char *base = s->locked ? "Locked" : "Unlocked";
  if (s->extra_flags & EXTRA_SENTRY_ON) {
    snprintf(out, n, compact ? "%s [S]" : "%s · Sentry", base);
  } else {
    snprintf(out, n, "%s", base);
  }
}

void fmt_climate_detail(const VehicleState *s, bool compact, char *out, size_t n) {
  if (s->extra_flags & EXTRA_DEFROST_ON) {
    snprintf(out, n, "Defrost · %d°", s->target_temp);
  } else if (compact) {
    fmt_climate_compact(s, out, n);
  } else {
    fmt_climate_subtitle(s, out, n);
  }
}

void fmt_lock_tile(const VehicleState *s, char *top, size_t tn, char *sub, size_t sn) {
  snprintf(top, tn, "%s", s->locked ? "Locked" : "Unlocked");
  snprintf(sub, sn, "%s", (s->extra_flags & EXTRA_SENTRY_ON) ? "Sentry" : "Doors");
}

void fmt_climate_tile(const VehicleState *s, char *top, size_t tn, char *sub, size_t sn) {
  bool defrost = (s->extra_flags & EXTRA_DEFROST_ON) != 0;
  if (s->climate_on || defrost) {
    snprintf(top, tn, "%d°→%d°", s->inside_temp, s->target_temp);
  } else {
    snprintf(top, tn, "%d°", s->inside_temp);
  }
  snprintf(sub, sn, "%s", defrost ? "Defrost" : s->climate_on ? "AC On" : "AC Off");
}

void fmt_charge_detail(const VehicleState *s, char *out, size_t n) {
  if (s->charging == CHARGE_CHARGING && s->charge_kw > 0) {
    int m = s->charge_eta;
    if (m > 0) {
      int h = m / 60, mm = m % 60;
      if (h > 0) snprintf(out, n, "%dkW · %dh%02dm", s->charge_kw, h, mm);
      else       snprintf(out, n, "%dkW · %dm", s->charge_kw, mm);
    } else {
      snprintf(out, n, "Charging · %dkW", s->charge_kw);
    }
    return;
  }
  fmt_charge_subtitle(s, out, n);
}

const char *sentry_toggle_label(const VehicleState *s) {
  return (s->extra_flags & EXTRA_SENTRY_ON) ? "Sentry Off" : "Sentry On";
}

int sentry_toggle_cmd(const VehicleState *s) {
  return (s->extra_flags & EXTRA_SENTRY_ON) ? CMD_SENTRY_OFF : CMD_SENTRY_ON;
}

const char *defrost_toggle_label(const VehicleState *s) {
  return (s->extra_flags & EXTRA_DEFROST_ON) ? "Defrost Off" : "Max Defrost";
}

int defrost_toggle_cmd(const VehicleState *s) {
  return (s->extra_flags & EXTRA_DEFROST_ON) ? CMD_DEFROST_OFF : CMD_DEFROST_ON;
}

const char *windows_toggle_label(const VehicleState *s) {
  return (s->extra_flags & EXTRA_WINDOW_OPEN) ? "Close Windows" : "Vent Windows";
}

int windows_toggle_cmd(const VehicleState *s) {
  return (s->extra_flags & EXTRA_WINDOW_OPEN) ? CMD_CLOSE_WINDOWS : CMD_VENT_WINDOWS;
}

int controls_row_temp_delta(ControlsRow row) {
  if (row == CTRL_ROW_TEMP_UP)   return  1;
  if (row == CTRL_ROW_TEMP_DOWN) return -1;
  return 0;
}

bool charge_is_connected(const VehicleState *s) {
  return s->charging == CHARGE_CHARGING ||
         s->charging == CHARGE_STOPPED  ||
         s->charging == CHARGE_COMPLETE;
}

const char *charge_toggle_label(const VehicleState *s) {
  return s->charging == CHARGE_CHARGING ? "Stop Charging" : "Start Charging";
}

int charge_toggle_cmd(const VehicleState *s) {
  return s->charging == CHARGE_CHARGING ? CMD_CHARGE_STOP : CMD_CHARGE_START;
}

void fmt_battery_subtitle(const VehicleState *s, char *out, size_t n) {
  if (s->battery >= 0)
    snprintf(out, n, "%d%%  •  %d mi", s->battery, s->range);
  else
    snprintf(out, n, "—");
}

void fmt_battery_pct(const VehicleState *s, char *out, size_t n) {
  if (s->battery >= 0)
    snprintf(out, n, "%d%%", s->battery);
  else
    snprintf(out, n, "—");
}

void fmt_battery_num(const VehicleState *s, char *out, size_t n) {
  if (s->battery >= 0)
    snprintf(out, n, "%d", s->battery);
  else
    snprintf(out, n, "—");
}

void fmt_range(const VehicleState *s, char *out, size_t n) {
  if (s->range >= 0)
    snprintf(out, n, "%d %s", s->range, s->dist_km ? "km" : "mi");
  else
    snprintf(out, n, "%s", "");
}

BatteryLevel battery_level(int pct) {
  if (pct < 0)   return BATTERY_UNKNOWN;
  if (pct <= 20) return BATTERY_LOW;
  if (pct <= 50) return BATTERY_MED;
  return BATTERY_HIGH;
}

void fmt_lock_subtitle(const VehicleState *s, char *out, size_t n) {
  snprintf(out, n, "%s", s->locked ? "Locked" : "Unlocked");
}

void fmt_climate_subtitle(const VehicleState *s, char *out, size_t n) {
  if (s->climate_on)
    snprintf(out, n, "On  •  in %d° → %d°", s->inside_temp, s->target_temp);
  else
    snprintf(out, n, "Off  •  in %d°", s->inside_temp);
}

void fmt_climate_compact(const VehicleState *s, char *out, size_t n) {
  if (s->climate_on)
    snprintf(out, n, "AC %d°→%d°", s->inside_temp, s->target_temp);
  else
    snprintf(out, n, "AC Off · %d°", s->inside_temp);
}

const char *awake_label(int awake) {
  switch (awake) {
    case AWAKE_AWAKE:   return "Awake";
    case AWAKE_ASLEEP:  return "Asleep";
    case AWAKE_WAITING: return "Waiting for sleep";
    default:            return "—";
  }
}

void fmt_freshness_age(int age_sec, char *out, size_t n) {
  if (age_sec < 0)          snprintf(out, n, "%s", "");
  else if (age_sec < 60)    snprintf(out, n, "%s", "now");
  else if (age_sec < 3600)  snprintf(out, n, "%dm", age_sec / 60);
  else if (age_sec < 86400) snprintf(out, n, "%dh", age_sec / 3600);
  else                      snprintf(out, n, "%s", ">1d");
}

void fmt_power_subtitle(const VehicleState *s, char *out, size_t n) {
  snprintf(out, n, "%s", awake_label(s->awake));
}

void fmt_footer_line(const VehicleState *s, int age_sec, char *out, size_t n) {
  if (age_sec < 0) {
    snprintf(out, n, "%s", awake_label(s->awake));
    return;
  }
  const char *pwr = (s->awake == AWAKE_WAITING) ? "Sleep soon" : awake_label(s->awake);
  char age[16];
  fmt_freshness_age(age_sec, age, sizeof(age));
  snprintf(out, n, "%s · %s", pwr, age);
}

static void append_str(char *out, size_t n, size_t *pos, const char *s) {
  if (!n || *pos >= n - 1) return;
  int w = snprintf(out + *pos, n - *pos, "%s", s);
  if (w > 0) {
    *pos += (size_t)w;
    if (*pos >= n) *pos = n - 1;
  }
}

void fmt_glance_subtitle(const VehicleState *s, char *out, size_t n) {
  if (!n) return;
  if (s->battery < 0) {
    out[0] = '\0';
    return;
  }
  size_t pos = 0;
  int w = snprintf(out, n, "%d%%", s->battery);
  if (w > 0) {
    pos = (size_t)w;
    if (pos >= n) pos = n - 1;
  }
  if (s->range > 0 && pos < n - 1) {
    w = snprintf(out + pos, n - pos, " · %d %s", s->range, s->dist_km ? "km" : "mi");
    if (w > 0) {
      pos += (size_t)w;
      if (pos >= n) pos = n - 1;
    }
  }
  if      (s->extra_flags & EXTRA_DOOR_OPEN)   append_str(out, n, &pos, " · Door open");
  else if (s->extra_flags & EXTRA_FRUNK_OPEN)  append_str(out, n, &pos, " · Frunk open");
  else if (s->extra_flags & EXTRA_TRUNK_OPEN)  append_str(out, n, &pos, " · Trunk open");
  else if (s->extra_flags & EXTRA_WINDOW_OPEN) append_str(out, n, &pos, " · Window open");

  if (s->charging == CHARGE_CHARGING && pos < n - 1) {
    if (s->charge_kw > 0) {
      w = snprintf(out + pos, n - pos, " · Charging %dkW", s->charge_kw);
      if (w > 0) {
        pos += (size_t)w;
        if (pos >= n) pos = n - 1;
      }
    } else {
      append_str(out, n, &pos, " · Charging");
    }
  } else if (s->charging == CHARGE_COMPLETE) {
    append_str(out, n, &pos, " · Charged");
  }

  append_str(out, n, &pos, s->locked ? " · Locked" : " · Unlocked");

  if (s->extra_flags & EXTRA_DEFROST_ON) append_str(out, n, &pos, " · Defrost");
  else if (s->climate_on)                append_str(out, n, &pos, " · Climate on");
}

bool charge_show_status(const VehicleState *s) {
  return s->charging == CHARGE_CHARGING || s->charging == CHARGE_COMPLETE;
}

void fmt_charge_subtitle(const VehicleState *s, char *out, size_t n) {
  if (s->charging == CHARGE_COMPLETE) {
    snprintf(out, n, "Charge complete");
  } else if (s->charging == CHARGE_CHARGING) {
    int m = s->charge_eta;
    if (m > 0) {
      int h = m / 60, mm = m % 60;
      if (h > 0) snprintf(out, n, "Charging · %dh%02dm", h, mm);
      else       snprintf(out, n, "Charging · %dm", mm);
    } else {
      snprintf(out, n, "Charging");
    }
  } else {
    snprintf(out, n, "%s", "");
  }
}

bool status_is_confirmation(const char *msg) {
  if (!msg || !msg[0]) return false;
  size_t len = strlen(msg);
  // In-progress strings end with the UTF-8 ellipsis "…" (E2 80 A6); those are
  // not confirmations (no success buzz until the command actually lands).
  if (len >= 3 &&
      (unsigned char)msg[len - 3] == 0xE2 &&
      (unsigned char)msg[len - 2] == 0x80 &&
      (unsigned char)msg[len - 1] == 0xA6) {
    return false;
  }
  return true;
}

const char *status_header_text(const char *name) {
  return (name && name[0]) ? name : "Status";
}

const char *lock_toggle_label(const VehicleState *s) {
  return s->locked ? "Unlock" : "Lock";
}

const char *climate_toggle_label(const VehicleState *s) {
  return s->climate_on ? "Climate Off" : "Climate On";
}

int lock_toggle_cmd(const VehicleState *s) {
  return s->locked ? CMD_UNLOCK : CMD_LOCK;
}

int climate_toggle_cmd(const VehicleState *s) {
  return s->climate_on ? CMD_CLIMATE_OFF : CMD_CLIMATE_ON;
}

IconKind lock_toggle_icon(const VehicleState *s) {
  return s->locked ? ICON_KIND_LOCKED : ICON_KIND_UNLOCKED;
}

IconKind climate_toggle_icon(const VehicleState *s) {
  return s->climate_on ? ICON_KIND_CLIMATE_ON : ICON_KIND_CLIMATE_OFF;
}

ButtonAction clamp_button_action(int val, ButtonAction fallback) {
  if (val >= 0 && val <= BTN_ACTION_MAX) return (ButtonAction)val;
  return fallback;
}

IconKind button_action_icon(ButtonAction action, const VehicleState *s) {
  switch (action) {
    case BTN_LOCK:        return lock_toggle_icon(s);
    case BTN_CLIMATE:     return climate_toggle_icon(s);
    case BTN_TRUNK:       return ICON_KIND_TRUNK;
    case BTN_FRUNK:       return ICON_KIND_FRUNK;
    case BTN_CHARGE_PORT: return ICON_KIND_CHARGE;
    case BTN_SENTRY:      return ICON_KIND_SENTRY;
    case BTN_DEFROST:     return ICON_KIND_DEFROST;
    case BTN_WINDOWS:     return ICON_KIND_WINDOWS;
    case BTN_FLASH:       return ICON_KIND_FLASH;
    case BTN_HONK:        return ICON_KIND_HONK;
    case BTN_REFRESH:     return ICON_KIND_REFRESH;
    case BTN_VOICE:       return ICON_KIND_VOICE;
    default:              return ICON_KIND_NONE;
  }
}

const char *button_action_badge(ButtonAction action, const VehicleState *s) {
  (void)s;
  switch (action) {
    case BTN_TEMP_STEPPER: return "TMP";
    default:               return NULL;
  }
}

int button_action_cmd(ButtonAction action, const VehicleState *s) {
  switch (action) {
    case BTN_LOCK:        return lock_toggle_cmd(s);
    case BTN_CLIMATE:     return climate_toggle_cmd(s);
    case BTN_TRUNK:       return CMD_TRUNK;
    case BTN_FRUNK:       return CMD_FRUNK;
    case BTN_CHARGE_PORT: return CMD_CHARGE_PORT;
    case BTN_SENTRY:      return sentry_toggle_cmd(s);
    case BTN_DEFROST:     return defrost_toggle_cmd(s);
    case BTN_WINDOWS:     return windows_toggle_cmd(s);
    case BTN_FLASH:       return CMD_FLASH_LIGHTS;
    case BTN_HONK:        return CMD_HONK_HORN;
    case BTN_REFRESH:     return CMD_REFRESH;
    case BTN_TEMP_STEPPER:
    case BTN_VOICE:
    default:              return -1;
  }
}

const char *button_action_toast(ButtonAction action, const VehicleState *s) {
  switch (action) {
    case BTN_LOCK:        return s->locked ? "Unlocking…" : "Locking…";
    case BTN_CLIMATE:     return s->climate_on ? "Climate off…" : "Climate on…";
    case BTN_TRUNK:       return "Opening trunk…";
    case BTN_FRUNK:       return "Opening frunk…";
    case BTN_CHARGE_PORT: return "Charge port…";
    case BTN_SENTRY:      return (s->extra_flags & EXTRA_SENTRY_ON)   ? "Sentry off…"      : "Sentry on…";
    case BTN_DEFROST:     return (s->extra_flags & EXTRA_DEFROST_ON)  ? "Defrost off…"     : "Defrost on…";
    case BTN_WINDOWS:     return (s->extra_flags & EXTRA_WINDOW_OPEN) ? "Closing windows…" : "Venting windows…";
    case BTN_FLASH:       return "Flashing…";
    case BTN_HONK:        return "Honking…";
    case BTN_REFRESH:     return "Refreshing…";
    case BTN_TEMP_STEPPER:
    case BTN_VOICE:
    default:              return "";
  }
}

bool button_action_is_guardable(ButtonAction action) {
  switch (action) {
    case BTN_LOCK:
    case BTN_CLIMATE:
    case BTN_TRUNK:
    case BTN_FRUNK:
    case BTN_CHARGE_PORT:
    case BTN_SENTRY:
    case BTN_DEFROST:
    case BTN_WINDOWS:
    case BTN_FLASH:
    case BTN_HONK:
      return true;
    case BTN_REFRESH:
    case BTN_TEMP_STEPPER:
    case BTN_VOICE:
    default:
      return false;
  }
}

bool button_slot_requires_hold(ButtonAction action, const VehicleState *s,
                               bool is_top, uint8_t safety_flags) {
  if (!button_action_is_guardable(action)) return false;
  uint8_t slot_bit = is_top ? SAFETY_CONFIRM_TOP_BTN : SAFETY_CONFIRM_BOT_BTN;
  if (safety_flags & slot_bit) return true;
  return cmd_requires_hold(button_action_cmd(action, s), safety_flags);
}

const char *button_action_hold_title(ButtonAction action, const VehicleState *s) {
  switch (action) {
    case BTN_LOCK:        return s->locked ? "UNLOCK DOORS" : "LOCK DOORS";
    case BTN_CLIMATE:     return s->climate_on ? "CLIMATE OFF" : "CLIMATE ON";
    case BTN_TRUNK:       return "OPEN TRUNK";
    case BTN_FRUNK:       return "OPEN FRUNK";
    case BTN_CHARGE_PORT: return "CHARGE PORT";
    case BTN_SENTRY:      return (s->extra_flags & EXTRA_SENTRY_ON)   ? "SENTRY OFF"    : "SENTRY ON";
    case BTN_DEFROST:     return (s->extra_flags & EXTRA_DEFROST_ON)  ? "DEFROST OFF"   : "MAX DEFROST";
    case BTN_WINDOWS:     return (s->extra_flags & EXTRA_WINDOW_OPEN) ? "CLOSE WINDOWS" : "VENT WINDOWS";
    case BTN_FLASH:       return "FLASH LIGHTS";
    case BTN_HONK:        return "HONK HORN";
    default:              return "CONFIRM";
  }
}

const char *button_action_hold_sub(ButtonAction action, const VehicleState *s) {
  switch (action) {
    case BTN_FRUNK: return "No remote close";
    case BTN_LOCK:  return s->locked ? "Hold to unlock" : "Hold to confirm";
    default:        return "Hold to confirm";
  }
}
