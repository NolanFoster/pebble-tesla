# Tesla Control — Manifest v2 Watchface Complications Plugin

This directory is a standalone **Manifest v2** companion plugin package for Pebble SDK 4.44+ watchfaces that support external complication data sources and quick actions.

It lives in `plugin/` so the primary watchapp's root `package.json` stays compatible with older SDK 4.3 build environments (such as GitHub Actions CI).

## Exposed Sources

| ID | Label | Example |
|---|---|---|
| `battery` | Battery % | `84%` |
| `range` | Range | `240 mi` / `386 km` |
| `lock_status` | Lock Status | `Locked` / `Unlocked` |
| `climate_status` | Climate | `72°F` / `Defrost` / `Off` |
| `charge_status` | Charging | `11kW · 45m` / `Charged` / `Idle` |

## Exposed Actions

| ID | Label | Tessie Endpoint |
|---|---|---|
| `lock` | Lock Doors | `POST /{vin}/command/lock?wait_for_completion=true` |
| `unlock` | Unlock Doors | `POST /{vin}/command/unlock?wait_for_completion=true` |
| `start_climate` | Start Climate | `POST /{vin}/command/start_climate?wait_for_completion=true` |
| `stop_climate` | Stop Climate | `POST /{vin}/command/stop_climate?wait_for_completion=true` |
| `refresh` | Refresh State | `GET /{vin}/state` |

## Runtime Registration

Uses the documented Pebble Manifest v2 plugin host API (`Pebble.registerSourceHandler` and `Pebble.registerActionHandler`) backed by the runtime's global `fetch`:

- Source handler responds with `respond.data({ validUntilMs, instances })` or `respond.error('PLUGIN_UNAVAILABLE')`.
- Action handler responds with `respond.success()`, `respond.error('UNKNOWN_ACTION')`, or `respond.error('ACTION_FAILED')`.

## Packaging with Pebble SDK 4.44+

When building with a Pebble SDK version that supports Manifest v2 plugins:

```bash
cd plugin
pebble build
```

All complication formatters, fetch logic, and action handlers are unit-tested from the repository root via `npm run test:js` (`test/js/plugin.test.js`).
