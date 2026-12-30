// PebbleKit JS — runs in the phone's Pebble app.
// Bridges the watch <-> Tessie API (https://api.tessie.com).
//
// Tessie endpoints used:
//   GET  https://api.tessie.com/{vin}/state
//   POST https://api.tessie.com/{vin}/command/{name}?wait_for_completion=true
// Auth: Authorization: Bearer <TESSIE_TOKEN>

// ---- Command codes (must match the enum in main.c) ----
var CMD = {
  REFRESH: 0, LOCK: 1, UNLOCK: 2,
  CLIMATE_ON: 3, CLIMATE_OFF: 4,
  TEMP_UP: 5, TEMP_DOWN: 6,
  FRUNK: 7, TRUNK: 8, CHARGE_PORT: 9,
  WAKE: 10,
  CHARGE_START: 11, CHARGE_STOP: 12,
  LIMIT_UP: 13, LIMIT_DOWN: 14,
  SET_TEMP: 15,
  SENTRY_ON: 16, SENTRY_OFF: 17,
  DEFROST_ON: 18, DEFROST_OFF: 19,
  VENT_WINDOWS: 20, CLOSE_WINDOWS: 21,
  FLASH_LIGHTS: 22, HONK_HORN: 23,
  VOICE: 24
};

var API_BASE = 'https://api.tessie.com';

// Post-command state polling (see refreshAfterCommand).
var REFRESH_FIRST_MS = 800;   // wait before the first read after a command
var REFRESH_RETRY_MS = 1500;  // gap between subsequent reads while state lags
var REFRESH_MAX_READS = 4;    // give up after this many reads (~5s of polling)
var WAKE_RETRY_DELAY_MS = 1500;   // delay before retrying a dropped /wake call
var STATUS_RETRY_DELAY_MS = 1000; // delay before retrying a dropped /status check

function isTransientError(err) {
  return err === 'Network error' ||
         err === 'Timed out (car asleep?)' ||
         err === 'HTTP 408' ||
         err === 'HTTP 502' ||
         err === 'HTTP 503' ||
         err === 'HTTP 504';
}

// ---- Config persisted via localStorage (set by config page) ----
function parseBtnSetting(raw, fallback) {
  if (raw == null || raw === '') return fallback;
  var n = parseInt(raw, 10);
  if (isNaN(n)) return fallback;
  return Math.max(0, Math.min(12, n));
}

function getConfig() {
  return {
    token: localStorage.getItem('tessie_token') || '',
    vin: localStorage.getItem('tessie_vin') || '',
    useFahrenheit: localStorage.getItem('use_f') === '1',
    useKm: localStorage.getItem('use_km') === '1',
    showClock: localStorage.getItem('show_clock') !== '0', // default on (absent → shown)
    confirmFrunk: localStorage.getItem('confirm_frunk') !== '0', // default on (Model 3/Y can't close remotely)
    confirmUnlock: localStorage.getItem('confirm_unlock') === '1', // default off
    confirmTopBtn: localStorage.getItem('confirm_top_btn') !== '0', // default on
    confirmBotBtn: localStorage.getItem('confirm_bot_btn') !== '0', // default on
    quickAction: Math.max(0, Math.min(4, parseInt(localStorage.getItem('quick_action') || '0', 10) || 0)),
    topBtn: parseBtnSetting(localStorage.getItem('top_btn'), 0),
    botBtn: parseBtnSetting(localStorage.getItem('bot_btn'), 1),
    vehicles: (function () {
      try {
        var parsed = JSON.parse(localStorage.getItem('saved_vehicles') || '[]');
        return Array.isArray(parsed) ? parsed : [];
      } catch (e) { return []; }
    })(),
    lastTarget: parseFloat(localStorage.getItem('last_target') || '21'), // °C (0.5° precision)
    lastLimit: parseInt(localStorage.getItem('last_limit') || '80', 10)    // charge %
  };
}

function sendToWatch(dict) {
  Pebble.sendAppMessage(dict,
    function () {},
    function (e) { console.log('sendAppMessage failed: ' + JSON.stringify(e)); });
}

function sendError(msg) {
  sendToWatch({ ERROR: String(msg).substring(0, 60) });
}

// ---- HTTP helpers ----
function tessie(method, path, cb, timeoutMs) {
  var cfg = getConfig();
  if (!cfg.token || !cfg.vin) {
    sendError('Set token & VIN in app settings');
    return;
  }
  var url = API_BASE + '/' + encodeURIComponent(cfg.vin) + path;
  var xhr = new XMLHttpRequest();
  xhr.open(method, url, true);
  xhr.setRequestHeader('Authorization', 'Bearer ' + cfg.token);
  xhr.timeout = timeoutMs || 35000; // commands can take a while if the car is asleep
  xhr.onload = function () {
    if (xhr.status === 0) {
      cb('Network error');
    } else if (xhr.status >= 200 && xhr.status < 300) {
      var data = null;
      try { data = JSON.parse(xhr.responseText); } catch (e) {}
      cb(null, data);
    } else if (xhr.status === 401) {
      cb('Auth failed — check token');
    } else {
      cb('HTTP ' + xhr.status);
    }
  };
  xhr.onerror = function () { cb('Network error'); };
  xhr.ontimeout = function () { cb('Timed out (car asleep?)'); };
  xhr.send();
}

// Tessie GET /{vin}/status -> { status: "asleep" | "waiting_for_sleep" | "awake" }.
// Keep these codes in sync with the AwakeStatus enum in logic.h.
function awakeCode(status) {
  switch (status) {
    case 'awake':             return 1;  // AWAKE_AWAKE
    case 'asleep':            return 0;  // AWAKE_ASLEEP
    case 'waiting_for_sleep': return 2;  // AWAKE_WAITING
    default:                  return -1; // AWAKE_UNKNOWN
  }
}

// Map Tessie charge_state.charging_state onto a ChargeState code (must match the
// ChargeState enum in logic.h). "Connected but idle" (Stopped/NoPower) and
// "Complete" both mean the cable is plugged in, which is what gates the Start/Stop
// control on the watch.
function chargeCode(status) {
  switch (status) {
    case 'Charging':     return 2;  // CHARGE_CHARGING
    case 'Starting':     return 2;  // about to charge -> treat as charging
    case 'Complete':     return 3;  // CHARGE_COMPLETE
    case 'Stopped':      return 1;  // CHARGE_STOPPED (plugged, idle)
    case 'NoPower':      return 1;  // plugged but no power -> idle
    case 'Disconnected': return 0;  // CHARGE_DISCONNECTED
    default:             return -1; // CHARGE_UNKNOWN
  }
}

// Map Tessie's exterior paint onto a PaintColor code (must match the PaintColor
// enum in logic.h). Tessie reports the paint two ways: a friendly
// vehicle_config.exterior_color string ("MidnightSilver", "DeepBlue", …) and a
// comma-separated option_codes string ("PPSW,PMNG,…"). Prefer the friendly name;
// fall back to the option code. Returns -1 (PAINT_UNKNOWN) when neither resolves,
// which leaves the watch on its default accent. Order matters: "MidnightCherryRed"
// must read as red (not the dark "Midnight…" grey), so red is matched first.
function paintCode(s) {
  var cfg = (s && s.vehicle_config) || {};
  var name = String(cfg.exterior_color || '').toLowerCase();
  if (name) {
    if (/cherry|red/.test(name))                return 0; // PAINT_RED
    if (/pearl|white/.test(name))               return 1; // PAINT_WHITE
    if (/black|obsidian/.test(name))            return 2; // PAINT_BLACK
    if (/blue/.test(name))                      return 5; // PAINT_BLUE
    if (/midnight|stealth|gr[ae]y/.test(name))  return 4; // PAINT_GREY (dark)
    if (/silver|quicksilver|titanium/.test(name)) return 3; // PAINT_SILVER (light)
  }
  var codes = String(cfg.option_codes || '').toUpperCase();
  if (codes) {
    if (/\b(PPMR|PR00|PR01|PRMR)\b/.test(codes)) return 0; // red
    if (/\b(PPSW|PBCW|PMWH)\b/.test(codes))      return 1; // white
    if (/\b(PBSB|PMBL)\b/.test(codes))           return 2; // black
    if (/\b(PPSB|PMNS)\b/.test(codes))           return 5; // blue
    if (/\b(PMNG|PN00)\b/.test(codes))           return 4; // dark grey
    if (/\b(PMSS|PN01|PMTG)\b/.test(codes))      return 3; // silver
  }
  return -1; // PAINT_UNKNOWN
}

// ---- State fetch ----
function refreshState() {
  // Power status is a separate, cheap endpoint that does NOT wake the car.
  tessie('GET', '/status', function (serr, st) {
    var awake = awakeCode(st && st.status);
    refreshVehicleData(awake);
  });
}

function refreshVehicleData(awake) {
  // A live read (use_cache=false) reaches out to the car, so it only works while
  // the car is awake; on a sleeping car it stalls and Tessie returns 408. Only
  // force a live read when /status says the car is awake — otherwise take
  // Tessie's cached snapshot, which returns last-known values immediately
  // without a timeout (and still drives the card + launcher glance). awake===1
  // is AWAKE_AWAKE; asleep/waiting/unknown all fall back to the cached read.
  var path = (awake === 1) ? '/state?use_cache=false' : '/state';
  tessie('GET', path, function (err, s) {
    if (err) {
      // If /status was stale and the car fell asleep right as we requested a
      // live read, fall back to Tessie's cached snapshot instead of erroring.
      if (awake === 1 && isTransientError(err)) {
        var fallbackAwake = (err === 'HTTP 408') ? 0 : -1;
        tessie('GET', '/state', function (cerr, cs) {
          if (cerr) { sendError(cerr); return; }
          if (!cs) { sendError('No state'); return; }
          pushState(cs, fallbackAwake);
        });
        return;
      }
      sendError(err);
      return;
    }
    if (!s) { sendError('No state'); return; }
    pushState(s, awake);
  });
}

// Extract rich vehicle flags bitmask (keep in sync with EXTRA_* in logic.h).
function extractExtraFlags(s) {
  var vehicle = (s && s.vehicle_state) || {};
  var climate = (s && s.climate_state) || {};
  var flags = 0;
  if (vehicle.sentry_mode) flags |= (1 << 0);
  if (climate.is_front_defroster_on) flags |= (1 << 1);
  if (vehicle.df || vehicle.dr || vehicle.pf || vehicle.pr) flags |= (1 << 2);
  if (vehicle.ft) flags |= (1 << 3);
  if (vehicle.rt) flags |= (1 << 4);
  if (vehicle.fd_window || vehicle.rd_window || vehicle.fp_window || vehicle.rp_window) flags |= (1 << 5);
  return flags;
}

// Map a Tessie /state object onto the watch's message keys and send it.
function pushState(s, awake) {
  var cfg = getConfig();
  var charge = s.charge_state || {};
  var climate = s.climate_state || {};
  var vehicle = s.vehicle_state || {};

  // User-set vehicle name. `display_name` is the top-level Tesla/Tessie field;
  // fall back to vehicle_state.vehicle_name. Truncate at a codepoint boundary so
  // multi-byte sequences (e.g. emoji) are never split mid-character.
  var name = s.display_name || vehicle.vehicle_name || '';
  name = Array.from(name).slice(0, 24).join('');

  var battery = charge.battery_level != null ? charge.battery_level : 0;
  // Tessie reports battery_range in miles; convert to km when the user prefers it.
  var rangeMi = charge.battery_range != null ? charge.battery_range : 0;
  var range = Math.round(cfg.useKm ? rangeMi * 1.609344 : rangeMi);
  var locked = !!vehicle.locked;
  var climateOn = !!climate.is_climate_on;

  var insideC = Math.round(climate.inside_temp != null ? climate.inside_temp : 0);
  // Preserve 0.5°C precision so e.g. 21.5°C round-trips cleanly back to 71°F.
  var rawTarget = climate.driver_temp_setting != null
    ? climate.driver_temp_setting : cfg.lastTarget;
  var targetC = Math.round(rawTarget * 2) / 2;

  // remember target so +/- has a base even before next refresh
  localStorage.setItem('last_target', String(targetC));

  // Charging: state code, target limit, and (while charging) minutes to the
  // limit. Tessie's time_to_full_charge is in hours; convert to whole minutes.
  var charging = chargeCode(charge.charging_state);
  var chargeLimit = charge.charge_limit_soc != null ? charge.charge_limit_soc : -1;
  if (chargeLimit >= 0) localStorage.setItem('last_limit', String(chargeLimit));
  var chargeTime = -1;
  if (charging === 2 && charge.time_to_full_charge > 0) {
    chargeTime = Math.round(charge.time_to_full_charge * 60);
  }
  var chargeKw = (charging === 2 && charge.charger_power > 0)
    ? Math.round(charge.charger_power) : -1;

  function maybeF(c) { return cfg.useFahrenheit ? Math.round(c * 9 / 5 + 32) : c; }

  var outsideTemp = (climate.outside_temp != null)
    ? maybeF(Math.round(climate.outside_temp)) : -999;
  var safetyFlags = (cfg.confirmFrunk ? 1 : 0) |
                    (cfg.confirmUnlock ? 2 : 0) |
                    (cfg.confirmTopBtn ? 4 : 0) |
                    (cfg.confirmBotBtn ? 8 : 0);
  var extraFlags = extractExtraFlags(s);

  var dict = {
    BATTERY:      battery,
    RANGE:        range,
    LOCKED:       locked ? 1 : 0,
    CLIMATE_ON:   climateOn ? 1 : 0,
    INSIDE_TEMP:  maybeF(insideC),
    TARGET_TEMP:  maybeF(targetC),
    ONLINE:       (s.state === 'online') ? 1 : 0,
    AWAKE:        awake,
    NAME:         name,
    CHARGING:     charging,
    CHARGE_LIMIT: chargeLimit,
    CHARGE_TIME:  chargeTime,
    DIST_UNIT:    cfg.useKm ? 1 : 0,
    SHOW_CLOCK:   cfg.showClock ? 1 : 0,
    TEMP_UNIT:    cfg.useFahrenheit ? 1 : 0,
    SAFETY_FLAGS: safetyFlags,
    EXTRA_FLAGS:  extraFlags,
    CHARGE_KW:    chargeKw,
    OUTSIDE_TEMP: outsideTemp,
    QUICK_ACTION: cfg.quickAction,
    TOP_BTN:      cfg.topBtn,
    BOT_BTN:      cfg.botBtn
  };

  // Only send the paint color when we can identify it, so the watch keeps its
  // default accent rather than being forced to a fallback on every refresh.
  var paint = paintCode(s);
  if (paint >= 0) dict.PAINT_COLOR = paint;

  sendToWatch(dict);

  // Mirror the freshest read onto the launcher glance so battery/lock show under
  // the app name without opening it. Driven from pushState so the glance updates
  // on the same path as the in-app card (initial refresh, manual refresh, and
  // post-command polls) and never drifts from what the watch shows.
  updateGlance({ name: name, battery: battery, range: range, locked: locked,
                 climateOn: climateOn, charging: charging, distKm: cfg.useKm,
                 chargeKw: chargeKw, extraFlags: extraFlags });
}

// Build the one-line launcher glance subtitle from the values we just pushed to
// the watch. Pure + exported so it's unit-testable like the other helpers.
function buildGlanceSubtitle(v) {
  var parts = [];
  var head = v.battery + '%';
  if (v.range > 0) head += ' · ' + v.range + (v.distKm ? ' km' : ' mi');
  parts.push(head);
  var flags = v.extraFlags || 0;
  if (flags & 4) parts.push('Door open');
  else if (flags & 8) parts.push('Frunk open');
  else if (flags & 16) parts.push('Trunk open');
  else if (flags & 32) parts.push('Window open');
  if (v.charging === 2) parts.push(v.chargeKw > 0 ? ('Charging ' + v.chargeKw + 'kW') : 'Charging');
  else if (v.charging === 3) parts.push('Charged');
  parts.push(v.locked ? 'Locked' : 'Unlocked');
  if (flags & 2) parts.push('Defrost');
  else if (v.climateOn) parts.push('Climate on');
  return parts.join(' · ');
}

// The glance icon. PebbleKit JS *requires* layout.icon — a slice without it is
// rejected (the failure callback fires and nothing appears). This is our own
// sedan glyph, declared as publishedMedia "TESLA_GLANCE" in package.json and
// referenced here via the app:// scheme.
var GLANCE_ICON = 'app://images/TESLA_GLANCE';

// Publish (reload) the app's launcher glance. A single slice with no expiration
// so it persists until the next reload. appGlanceReload arrived with the
// AppGlance API (SDK 4.0); guard so older runtimes simply skip it.
function updateGlance(v) {
  if (typeof Pebble === 'undefined' || !Pebble.appGlanceReload) return;
  var slice = { layout: { icon: GLANCE_ICON, subtitleTemplateString: buildGlanceSubtitle(v) } };
  Pebble.appGlanceReload([slice],
    function () { console.log('appGlanceReload ok'); },
    function (e) { console.log('appGlanceReload failed: ' + JSON.stringify(e)); });
}

// After a command, the car's reported state can lag the change by a few seconds
// even with wait_for_completion=true, so a single read often echoes the OLD
// value. Re-read /state up to REFRESH_MAX_READS times, REFRESH_RETRY_MS apart,
// pushing each read to the watch and stopping early once `isSettled(state)` is
// true. The car is awake here (we just commanded it), so we skip the /status
// precheck and report AWAKE_AWAKE. `isSettled` is optional: when absent (e.g.
// frunk/trunk, which have no status row), the first read is enough.
function refreshAfterCommand(isSettled, readsLeft) {
  tessie('GET', '/state?use_cache=false', function (err, s) {
    if (err) {
      if (isTransientError(err)) {
        if (readsLeft > 1) {
          setTimeout(function () { refreshAfterCommand(isSettled, readsLeft - 1); }, REFRESH_RETRY_MS);
        } else {
          // Silent cached fallback so a transient poll error never overwrites
          // the confirmation toast of a command that already succeeded.
          tessie('GET', '/state', function (cerr, cs) {
            if (!cerr && cs) pushState(cs, -1 /* AWAKE_UNKNOWN */);
          });
        }
        return;
      }
      sendError(err);
      return;
    }
    if (!s) { sendError('No state'); return; }
    pushState(s, 1 /* AWAKE_AWAKE */);
    if (isSettled && !isSettled(s) && readsLeft > 1) {
      setTimeout(function () { refreshAfterCommand(isSettled, readsLeft - 1); }, REFRESH_RETRY_MS);
    }
  });
}

// Predicates describing the state a command is expected to produce.
function isLocked(s)    { return !!(s.vehicle_state && s.vehicle_state.locked); }
function isClimateOn(s) { return !!(s.climate_state && s.climate_state.is_climate_on); }
function isCharging(s)  { return !!(s.charge_state && s.charge_state.charging_state === 'Charging'); }
function isSentryOn(s)  { return !!(s.vehicle_state && s.vehicle_state.sentry_mode); }
function isDefrostOn(s) { return !!(s.climate_state && s.climate_state.is_front_defroster_on); }

// ---- Command dispatch ----
// Wake the car, recovering cleanly when a mobile HTTP stack drops a long-held
// POST /wake socket while Tessie is already waking the vehicle in the background.
function wakeWithRetry(onAwake, onError, attemptsLeft) {
  tessie('POST', '/wake', function (werr, wd) {
    if (!werr) {
      if (wd && wd.result === false) { onError('Wake timed out'); return; }
      onAwake();
      return;
    }
    if (isTransientError(werr) && attemptsLeft > 0) {
      tessie('GET', '/status', function (serr, st) {
        if (!serr && st && st.status === 'awake') {
          onAwake();
          return;
        }
        setTimeout(function () {
          wakeWithRetry(onAwake, onError, attemptsLeft - 1);
        }, WAKE_RETRY_DELAY_MS);
      });
      return;
    }
    onError(werr);
  }, 95000);
}

// Tesla commands only succeed when the car is awake. Check status (retrying a
// dropped /status read once); if it isn't awake, wake first before running
// `then(didWake)`.
function ensureAwake(then, statusRetriesLeft) {
  if (statusRetriesLeft == null) statusRetriesLeft = 1;
  tessie('GET', '/status', function (err, st) {
    if (err) {
      if (isTransientError(err) && statusRetriesLeft > 0) {
        setTimeout(function () {
          ensureAwake(then, statusRetriesLeft - 1);
        }, STATUS_RETRY_DELAY_MS);
        return;
      }
      sendError(err);
      return;
    }
    if (st && st.status === 'awake') { then(false); return; }
    sendToWatch({ STATUS: 'Waking…' });
    wakeWithRetry(function () { then(true); }, sendError, 1);
  });
}

function postCommandWithWakeRetry(path, isIdempotent, onSuccess) {
  ensureAwake(function (didWake) {
    tessie('POST', path, function (err, data) {
      if (!err) { onSuccess(data); return; }
      if (isTransientError(err) && !didWake && isIdempotent) {
        tessie('GET', '/status', function (serr, st) {
          if (serr || !st) { sendError(err); return; }
          if (st.status !== 'awake') {
            // Confirmed asleep/transitioning — safe to wake and retry an idempotent command.
            sendToWatch({ STATUS: 'Waking…' });
            wakeWithRetry(function () {
              tessie('POST', path, function (rerr, rdata) {
                if (rerr) { sendError(rerr); return; }
                onSuccess(rdata);
              });
            }, sendError, 1);
          } else {
            tessie('POST', path, function (rerr, rdata) {
              if (rerr) { sendError(rerr); return; }
              onSuccess(rdata);
            });
          }
        });
        return;
      }
      sendError(err);
    });
  });
}

function doCommand(path, okMsg, isSettled) {
  var isIdempotent = !!isSettled || /close_windows/.test(path);
  postCommandWithWakeRetry(path + '?wait_for_completion=true', isIdempotent, function (data) {
    if (data && data.result === false) {
      sendError('Command rejected');
      return;
    }
    sendToWatch({ STATUS: okMsg });
    // re-read state until it reflects the command (Tesla's report can lag)
    setTimeout(function () {
      refreshAfterCommand(isSettled, REFRESH_MAX_READS);
    }, REFRESH_FIRST_MS);
  });
}

function setTemperature(deltaC) {
  var cfg = getConfig();
  var base = cfg.lastTarget;            // stored in °C
  var next = Math.max(15, Math.min(28, base + deltaC));
  localStorage.setItem('last_target', String(next));
  // Tessie Set Temperatures expects Celsius via ?temperature=
  postCommandWithWakeRetry('/command/set_temperatures?temperature=' + next, true, function () {
    // Confirm in the user's preferred unit (the target is tracked in °C).
    var shown = cfg.useFahrenheit ? Math.round(next * 9 / 5 + 32) : next;
    sendToWatch({ STATUS: 'Set ' + shown + (cfg.useFahrenheit ? '°F' : '°C') });
    setTimeout(function () {
      refreshAfterCommand(function (s) {
        return s.climate_state &&
          Math.round(s.climate_state.driver_temp_setting) === next;
      }, REFRESH_MAX_READS);
    }, REFRESH_FIRST_MS);
  });
}

function setExactTemperature(displayTemp) {
  var cfg = getConfig();
  var targetC = cfg.useFahrenheit
    ? Math.round(((displayTemp - 32) * 5 / 9) * 2) / 2
    : displayTemp;
  targetC = Math.max(15, Math.min(28, targetC));
  var shown = cfg.useFahrenheit
    ? Math.max(59, Math.min(82, Math.round(displayTemp)))
    : targetC;
  localStorage.setItem('last_target', String(targetC));
  postCommandWithWakeRetry('/command/set_temperatures?temperature=' + targetC, true, function (data) {
    if (data && data.result === false) { sendError('Command rejected'); return; }
    sendToWatch({ STATUS: 'Set ' + shown + (cfg.useFahrenheit ? '°F' : '°C') });
    setTimeout(function () {
      refreshAfterCommand(function (s) {
        return s.climate_state &&
          Math.abs(s.climate_state.driver_temp_setting - targetC) < 0.25;
      }, REFRESH_MAX_READS);
    }, REFRESH_FIRST_MS);
  });
}

// Charge limit is nudged in 5% steps and clamped to [50,100] (Tesla's daily
// range). The current limit is tracked in localStorage (refreshed from each
// /state read) so +/- has a base before the next refresh, mirroring setTemperature.
function setChargeLimit(deltaPct) {
  var cfg = getConfig();
  var next = Math.max(50, Math.min(100, cfg.lastLimit + deltaPct));
  localStorage.setItem('last_limit', String(next));
  postCommandWithWakeRetry('/command/set_charge_limit?percent=' + next, true, function (data) {
    if (data && data.result === false) { sendError('Command rejected'); return; }
    sendToWatch({ STATUS: 'Limit ' + next + '%' });
    setTimeout(function () {
      refreshAfterCommand(function (s) {
        return s.charge_state && s.charge_state.charge_limit_soc === next;
      }, REFRESH_MAX_READS);
    }, REFRESH_FIRST_MS);
  });
}

// Explicit user-initiated wake (the "Wake" controls row). Unlike ensureAwake,
// this is the whole action: POST /wake, then refresh so the watch reflects the
// new power state (and the Wake row drops off the controls menu).
function wakeVehicle() {
  sendToWatch({ STATUS: 'Waking…' });
  wakeWithRetry(function () {
    sendToWatch({ STATUS: 'Awake' });
    refreshState();
  }, sendError, 1);
}

function parseVoiceCommand(text, cfg) {
  var t = String(text || '').toLowerCase().trim();
  if (!t) return { error: 'No voice command' };

  if (/\bfrunk\b|\bfront\s+trunk\b/.test(t)) {
    if (!cfg || cfg.confirmFrunk !== false) {
      return { error: 'Confirm Frunk on watch' };
    }
    return { cmd: CMD.FRUNK };
  }
  if (/\bunlock\b/.test(t)) {
    if (cfg && cfg.confirmUnlock) {
      return { error: 'Confirm Unlock on watch' };
    }
    return { cmd: CMD.UNLOCK };
  }
  if (/\block\b/.test(t)) return { cmd: CMD.LOCK };

  if (/\bdefrost\b/.test(t)) {
    return { cmd: /\b(off|stop|disable)\b/.test(t) ? CMD.DEFROST_OFF : CMD.DEFROST_ON };
  }
  if (/\bsentry\b/.test(t)) {
    return { cmd: /\b(off|stop|disable)\b/.test(t) ? CMD.SENTRY_OFF : CMD.SENTRY_ON };
  }

  var tempMatch = t.match(/(?:temp(?:erature)?|cool|heat|warm|ac|a\/c|climate|set)\b[^0-9]*?(-?\d+(?:\.\d+)?)\s*(?:°|deg(?:rees?)?)?\s*(fahrenheit|celsius|centigrade|[fc])\b/)
    || t.match(/(?:temp(?:erature)?|cool|heat|warm|ac|a\/c|climate|set)\b[^0-9]*?(-?\d+(?:\.\d+)?)(?=\s|$)/)
    || t.match(/\b(-?\d+(?:\.\d+)?)\s*(?:(?:°\s*|deg(?:rees?)?\s*)(fahrenheit|celsius|centigrade|[fc])?|(fahrenheit|celsius|centigrade|[fc]))\b/);
  if (tempMatch) {
    var n = parseFloat(tempMatch[1]);
    var rawUnit = tempMatch[2] || tempMatch[3] || '';
    var unit = rawUnit ? rawUnit.charAt(0) : '';
    var spokenF;
    if (unit === 'f') spokenF = true;
    else if (unit === 'c') spokenF = false;
    else if (n >= 59 && n <= 82) spokenF = true;
    else if (n >= 15 && n <= 28) spokenF = false;
    else return { error: 'Invalid temperature' };

    if (spokenF && (n < 59 || n > 82)) return { error: 'Invalid temperature' };
    if (!spokenF && (n < 15 || n > 28)) return { error: 'Invalid temperature' };

    var useF = !!(cfg && cfg.useFahrenheit);
    var displayTemp;
    if (spokenF && !useF) displayTemp = Math.round(((n - 32) * 5 / 9) * 2) / 2;
    else if (!spokenF && useF) displayTemp = Math.round(n * 9 / 5 + 32);
    else if (useF) displayTemp = Math.round(n);
    else displayTemp = Math.round(n * 2) / 2;
    return { cmd: CMD.SET_TEMP, arg: displayTemp };
  }

  if (/\b(climate|ac|a\/c|air|precondition|cool|heat|warm)\b/.test(t)) {
    return { cmd: /\b(off|stop|disable)\b/.test(t) ? CMD.CLIMATE_OFF : CMD.CLIMATE_ON };
  }
  if (/\bwindows?\b/.test(t)) {
    return { cmd: /\b(close|shut|up)\b/.test(t) ? CMD.CLOSE_WINDOWS : CMD.VENT_WINDOWS };
  }
  if (/\btrunk\b|\bhatch\b/.test(t)) return { cmd: CMD.TRUNK };
  if (/\bcharge\s*port\b|\bport\b/.test(t)) return { cmd: CMD.CHARGE_PORT };
  if (/\bcharg/.test(t)) {
    return { cmd: /\b(stop|off|pause|end)\b/.test(t) ? CMD.CHARGE_STOP : CMD.CHARGE_START };
  }
  if (/\b(flash|lights?|blink)\b/.test(t)) return { cmd: CMD.FLASH_LIGHTS };
  if (/\b(honk|horn|beep)\b/.test(t)) return { cmd: CMD.HONK_HORN };
  if (/\bwake\b/.test(t)) return { cmd: CMD.WAKE };
  if (/\b(refresh|update|status)\b/.test(t)) return { cmd: CMD.REFRESH };

  return { error: 'Unknown voice command' };
}

function handleCommand(code, arg, voiceText) {
  switch (code) {
    case CMD.REFRESH:       refreshState(); break;
    case CMD.WAKE:          wakeVehicle(); break;
    case CMD.LOCK:          doCommand('/command/lock', 'Locked', isLocked); break;
    case CMD.UNLOCK:        doCommand('/command/unlock', 'Unlocked', function (s) { return !isLocked(s); }); break;
    case CMD.CLIMATE_ON:    doCommand('/command/start_climate', 'Climate on', isClimateOn); break;
    case CMD.CLIMATE_OFF:   doCommand('/command/stop_climate', 'Climate off', function (s) { return !isClimateOn(s); }); break;
    case CMD.FRUNK:         doCommand('/command/activate_front_trunk', 'Frunk'); break;
    case CMD.TRUNK:         doCommand('/command/activate_rear_trunk', 'Trunk'); break;
    case CMD.CHARGE_PORT:   doCommand('/command/open_charge_port', 'Charge port'); break;
    case CMD.CHARGE_START:  doCommand('/command/start_charging', 'Charging', isCharging); break;
    case CMD.CHARGE_STOP:   doCommand('/command/stop_charging', 'Charge stopped', function (s) { return !isCharging(s); }); break;
    case CMD.LIMIT_UP:      setChargeLimit(+5); break;
    case CMD.LIMIT_DOWN:    setChargeLimit(-5); break;
    case CMD.TEMP_UP:       setTemperature(+1); break;
    case CMD.TEMP_DOWN:     setTemperature(-1); break;
    case CMD.SET_TEMP:      setExactTemperature(arg != null ? arg : getConfig().lastTarget); break;
    case CMD.SENTRY_ON:     doCommand('/command/enable_sentry', 'Sentry on', isSentryOn); break;
    case CMD.SENTRY_OFF:    doCommand('/command/disable_sentry', 'Sentry off', function (s) { return !isSentryOn(s); }); break;
    case CMD.DEFROST_ON:    doCommand('/command/start_max_defrost', 'Defrost on', isDefrostOn); break;
    case CMD.DEFROST_OFF:   doCommand('/command/stop_max_defrost', 'Defrost off', function (s) { return !isDefrostOn(s); }); break;
    case CMD.VENT_WINDOWS:  doCommand('/command/vent_windows', 'Windows vented'); break;
    case CMD.CLOSE_WINDOWS: doCommand('/command/close_windows', 'Windows closed'); break;
    case CMD.FLASH_LIGHTS:  doCommand('/command/flash', 'Lights flashed'); break;
    case CMD.HONK_HORN:     doCommand('/command/honk', 'Honked'); break;
    case CMD.VOICE:
      var parsed = parseVoiceCommand(voiceText, getConfig());
      if (parsed.error) { sendError(parsed.error); break; }
      handleCommand(parsed.cmd, parsed.arg);
      break;
    default: sendError('Unknown cmd ' + code);
  }
}

// ---- Pebble events ----
Pebble.addEventListener('ready', function () {
  console.log('Tesla Control JS ready');
  refreshState();
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload;
  if (p.CMD != null) handleCommand(p.CMD, p.TEMP_DELTA, p.VOICE_TEXT);
});

// ---- Configuration page ----
Pebble.addEventListener('showConfiguration', function () {
  var cfg = getConfig();
  // Pass current values so the page can prefill (token intentionally not echoed back fully)
  var base = 'data:text/html,' + encodeURIComponent(buildConfigHtml(cfg));
  Pebble.openURL(base);
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e.response) return;
  var cfg;
  try { cfg = JSON.parse(decodeURIComponent(e.response)); }
  catch (err) { try { cfg = JSON.parse(e.response); } catch (e2) { return; } }
  if (cfg.token)  localStorage.setItem('tessie_token', cfg.token);
  if (cfg.vin)    localStorage.setItem('tessie_vin', cfg.vin.trim().toUpperCase());
  localStorage.setItem('use_f', cfg.useFahrenheit ? '1' : '0');
  localStorage.setItem('use_km', cfg.useKm ? '1' : '0');
  localStorage.setItem('show_clock', cfg.showClock ? '1' : '0');
  localStorage.setItem('confirm_frunk', cfg.confirmFrunk === false ? '0' : '1');
  localStorage.setItem('confirm_unlock', cfg.confirmUnlock ? '1' : '0');
  localStorage.setItem('confirm_top_btn', cfg.confirmTopBtn === false ? '0' : '1');
  localStorage.setItem('confirm_bot_btn', cfg.confirmBotBtn === false ? '0' : '1');
  var qa = parseInt(cfg.quickAction, 10);
  if (isNaN(qa)) qa = 0;
  localStorage.setItem('quick_action', String(Math.max(0, Math.min(4, qa))));
  localStorage.setItem('top_btn', String(parseBtnSetting(cfg.topBtn, 0)));
  localStorage.setItem('bot_btn', String(parseBtnSetting(cfg.botBtn, 1)));
  if (Array.isArray(cfg.vehicles)) {
    localStorage.setItem('saved_vehicles', JSON.stringify(cfg.vehicles));
  }
  refreshState();
});

function escapeHtml(str) {
  return String(str || '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

var SIDE_BTN_OPTIONS = [
  [0, 'Lock / Unlock'],
  [1, 'Climate On / Off'],
  [2, 'Open Trunk'],
  [3, 'Open Frunk'],
  [4, 'Charge Port'],
  [5, 'Sentry Mode'],
  [6, 'Max Defrost'],
  [7, 'Vent / Close Windows'],
  [8, 'Temp Stepper'],
  [9, 'Flash Lights'],
  [10, 'Honk Horn'],
  [11, 'Refresh'],
  [12, 'Voice Command']
];

function buildBtnOptionsHtml(selectedVal) {
  return SIDE_BTN_OPTIONS.map(function (opt) {
    return '<option value="' + opt[0] + '"' + (opt[0] === selectedVal ? ' selected' : '') + '>' + opt[1] + '</option>';
  }).join('');
}

// Inline config page (data URI keeps everything self-contained, no hosting needed).
function buildConfigHtml(cfg) {
  var vehiclesJson = JSON.stringify(cfg.vehicles || []).replace(/</g, '\\u003c');
  var hasToken = cfg.token ? 'true' : 'false';
  var confirmFrunk = cfg.confirmFrunk !== false;
  var confirmUnlock = !!cfg.confirmUnlock;
  var confirmTopBtn = cfg.confirmTopBtn !== false;
  var confirmBotBtn = cfg.confirmBotBtn !== false;
  var quickAction = Math.max(0, Math.min(4, parseInt(cfg.quickAction, 10) || 0));
  var topBtn = parseBtnSetting(cfg.topBtn, 0);
  var botBtn = parseBtnSetting(cfg.botBtn, 1);
  return '<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<style>' +
    'body{font-family:-apple-system,Segoe UI,Roboto,sans-serif;margin:0;background:#0a0a0a;color:#f5f5f5}' +
    '.wrap{max-width:480px;margin:0 auto;padding:24px 20px 36px}' +
    'h1{font-size:22px;font-weight:800;letter-spacing:-.02em;margin:0 0 4px}' +
    '.sub{color:#888;font-size:13px;margin:0 0 20px}' +
    'label{display:block;font-size:11px;font-weight:700;text-transform:uppercase;letter-spacing:.08em;color:#9a9a9a;margin:18px 0 7px}' +
    'input[type=text],input[type=password],select{width:100%;box-sizing:border-box;padding:12px 13px;border-radius:11px;border:1px solid #2a2a2a;background:#161616;color:#fff;font-size:15px}' +
    'input:focus,select:focus{outline:none;border-color:#e31937}' +
    '.btns{display:flex;gap:8px;margin-top:10px}' +
    '.btn2{flex:1;padding:10px 12px;border-radius:10px;border:1px solid #303440;background:#181a22;color:#fff;font-size:13px;font-weight:700;cursor:pointer}' +
    '.btn2.primary{background:#e31937;border-color:#e31937}' +
    '.status{font-size:12px;margin-top:8px;min-height:16px;color:#38d97c}' +
    '.status.err{color:#ff5c72}' +
    '.cars{display:flex;flex-direction:column;gap:7px;margin-top:8px}' +
    '.car{padding:10px 12px;border-radius:10px;background:#15171e;border:1px solid #2a2f3d;display:flex;justify-content:space-between;align-items:center;cursor:pointer}' +
    '.car.sel{border-color:#e31937;background:rgba(227,25,55,.12)}' +
    '.car-name{font-weight:700;font-size:14px}' +
    '.car-meta{font-size:11px;color:#8e95a6;font-family:ui-monospace,monospace;margin-top:2px}' +
    '.car-chk{color:#e31937;font-weight:900;font-size:15px}' +
    '.row{display:flex;align-items:center;gap:10px;margin-top:13px;font-size:14px}' +
    '.row input{width:20px;height:20px;accent-color:#e31937}' +
    '.note{font-size:12px;color:#6f6f6f;margin-top:6px;line-height:1.45}' +
    'a{color:#e31937;text-decoration:none}' +
    '.save{margin-top:26px;width:100%;padding:14px;border:none;border-radius:13px;background:#e31937;color:#fff;font-size:16px;font-weight:700;letter-spacing:.01em;cursor:pointer}' +
    '.save:active{background:#b3122c}' +
    '</style></head><body><div class="wrap">' +
    '<h1>Tesla Control</h1>' +
    '<p class="sub">Connect via your Tessie account</p>' +
    '<label>Tessie API Token</label>' +
    '<input id="token" type="password" placeholder="' + (cfg.token ? '•••••• (saved)' : 'paste token') + '">' +
    '<div class="btns">' +
    '<button type="button" class="btn2 primary" id="btnFetch" onclick="fetchVehicles()">Fetch Vehicles</button>' +
    '<button type="button" class="btn2" id="btnTest" onclick="testConn()">Test Connection</button>' +
    '</div>' +
    '<div id="status" class="status"></div>' +
    '<p class="note">Get yours at <a href="https://dash.tessie.com/settings/api">dash.tessie.com/settings/api</a></p>' +
    '<label>Active Vehicle</label>' +
    '<div id="cars" class="cars"></div>' +
    '<input id="vin" type="text" style="margin-top:8px" value="' + escapeHtml(cfg.vin) + '" placeholder="5YJ3... (auto-filled above)">' +
    '<label>Units &amp; Display</label>' +
    '<div class="row"><input id="usef" type="checkbox" ' + (cfg.useFahrenheit ? 'checked' : '') + '><span>Show temperatures in °F</span></div>' +
    '<div class="row"><input id="usekm" type="checkbox" ' + (cfg.useKm ? 'checked' : '') + '><span>Show distance in km</span></div>' +
    '<div class="row"><input id="showclock" type="checkbox" ' + (cfg.showClock ? 'checked' : '') + '><span>Show clock on screen</span></div>' +
    '<label>Safety Guards</label>' +
    '<div class="row"><input id="confirmfrunk" type="checkbox" ' + (confirmFrunk ? 'checked' : '') + '><span>Hold-to-confirm Frunk</span></div>' +
    '<div class="row"><input id="confirmunlock" type="checkbox" ' + (confirmUnlock ? 'checked' : '') + '><span>Hold-to-confirm Unlock</span></div>' +
    '<label>Quick Launch Action</label>' +
    '<select id="quickaction">' +
    '<option value="0"' + (quickAction === 0 ? ' selected' : '') + '>Open status card (default)</option>' +
    '<option value="1"' + (quickAction === 1 ? ' selected' : '') + '>Toggle Climate</option>' +
    '<option value="2"' + (quickAction === 2 ? ' selected' : '') + '>Lock doors</option>' +
    '<option value="3"' + (quickAction === 3 ? ' selected' : '') + '>Open Temp Stepper</option>' +
    '<option value="4"' + (quickAction === 4 ? ' selected' : '') + '>Start Max Defrost</option>' +
    '</select>' +
    '<p class="note">Runs immediately when launched from a Pebble Quick Launch button.</p>' +
    '<label>Side Buttons</label>' +
    '<div class="note" style="margin-top:0;margin-bottom:6px">Top Button (Up)</div>' +
    '<select id="topbtn">' + buildBtnOptionsHtml(topBtn) + '</select>' +
    '<div class="row" style="margin-top:8px"><input id="confirmtopbtn" type="checkbox" ' + (confirmTopBtn ? 'checked' : '') + '><span>Hold-to-confirm Top Button</span></div>' +
    '<div class="note" style="margin-top:12px;margin-bottom:6px">Bottom Button (Down)</div>' +
    '<select id="botbtn">' + buildBtnOptionsHtml(botBtn) + '</select>' +
    '<div class="row" style="margin-top:8px"><input id="confirmbotbtn" type="checkbox" ' + (confirmBotBtn ? 'checked' : '') + '><span>Hold-to-confirm Bottom Button</span></div>' +
    '<p class="note">Hold-to-confirm guards any car action assigned to a button (Refresh, Temp Stepper, and Voice open immediately). Long-press Bottom always opens Temp Stepper; long-press Select starts Voice Command.</p>' +
    '<button type="button" class="save" onclick="save()">Save</button>' +
    '</div><script>' +
    'var SAVED_VEHICLES=' + vehiclesJson + ';' +
    'var HAS_SAVED_TOKEN=' + hasToken + ';' +
    'function setStatus(msg,err){var el=document.getElementById("status");el.textContent=msg;el.className="status"+(err?" err":"");}' +
    'function getToken(){var v=document.getElementById("token").value.trim();return (v&&v.indexOf("•")===-1)?v:"";}' +
    'function renderCars(){' +
    'var wrap=document.getElementById("cars");while(wrap.firstChild)wrap.removeChild(wrap.firstChild);' +
    'var cur=(document.getElementById("vin").value||"").trim().toUpperCase();' +
    'SAVED_VEHICLES.forEach(function(c){' +
    'var row=document.createElement("div");row.className="car"+(c.vin===cur?" sel":"");' +
    'var left=document.createElement("div");' +
    'var nm=document.createElement("div");nm.className="car-name";nm.textContent=c.name||"Tesla";' +
    'var meta=document.createElement("div");meta.className="car-meta";' +
    'var vshort=c.vin.length>8?c.vin.slice(0,4)+"…"+c.vin.slice(-4):c.vin;' +
    'meta.textContent=vshort+(c.state?" · "+c.state:"");' +
    'left.appendChild(nm);left.appendChild(meta);' +
    'var chk=document.createElement("div");chk.className="car-chk";chk.textContent=c.vin===cur?"✓":"";' +
    'row.appendChild(left);row.appendChild(chk);' +
    'row.onclick=function(){document.getElementById("vin").value=c.vin;renderCars();};' +
    'wrap.appendChild(row);' +
    '});}' +
    'function fetchVehicles(){' +
    'var tok=getToken();' +
    'if(!tok){setStatus(HAS_SAVED_TOKEN?"Paste token above to refresh vehicle list":"Enter your Tessie token first",true);return;}' +
    'setStatus("Fetching vehicles…",false);' +
    'var xhr=new XMLHttpRequest();xhr.open("GET","https://api.tessie.com/vehicles",true);' +
    'xhr.setRequestHeader("Authorization","Bearer "+tok);xhr.timeout=15000;' +
    'xhr.onload=function(){' +
    'if(xhr.status===401){setStatus("✗ Invalid token (401)",true);return;}' +
    'if(xhr.status<200||xhr.status>=300){setStatus("✗ HTTP "+xhr.status,true);return;}' +
    'try{var data=JSON.parse(xhr.responseText);var list=data.results||data||[];' +
    'SAVED_VEHICLES=list.map(function(v){return {vin:(v.vin||"").toUpperCase(),name:(v.display_name||(v.last_state&&v.last_state.display_name)||"Tesla"),state:(v.last_state&&v.last_state.state)||""};}).filter(function(v){return v.vin;});' +
    'if(SAVED_VEHICLES.length&&!document.getElementById("vin").value.trim()){document.getElementById("vin").value=SAVED_VEHICLES[0].vin;}' +
    'renderCars();setStatus("✓ Found "+SAVED_VEHICLES.length+" vehicle"+(SAVED_VEHICLES.length===1?"":"s"),false);' +
    '}catch(e){setStatus("✗ Invalid response",true);}};' +
    'xhr.onerror=function(){setStatus("✗ Network error",true);};' +
    'xhr.ontimeout=function(){setStatus("✗ Request timed out",true);};' +
    'xhr.send();}' +
    'function testConn(){' +
    'var tok=getToken();var vin=(document.getElementById("vin").value||"").trim().toUpperCase();' +
    'if(!tok){setStatus(HAS_SAVED_TOKEN?"Paste token above to run connection test":"Enter your Tessie token first",true);return;}' +
    'if(!vin){setStatus("Enter or pick a vehicle VIN first",true);return;}' +
    'setStatus("Testing "+vin.slice(-4)+"…",false);' +
    'var xhr=new XMLHttpRequest();xhr.open("GET","https://api.tessie.com/"+encodeURIComponent(vin)+"/status",true);' +
    'xhr.setRequestHeader("Authorization","Bearer "+tok);xhr.timeout=15000;' +
    'xhr.onload=function(){' +
    'if(xhr.status===401){setStatus("✗ Invalid token (401)",true);return;}' +
    'if(xhr.status<200||xhr.status>=300){setStatus("✗ HTTP "+xhr.status,true);return;}' +
    'try{var st=JSON.parse(xhr.responseText);setStatus("✓ Connected · "+(st.status||"ok"),false);}catch(e){setStatus("✓ Connected",false);}};' +
    'xhr.onerror=function(){setStatus("✗ Network error",true);};' +
    'xhr.ontimeout=function(){setStatus("✗ Timed out",true);};' +
    'xhr.send();}' +
    'document.getElementById("vin").addEventListener("input",renderCars);' +
    'renderCars();' +
    'function save(){' +
    'var t=getToken();' +
    'var v=document.getElementById("vin").value;' +
    'var f=document.getElementById("usef").checked;' +
    'var k=document.getElementById("usekm").checked;' +
    'var c=document.getElementById("showclock").checked;' +
    'var cf=document.getElementById("confirmfrunk").checked;' +
    'var cu=document.getElementById("confirmunlock").checked;' +
    'var ct=document.getElementById("confirmtopbtn").checked;' +
    'var cb=document.getElementById("confirmbotbtn").checked;' +
    'var qa=parseInt(document.getElementById("quickaction").value,10)||0;' +
    'var tb=parseInt(document.getElementById("topbtn").value,10);if(isNaN(tb))tb=0;' +
    'var bb=parseInt(document.getElementById("botbtn").value,10);if(isNaN(bb))bb=1;' +
    'var out={vin:v,useFahrenheit:f,useKm:k,showClock:c,confirmFrunk:cf,confirmUnlock:cu,confirmTopBtn:ct,confirmBotBtn:cb,quickAction:qa,topBtn:tb,botBtn:bb,vehicles:SAVED_VEHICLES};' +
    'if(t){out.token=t;}' +
    'var rt=(location.href.match(/[?&]return_to=([^&#]*)/)||[])[1];' +
    'var base=rt?decodeURIComponent(rt):"pebblejs://close#";' +
    'location.href=base+encodeURIComponent(JSON.stringify(out));' +
    '}' +
    '</scr' + 'ipt></body></html>';
}

// Test-only export. pypkjs / JerryScript have no CommonJS `module`, so this
// guard is a no-op at runtime on the phone; it only activates under Node/Jest.
if (typeof module !== 'undefined' && module.exports) {
  module.exports = {
    CMD: CMD,
    parseBtnSetting: parseBtnSetting,
    getConfig: getConfig,
    tessie: tessie,
    isTransientError: isTransientError,
    refreshState: refreshState,
    doCommand: doCommand,
    setTemperature: setTemperature,
    setExactTemperature: setExactTemperature,
    setChargeLimit: setChargeLimit,
    handleCommand: handleCommand,
    parseVoiceCommand: parseVoiceCommand,
    ensureAwake: ensureAwake,
    awakeCode: awakeCode,
    chargeCode: chargeCode,
    paintCode: paintCode,
    extractExtraFlags: extractExtraFlags,
    buildConfigHtml: buildConfigHtml,
    buildGlanceSubtitle: buildGlanceSubtitle,
    updateGlance: updateGlance
  };
}
