var fs = require('fs');
var path = require('path');

var ROOT_PKG_PATH = path.resolve(__dirname, '../../package.json');
var PLUGIN_PKG_PATH = path.resolve(__dirname, '../../plugin/package.json');
var PLUGIN = require('../../plugin/src/plugin/index.js');

describe('Manifest v2 Watchface Complications Plugin', function () {
  test('package.json and plugin/package.json declare Internet permission for api.tessie.com', function () {
    var rootPkg = JSON.parse(fs.readFileSync(ROOT_PKG_PATH, 'utf8'));
    var pkg = JSON.parse(fs.readFileSync(PLUGIN_PKG_PATH, 'utf8'));
    expect(pkg.pebble && pkg.pebble.manifestVersion).toBe(2);
    expect(pkg.pebble && pkg.pebble.plugin).toBeTruthy();

    [rootPkg, pkg].forEach(function (manifest) {
      var internet = (manifest.pebble.usesPermissions || []).find(function (p) {
        return p && p.name === 'Internet';
      });
      expect(internet).toBeTruthy();
      expect(internet.parameters.domains).toContain('api.tessie.com');
    });

    var sourceIds = pkg.pebble.plugin.sources.map(function (s) { return s.id; });
    expect(sourceIds).toEqual(['battery', 'range', 'lock_status', 'climate_status', 'charge_status']);

    var actionIds = pkg.pebble.plugin.actions.map(function (a) { return a.id; });
    expect(actionIds).toEqual(Object.keys(PLUGIN.ACTION_ENDPOINTS));
  });

  describe('formatComplications', function () {
    test('formats charging state with kW, ETA, °F, and miles', function () {
      var out = PLUGIN.formatComplications({
        charge_state: { battery_level: 64, battery_range: 185.2, charging_state: 'Charging', charger_power: 11.2, time_to_full_charge: 0.75 },
        climate_state: { is_climate_on: true, driver_temp_setting: 22 },
        vehicle_state: { locked: true }
      }, { useFahrenheit: true, useKm: false });

      expect(out).toEqual({
        battery: '64%',
        range: '185 mi',
        lock_status: 'Locked',
        climate_status: '72°F',
        charge_status: '11kW · 45m'
      });
    });

    test('formats km, °C, defrost, unlocked, and complete charging', function () {
      var out = PLUGIN.formatComplications({
        charge_state: { battery_level: 90, battery_range: 200, charging_state: 'Complete' },
        climate_state: { is_climate_on: true, is_front_defroster_on: true, driver_temp_setting: 21.5 },
        vehicle_state: { locked: false }
      }, { useFahrenheit: false, useKm: true });

      expect(out).toEqual({
        battery: '90%',
        range: '322 km',
        lock_status: 'Unlocked',
        climate_status: 'Defrost',
        charge_status: 'Charged'
      });
    });

    test('handles missing fields gracefully', function () {
      expect(PLUGIN.formatComplications({}, {})).toEqual({
        battery: '—',
        range: '—',
        lock_status: '—',
        climate_status: 'Off',
        charge_status: 'Idle'
      });
    });
  });

  describe('fetchTeslaComplications', function () {
    test('fetches /state with Bearer auth and formats complications', function (done) {
      var httpGet = jest.fn(function (url, headers, cb) {
        expect(url).toBe('https://api.tessie.com/5YJ3TEST/state');
        expect(headers.Authorization).toBe('Bearer tok_123');
        cb(null, {
          charge_state: { battery_level: 80, battery_range: 240, charging_state: 'Stopped' },
          climate_state: { is_climate_on: false },
          vehicle_state: { locked: true }
        });
      });

      PLUGIN.fetchTeslaComplications({ token: 'tok_123', vin: '5YJ3TEST' }, httpGet, function (err, res) {
        expect(err).toBeNull();
        expect(res.battery).toBe('80%');
        expect(res.charge_status).toBe('Idle');
        done();
      });
    });

    test('errors cleanly on missing credentials or HTTP error', function (done) {
      PLUGIN.fetchTeslaComplications({}, jest.fn(), function (err) {
        expect(err).toBeTruthy();
        var failingGet = jest.fn(function (url, headers, cb) { cb(new Error('401 Unauthorized')); });
        PLUGIN.fetchTeslaComplications({ token: 'bad', vin: '5YJ3' }, failingGet, function (err2) {
          expect(err2.message).toBe('401 Unauthorized');
          done();
        });
      });
    });
  });

  describe('runPluginAction', function () {
    var cfg = { token: 'tok_123', vin: '5YJ3TEST' };

    ['lock', 'unlock', 'start_climate', 'stop_climate'].forEach(function (id) {
      test('dispatches ' + id, function (done) {
        var httpReq = jest.fn(function (method, url, headers, cb) {
          expect(method).toBe('POST');
          expect(url).toContain(PLUGIN.ACTION_ENDPOINTS[id].path);
          expect(headers.Authorization).toBe('Bearer tok_123');
          cb(null, { result: true });
        });
        PLUGIN.runPluginAction(id, cfg, httpReq, function (err, res) {
          expect(err).toBeNull();
          expect(res).toEqual({ ok: true, action: id });
          done();
        });
      });
    });

    test('refresh returns formatted complications', function (done) {
      var httpReq = jest.fn(function (method, url, headers, cb) {
        expect(method).toBe('GET');
        expect(url).toBe('https://api.tessie.com/5YJ3TEST/state');
        cb(null, { charge_state: { battery_level: 55 }, vehicle_state: { locked: true } });
      });
      PLUGIN.runPluginAction('refresh', cfg, httpReq, function (err, res) {
        expect(err).toBeNull();
        expect(res.ok).toBe(true);
        expect(res.complications.battery).toBe('55%');
        done();
      });
    });

    test('rejects unknown action and missing credentials', function (done) {
      PLUGIN.runPluginAction('honk', cfg, jest.fn(), function (err) {
        expect(err.message).toContain('Unknown action');
        PLUGIN.runPluginAction('lock', {}, jest.fn(), function (err2) {
          expect(err2).toBeTruthy();
          done();
        });
      });
    });
  });

  describe('registerPluginHandlers', function () {
    test('registers source and action handlers via Pebble host API and adapts fetch responses', function (done) {
      var sourceHandler;
      var actionHandler;
      var mockPebble = {
        registerSourceHandler: jest.fn(function (fn) { sourceHandler = fn; }),
        registerActionHandler: jest.fn(function (fn) { actionHandler = fn; })
      };
      var mockFetch = jest.fn(function (url, opts) {
        if (opts.method === 'GET') {
          return Promise.resolve({
            ok: true,
            status: 200,
            json: function () {
              return Promise.resolve({
                charge_state: { battery_level: 84, battery_range: 240, charging_state: 'Disconnected' },
                climate_state: { is_climate_on: false },
                vehicle_state: { locked: true }
              });
            }
          });
        }
        return Promise.resolve({
          ok: true,
          status: 200,
          json: function () { return Promise.resolve({ result: true }); }
        });
      });
      var getCfg = function () { return { token: 'tok_123', vin: '5YJ3TEST', useFahrenheit: true, useKm: false }; };

      expect(PLUGIN.registerPluginHandlers(mockPebble, mockFetch, getCfg)).toBe(true);
      expect(mockPebble.registerSourceHandler).toHaveBeenCalledTimes(1);
      expect(mockPebble.registerActionHandler).toHaveBeenCalledTimes(1);

      var sourceRespond = {
        data: jest.fn(function (payload) {
          expect(payload.validUntilMs).toBeGreaterThan(Date.now());
          expect(payload.instances).toEqual([{
            instanceId: '5YJ3TEST',
            properties: {
              battery: { shortText: { text: '84%' } },
              range: { shortText: { text: '240 mi' } },
              lock_status: { shortText: { text: 'Locked' } },
              climate_status: { shortText: { text: 'Off' } },
              charge_status: { shortText: { text: 'Idle' } }
            }
          }]);

          var actionRespond = {
            success: jest.fn(function () {
              var badRespond = { success: jest.fn(), error: jest.fn() };
              actionHandler({ action: 'unknown', args: {} }, badRespond);
              expect(badRespond.error).toHaveBeenCalledWith('UNKNOWN_ACTION');
              done();
            }),
            error: jest.fn(function (code) { done(new Error('Unexpected action error: ' + code)); })
          };
          actionHandler({ action: 'lock', args: {} }, actionRespond);
        }),
        error: jest.fn(function (code) { done(new Error('Unexpected source error: ' + code)); })
      };
      sourceHandler({ category: 'vehicle', item: 'tesla' }, sourceRespond);
    });
  });
});
