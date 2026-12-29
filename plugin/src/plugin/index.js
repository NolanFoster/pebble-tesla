// Companion Manifest v2 Watchface Complications Plugin for Tesla Control.
// Exposes Tessie vehicle telemetry sources and quick actions for SDK 4.44+
// watchfaces without introducing manifestVersion: 2 into the main watchapp's
// package.json (which remains compatible with SDK 4.3 builds).

var API_BASE = 'https://api.tessie.com';

var ACTION_ENDPOINTS = {
  lock:          { method: 'POST', path: '/command/lock?wait_for_completion=true' },
  unlock:        { method: 'POST', path: '/command/unlock?wait_for_completion=true' },
  start_climate: { method: 'POST', path: '/command/start_climate?wait_for_completion=true' },
  stop_climate:  { method: 'POST', path: '/command/stop_climate?wait_for_completion=true' },
  refresh:       { method: 'GET',  path: '/state' }
};

function formatComplications(state, cfg) {
  var s = state || {};
  var c = cfg || {};
  var charge = s.charge_state || {};
  var climate = s.climate_state || {};
  var vehicle = s.vehicle_state || {};

  var battery = (charge.battery_level != null) ? (charge.battery_level + '%') : '—';

  var range = '—';
  if (charge.battery_range != null) {
    var r = Math.round(c.useKm ? charge.battery_range * 1.609344 : charge.battery_range);
    range = r + (c.useKm ? ' km' : ' mi');
  }

  var lockStatus = (vehicle.locked == null) ? '—' : (vehicle.locked ? 'Locked' : 'Unlocked');

  var climateStatus = 'Off';
  if (climate.is_front_defroster_on) {
    climateStatus = 'Defrost';
  } else if (climate.is_climate_on) {
    var targetC = climate.driver_temp_setting != null ? climate.driver_temp_setting : climate.inside_temp;
    if (targetC != null) {
      var shown = c.useFahrenheit ? Math.round(targetC * 9 / 5 + 32) : Math.round(targetC * 2) / 2;
      climateStatus = shown + (c.useFahrenheit ? '°F' : '°C');
    } else {
      climateStatus = 'On';
    }
  }

  var chargeStatus = 'Idle';
  if (charge.charging_state === 'Charging' || charge.charging_state === 'Starting') {
    var kw = charge.charger_power > 0 ? Math.round(charge.charger_power) : 0;
    var mins = charge.time_to_full_charge > 0 ? Math.round(charge.time_to_full_charge * 60) : 0;
    if (kw > 0 && mins > 0) {
      chargeStatus = kw + 'kW · ' + mins + 'm';
    } else if (kw > 0) {
      chargeStatus = kw + 'kW';
    } else if (mins > 0) {
      chargeStatus = mins + 'm';
    } else {
      chargeStatus = 'Charging';
    }
  } else if (charge.charging_state === 'Complete') {
    chargeStatus = 'Charged';
  }

  return {
    battery: battery,
    range: range,
    lock_status: lockStatus,
    climate_status: climateStatus,
    charge_status: chargeStatus
  };
}

function fetchTeslaComplications(cfg, httpGet, cb) {
  if (!cfg || !cfg.token || !cfg.vin) {
    cb(new Error('Missing Tessie token or VIN'));
    return;
  }
  var url = API_BASE + '/' + encodeURIComponent(cfg.vin) + '/state';
  var headers = { Authorization: 'Bearer ' + cfg.token };
  httpGet(url, headers, function (err, data) {
    if (err) {
      cb(err);
      return;
    }
    cb(null, formatComplications(data, cfg));
  });
}

function runPluginAction(actionId, cfg, httpReq, cb) {
  if (!cfg || !cfg.token || !cfg.vin) {
    cb(new Error('Missing Tessie token or VIN'));
    return;
  }
  var spec = ACTION_ENDPOINTS[actionId];
  if (!spec) {
    cb(new Error('Unknown action: ' + actionId));
    return;
  }
  var url = API_BASE + '/' + encodeURIComponent(cfg.vin) + spec.path;
  var headers = { Authorization: 'Bearer ' + cfg.token };
  httpReq(spec.method, url, headers, function (err, data) {
    if (err) {
      cb(err);
      return;
    }
    if (actionId === 'refresh') {
      cb(null, { ok: true, complications: formatComplications(data, cfg) });
      return;
    }
    if (data && data.result === false) {
      cb(new Error('Command rejected'));
      return;
    }
    cb(null, { ok: true, action: actionId });
  });
}

// Guarded registration for Pebble SDK 4.44+ Manifest v2 plugin host runtime.
if (typeof PebblePlugin !== 'undefined' && typeof PebblePlugin.register === 'function') {
  PebblePlugin.register({
    id: 'tesla-control-plugin',
    fetch: function (cfg, httpGet, cb) { fetchTeslaComplications(cfg, httpGet, cb); },
    runAction: function (actionId, cfg, httpReq, cb) { runPluginAction(actionId, cfg, httpReq, cb); }
  });
}

if (typeof module !== 'undefined' && module.exports) {
  module.exports = {
    ACTION_ENDPOINTS: ACTION_ENDPOINTS,
    formatComplications: formatComplications,
    fetchTeslaComplications: fetchTeslaComplications,
    runPluginAction: runPluginAction
  };
}
