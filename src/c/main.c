#include <pebble.h>
#include "logic.h"

// ---- Message keys (must match package.json messageKeys) ----
#define KEY_CMD          MESSAGE_KEY_CMD
#define KEY_STATUS       MESSAGE_KEY_STATUS
#define KEY_BATTERY      MESSAGE_KEY_BATTERY
#define KEY_RANGE        MESSAGE_KEY_RANGE
#define KEY_LOCKED       MESSAGE_KEY_LOCKED
#define KEY_CLIMATE_ON   MESSAGE_KEY_CLIMATE_ON
#define KEY_INSIDE_TEMP  MESSAGE_KEY_INSIDE_TEMP
#define KEY_TARGET_TEMP  MESSAGE_KEY_TARGET_TEMP
#define KEY_ONLINE       MESSAGE_KEY_ONLINE
#define KEY_AWAKE        MESSAGE_KEY_AWAKE
#define KEY_NAME         MESSAGE_KEY_NAME
#define KEY_ERROR        MESSAGE_KEY_ERROR
#define KEY_TEMP_DELTA   MESSAGE_KEY_TEMP_DELTA
#define KEY_PAINT_COLOR  MESSAGE_KEY_PAINT_COLOR
#define KEY_CHARGING     MESSAGE_KEY_CHARGING
#define KEY_CHARGE_LIMIT MESSAGE_KEY_CHARGE_LIMIT
#define KEY_CHARGE_TIME  MESSAGE_KEY_CHARGE_TIME
#define KEY_DIST_UNIT    MESSAGE_KEY_DIST_UNIT
#define KEY_SHOW_CLOCK   MESSAGE_KEY_SHOW_CLOCK
#define KEY_TEMP_UNIT    MESSAGE_KEY_TEMP_UNIT
#define KEY_SAFETY_FLAGS MESSAGE_KEY_SAFETY_FLAGS
#define KEY_EXTRA_FLAGS  MESSAGE_KEY_EXTRA_FLAGS
#define KEY_CHARGE_KW    MESSAGE_KEY_CHARGE_KW
#define KEY_OUTSIDE_TEMP MESSAGE_KEY_OUTSIDE_TEMP
#define KEY_QUICK_ACTION MESSAGE_KEY_QUICK_ACTION
#define KEY_VOICE_TEXT   MESSAGE_KEY_VOICE_TEXT
#define KEY_TOP_BTN      MESSAGE_KEY_TOP_BTN
#define KEY_BOT_BTN      MESSAGE_KEY_BOT_BTN

// ---- Command codes (TeslaCommand enum) come from logic.h ----

// ---- Cached vehicle state ----
static int      s_battery     = -1;
static int      s_range       = -1;
static bool     s_locked      = true;
static bool     s_climate_on  = false;
static int      s_inside_temp = 0;
static int      s_target_temp = 0;
static bool     s_online      = false;
static int      s_awake       = AWAKE_UNKNOWN;
static int      s_charging    = CHARGE_UNKNOWN;  // ChargeState
static int      s_charge_limit = -1;             // target percent, <0 unknown
static int      s_charge_eta  = -1;              // minutes to limit while charging
static int      s_charge_kw   = -1;              // charger power kW, <0 unknown
static int      s_outside_temp = -999;           // outside temp in display units, -999 unknown
static bool     s_dist_km     = false;           // render range in km (else miles)
static bool     s_use_f       = false;           // display temps in °F (else °C)
static uint8_t  s_safety_flags = SAFETY_DEFAULT; // SAFETY_CONFIRM_* bitmask
static uint8_t  s_extra_flags = 0;               // EXTRA_* bitmask
static uint8_t  s_quick_action = QUICK_OPEN;     // QuickLaunchAction setting
static uint8_t  s_top_btn = BTN_LOCK;            // ButtonAction for UP/top slot
static uint8_t  s_bot_btn = BTN_CLIMATE;         // ButtonAction for DOWN/bottom slot
static bool     s_show_clock  = true;            // show the current time atop the card
static bool     s_connected   = true;            // phone (PebbleKit JS) reachable
static time_t   s_last_updated = 0;              // epoch seconds of last state sync
static char     s_name[100]   = "";   // vehicle name (UTF-8; room for ~24 emoji)
static char     s_error[64]   = "";
static int      s_paint       = PAINT_UNKNOWN;  // exterior paint -> accent theme
static bool     s_dark_fg     = false;          // accent is light -> draw fg in black

// ---- UI ----
static Window         *s_main_window;
static Layer          *s_card_layer;     // custom-drawn status "card" (left of action bar)
static Layer          *s_action_bar;     // lock (up) / settings (select) / climate (down)
// Bitmaps + accent currently shown on the custom action bar; the update_proc
// reads these. update_action_bar_icons()/apply_theme() set them then mark dirty.
static GBitmap        *s_ab_up, *s_ab_select, *s_ab_down;
static const char     *s_ab_up_badge = NULL, *s_ab_down_badge = NULL;
static GColor          s_ab_accent;      // accent bg; set by apply_theme() before the first paint
static GBitmap        *s_icon_locked, *s_icon_unlocked, *s_icon_settings;
static GBitmap        *s_icon_climate_on, *s_icon_climate_off;
// Dark (black-glyph) variants of the action-bar icons, used on light accents
// (e.g. a white- or silver-car theme) so the glyphs stay visible.
static GBitmap        *s_icon_locked_d, *s_icon_unlocked_d, *s_icon_settings_d;
static GBitmap        *s_icon_climate_on_d, *s_icon_climate_off_d;
// "More Controls" menu glyphs, plus black-glyph variants for the highlighted
// row when the car theme makes that row's background light.
static GBitmap        *s_icon_temp_up, *s_icon_temp_down, *s_icon_frunk;
static GBitmap        *s_icon_trunk, *s_icon_charge, *s_icon_refresh;
static GBitmap        *s_icon_sentry, *s_icon_defrost, *s_icon_windows;
static GBitmap        *s_icon_flash, *s_icon_honk, *s_icon_voice;
static GBitmap        *s_icon_temp_up_d, *s_icon_temp_down_d, *s_icon_frunk_d;
static GBitmap        *s_icon_trunk_d, *s_icon_charge_d, *s_icon_refresh_d;
static GBitmap        *s_icon_sentry_d, *s_icon_defrost_d, *s_icon_windows_d;
static GBitmap        *s_icon_flash_d, *s_icon_honk_d, *s_icon_voice_d;

static Window      *s_controls_window;   // "More Controls" sub-window (select button)
static MenuLayer   *s_controls_menu;
static Layer       *s_controls_toast_layer;

// Inline Climate & Temp Stepper sub-window (long-press Down or Climate -> Set Temp)
static Window      *s_temp_window;
static Layer       *s_temp_layer;
static Layer       *s_temp_toast_layer;
static int          s_stepper_temp = 21;
static bool         s_stepper_dirty = false;
static AppTimer    *s_temp_debounce_timer = NULL;

// Hold-to-confirm safety guard sub-window (Frunk / optional Unlock / Side Buttons)
static Window      *s_hold_window;
static Layer       *s_hold_layer;
static TeslaCommand s_hold_cmd = CMD_FRUNK;
static char         s_hold_title[28] = "";
static char         s_hold_sub[36] = "";
static char         s_hold_sending_msg[36] = "";
static int          s_hold_pct = 0;
static AppTimer    *s_hold_timer = NULL;

static Layer       *s_main_toast_layer;  // non-blocking dark bottom toast on main window

// Non-blocking bottom toast state (replaces the old full-screen white Window)
static bool      s_toast_visible        = false;
static bool      s_toast_is_error       = false;
static bool      s_toast_is_in_progress = false;
static char      s_toast_msg[64]        = "";
static time_t    s_toast_started_at     = 0;
static uint8_t   s_toast_anim_step      = 0;
static AppTimer *s_toast_dismiss_timer  = NULL;
static AppTimer *s_toast_tick_timer     = NULL;

// Battery-fill animation: the gauge draws from s_anim_pct, which eases from the
// previous value to s_battery whenever a fresh reading arrives.
static int          s_anim_pct  = -1;    // value the gauge currently renders (-1 = none yet)
static int          s_anim_from = 0;
static int          s_anim_to   = 0;

// Quick Launch pending action state (cancelled by manual input or executed on
// first state sync / fallback timer).
static QuickLaunchAction s_quick_pending = QUICK_OPEN;
static AppTimer         *s_quick_timer   = NULL;

#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation = NULL;
#endif

#if PBL_API_EXISTS(touch_service_subscribe)
static bool    s_touch_subscribed  = false;
static bool    s_touch_down        = false;
static bool    s_hold_touch_active = false;
static int16_t s_touch_x           = 0;
static int16_t s_touch_y           = 0;
#endif

// Forward decls
static void send_command(TeslaCommand cmd, int arg);
static void send_voice_command(const char *text);
static void start_voice_command(void);
static void trigger_lock_toggle(void);
static void trigger_climate_toggle(void);
static void trigger_defrost_toggle(void);
static void temp_step(int delta);
static void cancel_quick_action(void);
static void update_action_bar_icons(void);
static void push_controls_window(void);
static void push_temp_window(void);
static void push_hold_window(TeslaCommand cmd, const char *title,
                             const char *sub, const char *sending_msg);
static void apply_theme(void);
static void update_clock_subscription(void);

// ---------------------------------------------------------------------------
// Haptics
// ---------------------------------------------------------------------------
static void haptic_tap(void) {
  static const uint32_t segs[] = { 30 };
  VibePattern pat = { .durations = segs, .num_segments = ARRAY_LENGTH(segs) };
  vibes_enqueue_custom_pattern(pat);
}

static void haptic_wake(void) {
  static const uint32_t segs[] = { 60 };
  VibePattern pat = { .durations = segs, .num_segments = ARRAY_LENGTH(segs) };
  vibes_enqueue_custom_pattern(pat);
  light_enable_interaction();
}

// ---------------------------------------------------------------------------
// Non-blocking dark bottom toast (replaces the full-screen white Window)
// ---------------------------------------------------------------------------
static void mark_toast_layers_dirty(void) {
  if (s_main_toast_layer) layer_mark_dirty(s_main_toast_layer);
  if (s_controls_toast_layer) layer_mark_dirty(s_controls_toast_layer);
  if (s_temp_toast_layer) layer_mark_dirty(s_temp_toast_layer);
}

static void cancel_toast_timers(void) {
  if (s_toast_dismiss_timer) {
    app_timer_cancel(s_toast_dismiss_timer);
    s_toast_dismiss_timer = NULL;
  }
  if (s_toast_tick_timer) {
    app_timer_cancel(s_toast_tick_timer);
    s_toast_tick_timer = NULL;
  }
}

static void hide_toast(void) {
  cancel_toast_timers();
  s_toast_visible = false;
  s_toast_is_in_progress = false;
  mark_toast_layers_dirty();
}

static void toast_dismiss_cb(void *ctx) {
  s_toast_dismiss_timer = NULL;
  s_toast_visible = false;
  s_toast_is_in_progress = false;
  mark_toast_layers_dirty();
}

static void toast_tick_cb(void *ctx) {
  s_toast_tick_timer = NULL;
  if (!s_toast_visible || !s_toast_is_in_progress) return;
  s_toast_anim_step = (uint8_t)((s_toast_anim_step + 1) % 3);
  mark_toast_layers_dirty();
  s_toast_tick_timer = app_timer_register(1000, toast_tick_cb, NULL);
}

static void show_toast(const char *msg, uint32_t dismiss_ms,
                       bool is_error, bool is_in_progress) {
  cancel_toast_timers();
  strncpy(s_toast_msg, msg, sizeof(s_toast_msg) - 1);
  s_toast_msg[sizeof(s_toast_msg) - 1] = '\0';
  s_toast_visible        = true;
  s_toast_is_error       = is_error;
  s_toast_is_in_progress = is_in_progress;
  s_toast_started_at     = time(NULL);
  s_toast_anim_step      = 0;

  mark_toast_layers_dirty();

  if (is_in_progress) {
    s_toast_tick_timer = app_timer_register(1000, toast_tick_cb, NULL);
  }
  if (dismiss_ms > 0) {
    s_toast_dismiss_timer = app_timer_register(dismiss_ms, toast_dismiss_cb, NULL);
  }
}

static void toast_update_proc(Layer *layer, GContext *gctx) {
  if (!s_toast_visible) return;
  GRect b = layer_get_bounds(layer);
  const bool is_large = (b.size.h >= 200);

  const int16_t h = is_large ? 36 : 32;
  const int16_t mx = PBL_IF_ROUND_ELSE(is_large ? 34 : 20, 6);
  const int16_t mb = PBL_IF_ROUND_ELSE(is_large ? 18 : 14, 6);
  GRect box = GRect(mx, b.size.h - h - mb, b.size.w - 2 * mx, h);

#if defined(PBL_COLOR)
  GColor bg = GColorOxfordBlue;
  GColor border = s_toast_is_error ? GColorRed
                : s_toast_is_in_progress ? GColorYellow
                : GColorGreen;
  graphics_context_set_fill_color(gctx, bg);
  graphics_fill_rect(gctx, box, 8, GCornersAll);
  graphics_context_set_stroke_color(gctx, border);
  graphics_context_set_stroke_width(gctx, 2);
  graphics_draw_round_rect(gctx, box, 8);
  graphics_context_set_text_color(gctx, GColorWhite);
#else
  graphics_context_set_fill_color(gctx, GColorBlack);
  graphics_fill_rect(gctx, box, 6, GCornersAll);
  graphics_context_set_stroke_color(gctx, GColorWhite);
  graphics_context_set_stroke_width(gctx, 1);
  graphics_draw_round_rect(gctx, GRect(box.origin.x + 1, box.origin.y + 1,
                                       box.size.w - 2, box.size.h - 2), 5);
  graphics_context_set_text_color(gctx, GColorWhite);
#endif

  char display[80];
  int elapsed = (int)(time(NULL) - s_toast_started_at);
  if (s_toast_is_in_progress && elapsed >= 3) {
    snprintf(display, sizeof(display), "%s %ds", s_toast_msg, elapsed);
  } else {
    snprintf(display, sizeof(display), "%s", s_toast_msg);
  }

  GFont f = is_large ? fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD)
                     : fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  int16_t ty = box.origin.y + (box.size.h - (is_large ? 22 : 18)) / 2 - (s_toast_is_in_progress ? 2 : 1);
  graphics_draw_text(gctx, display, f,
    GRect(box.origin.x + 6, ty, box.size.w - 12, is_large ? 24 : 20),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  if (s_toast_is_in_progress) {
    const int16_t bar_w = box.size.w - 24;
    const int16_t seg_w = (bar_w - 6) / 3;
    const int16_t bx = box.origin.x + 12;
    const int16_t by = box.origin.y + box.size.h - 6;
    for (int i = 0; i < 3; i++) {
      bool active = (i == s_toast_anim_step);
#if defined(PBL_COLOR)
      graphics_context_set_fill_color(gctx, active ? GColorYellow : GColorDarkGray);
#else
      graphics_context_set_fill_color(gctx, active ? GColorWhite : GColorBlack);
#endif
      graphics_fill_rect(gctx, GRect(bx + i * (seg_w + 3), by, seg_w, 3), 1, GCornersAll);
    }
  }
}

static Layer *create_toast_layer(Layer *root) {
  GRect b = layer_get_bounds(root);
  Layer *l = layer_create(b);
  layer_set_update_proc(l, toast_update_proc);
  layer_add_child(root, l);
  return l;
}

static int current_age_sec(void) {
  if (s_last_updated <= 0) return -1;
  time_t now = time(NULL);
  return (now >= s_last_updated) ? (int)(now - s_last_updated) : 0;
}

// Snapshot the cached globals into a VehicleState for the pure logic helpers.
static VehicleState current_state(void) {
  return (VehicleState){
    .battery = s_battery, .range = s_range,
    .inside_temp = s_inside_temp, .target_temp = s_target_temp,
    .locked = s_locked, .climate_on = s_climate_on, .online = s_online,
    .awake = s_awake,
    .charging = s_charging, .charge_limit = s_charge_limit,
    .charge_eta = s_charge_eta, .dist_km = s_dist_km,
    .charge_kw = s_charge_kw, .outside_temp = s_outside_temp,
    .use_f = s_use_f, .extra_flags = s_extra_flags,
  };
}

// ---------------------------------------------------------------------------
// Persistent state cache
//
// The design guidelines recommend caching the last-loaded data so the card shows
// known values immediately on launch (and during a Bluetooth/phone outage)
// instead of dashes until the first round-trip completes. We snapshot the cached
// globals into one versioned struct via persist_write_data; a version bump
// invalidates an old layout rather than reading it back wrong.
// ---------------------------------------------------------------------------
#define PERSIST_KEY_STATE   1
#define PERSIST_VERSION      8   // bump when the struct layout changes

typedef struct {
  int32_t version;
  int32_t battery, range, inside_temp, target_temp, awake, paint;
  int32_t charging, charge_limit, charge_eta, charge_kw, outside_temp;
  int32_t updated_at;
  uint8_t locked, climate_on, online, dist_km, show_clock;
  uint8_t use_f, safety_flags, extra_flags, quick_action, top_btn, bot_btn;
  char    name[100];
} PersistState;

static void save_state(void) {
  PersistState p = {
    .version = PERSIST_VERSION,
    .battery = s_battery, .range = s_range,
    .inside_temp = s_inside_temp, .target_temp = s_target_temp,
    .awake = s_awake, .paint = s_paint,
    .charging = s_charging, .charge_limit = s_charge_limit, .charge_eta = s_charge_eta,
    .charge_kw = s_charge_kw, .outside_temp = s_outside_temp,
    .updated_at = (int32_t)s_last_updated,
    .locked = s_locked, .climate_on = s_climate_on, .online = s_online,
    .dist_km = s_dist_km, .show_clock = s_show_clock,
    .use_f = s_use_f, .safety_flags = s_safety_flags, .extra_flags = s_extra_flags,
    .quick_action = s_quick_action, .top_btn = s_top_btn, .bot_btn = s_bot_btn,
  };
  strncpy(p.name, s_name, sizeof(p.name) - 1);
  p.name[sizeof(p.name) - 1] = '\0';
  persist_write_data(PERSIST_KEY_STATE, &p, sizeof(p));
}

// Populate the cached globals from the last saved snapshot (if any), so the
// first paint shows real values. Returns whether a usable cache was loaded.
static bool load_state(void) {
  if (!persist_exists(PERSIST_KEY_STATE)) return false;
  PersistState p;
  int read = persist_read_data(PERSIST_KEY_STATE, &p, sizeof(p));
  if (read != (int)sizeof(p) || p.version != PERSIST_VERSION) return false;
  s_battery = p.battery; s_range = p.range;
  s_inside_temp = p.inside_temp; s_target_temp = p.target_temp;
  s_awake = p.awake; s_paint = p.paint;
  s_charging = p.charging; s_charge_limit = p.charge_limit; s_charge_eta = p.charge_eta;
  s_charge_kw = p.charge_kw; s_outside_temp = p.outside_temp;
  s_last_updated = (time_t)p.updated_at;
  s_locked = p.locked; s_climate_on = p.climate_on; s_online = p.online;
  s_dist_km = p.dist_km; s_show_clock = p.show_clock;
  s_use_f = p.use_f; s_safety_flags = p.safety_flags; s_extra_flags = p.extra_flags;
  s_quick_action = (p.quick_action <= QUICK_DEFROST) ? p.quick_action : QUICK_OPEN;
  s_top_btn = (uint8_t)clamp_button_action(p.top_btn, BTN_LOCK);
  s_bot_btn = (uint8_t)clamp_button_action(p.bot_btn, BTN_CLIMATE);
  strncpy(s_name, p.name, sizeof(s_name) - 1);
  s_name[sizeof(s_name) - 1] = '\0';
  s_anim_pct = s_battery;   // snap the gauge to the cached level (no sweep-up)
  return true;
}

// ---------------------------------------------------------------------------
// Battery-fill animation
// ---------------------------------------------------------------------------
static void batt_anim_update(Animation *a, const AnimationProgress p) {
  s_anim_pct = s_anim_from + (s_anim_to - s_anim_from) * p / ANIMATION_NORMALIZED_MAX;
  if (s_card_layer) layer_mark_dirty(s_card_layer);
}

static const AnimationImplementation s_batt_anim_impl = {
  .update = batt_anim_update,
};

// Ease the gauge from its current value to `to`. Snaps (no animation) on the
// very first known reading so the card doesn't sweep up from 0 on launch. The
// scheduled animation is owned and auto-destroyed by the framework; we never
// retain the pointer, and cancel any in-flight sweep with unschedule_all.
static void animate_battery_to(int to) {
  animation_unschedule_all();
  if (s_anim_pct < 0 || to < 0) {        // first/unknown reading: just snap
    s_anim_pct = to;
    if (s_card_layer) layer_mark_dirty(s_card_layer);
    return;
  }
  s_anim_from = s_anim_pct;
  s_anim_to   = to;
  Animation *a = animation_create();
  animation_set_implementation(a, &s_batt_anim_impl);
  animation_set_duration(a, 600);
  animation_set_curve(a, AnimationCurveEaseOut);
  animation_schedule(a);
}

// ---------------------------------------------------------------------------
// Status card (left of the action bar)
//
// Visual language: Frank Lloyd Wright / Usonian. A warm earthy palette on a
// black ground, a large geometric (LECO) battery "hero" ring, and an art-glass
// ornament band of stepped squares separating the hero from the status rows.
// ---------------------------------------------------------------------------

// Cherokee-Red signature accent — the single action color (action bar, menu
// highlight). On 1-bit displays there is no accent (handled at call sites).
#define ACCENT_COLOR PBL_IF_COLOR_ELSE(GColorRoseVale, GColorWhite)

// Custom action bar geometry. Wider than the stock ACTION_BAR_WIDTH (~30 rect /
// ~20 round) so the larger glyphs have breathing room. The top/down glyphs sit
// AB_ICON_EDGE_PAD from the screen edge; on round we keep a bigger pad so the
// corner icons stay inside the visible disc.
#define AB_WIDTH          PBL_IF_ROUND_ELSE(34, 36)
#define AB_ICON_EDGE_PAD  PBL_IF_ROUND_ELSE(22, 6)

#if defined(PBL_COLOR)
// Battery arc: vibrant red -> yellow -> green, the most saturated colors in the
// Pebble palette so the charge level pops against the black ground and the dark
// track.
static GColor battery_arc_color(int battery) {
  switch (battery_level(battery)) {
    case BATTERY_LOW:  return GColorRed;        // critical
    case BATTERY_MED:  return GColorYellow;     // mid
    case BATTERY_HIGH: return GColorGreen;      // healthy
    default:           return GColorLightGray;  // unknown — neutral, still legible
  }
}
#endif

#if defined(PBL_ROUND)
// Outer-bezel battery bar for round watches: hugs the circular rim along the
// unobstructed arc from 146° (bottom-right) clockwise through bottom, left,
// and top to 34° (top-right), leaving the right action bar completely clear.
static void draw_round_bezel_gauge(GContext *gctx, GRect full_bounds, GRect hero_box,
                                   const VehicleState *st, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const uint16_t thick = (full_bounds.size.w >= 240) ? 9 : 7;
  GRect rim = GRect(2, 2, full_bounds.size.w - 4, full_bounds.size.h - 4);
  const int32_t start = DEG_TO_TRIGANGLE(146);
  const int32_t span = DEG_TO_TRIGANGLE(248);
  const int32_t fill_end = start + (int32_t)((int64_t)span * pct / 100);
  const int32_t lim_ang = (st->charge_limit > 0 && st->charge_limit <= 100)
    ? (start + (int32_t)((int64_t)span * st->charge_limit / 100)) : -1;

#if defined(PBL_COLOR)
  const bool charging = (st->charging == CHARGE_CHARGING);
  graphics_context_set_fill_color(gctx, GColorDarkGray);
  graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, thick, start, start + span);
  if (charging && lim_ang > fill_end) {
    graphics_context_set_fill_color(gctx, GColorMintGreen);
    graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, thick, fill_end, lim_ang);
  }
  graphics_context_set_fill_color(gctx, battery_arc_color(st->battery));
  if (pct > 0) {
    graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, thick, start, fill_end);
  }
#else
  graphics_context_set_fill_color(gctx, GColorBlack);
  graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, 2, start, start + span);
  if (pct > 0) {
    graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, thick, start, fill_end);
  }
#endif

  if (lim_ang >= 0 && st->charge_limit < 100) {
    const int32_t tickw = DEG_TO_TRIGANGLE(2);
    graphics_context_set_fill_color(gctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
    graphics_fill_radial(gctx, rim, GOvalScaleModeFitCircle, thick + 4,
                         lim_ang - tickw, lim_ang + tickw);
  }

  graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
  int16_t num_h;
  GFont f_num;
  if (st->battery < 0) {
    f_num = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
    num_h = 30;
  } else if (full_bounds.size.w >= 240) {
    f_num = fonts_get_system_font(FONT_KEY_LECO_42_NUMBERS);
    num_h = 42;
  } else {
    f_num = fonts_get_system_font(FONT_KEY_LECO_38_BOLD_NUMBERS);
    num_h = 38;
  }
  char buf[16];
  fmt_battery_num(st, buf, sizeof(buf));
  graphics_draw_text(gctx, buf, f_num,
    GRect(hero_box.origin.x, hero_box.origin.y + (hero_box.size.h - num_h) / 2 - 2,
          hero_box.size.w, num_h),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}
#else
// Circular battery gauge: a ring whose filled arc tracks the charge level, with
// the charge percentage as a big geometric (LECO) number centered inside. The
// arc sweeps clockwise from 12 o'clock (graphics_fill_radial's 0 angle). `pct`
// is passed in (rather than read from st) so the fill animation can drive it;
// the *known/unknown* distinction still comes from st->battery.
static void draw_battery_gauge(GContext *gctx, GRect box, const VehicleState *st, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const uint16_t thick = PBL_IF_ROUND_ELSE(8, 7);
  const int32_t end = TRIG_MAX_ANGLE * pct / 100;
  // Charge-limit angle (a notch on the ring), used to draw a "pending" arc from
  // the current level to the limit while charging and a tick at the target.
  const int32_t lim_end = (st->charge_limit > 0 && st->charge_limit <= 100)
    ? TRIG_MAX_ANGLE * st->charge_limit / 100 : -1;

#if defined(PBL_COLOR)
  const bool charging = (st->charging == CHARGE_CHARGING);
  graphics_context_set_fill_color(gctx, GColorDarkGray);                  // track
  graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, thick, 0, TRIG_MAX_ANGLE);
  if (charging && lim_end > end) {                                        // pending → limit
    graphics_context_set_fill_color(gctx, GColorMintGreen);
    graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, thick, end, lim_end);
  }
  graphics_context_set_fill_color(gctx, battery_arc_color(st->battery));  // charge
  graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, thick, 0, end);
#else
  // 1-bit: a thin full track ring plus a thicker progress arc (the extra
  // thickness, not color, conveys the level).
  graphics_context_set_fill_color(gctx, GColorBlack);
  graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, 2, 0, TRIG_MAX_ANGLE);
  graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, thick, 0, end);
#endif

  // Charge-limit tick: a short notch poking inward at the target angle, so the
  // limit is legible whether or not the car is currently charging. Skipped at
  // 100% (it would sit on the 12-o'clock start) and when the limit is unknown.
  if (lim_end >= 0 && st->charge_limit < 100) {
    const int32_t tickw = TRIG_MAX_ANGLE / 90;        // ~2° wide
    int32_t a0 = lim_end - tickw; if (a0 < 0) a0 = 0;
    int32_t a1 = lim_end + tickw; if (a1 > TRIG_MAX_ANGLE) a1 = TRIG_MAX_ANGLE;
    graphics_context_set_fill_color(gctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
    graphics_fill_radial(gctx, box, GOvalScaleModeFitCircle, thick + 3, a0, a1);
  }

  // Percentage hero, centered. The LECO numbers font scales with the ring so it
  // never collides with the arc; an unknown reading uses a GOTHIC em-dash (LECO
  // has no dash glyph).
  graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
  int16_t num_h;
  GFont f_num;
  if (st->battery < 0) {
    f_num = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
    num_h = 30;
  } else if (box.size.w >= 92) {
    f_num = fonts_get_system_font(FONT_KEY_LECO_42_NUMBERS);
    num_h = 42;
  } else if (box.size.w >= 68) {
    f_num = fonts_get_system_font(FONT_KEY_LECO_38_BOLD_NUMBERS);
    num_h = 38;
  } else {
    f_num = fonts_get_system_font(FONT_KEY_LECO_28_LIGHT_NUMBERS);
    num_h = 28;
  }
  char buf[16];
  fmt_battery_num(st, buf, sizeof(buf));
  graphics_draw_text(gctx, buf, f_num,
    GRect(box.origin.x, box.origin.y + (box.size.h - num_h) / 2 - 4, box.size.w, num_h),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}
#endif

// Art-glass ornament: a thin "prairie rule" with three ascending stepped
// squares centered on it — Wright's Tree-of-Life motif abstracted into a few
// primitives. Marks the compression point between the hero and the status rows.
// Rectangular displays only (round has no room and never calls it).
#if !defined(PBL_ROUND)
static void draw_ornament(GContext *gctx, int16_t cx, int16_t y, int16_t w) {
  const GColor c = PBL_IF_COLOR_ELSE(GColorBrass, GColorBlack);
  graphics_context_set_fill_color(gctx, c);
  graphics_fill_rect(gctx, GRect(cx - w / 2, y, w, 1), 0, GCornerNone);
  const int16_t sz[3] = {3, 4, 5};
  const int16_t gap = 4;
  const int16_t total = sz[0] + sz[1] + sz[2] + 2 * gap;
  int16_t x = cx - total / 2;
  for (int i = 0; i < 3; i++) {
    graphics_fill_rect(gctx, GRect(x, y - sz[i], sz[i], sz[i]), 0, GCornerNone);
    x += sz[i] + gap;
  }
}
#endif

// One status line: a leading state-colored dot plus its label. On round the
// centered layout has no room for a left dot, so the text itself is tinted; on
// 1-bit the dot is a filled (true) or hollow (false) circle.
static void draw_status_row(GContext *gctx, GRect content, int16_t y, int16_t h,
                            GColor accent, bool filled, const char *text, GFont f) {
#if defined(PBL_ROUND)
  graphics_context_set_text_color(gctx, accent);
  graphics_draw_text(gctx, text, f, GRect(content.origin.x, y, content.size.w, h),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  (void)filled;
#else
  const int16_t r = 4;
  const GPoint dot = GPoint(content.origin.x + r, y + h / 2);
#if defined(PBL_COLOR)
  graphics_context_set_fill_color(gctx, accent);
  graphics_fill_circle(gctx, dot, r);
  graphics_context_set_text_color(gctx, GColorWhite);
#else
  if (filled) {
    graphics_context_set_fill_color(gctx, GColorBlack);
    graphics_fill_circle(gctx, dot, r);
  } else {
    graphics_context_set_stroke_color(gctx, GColorBlack);
    graphics_draw_circle(gctx, dot, r);
  }
  graphics_context_set_text_color(gctx, GColorBlack);
  (void)accent;
#endif
  graphics_draw_text(gctx, text, f,
    GRect(content.origin.x + 2 * r + 6, y, content.size.w - 2 * r - 6, h),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
#endif
}

static void draw_status_tile(GContext *gctx, CardRect r, GColor border,
                             const char *top, const char *sub, GColor sub_color) {
  GRect box = GRect(r.x, r.y, r.w, r.h);
#if defined(PBL_COLOR)
  graphics_context_set_fill_color(gctx, GColorOxfordBlue);
  graphics_fill_rect(gctx, box, 8, GCornersAll);
  graphics_context_set_stroke_color(gctx, border);
  graphics_context_set_stroke_width(gctx, 2);
  graphics_draw_round_rect(gctx, box, 8);
  graphics_context_set_text_color(gctx, GColorWhite);
#else
  graphics_context_set_stroke_color(gctx, GColorBlack);
  graphics_context_set_stroke_width(gctx, 1);
  graphics_draw_round_rect(gctx, box, 6);
  graphics_context_set_text_color(gctx, GColorBlack);
  (void)border;
  (void)sub_color;
#endif
  graphics_draw_text(gctx, top, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
    GRect(box.origin.x + 2, box.origin.y + 2, box.size.w - 4, 22),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
#if defined(PBL_COLOR)
  graphics_context_set_text_color(gctx, sub_color);
#endif
  graphics_draw_text(gctx, sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
    GRect(box.origin.x + 2, box.origin.y + 22, box.size.w - 4, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

// Draws a single screenful of vehicle status: name, the battery hero, an
// art-glass ornament band, then lock / climate / power rows (or side-by-side
// rounded pill tiles on large touch displays). Geometry comes from the shared
// compute_card_layout() helper in logic.c so drawing and touch hit-testing
// never drift apart.
static void card_update_proc(Layer *layer, GContext *gctx) {
  GRect b = layer_get_bounds(layer);
  VehicleState st = current_state();
  const int full_w = b.size.w + PBL_IF_ROUND_ELSE(0, AB_WIDTH);
  CardLayout lay = compute_card_layout(full_w, b.size.h, AB_WIDTH, s_show_clock,
                                       PBL_IF_ROUND_ELSE(true, false));

  GColor fg = PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);
#if defined(PBL_ROUND)
  const GTextAlignment align = GTextAlignmentCenter;
#else
  const GTextAlignment align = GTextAlignmentLeft;
#endif
  GRect content = GRect(lay.content_x, b.origin.y, lay.content_w, b.size.h);

  char line[40];
  GFont f_name = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  GFont f_body = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);

  // Current time, so the clock stays glanceable while the app is left open.
  if (s_show_clock) {
    char tbuf[8];
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    bool h24 = clock_is_24h_style();
    strftime(tbuf, sizeof(tbuf), h24 ? "%H:%M" : "%I:%M", lt);
    char *tstr = tbuf;
    if (!h24 && tbuf[0] == '0') tstr++;  // "09:41" -> "9:41"
    graphics_context_set_text_color(gctx, fg);
    graphics_draw_text(gctx, tstr, f_body,
      GRect(content.origin.x, lay.clock_y, content.size.w, 20),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  // Vehicle name (or "Status").
  graphics_context_set_text_color(gctx, fg);
  graphics_draw_text(gctx, status_header_text(s_name), f_name,
    GRect(content.origin.x, lay.name_y, content.size.w, 28),
    GTextOverflowModeTrailingEllipsis, align, NULL);

  // Battery hero: outer-bezel arc on round watches, bold inner ring on rect.
  GRect gauge = GRect(lay.gauge.x, lay.gauge.y, lay.gauge.w, lay.gauge.h);
#if defined(PBL_ROUND)
  draw_round_bezel_gauge(gctx, b, gauge, &st, s_anim_pct);
#else
  draw_battery_gauge(gctx, gauge, &st, s_anim_pct);
#endif

  // Range, just beneath the ring.
  graphics_context_set_text_color(gctx, fg);
  fmt_range(&st, line, sizeof(line));
  graphics_draw_text(gctx, line, f_body,
    GRect(content.origin.x, lay.range_y, content.size.w, 18),
    GTextOverflowModeTrailingEllipsis, align, NULL);

  // Art-glass ornament band (only on compact stacked rectangular screens).
#if !defined(PBL_ROUND)
  if (lay.show_ornament)
    draw_ornament(gctx, content.origin.x + content.size.w / 2, lay.orn_y + 5, content.size.w);
#endif

  if (lay.use_tiles) {
    char top[24], sub[24];
    fmt_lock_tile(&st, top, sizeof(top), sub, sizeof(sub));
    draw_status_tile(gctx, lay.lock_target,
      PBL_IF_COLOR_ELSE(st.locked ? GColorArmyGreen : GColorChromeYellow, GColorBlack),
      top, sub,
      PBL_IF_COLOR_ELSE((st.extra_flags & EXTRA_SENTRY_ON) ? GColorYellow : GColorLightGray, GColorBlack));

    fmt_climate_tile(&st, top, sizeof(top), sub, sizeof(sub));
    bool defrost = (st.extra_flags & EXTRA_DEFROST_ON) != 0;
    GColor c_border = PBL_IF_COLOR_ELSE(defrost ? GColorRed : st.climate_on ? GColorOrange : GColorWindsorTan, GColorBlack);
    GColor c_sub = PBL_IF_COLOR_ELSE(defrost ? GColorRed : st.climate_on ? GColorOrange : GColorLightGray, GColorBlack);
    draw_status_tile(gctx, lay.climate_target, c_border, top, sub, c_sub);
  } else {
    const bool compact = (content.size.w < 120) || PBL_IF_ROUND_ELSE(true, false);
    GFont f_row = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    // Doors (lock state + Sentry badge): green when secured, ochre when open.
    fmt_lock_detail(&st, compact, line, sizeof(line));
    draw_status_row(gctx, content, lay.lock_target.y, lay.row_h,
      PBL_IF_COLOR_ELSE(st.locked ? GColorArmyGreen : GColorChromeYellow, GColorBlack),
      st.locked, line, f_row);

    // Climate (with Defrost indicator): compact format on narrow/small cards
    fmt_climate_detail(&st, compact, line, sizeof(line));
    draw_status_row(gctx, content, lay.climate_target.y, lay.row_h,
      PBL_IF_COLOR_ELSE((st.extra_flags & EXTRA_DEFROST_ON) ? GColorRed
                      : st.climate_on ? GColorOrange : GColorWindsorTan, GColorBlack),
      st.climate_on || (st.extra_flags & EXTRA_DEFROST_ON), line, f_row);
  }

  // Footer (small) — rectangular displays and large round (gabbro). Priority:
  // phone offline -> open door/frunk/trunk/window alert -> charging kW/ETA ->
  // awake state + freshness age.
  if (!PBL_IF_ROUND_ELSE(true, false) || lay.use_tiles) {
    char alert_buf[24];
    fmt_open_alert(st.extra_flags, alert_buf, sizeof(alert_buf));
    if (!s_connected) {
      snprintf(line, sizeof(line), "Phone offline");
      graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorBlack));
    } else if (alert_buf[0]) {
      snprintf(line, sizeof(line), "! %s", alert_buf);
      graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
    } else if (charge_show_status(&st)) {
      fmt_charge_detail(&st, line, sizeof(line));
      graphics_context_set_text_color(gctx,
        PBL_IF_COLOR_ELSE(st.charging == CHARGE_CHARGING ? GColorGreen : fg, GColorBlack));
    } else {
      fmt_footer_line(&st, current_age_sec(), line, sizeof(line));
      graphics_context_set_text_color(gctx, fg);
    }
    graphics_draw_text(gctx, line, fonts_get_system_font(FONT_KEY_GOTHIC_14),
      GRect(content.origin.x, lay.footer_y, content.size.w, 18),
      GTextOverflowModeTrailingEllipsis, align, NULL);
  }
}

// ---------------------------------------------------------------------------
// Action bar (lock = up, settings = select, climate = down)
// ---------------------------------------------------------------------------
// Draw one centered icon at vertical position y within the bar bounds.
static int16_t ab_edge_pad(GRect b) {
  return PBL_IF_ROUND_ELSE(b.size.h >= 240 ? 74 : 46, 6);
}

// Draw one icon at vertical position y within the bar bounds. On round watches
// edge slots sit near the curved bezel, so align them toward the inner edge.
static void ab_draw_icon(GContext *ctx, GRect b, GBitmap *icon, int16_t y, bool edge_slot) {
  if (!icon) return;
  GRect r = gbitmap_get_bounds(icon);
  int16_t x = PBL_IF_ROUND_ELSE(
    edge_slot ? (b.origin.x + 1) : (b.origin.x + (b.size.w - r.size.w) / 2),
    b.origin.x + (b.size.w - r.size.w) / 2);
  graphics_draw_bitmap_in_rect(ctx, icon, GRect(x, y, r.size.w, r.size.h));
}

static void ab_draw_badge(GContext *ctx, GRect b, const char *badge, int16_t y) {
  if (!badge) return;
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(s_dark_fg ? GColorBlack : GColorWhite, GColorWhite));
  graphics_draw_text(ctx, badge, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    GRect(b.origin.x, y, b.size.w, 18),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Custom action bar: fill with the accent color, then draw the up/select/down
// glyphs (or short text badges for actions without dedicated icons) ourselves
// so we control column width and pin top/bottom slots to the screen edges.
static void action_bar_update_proc(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  const int16_t pad = ab_edge_pad(b);
  graphics_context_set_fill_color(ctx, s_ab_accent);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  // Honor the transparent PNG alpha so clear pixels show the accent fill.
  graphics_context_set_compositing_mode(ctx, PBL_IF_COLOR_ELSE(GCompOpSet, GCompOpAssign));

  if (s_ab_up) {
    ab_draw_icon(ctx, b, s_ab_up, b.origin.y + pad, true);
  } else {
    ab_draw_badge(ctx, b, s_ab_up_badge, b.origin.y + pad + 4);
  }
  if (s_ab_select) {
    GRect r = gbitmap_get_bounds(s_ab_select);
    ab_draw_icon(ctx, b, s_ab_select, b.origin.y + (b.size.h - r.size.h) / 2, false);
  }
  if (s_ab_down) {
    GRect r = gbitmap_get_bounds(s_ab_down);
    ab_draw_icon(ctx, b, s_ab_down,
                 b.origin.y + b.size.h - r.size.h - pad, true);
  } else {
    ab_draw_badge(ctx, b, s_ab_down_badge, b.origin.y + b.size.h - 20 - pad);
  }
}

static void trigger_lock_toggle(void) {
  VehicleState st = current_state();
  int cmd = lock_toggle_cmd(&st);
  if (cmd_requires_hold(cmd, s_safety_flags)) {
    push_hold_window((TeslaCommand)cmd, "UNLOCK DOORS", "Hold to unlock", "Unlocking…");
    return;
  }
  send_command((TeslaCommand)cmd, 0);
  show_toast(s_locked ? "Unlocking…" : "Locking…", 0, false, true);
}

static void trigger_climate_toggle(void) {
  VehicleState st = current_state();
  send_command((TeslaCommand)climate_toggle_cmd(&st), 0);
  show_toast(s_climate_on ? "Climate off…" : "Climate on…", 0, false, true);
}

static void trigger_button_action(ButtonAction act, bool is_top) {
  VehicleState st = current_state();
  if (button_slot_requires_hold(act, &st, is_top, s_safety_flags)) {
    int cmd = button_action_cmd(act, &st);
    if (cmd >= 0) {
      push_hold_window((TeslaCommand)cmd,
                       button_action_hold_title(act, &st),
                       button_action_hold_sub(act, &st),
                       button_action_toast(act, &st));
    }
    return;
  }
  if (act == BTN_LOCK) { trigger_lock_toggle(); return; }
  if (act == BTN_CLIMATE) { trigger_climate_toggle(); return; }
  if (act == BTN_DEFROST) { trigger_defrost_toggle(); return; }
  if (act == BTN_TEMP_STEPPER) { push_temp_window(); return; }
  if (act == BTN_VOICE) { start_voice_command(); return; }
  int cmd = button_action_cmd(act, &st);
  if (cmd >= 0) {
    send_command((TeslaCommand)cmd, 0);
    show_toast(button_action_toast(act, &st), 0, false, true);
  }
}

static void ab_up_click(ClickRecognizerRef rec, void *ctx) {
  cancel_quick_action();
  haptic_tap();
  trigger_button_action((ButtonAction)s_top_btn, true);
}

static void ab_down_click(ClickRecognizerRef rec, void *ctx) {
  cancel_quick_action();
  haptic_tap();
  trigger_button_action((ButtonAction)s_bot_btn, false);
}

static void ab_down_long_click(ClickRecognizerRef rec, void *ctx) {
  cancel_quick_action();
  haptic_tap();
  push_temp_window();
}

static void ab_select_click(ClickRecognizerRef rec, void *ctx) {
  cancel_quick_action();
  haptic_tap();
  push_controls_window();
}

#if defined(PBL_MICROPHONE)
static void ab_select_long_click(ClickRecognizerRef rec, void *ctx) {
  cancel_quick_action();
  haptic_tap();
  start_voice_command();
}
#endif

static void action_bar_click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP,     ab_up_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, ab_select_click);
  window_single_click_subscribe(BUTTON_ID_DOWN,   ab_down_click);
  window_long_click_subscribe(BUTTON_ID_DOWN, 500, ab_down_long_click, NULL);
#if defined(PBL_MICROPHONE)
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, ab_select_long_click, NULL);
#endif
}

static GBitmap *bitmap_for_icon_kind(IconKind k, bool dark) {
  switch (k) {
    case ICON_KIND_LOCKED:      return dark ? s_icon_locked_d      : s_icon_locked;
    case ICON_KIND_UNLOCKED:    return dark ? s_icon_unlocked_d    : s_icon_unlocked;
    case ICON_KIND_CLIMATE_ON:  return dark ? s_icon_climate_on_d  : s_icon_climate_on;
    case ICON_KIND_CLIMATE_OFF: return dark ? s_icon_climate_off_d : s_icon_climate_off;
    case ICON_KIND_TRUNK:       return dark ? s_icon_trunk_d       : s_icon_trunk;
    case ICON_KIND_FRUNK:       return dark ? s_icon_frunk_d       : s_icon_frunk;
    case ICON_KIND_CHARGE:      return dark ? s_icon_charge_d      : s_icon_charge;
    case ICON_KIND_REFRESH:     return dark ? s_icon_refresh_d     : s_icon_refresh;
    case ICON_KIND_SENTRY:      return dark ? s_icon_sentry_d      : s_icon_sentry;
    case ICON_KIND_DEFROST:     return dark ? s_icon_defrost_d     : s_icon_defrost;
    case ICON_KIND_WINDOWS:     return dark ? s_icon_windows_d     : s_icon_windows;
    case ICON_KIND_FLASH:       return dark ? s_icon_flash_d       : s_icon_flash;
    case ICON_KIND_HONK:        return dark ? s_icon_honk_d        : s_icon_honk;
    case ICON_KIND_VOICE:       return dark ? s_icon_voice_d       : s_icon_voice;
    case ICON_KIND_NONE:
    default:                    return NULL;
  }
}

// Refresh the up/down glyphs (or short badges) to match the configured side
// buttons and current vehicle state. On a light accent (s_dark_fg) the
// black-glyph variants are used so the icons keep contrast against the bar.
static void update_action_bar_icons(void) {
  if (!s_action_bar) return;
  VehicleState st = current_state();
  bool dark = PBL_IF_COLOR_ELSE(s_dark_fg, false);
  ButtonAction top_act = (ButtonAction)s_top_btn;
  ButtonAction bot_act = (ButtonAction)s_bot_btn;
  s_ab_up         = bitmap_for_icon_kind(button_action_icon(top_act, &st), dark);
  s_ab_up_badge   = button_action_badge(top_act, &st);
  s_ab_select     = dark ? s_icon_settings_d : s_icon_settings;
  s_ab_down       = bitmap_for_icon_kind(button_action_icon(bot_act, &st), dark);
  s_ab_down_badge = button_action_badge(bot_act, &st);
  layer_mark_dirty(s_action_bar);
}

// ---------------------------------------------------------------------------
// Car-color theme: map the reported paint onto an accent color plus a
// contrast-safe foreground. The accent is used as a *background* (action bar,
// menu highlight) behind icons/text, so light accents (white, silver) pair with
// a black foreground and dark accents with white — keeping everything legible.
// ---------------------------------------------------------------------------
#if defined(PBL_COLOR)
typedef struct { GColor accent; bool dark_fg; } Theme;

static Theme theme_for_paint(int paint) {
  switch (paint) {
    case PAINT_WHITE:  return (Theme){ GColorWhite,     true  };
    case PAINT_BLACK:  return (Theme){ GColorBlack,     false };
    case PAINT_SILVER: return (Theme){ GColorLightGray, true  };
    case PAINT_GREY:   return (Theme){ GColorDarkGray,  false };
    case PAINT_BLUE:   return (Theme){ GColorDukeBlue,  false };
    case PAINT_RED:    // brand red is the Usonian Cherokee-Red signature
    default:           return (Theme){ ACCENT_COLOR,    false }; // unknown -> brand accent
  }
}

static GColor theme_fg(const Theme *t) {
  return t->dark_fg ? GColorBlack : GColorWhite;
}

static void apply_theme(void) {
  Theme th = theme_for_paint(s_paint);
  s_dark_fg = th.dark_fg;
  s_ab_accent = th.accent;
  if (s_action_bar) layer_mark_dirty(s_action_bar);
  update_action_bar_icons();  // picks the glyph polarity that matches s_dark_fg
  if (s_controls_menu)
    menu_layer_set_highlight_colors(s_controls_menu, th.accent, theme_fg(&th));
}
#else
// Monochrome platforms use a solid black action bar with crisp white icons.
static void apply_theme(void) { s_ab_accent = GColorBlack; update_action_bar_icons(); }
#endif

// ---------------------------------------------------------------------------
// Inline Climate & Temp Stepper sub-window (long-press Down or Set Temp row)
// ---------------------------------------------------------------------------
static void cancel_temp_timer(void) {
  if (s_temp_debounce_timer) {
    app_timer_cancel(s_temp_debounce_timer);
    s_temp_debounce_timer = NULL;
  }
}

static void flush_temp_stepper(void) {
  cancel_temp_timer();
  if (!s_stepper_dirty) return;
  s_stepper_dirty = false;
  char msg[32];
  snprintf(msg, sizeof(msg), "Setting %d°%s…", s_stepper_temp, s_use_f ? "F" : "C");
  send_command(CMD_SET_TEMP, s_stepper_temp);
  show_toast(msg, 0, false, true);
}

static void temp_debounce_cb(void *ctx) {
  s_temp_debounce_timer = NULL;
  flush_temp_stepper();
}

static void schedule_temp_send(void) {
  s_stepper_dirty = true;
  cancel_temp_timer();
  s_temp_debounce_timer = app_timer_register(1200, temp_debounce_cb, NULL);
}

static void temp_layer_update_proc(Layer *layer, GContext *gctx) {
  GRect b = layer_get_bounds(layer);
  const GColor bg = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite);
  const GColor fg = PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);
  const GColor dim = PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack);
  graphics_context_set_fill_color(gctx, bg);
  graphics_fill_rect(gctx, b, 0, GCornerNone);

  // Right-side themed action bar (+ / AC / −)
  GRect ab = GRect(b.size.w - AB_WIDTH, 0, AB_WIDTH, b.size.h);
  const int16_t pad = ab_edge_pad(b);
  graphics_context_set_fill_color(gctx, s_ab_accent);
  graphics_fill_rect(gctx, ab, 0, GCornerNone);
  graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(s_dark_fg ? GColorBlack : GColorWhite, GColorWhite));
  GFont f_btn = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  GFont f_sm  = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  const int16_t gx = PBL_IF_ROUND_ELSE(ab.origin.x + 1, ab.origin.x);
  const int16_t gw = PBL_IF_ROUND_ELSE(24, ab.size.w);
  graphics_draw_text(gctx, "+", f_btn, GRect(gx, pad, gw, 28),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_draw_text(gctx, "AC", f_sm, GRect(ab.origin.x, b.size.h / 2 - 9, ab.size.w, 18),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_draw_text(gctx, "−", f_btn, GRect(gx, b.size.h - 28 - pad, gw, 28),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);

#if defined(PBL_ROUND)
  const int16_t left_m = (b.size.w >= 240) ? 18 : 10;
  GRect content = GRect(left_m, 0, b.size.w - AB_WIDTH - 4 - left_m, b.size.h);
#else
  GRect content = GRect(6, 0, b.size.w - AB_WIDTH - 12, b.size.h);
#endif
  const bool is_large = (b.size.h >= 200);
  int16_t cy = b.size.h / 2;

  graphics_context_set_text_color(gctx, dim);
  graphics_draw_text(gctx, "CABIN TEMP", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    GRect(content.origin.x, cy - (is_large ? 66 : 56), content.size.w, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  char num[16];
  snprintf(num, sizeof(num), "%d", s_stepper_temp);
  graphics_context_set_text_color(gctx, fg);
  graphics_draw_text(gctx, num,
    fonts_get_system_font(is_large ? FONT_KEY_LECO_42_NUMBERS : FONT_KEY_LECO_38_BOLD_NUMBERS),
    GRect(content.origin.x, cy - (is_large ? 36 : 30), content.size.w, is_large ? 46 : 40),
    GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  char info[40];
  if (s_outside_temp > -900) {
    snprintf(info, sizeof(info), "°%s · In %d° Out %d°",
             s_use_f ? "F" : "C", s_inside_temp, s_outside_temp);
  } else {
    snprintf(info, sizeof(info), "°%s · Inside %d°", s_use_f ? "F" : "C", s_inside_temp);
  }
  graphics_draw_text(gctx, info, fonts_get_system_font(FONT_KEY_GOTHIC_14),
    GRect(content.origin.x, cy + (is_large ? 16 : 14), content.size.w, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  const bool defrost = (s_extra_flags & EXTRA_DEFROST_ON) != 0;
  snprintf(info, sizeof(info), "%s%s",
           s_climate_on ? "AC On" : "AC Off", defrost ? " · Defrost" : "");
#if defined(PBL_COLOR)
  graphics_context_set_text_color(gctx, defrost ? GColorRed : s_climate_on ? GColorOrange : dim);
#else
  graphics_context_set_text_color(gctx, GColorBlack);
#endif
  graphics_draw_text(gctx, info, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
    GRect(content.origin.x, cy + (is_large ? 36 : 32), content.size.w, 22),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  if (is_large) {
#if defined(PBL_ROUND)
    GRect pill = GRect(46, cy + 58, b.size.w - AB_WIDTH - 54, 26);
#else
    GRect pill = GRect(content.origin.x + 8, cy + 58, content.size.w - 16, 26);
#endif
#if defined(PBL_COLOR)
    graphics_context_set_fill_color(gctx, GColorOxfordBlue);
    graphics_fill_rect(gctx, pill, 6, GCornersAll);
    graphics_context_set_stroke_color(gctx, defrost ? GColorRed : GColorDarkGray);
    graphics_context_set_stroke_width(gctx, 2);
    graphics_draw_round_rect(gctx, pill, 6);
    graphics_context_set_text_color(gctx, defrost ? GColorRed : GColorWhite);
#else
    graphics_context_set_stroke_color(gctx, GColorBlack);
    graphics_draw_round_rect(gctx, pill, 6);
    graphics_context_set_text_color(gctx, GColorBlack);
#endif
    graphics_draw_text(gctx, defrost ? "Defrost: ON" : "Max Defrost",
      fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
      GRect(pill.origin.x + 4, pill.origin.y + 4, pill.size.w - 8, 18),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  } else {
    graphics_context_set_text_color(gctx, dim);
    graphics_draw_text(gctx, "Hold SEL: Defrost", fonts_get_system_font(FONT_KEY_GOTHIC_14),
      GRect(content.origin.x, cy + 54, content.size.w, 18),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
}

static void temp_step(int delta) {
  haptic_tap();
  s_stepper_temp = clamp_display_temp(s_stepper_temp + delta, s_use_f);
  schedule_temp_send();
  if (s_temp_layer) layer_mark_dirty(s_temp_layer);
}

static void temp_up_click(ClickRecognizerRef rec, void *ctx) {
  temp_step(+1);
}

static void temp_down_click(ClickRecognizerRef rec, void *ctx) {
  temp_step(-1);
}

static void temp_select_click(ClickRecognizerRef rec, void *ctx) {
  haptic_tap();
  trigger_climate_toggle();
}

static void trigger_defrost_toggle(void) {
  VehicleState st = current_state();
  bool turn_on = (st.extra_flags & EXTRA_DEFROST_ON) == 0;
  send_command((TeslaCommand)defrost_toggle_cmd(&st), 0);
  show_toast(turn_on ? "Defrost on…" : "Defrost off…", 0, false, true);
}

static void temp_select_long_click(ClickRecognizerRef rec, void *ctx) {
  haptic_tap();
  trigger_defrost_toggle();
}

static void temp_click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP, temp_up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, temp_down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, temp_select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, temp_select_long_click, NULL);
}

static void temp_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  window_set_background_color(w, PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite));
  s_stepper_temp = clamp_display_temp(s_target_temp > 0 ? s_target_temp : (s_use_f ? 70 : 21), s_use_f);
  s_stepper_dirty = false;
  s_temp_layer = layer_create(b);
  layer_set_update_proc(s_temp_layer, temp_layer_update_proc);
  layer_add_child(root, s_temp_layer);
  window_set_click_config_provider(w, temp_click_config);
  s_temp_toast_layer = create_toast_layer(root);
}

static void temp_window_unload(Window *w) {
  if (s_stepper_dirty) {
    flush_temp_stepper();
  } else {
    cancel_temp_timer();
  }
  layer_destroy(s_temp_toast_layer);
  s_temp_toast_layer = NULL;
  layer_destroy(s_temp_layer);
  s_temp_layer = NULL;
}

static void push_temp_window(void) {
  if (!s_temp_window) {
    s_temp_window = window_create();
    window_set_window_handlers(s_temp_window, (WindowHandlers){
      .load = temp_window_load,
      .unload = temp_window_unload,
    });
  }
  window_stack_push(s_temp_window, true);
}

// ---------------------------------------------------------------------------
// Hold-to-confirm safety guard sub-window (Frunk / optional Unlock / Side Buttons)
// ---------------------------------------------------------------------------
static void cancel_hold_timer(void) {
  if (s_hold_timer) {
    app_timer_cancel(s_hold_timer);
    s_hold_timer = NULL;
  }
}

static void hold_tick_cb(void *ctx) {
  s_hold_timer = NULL;
  s_hold_pct += 10;
  if (s_hold_pct >= 100) {
    s_hold_pct = 0;
#if PBL_API_EXISTS(touch_service_subscribe)
    s_hold_touch_active = false;
#endif
    vibes_double_pulse();
    light_enable_interaction();
    TeslaCommand cmd = s_hold_cmd;
    char msg[36];
    strncpy(msg, s_hold_sending_msg, sizeof(msg) - 1);
    msg[sizeof(msg) - 1] = '\0';
    if (s_hold_window) window_stack_remove(s_hold_window, true);
    send_command(cmd, 0);
    show_toast(msg, 0, false, true);
    return;
  }
  if (s_hold_layer) layer_mark_dirty(s_hold_layer);
  s_hold_timer = app_timer_register(90, hold_tick_cb, NULL);
}

static void hold_begin(void) {
  haptic_tap();
  s_hold_pct = 10;
  if (s_hold_layer) layer_mark_dirty(s_hold_layer);
  cancel_hold_timer();
  s_hold_timer = app_timer_register(90, hold_tick_cb, NULL);
}

static void hold_cancel(void) {
  cancel_hold_timer();
  if (s_hold_pct > 0 && s_hold_pct < 100) {
    s_hold_pct = 0;
    if (s_hold_layer) layer_mark_dirty(s_hold_layer);
  }
}

static void hold_select_down(ClickRecognizerRef rec, void *ctx) {
  hold_begin();
}

static void hold_select_up(ClickRecognizerRef rec, void *ctx) {
  hold_cancel();
}

static void hold_click_config(void *ctx) {
  window_raw_click_subscribe(BUTTON_ID_SELECT, hold_select_down, hold_select_up, NULL);
}

static void hold_layer_update_proc(Layer *layer, GContext *gctx) {
  GRect b = layer_get_bounds(layer);
  const GColor bg = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite);
  const GColor fg = PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);
  graphics_context_set_fill_color(gctx, bg);
  graphics_fill_rect(gctx, b, 0, GCornerNone);

  const bool is_large = (b.size.h >= 200);
  const int16_t diam = is_large ? 96 : 74;
  const int16_t thick = is_large ? 8 : 6;
  const int16_t cy = b.size.h / 2;

  graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
  graphics_draw_text(gctx, "SAFETY GUARD", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    GRect(8, cy - diam / 2 - 28, b.size.w - 16, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  GRect ring = GRect((b.size.w - diam) / 2, cy - diam / 2, diam, diam);
#if defined(PBL_COLOR)
  graphics_context_set_fill_color(gctx, GColorDarkGray);
  graphics_fill_radial(gctx, ring, GOvalScaleModeFitCircle, thick, 0, TRIG_MAX_ANGLE);
  if (s_hold_pct > 0) {
    graphics_context_set_fill_color(gctx, GColorRed);
    graphics_fill_radial(gctx, ring, GOvalScaleModeFitCircle, thick, 0,
                         TRIG_MAX_ANGLE * s_hold_pct / 100);
  }
#else
  graphics_context_set_fill_color(gctx, GColorBlack);
  graphics_fill_radial(gctx, ring, GOvalScaleModeFitCircle, 2, 0, TRIG_MAX_ANGLE);
  if (s_hold_pct > 0) {
    graphics_fill_radial(gctx, ring, GOvalScaleModeFitCircle, thick, 0,
                         TRIG_MAX_ANGLE * s_hold_pct / 100);
  }
#endif

  graphics_context_set_text_color(gctx, fg);
  graphics_draw_text(gctx, s_hold_title, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    GRect(ring.origin.x + 8, cy - 16, ring.size.w - 16, 34),
    GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  graphics_draw_text(gctx, s_hold_sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
    GRect(8, cy + diam / 2 + 6, b.size.w - 16, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(gctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack));
#if PBL_API_EXISTS(touch_service_subscribe)
  graphics_draw_text(gctx, "Hold ring or SEL", fonts_get_system_font(FONT_KEY_GOTHIC_14),
    GRect(8, cy + diam / 2 + 24, b.size.w - 16, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
#else
  graphics_draw_text(gctx, "Hold SEL · BACK cancels", fonts_get_system_font(FONT_KEY_GOTHIC_14),
    GRect(8, cy + diam / 2 + 24, b.size.w - 16, 18),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
#endif
}

static void hold_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  window_set_background_color(w, PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite));
  s_hold_pct = 0;
  s_hold_layer = layer_create(b);
  layer_set_update_proc(s_hold_layer, hold_layer_update_proc);
  layer_add_child(root, s_hold_layer);
  window_set_click_config_provider(w, hold_click_config);
}

static void hold_window_unload(Window *w) {
  cancel_hold_timer();
  s_hold_pct = 0;
#if PBL_API_EXISTS(touch_service_subscribe)
  s_hold_touch_active = false;
#endif
  layer_destroy(s_hold_layer);
  s_hold_layer = NULL;
}

static void push_hold_window(TeslaCommand cmd, const char *title,
                             const char *sub, const char *sending_msg) {
  s_hold_cmd = cmd;
  strncpy(s_hold_title, title, sizeof(s_hold_title) - 1);
  s_hold_title[sizeof(s_hold_title) - 1] = '\0';
  strncpy(s_hold_sub, sub, sizeof(s_hold_sub) - 1);
  s_hold_sub[sizeof(s_hold_sub) - 1] = '\0';
  strncpy(s_hold_sending_msg, sending_msg, sizeof(s_hold_sending_msg) - 1);
  s_hold_sending_msg[sizeof(s_hold_sending_msg) - 1] = '\0';
  if (!s_hold_window) {
    s_hold_window = window_create();
    window_set_window_handlers(s_hold_window, (WindowHandlers){
      .load = hold_window_load,
      .unload = hold_window_unload,
    });
  }
  window_stack_push(s_hold_window, true);
}

// ---------------------------------------------------------------------------
// "More Controls" grouped sub-window (opened from the SELECT button)
// ---------------------------------------------------------------------------
static uint16_t mc_num_sections(MenuLayer *ml, void *ctx) {
  return CONTROLS_NUM_SECTIONS;
}

static int mc_sec_rows(uint16_t section, ControlsRow *rows) {
  VehicleState st = current_state();
  return controls_section_rows(&st, (int)section, rows, CONTROLS_MAX_ROWS);
}

static uint16_t mc_num_rows(MenuLayer *ml, uint16_t section, void *ctx) {
  ControlsRow rows[CONTROLS_MAX_ROWS];
  return (uint16_t)mc_sec_rows(section, rows);
}

static int16_t mc_header_height(MenuLayer *ml, uint16_t section, void *ctx) {
  return MENU_CELL_BASIC_HEADER_HEIGHT;
}

static void mc_draw_header(GContext *gctx, const Layer *cell, uint16_t section, void *ctx) {
  GRect cb = layer_get_bounds((Layer *)cell);
#if defined(PBL_ROUND)
  graphics_context_set_text_color(gctx, GColorWhite);
  graphics_draw_text(gctx, controls_section_title((int)section),
    fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    GRect(cb.origin.x, cb.origin.y + 1, cb.size.w, cb.size.h - 2),
    GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
#else
  menu_cell_basic_header_draw(gctx, cell, controls_section_title((int)section));
#endif
#if defined(PBL_COLOR)
  // Brass "prairie rule" under each section header to echo the card ornament.
  graphics_context_set_fill_color(gctx, GColorBrass);
  graphics_fill_rect(gctx, GRect(cb.origin.x, cb.origin.y + cb.size.h - 2,
                                 cb.size.w, 2), 0, GCornerNone);
#endif
}

// Per-row glyph (black variant when `dark`, to stay legible on a light accent).
static GBitmap *mc_icon(ControlsRow row, bool dark) {
  switch (row) {
    case CTRL_ROW_WAKE:        return NULL;
    case CTRL_ROW_TEMP_UP:     return dark ? s_icon_temp_up_d   : s_icon_temp_up;
    case CTRL_ROW_TEMP_DOWN:   return dark ? s_icon_temp_down_d : s_icon_temp_down;
    case CTRL_ROW_FRUNK:       return dark ? s_icon_frunk_d     : s_icon_frunk;
    case CTRL_ROW_TRUNK:       return dark ? s_icon_trunk_d     : s_icon_trunk;
    case CTRL_ROW_CHARGE_PORT: return dark ? s_icon_charge_d    : s_icon_charge;
    case CTRL_ROW_CHARGE:      return dark ? s_icon_charge_d    : s_icon_charge;
    case CTRL_ROW_LIMIT_UP:    return NULL;
    case CTRL_ROW_LIMIT_DOWN:  return NULL;
    case CTRL_ROW_REFRESH:     return dark ? s_icon_refresh_d   : s_icon_refresh;
    case CTRL_ROW_SET_TEMP:    return dark ? s_icon_climate_on_d: s_icon_climate_on;
    case CTRL_ROW_SENTRY:      return dark ? s_icon_sentry_d    : s_icon_sentry;
    case CTRL_ROW_DEFROST:     return dark ? s_icon_defrost_d   : s_icon_defrost;
    case CTRL_ROW_WINDOWS:     return dark ? s_icon_windows_d   : s_icon_windows;
    case CTRL_ROW_FLASH:       return dark ? s_icon_flash_d     : s_icon_flash;
    case CTRL_ROW_HONK:        return dark ? s_icon_honk_d      : s_icon_honk;
    case CTRL_ROW_VOICE:       return dark ? s_icon_voice_d     : s_icon_voice;
  }
  return NULL;
}

static void mc_draw_row(GContext *gctx, const Layer *cell, MenuIndex *idx, void *ctx) {
  bool dark = false;
#if defined(PBL_COLOR)
  if (s_dark_fg) {
    MenuIndex sel = menu_layer_get_selected_index(s_controls_menu);
    dark = (sel.section == idx->section && sel.row == idx->row);
  }
#else
  {
    MenuIndex sel = menu_layer_get_selected_index(s_controls_menu);
    dark = (sel.section == idx->section && sel.row == idx->row);
  }
#endif
  ControlsRow rows[CONTROLS_MAX_ROWS];
  int n = mc_sec_rows(idx->section, rows);
  if (idx->row >= n) { menu_cell_basic_draw(gctx, cell, "", NULL, NULL); return; }
  ControlsRow row = rows[idx->row];
  VehicleState st = current_state();
  const char *label = controls_row_label(row);
  if (row == CTRL_ROW_CHARGE)       label = charge_toggle_label(&st);
  else if (row == CTRL_ROW_SENTRY)  label = sentry_toggle_label(&st);
  else if (row == CTRL_ROW_DEFROST) label = defrost_toggle_label(&st);
  else if (row == CTRL_ROW_WINDOWS) label = windows_toggle_label(&st);

  char sub_buf[40] = "";
  const char *sub = NULL;
  switch (row) {
    case CTRL_ROW_WAKE:
      sub = "Car is asleep";
      break;
    case CTRL_ROW_FRUNK:
      sub = (s_safety_flags & SAFETY_CONFIRM_FRUNK) ? "Hold to confirm" : "Front cargo";
      break;
    case CTRL_ROW_TRUNK:
      sub = (s_extra_flags & EXTRA_TRUNK_OPEN) ? "Open" : "Rear hatch";
      break;
    case CTRL_ROW_SENTRY:
      sub = (s_extra_flags & EXTRA_SENTRY_ON) ? "Active" : "Off";
      break;
    case CTRL_ROW_WINDOWS:
      sub = (s_extra_flags & EXTRA_WINDOW_OPEN) ? "Window open" : "All closed";
      break;
    case CTRL_ROW_SET_TEMP:
      if (s_target_temp > 0) {
        snprintf(sub_buf, sizeof(sub_buf), "%d°%s · In %d°",
                 s_target_temp, s_use_f ? "F" : "C", s_inside_temp);
        sub = sub_buf;
      }
      break;
    case CTRL_ROW_DEFROST:
      sub = (s_extra_flags & EXTRA_DEFROST_ON) ? "Active" : "Off";
      break;
    case CTRL_ROW_TEMP_UP:
    case CTRL_ROW_TEMP_DOWN:
      if (s_target_temp > 0) {
        snprintf(sub_buf, sizeof(sub_buf), "Target %d°", s_target_temp);
        sub = sub_buf;
      }
      break;
    case CTRL_ROW_CHARGE:
      if (charge_show_status(&st)) {
        fmt_charge_detail(&st, sub_buf, sizeof(sub_buf));
        sub = sub_buf;
      } else {
        sub = "Plugged in";
      }
      break;
    case CTRL_ROW_LIMIT_UP:
    case CTRL_ROW_LIMIT_DOWN:
      if (s_charge_limit >= 0) {
        snprintf(sub_buf, sizeof(sub_buf), "Limit %d%%", s_charge_limit);
        sub = sub_buf;
      }
      break;
    case CTRL_ROW_REFRESH:
      fmt_footer_line(&st, current_age_sec(), sub_buf, sizeof(sub_buf));
      sub = sub_buf;
      break;
    case CTRL_ROW_VOICE:
      sub = "Speak a command";
      break;
    default:
      break;
  }
  menu_cell_basic_draw(gctx, cell, label, sub, mc_icon(row, dark));
}

// Transient "…ing" toast shown after a row is selected.
static const char *mc_status(ControlsRow row) {
  switch (row) {
    case CTRL_ROW_WAKE:        return "Waking…";
    case CTRL_ROW_TEMP_UP:     return "Temp +1°…";
    case CTRL_ROW_TEMP_DOWN:   return "Temp -1°…";
    case CTRL_ROW_FRUNK:       return "Opening frunk…";
    case CTRL_ROW_TRUNK:       return "Opening trunk…";
    case CTRL_ROW_CHARGE_PORT: return "Charge port…";
    case CTRL_ROW_CHARGE:      return "Charging…";
    case CTRL_ROW_LIMIT_UP:    return "Limit +5%…";
    case CTRL_ROW_LIMIT_DOWN:  return "Limit -5%…";
    case CTRL_ROW_REFRESH:     return "Refreshing…";
    case CTRL_ROW_SET_TEMP:    return "Temp…";
    case CTRL_ROW_SENTRY:      return "Sentry…";
    case CTRL_ROW_DEFROST:     return "Defrost…";
    case CTRL_ROW_WINDOWS:     return "Windows…";
    case CTRL_ROW_FLASH:       return "Flashing…";
    case CTRL_ROW_HONK:        return "Honking…";
    case CTRL_ROW_VOICE:       return "Voice…";
  }
  return "…";
}

static void mc_select(MenuLayer *ml, MenuIndex *idx, void *ctx) {
  ControlsRow rows[CONTROLS_MAX_ROWS];
  int n = mc_sec_rows(idx->section, rows);
  if (idx->row >= n) return;
  haptic_tap();
  ControlsRow row = rows[idx->row];
  VehicleState st = current_state();

  if (row == CTRL_ROW_SET_TEMP) {
    push_temp_window();
    return;
  }
  if (row == CTRL_ROW_VOICE) {
    start_voice_command();
    return;
  }
  if (row == CTRL_ROW_FRUNK && cmd_requires_hold(CMD_FRUNK, s_safety_flags)) {
    push_hold_window(CMD_FRUNK, "OPEN FRUNK", "No remote close", "Opening frunk…");
    return;
  }
  if (row == CTRL_ROW_CHARGE) {
    send_command((TeslaCommand)charge_toggle_cmd(&st), 0);
    show_toast(st.charging == CHARGE_CHARGING ? "Stopping…" : "Starting…", 0, false, true);
    return;
  }
  if (row == CTRL_ROW_SENTRY) {
    bool turn_on = (st.extra_flags & EXTRA_SENTRY_ON) == 0;
    send_command((TeslaCommand)sentry_toggle_cmd(&st), 0);
    show_toast(turn_on ? "Sentry on…" : "Sentry off…", 0, false, true);
    return;
  }
  if (row == CTRL_ROW_DEFROST) {
    bool turn_on = (st.extra_flags & EXTRA_DEFROST_ON) == 0;
    send_command((TeslaCommand)defrost_toggle_cmd(&st), 0);
    show_toast(turn_on ? "Defrost on…" : "Defrost off…", 0, false, true);
    return;
  }
  if (row == CTRL_ROW_WINDOWS) {
    bool close = (st.extra_flags & EXTRA_WINDOW_OPEN) != 0;
    send_command((TeslaCommand)windows_toggle_cmd(&st), 0);
    show_toast(close ? "Closing windows…" : "Venting windows…", 0, false, true);
    return;
  }
  send_command((TeslaCommand)controls_row_cmd(row), controls_row_temp_delta(row));
  show_toast(mc_status(row), 0, false, true);
}

static void controls_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  s_controls_menu = menu_layer_create(b);
  menu_layer_set_callbacks(s_controls_menu, NULL, (MenuLayerCallbacks){
    .get_num_sections = mc_num_sections,
    .get_num_rows = mc_num_rows,
    .get_header_height = mc_header_height,
    .draw_header = mc_draw_header,
    .draw_row = mc_draw_row,
    .select_click = mc_select,
  });
  menu_layer_set_click_config_onto_window(s_controls_menu, w);
  // Dark, cohesive theme so the white glyphs read on every row and the menu
  // matches the card. The accent highlight is the Cherokee-Red signature.
  menu_layer_set_normal_colors(s_controls_menu, GColorBlack, GColorWhite);
#if defined(PBL_COLOR)
  // Highlight follows the car-color theme; the row icons flip polarity to match
  // (see mc_draw_row) so they stay visible on light accents.
  Theme th = theme_for_paint(s_paint);
  menu_layer_set_highlight_colors(s_controls_menu, th.accent, theme_fg(&th));
#else
  menu_layer_set_highlight_colors(s_controls_menu, GColorWhite, GColorBlack);
#endif
  layer_add_child(root, menu_layer_get_layer(s_controls_menu));
  s_controls_toast_layer = create_toast_layer(root);
}

static void controls_window_unload(Window *w) {
  layer_destroy(s_controls_toast_layer);
  s_controls_toast_layer = NULL;
  menu_layer_destroy(s_controls_menu);
  s_controls_menu = NULL;
}

static void push_controls_window(void) {
  if (!s_controls_window) {
    s_controls_window = window_create();
    window_set_window_handlers(s_controls_window, (WindowHandlers){
      .load = controls_window_load,
      .unload = controls_window_unload,
    });
  }
  window_stack_push(s_controls_window, true);
}

// ---------------------------------------------------------------------------
// AppMessage
// ---------------------------------------------------------------------------
static void send_command(TeslaCommand cmd, int arg) {
  // The card footer flags a lost phone link (see connection_handler), but we no
  // longer hard-block the send on s_connected: connection_service_peek can read
  // "disconnected" while AppMessage actually still works, which would wrongly
  // reject valid commands. Always attempt the send; if the link really is down,
  // outbox_failed surfaces "Send failed".
  DictionaryIterator *it;
  AppMessageResult r = app_message_outbox_begin(&it);
  if (r != APP_MSG_OK) {
    vibes_long_pulse();
    light_enable_interaction();
    show_toast("Phone busy", 1800, true, false);
    return;
  }
  // TeslaCommand is a narrow enum: arm-none-eabi-gcc defaults to -fshort-enums,
  // so `cmd` occupies 1 byte. Writing &cmd with sizeof(int)=4 would read 3 bytes
  // of adjacent stack garbage into the high bytes (the watch sent 2 but the phone
  // saw 0xE1980002). Copy into a real int32 whose width matches the requested size.
  int32_t cmd_val = (int32_t)cmd;
  dict_write_int(it, KEY_CMD, &cmd_val, sizeof(cmd_val), true);
  if (cmd_has_temp_delta(cmd)) {
    dict_write_int(it, KEY_TEMP_DELTA, &arg, sizeof(arg), true);
  }
  app_message_outbox_send();
}

static void send_voice_command(const char *text) {
  if (!text || !text[0]) return;
  DictionaryIterator *it;
  AppMessageResult r = app_message_outbox_begin(&it);
  if (r != APP_MSG_OK) {
    vibes_long_pulse();
    light_enable_interaction();
    show_toast("Phone busy", 1800, true, false);
    return;
  }
  int32_t cmd_val = (int32_t)CMD_VOICE;
  dict_write_int(it, KEY_CMD, &cmd_val, sizeof(cmd_val), true);
  dict_write_cstring(it, KEY_VOICE_TEXT, text);
  app_message_outbox_send();
}

// ---------------------------------------------------------------------------
// Voice Dictation (Quick Commands)
// ---------------------------------------------------------------------------
#if defined(PBL_MICROPHONE)
static void dictation_cb(DictationSession *session, DictationSessionStatus status,
                         char *transcription, void *ctx) {
  if (status == DictationSessionStatusSuccess && transcription && transcription[0]) {
    send_voice_command(transcription);
    show_toast("Running voice…", 0, false, true);
    return;
  }
  if (status == DictationSessionStatusFailureTranscriptionRejected ||
      status == DictationSessionStatusFailureTranscriptionRejectedWithError) {
    return;
  }
  vibes_long_pulse();
  light_enable_interaction();
  show_toast(status == DictationSessionStatusFailureNoSpeechDetected
               ? "No speech" : "Voice failed", 1800, true, false);
}

static void start_voice_command(void) {
  if (!s_dictation) {
    s_dictation = dictation_session_create(96, dictation_cb, NULL);
    if (!s_dictation) {
      show_toast("Voice unavailable", 1800, true, false);
      return;
    }
  }
  dictation_session_start(s_dictation);
}
#else
static void start_voice_command(void) {
  show_toast("No microphone", 1800, true, false);
}
#endif

// ---------------------------------------------------------------------------
// Quick Launch instant action
// ---------------------------------------------------------------------------
static void cancel_quick_action(void) {
  s_quick_pending = QUICK_OPEN;
  if (s_quick_timer) {
    app_timer_cancel(s_quick_timer);
    s_quick_timer = NULL;
  }
}

static void execute_quick_action(QuickLaunchAction act) {
  switch (act) {
    case QUICK_TOGGLE_CLIMATE:
      trigger_climate_toggle();
      break;
    case QUICK_LOCK:
      send_command(CMD_LOCK, 0);
      show_toast("Locking…", 0, false, true);
      break;
    case QUICK_DEFROST:
      send_command(CMD_DEFROST_ON, 0);
      show_toast("Defrost on…", 0, false, true);
      break;
    default:
      break;
  }
}

static void quick_fallback_cb(void *ctx) {
  s_quick_timer = NULL;
  if (s_quick_pending == QUICK_OPEN) return;
  QuickLaunchAction act = s_quick_pending;
  s_quick_pending = QUICK_OPEN;
  execute_quick_action(act);
}

// ---------------------------------------------------------------------------
// TouchService direct tap zones (SDK 4.9+ touch-capable watches)
// ---------------------------------------------------------------------------
#if PBL_API_EXISTS(touch_service_subscribe)
static void touch_handler(const TouchEvent *event, void *context) {
  if (!event) return;
  Window *top = window_stack_get_top_window();

  if (event->type == TouchEvent_Touchdown) {
    if (top == s_hold_window) {
      GRect b = layer_get_bounds(window_get_root_layer(s_hold_window));
      int dx = event->x - b.size.w / 2;
      int dy = event->y - b.size.h / 2;
      if (dx >= -64 && dx <= 64 && dy >= -64 && dy <= 64) {
        s_hold_touch_active = true;
        hold_begin();
      }
      return;
    }
    s_touch_down = true;
    s_touch_x = event->x;
    s_touch_y = event->y;
    return;
  }

  if (event->type == TouchEvent_PositionUpdate) {
    if (s_hold_touch_active && top == s_hold_window) {
      GRect b = layer_get_bounds(window_get_root_layer(s_hold_window));
      int dx = event->x - b.size.w / 2;
      int dy = event->y - b.size.h / 2;
      if (dx < -72 || dx > 72 || dy < -72 || dy > 72) {
        s_hold_touch_active = false;
        hold_cancel();
      }
    }
    return;
  }

  if (event->type != TouchEvent_Liftoff) return;
  if (s_hold_touch_active) {
    s_hold_touch_active = false;
    hold_cancel();
    return;
  }
  if (!s_touch_down) return;
  s_touch_down = false;

  int dx = event->x - s_touch_x;
  int dy = event->y - s_touch_y;
  if (dx < -20 || dx > 20 || dy < -20 || dy > 20) return;

  if (top == s_main_window) {
    GRect b = layer_get_bounds(window_get_root_layer(s_main_window));
    TouchZone z = hit_test_main_card(event->x, event->y, b.size.w, b.size.h,
                                     AB_WIDTH, s_show_clock,
                                     PBL_IF_ROUND_ELSE(true, false));
    switch (z) {
      case TOUCH_LOCK_ROW:
        cancel_quick_action();
        haptic_tap();
        trigger_lock_toggle();
        break;
      case TOUCH_ACTION_UP:
        cancel_quick_action();
        haptic_tap();
        trigger_button_action((ButtonAction)s_top_btn, true);
        break;
      case TOUCH_ACTION_SELECT:
        cancel_quick_action();
        haptic_tap();
        push_controls_window();
        break;
      case TOUCH_ACTION_DOWN:
        cancel_quick_action();
        haptic_tap();
        trigger_button_action((ButtonAction)s_bot_btn, false);
        break;
      case TOUCH_CLIMATE_ROW:
        cancel_quick_action();
        haptic_tap();
        push_temp_window();
        break;
      case TOUCH_GAUGE:
        cancel_quick_action();
        haptic_tap();
        send_command(CMD_REFRESH, 0);
        show_toast("Refreshing…", 0, false, true);
        break;
      default:
        break;
    }
  } else if (top == s_temp_window) {
    GRect b = layer_get_bounds(window_get_root_layer(s_temp_window));
    TempTouchZone tz = hit_test_temp_window(event->x, event->y, b.size.w, b.size.h, AB_WIDTH);
    switch (tz) {
      case TEMP_TOUCH_UP:
        temp_step(+1);
        break;
      case TEMP_TOUCH_AC:
        haptic_tap();
        trigger_climate_toggle();
        break;
      case TEMP_TOUCH_DOWN:
        temp_step(-1);
        break;
      case TEMP_TOUCH_DEFROST:
        haptic_tap();
        trigger_defrost_toggle();
        break;
      default:
        break;
    }
  }
}
#endif

#if PBL_API_EXISTS(app_glance_reload)
static void glance_reload_cb(AppGlanceReloadSession *session, size_t limit, void *ctx) {
  if (limit < 1) return;
  const char *subtitle = (const char *)ctx;
  if (!subtitle || !subtitle[0]) return;
  AppGlanceSlice slice = {
    .layout = {
      .icon = APP_GLANCE_SLICE_DEFAULT_ICON,
      .subtitle_template_string = subtitle,
    },
    .expiration_time = APP_GLANCE_SLICE_NO_EXPIRATION,
  };
  AppGlanceResult res = app_glance_add_slice(session, slice);
  if (res != APP_GLANCE_RESULT_SUCCESS) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "app_glance_add_slice() failed: %d", (int)res);
  }
}

static void update_app_glance(void) {
  VehicleState st = current_state();
  char buf[96];
  fmt_glance_subtitle(&st, buf, sizeof(buf));
  if (buf[0]) {
    app_glance_reload(glance_reload_cb, buf);
  }
}
#else
static void update_app_glance(void) {}
#endif

static void inbox_received(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  bool got_state = false;

  if ((t = dict_find(it, KEY_ERROR))) {
    strncpy(s_error, t->value->cstring, sizeof(s_error) - 1);
    s_error[sizeof(s_error) - 1] = '\0';
    vibes_long_pulse();                 // a longer buzz flags something needing attention
    light_enable_interaction();
    show_toast(s_error, 2800, true, false);
    return;
  }
  if ((t = dict_find(it, KEY_STATUS))) {
    const char *msg = t->value->cstring;
    if (status_is_confirmation(msg)) {
      vibes_double_pulse();
      light_enable_interaction();
      show_toast(msg, 1600, false, false);
    } else {
      haptic_wake();
      show_toast(msg, 0, false, true);
    }
  }
  if ((t = dict_find(it, KEY_BATTERY)))     { s_battery = t->value->int32; got_state = true;
                                              animate_battery_to(s_battery); }
  if ((t = dict_find(it, KEY_RANGE)))       { s_range = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_LOCKED)))      { s_locked = t->value->int32 != 0; got_state = true; }
  if ((t = dict_find(it, KEY_CLIMATE_ON)))  { s_climate_on = t->value->int32 != 0; got_state = true; }
  if ((t = dict_find(it, KEY_INSIDE_TEMP))) { s_inside_temp = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_TARGET_TEMP))) { s_target_temp = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_ONLINE)))      { s_online = t->value->int32 != 0; got_state = true; }
  if ((t = dict_find(it, KEY_AWAKE)))       { s_awake = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_NAME))) {
    strncpy(s_name, t->value->cstring, sizeof(s_name) - 1);
    s_name[sizeof(s_name) - 1] = '\0';
    got_state = true;
  }
  if ((t = dict_find(it, KEY_PAINT_COLOR))) {
    int paint = t->value->int32;
    if (paint != s_paint) { s_paint = paint; apply_theme(); }
    got_state = true;
  }
  if ((t = dict_find(it, KEY_CHARGING)))     { s_charging = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_CHARGE_LIMIT))) { s_charge_limit = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_CHARGE_TIME)))  { s_charge_eta = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_DIST_UNIT)))    { s_dist_km = t->value->int32 != 0; got_state = true; }
  bool unit_changed = false;
  if ((t = dict_find(it, KEY_TEMP_UNIT))) {
    bool v = t->value->int32 != 0;
    unit_changed = (v != s_use_f);
    s_use_f = v;
    got_state = true;
  }
  if ((t = dict_find(it, KEY_SAFETY_FLAGS))) { s_safety_flags = (uint8_t)t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_EXTRA_FLAGS)))  { s_extra_flags = (uint8_t)t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_CHARGE_KW)))    { s_charge_kw = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_OUTSIDE_TEMP))) { s_outside_temp = t->value->int32; got_state = true; }
  if ((t = dict_find(it, KEY_QUICK_ACTION))) {
    int v = t->value->int32;
    if (v >= QUICK_OPEN && v <= QUICK_DEFROST) { s_quick_action = (uint8_t)v; got_state = true; }
  }
  if ((t = dict_find(it, KEY_TOP_BTN))) {
    s_top_btn = (uint8_t)clamp_button_action(t->value->int32, BTN_LOCK);
    got_state = true;
  }
  if ((t = dict_find(it, KEY_BOT_BTN))) {
    s_bot_btn = (uint8_t)clamp_button_action(t->value->int32, BTN_CLIMATE);
    got_state = true;
  }
  if ((t = dict_find(it, KEY_SHOW_CLOCK))) {
    bool v = t->value->int32 != 0;
    if (v != s_show_clock) { s_show_clock = v; update_clock_subscription(); }
    got_state = true;
  }

  if (got_state) {
    s_last_updated = time(NULL);
    save_state();                                     // cache for the next cold launch
    update_app_glance();                              // keep launcher glance in sync
    if (s_card_layer) layer_mark_dirty(s_card_layer);
    if (s_temp_layer) {
      if (unit_changed) {
        // Never send a pending edit computed in the old temperature unit.
        cancel_temp_timer();
        s_stepper_dirty = false;
      }
      if (!s_stepper_dirty) {
        s_stepper_temp = clamp_display_temp(
          s_target_temp > 0 ? s_target_temp : (s_use_f ? 70 : 21), s_use_f);
      }
      layer_mark_dirty(s_temp_layer);
    }
    update_action_bar_icons();                        // lock/climate glyph follows state
    if (s_controls_menu) menu_layer_reload_data(s_controls_menu);
    if (s_quick_pending != QUICK_OPEN) {
      QuickLaunchAction act = s_quick_pending;
      cancel_quick_action();
      execute_quick_action(act);
    } else if (s_toast_visible && s_toast_is_in_progress) {
      // Only dismiss an in-flight spinner; keep timed confirmations readable for
      // their full duration so refreshAfterCommand never cuts them off at 800ms.
      hide_toast();
    }
  }
}

static void inbox_dropped(AppMessageResult reason, void *ctx) {
  vibes_long_pulse();
  light_enable_interaction();
  show_toast("Msg dropped", 1800, true, false);
}

static void outbox_failed(DictionaryIterator *it, AppMessageResult reason, void *ctx) {
  vibes_long_pulse();
  light_enable_interaction();
  show_toast("Send failed", 1800, true, false);
}

static void outbox_sent(DictionaryIterator *it, void *ctx) {
  // command reached the phone; await STATUS/state reply
}

// ---------------------------------------------------------------------------
// Bluetooth / phone connection
//
// The design guidelines call for handling a lost link gracefully. We track the
// PebbleKit-JS (phone app) connection, surface a "Phone offline" footer, and
// short-circuit button presses with the same message (see send_command) so a tap
// gets instant feedback instead of a delayed "Send failed".
// ---------------------------------------------------------------------------
static void connection_handler(bool connected) {
  s_connected = connected;
  if (s_card_layer) layer_mark_dirty(s_card_layer);
}

// ---------------------------------------------------------------------------
// Minute tick (clock & freshness age)
//
// Redraws the card (and More Controls Refresh subtitle) every minute so both
// the optional on-screen clock and the footer freshness age ("now", "1m", "2m")
// stay accurate even when "Show clock" is turned off.
// ---------------------------------------------------------------------------
static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  if (s_card_layer) layer_mark_dirty(s_card_layer);
  if (s_controls_menu) menu_layer_reload_data(s_controls_menu);
}

static void update_clock_subscription(void) {
  // Minute ticks stay active for the freshness footer regardless of s_show_clock.
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  if (s_card_layer) layer_mark_dirty(s_card_layer);
}

// ---------------------------------------------------------------------------
// Main window
// ---------------------------------------------------------------------------
static void load_icons(void) {
  s_icon_locked      = gbitmap_create_with_resource(RESOURCE_ID_ICON_LOCKED);
  s_icon_unlocked    = gbitmap_create_with_resource(RESOURCE_ID_ICON_UNLOCKED);
  s_icon_settings    = gbitmap_create_with_resource(RESOURCE_ID_ICON_SETTINGS);
  s_icon_climate_on  = gbitmap_create_with_resource(RESOURCE_ID_ICON_CLIMATE_ON);
  s_icon_climate_off = gbitmap_create_with_resource(RESOURCE_ID_ICON_CLIMATE_OFF);
  s_icon_locked_d      = gbitmap_create_with_resource(RESOURCE_ID_ICON_LOCKED_DARK);
  s_icon_unlocked_d    = gbitmap_create_with_resource(RESOURCE_ID_ICON_UNLOCKED_DARK);
  s_icon_settings_d    = gbitmap_create_with_resource(RESOURCE_ID_ICON_SETTINGS_DARK);
  s_icon_climate_on_d  = gbitmap_create_with_resource(RESOURCE_ID_ICON_CLIMATE_ON_DARK);
  s_icon_climate_off_d = gbitmap_create_with_resource(RESOURCE_ID_ICON_CLIMATE_OFF_DARK);
  s_icon_temp_up     = gbitmap_create_with_resource(RESOURCE_ID_ICON_TEMP_UP);
  s_icon_temp_down   = gbitmap_create_with_resource(RESOURCE_ID_ICON_TEMP_DOWN);
  s_icon_frunk       = gbitmap_create_with_resource(RESOURCE_ID_ICON_FRUNK);
  s_icon_trunk       = gbitmap_create_with_resource(RESOURCE_ID_ICON_TRUNK);
  s_icon_charge      = gbitmap_create_with_resource(RESOURCE_ID_ICON_CHARGE);
  s_icon_refresh     = gbitmap_create_with_resource(RESOURCE_ID_ICON_REFRESH);
  s_icon_sentry      = gbitmap_create_with_resource(RESOURCE_ID_ICON_SENTRY);
  s_icon_defrost     = gbitmap_create_with_resource(RESOURCE_ID_ICON_DEFROST);
  s_icon_windows     = gbitmap_create_with_resource(RESOURCE_ID_ICON_WINDOWS);
  s_icon_flash       = gbitmap_create_with_resource(RESOURCE_ID_ICON_FLASH);
  s_icon_honk        = gbitmap_create_with_resource(RESOURCE_ID_ICON_HONK);
  s_icon_voice       = gbitmap_create_with_resource(RESOURCE_ID_ICON_VOICE);
  s_icon_temp_up_d   = gbitmap_create_with_resource(RESOURCE_ID_ICON_TEMP_UP_DARK);
  s_icon_temp_down_d = gbitmap_create_with_resource(RESOURCE_ID_ICON_TEMP_DOWN_DARK);
  s_icon_frunk_d     = gbitmap_create_with_resource(RESOURCE_ID_ICON_FRUNK_DARK);
  s_icon_trunk_d     = gbitmap_create_with_resource(RESOURCE_ID_ICON_TRUNK_DARK);
  s_icon_charge_d    = gbitmap_create_with_resource(RESOURCE_ID_ICON_CHARGE_DARK);
  s_icon_refresh_d   = gbitmap_create_with_resource(RESOURCE_ID_ICON_REFRESH_DARK);
  s_icon_sentry_d    = gbitmap_create_with_resource(RESOURCE_ID_ICON_SENTRY_DARK);
  s_icon_defrost_d   = gbitmap_create_with_resource(RESOURCE_ID_ICON_DEFROST_DARK);
  s_icon_windows_d   = gbitmap_create_with_resource(RESOURCE_ID_ICON_WINDOWS_DARK);
  s_icon_flash_d     = gbitmap_create_with_resource(RESOURCE_ID_ICON_FLASH_DARK);
  s_icon_honk_d      = gbitmap_create_with_resource(RESOURCE_ID_ICON_HONK_DARK);
  s_icon_voice_d     = gbitmap_create_with_resource(RESOURCE_ID_ICON_VOICE_DARK);
}

static void unload_icons(void) {
  gbitmap_destroy(s_icon_locked);      s_icon_locked = NULL;
  gbitmap_destroy(s_icon_unlocked);    s_icon_unlocked = NULL;
  gbitmap_destroy(s_icon_settings);    s_icon_settings = NULL;
  gbitmap_destroy(s_icon_climate_on);  s_icon_climate_on = NULL;
  gbitmap_destroy(s_icon_climate_off); s_icon_climate_off = NULL;
  gbitmap_destroy(s_icon_locked_d);      s_icon_locked_d = NULL;
  gbitmap_destroy(s_icon_unlocked_d);    s_icon_unlocked_d = NULL;
  gbitmap_destroy(s_icon_settings_d);    s_icon_settings_d = NULL;
  gbitmap_destroy(s_icon_climate_on_d);  s_icon_climate_on_d = NULL;
  gbitmap_destroy(s_icon_climate_off_d); s_icon_climate_off_d = NULL;
  gbitmap_destroy(s_icon_temp_up);     s_icon_temp_up = NULL;
  gbitmap_destroy(s_icon_temp_down);   s_icon_temp_down = NULL;
  gbitmap_destroy(s_icon_frunk);       s_icon_frunk = NULL;
  gbitmap_destroy(s_icon_trunk);       s_icon_trunk = NULL;
  gbitmap_destroy(s_icon_charge);      s_icon_charge = NULL;
  gbitmap_destroy(s_icon_refresh);     s_icon_refresh = NULL;
  gbitmap_destroy(s_icon_sentry);      s_icon_sentry = NULL;
  gbitmap_destroy(s_icon_defrost);     s_icon_defrost = NULL;
  gbitmap_destroy(s_icon_windows);     s_icon_windows = NULL;
  gbitmap_destroy(s_icon_flash);       s_icon_flash = NULL;
  gbitmap_destroy(s_icon_honk);        s_icon_honk = NULL;
  gbitmap_destroy(s_icon_voice);       s_icon_voice = NULL;
  gbitmap_destroy(s_icon_temp_up_d);   s_icon_temp_up_d = NULL;
  gbitmap_destroy(s_icon_temp_down_d); s_icon_temp_down_d = NULL;
  gbitmap_destroy(s_icon_frunk_d);     s_icon_frunk_d = NULL;
  gbitmap_destroy(s_icon_trunk_d);     s_icon_trunk_d = NULL;
  gbitmap_destroy(s_icon_charge_d);    s_icon_charge_d = NULL;
  gbitmap_destroy(s_icon_refresh_d);   s_icon_refresh_d = NULL;
  gbitmap_destroy(s_icon_sentry_d);    s_icon_sentry_d = NULL;
  gbitmap_destroy(s_icon_defrost_d);   s_icon_defrost_d = NULL;
  gbitmap_destroy(s_icon_windows_d);   s_icon_windows_d = NULL;
  gbitmap_destroy(s_icon_flash_d);     s_icon_flash_d = NULL;
  gbitmap_destroy(s_icon_honk_d);      s_icon_honk_d = NULL;
  gbitmap_destroy(s_icon_voice_d);     s_icon_voice_d = NULL;
}

static void main_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);

  window_set_background_color(w, PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite));

  // Status card fills everything except the action bar column (on rectangular
  // displays). On round the action bar overlaps the edge, so use full bounds.
  GRect card = PBL_IF_ROUND_ELSE(
    b,
    GRect(b.origin.x, b.origin.y, b.size.w - AB_WIDTH, b.size.h));
  s_card_layer = layer_create(card);
  layer_set_update_proc(s_card_layer, card_update_proc);
  layer_add_child(root, s_card_layer);

  // Custom action bar pinned to the right edge (replaces the stock ActionBarLayer
  // so we control width, icon size, and the top/bottom edge alignment).
  GRect ab = GRect(b.size.w - AB_WIDTH, b.origin.y, AB_WIDTH, b.size.h);
  s_action_bar = layer_create(ab);
  layer_set_update_proc(s_action_bar, action_bar_update_proc);
  layer_add_child(root, s_action_bar);
  window_set_click_config_provider(w, action_bar_click_config);
  apply_theme();  // accent bg + icon polarity for the current paint (defaults to ACCENT_COLOR)
  // Added last so the dark bottom toast draws above both card and action bar.
  s_main_toast_layer = create_toast_layer(root);
#if PBL_API_EXISTS(touch_service_subscribe)
  if (touch_service_is_enabled() && !s_touch_subscribed) {
    touch_service_subscribe(touch_handler, NULL);
    s_touch_subscribed = true;
  }
#endif
}

static void main_window_unload(Window *w) {
  update_app_glance();
#if PBL_API_EXISTS(touch_service_subscribe)
  if (s_touch_subscribed) {
    touch_service_unsubscribe();
    s_touch_subscribed = false;
  }
  s_touch_down = false;
#endif
  animation_unschedule_all();
  layer_destroy(s_main_toast_layer);
  s_main_toast_layer = NULL;
  layer_destroy(s_action_bar);
  s_action_bar = NULL;
  layer_destroy(s_card_layer);
  s_card_layer = NULL;
}

static void init(void) {
  load_icons();
  load_state();   // show last-known values immediately, before the first refresh
  update_clock_subscription();  // start ticking if the cached setting wants the clock

  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers){
    .load = main_window_load,
    .unload = main_window_unload,
  });

  app_message_register_inbox_received(inbox_received);
  app_message_register_inbox_dropped(inbox_dropped);
  app_message_register_outbox_failed(outbox_failed);
  app_message_register_outbox_sent(outbox_sent);
  app_message_open(512, 256);

  // Track the phone link so the card can flag a lost connection and button
  // presses fail fast (see connection_handler / send_command).
  s_connected = connection_service_peek_pebble_app_connection();
  connection_service_subscribe((ConnectionHandlers){
    .pebble_app_connection_handler = connection_handler,
  });

  window_stack_push(s_main_window, true);
  if (launch_reason() == APP_LAUNCH_QUICK_LAUNCH) {
    QuickLaunchAction qa = (QuickLaunchAction)s_quick_action;
    if (qa == QUICK_OPEN_TEMP) {
      haptic_tap();
      push_temp_window();
    } else if (qa == QUICK_TOGGLE_CLIMATE || qa == QUICK_LOCK || qa == QUICK_DEFROST) {
      s_quick_pending = qa;
      haptic_tap();
      show_toast(qa == QUICK_TOGGLE_CLIMATE ? "Quick: Climate…"
               : qa == QUICK_LOCK ? "Quick: Lock…"
               : "Quick: Defrost…", 0, false, true);
      s_quick_timer = app_timer_register(1800, quick_fallback_cb, NULL);
    }
  }
  // Note: JS 'ready' handler performs the initial refreshState() — no duplicate
  // CMD_REFRESH sent here.
}

static void deinit(void) {
  cancel_toast_timers();
  cancel_temp_timer();
  cancel_hold_timer();
  cancel_quick_action();
#if PBL_API_EXISTS(touch_service_subscribe)
  if (s_touch_subscribed) {
    touch_service_unsubscribe();
    s_touch_subscribed = false;
  }
#endif
#if defined(PBL_MICROPHONE)
  if (s_dictation) {
    dictation_session_destroy(s_dictation);
    s_dictation = NULL;
  }
#endif
  tick_timer_service_unsubscribe();
  connection_service_unsubscribe();
  if (s_hold_window) window_destroy(s_hold_window);
  if (s_temp_window) window_destroy(s_temp_window);
  if (s_controls_window) window_destroy(s_controls_window);
  window_destroy(s_main_window);
  unload_icons();
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
