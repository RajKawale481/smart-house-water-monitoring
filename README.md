# Smart House Water Monitoring — Hardware Electronics Project

This is an **IoT hardware electronics project** for monitoring and managing a household ground tank and overhead tank. The intended physical system includes water-level sensors, a controller such as an Arduino or ESP, a pump and control circuitry, and local indicators such as an LCD and buzzer. Wi-Fi and GSM notifications are part of the project concept.

This repository contains the project's **website and software companion**: a local dashboard, a deterministic simulation for demonstration, and an Arduino control-logic scaffold. The website is not the project itself, and simulation values are not physical sensor readings. No controller, Wi-Fi device, GSM module, or pump is connected by this application. Actual sensor models, tank capacities, pin assignments, pump arrangement, and communication protocols must be confirmed from the physical build before enabling hardware drivers.

## Requirements

- Node.js 22 or later (uses the built-in `node:sqlite` module)
- No npm package install is needed

## Run locally

```powershell
Copy-Item .env.example .env
npm start
```

Open <http://localhost:3000>. Set `PORT` to use a different local port. `npm run dev` restarts the server when server files change. The SQLite database is created at `data/water.sqlite` on first run. The `data` directory is ignored by Git.

## Deploy on Vercel

The root `server.ts` is Vercel's Node server entry point, and `vercel.json` routes the clean `/` URL to the dashboard. On Vercel, the demo SQLite file is placed in the function's temporary `/tmp` directory so the app can start despite the read-only project filesystem. This storage is per-instance and temporary: simulation history and settings can reset when Vercel replaces an instance. Use a hosted database before relying on persistent history or real hardware control.

## Simulation

The server advances the model once per second. Configured use drains the upper tank; the pump transfers configured water from ground to upper storage. In automatic mode, the pump starts when the upper tank is at or below the low threshold, and stops at the target, on source depletion, or at destination capacity. Manual start is available only in manual mode. Commands are checked on the server for enabled pump, source water and destination capacity. Changing simulated levels and using the empty-source demo are available under Tank monitoring and Settings.

The rates and tank capacities are demonstration configuration, not physical project specifications. Consumption and pump movement are simplified constant rates. History is kept in SQLite; CSV export includes up to 2,000 recent activity events.

## Data and migrations

`src/database.js` creates `settings`, `readings`, `events`, and `schema_migrations` tables idempotently on startup. The initial schema version is recorded as version 1. Settings and event/readings timestamps use ISO 8601 UTC strings. A future schema change should add a numbered migration and preserve existing history.

## API

All routes are served by the same local Node process:

| Method | Path | Purpose |
| --- | --- | --- |
| GET | `/api/state` | Current simulation state and dashboard history |
| GET | `/api/readings?limit=240` | Persisted tank readings |
| GET | `/api/events?limit=80` | Timestamped activity |
| GET | `/api/report.csv` | Download recent event history |
| POST | `/api/settings` | Validate and save capacities, thresholds and model configuration |
| POST | `/api/control` | Request `{"mode":"manual"}`, `{"mode":"automatic"}`, `{"pump":true}`, or `{"pump":false}` |
| POST | `/api/level` | Set simulation tank level, e.g. `{"tank":"ground","level":0}` |
| POST | `/api/reset` | Reset levels; `{"demo":true}` loads empty-source safety case |

Rejected requests return a JSON `error` and a 4xx status. Pump command confirmation is handled in the UI; server validation remains authoritative.

## Hardware electronics and Arduino integration

The `hardware/arduino/WaterManagementController/WaterManagementController.ino` file contains a board-neutral Arduino sketch scaffold for the dual-tank state machine. Its hardware hooks intentionally report unavailable and the pump path is disabled until the actual sensor drivers, wiring, pump topology, and fail-safe output behavior are implemented and reviewed. It does not assume a sensor type, pinout, tank capacity, or transport protocol.

The `hardware/esp32/SmartWaterController.ino` file is the ESP32 sketch supplied for this project and is kept as a firmware source file in this repository. It is not exposed through the dashboard website. That sketch assumes an ESP32 DevKit V1, two HC-SR04 sensors, a SIM800L on UART2, an I2C LCD, and an active-low relay on its documented pin map. Those assumptions come from the supplied source and must be checked against the real build before wiring or powering hardware. In particular, confirm the relay polarity and pump topology, use suitable level shifting for sensor/module signals, replace the Wi-Fi and phone placeholders locally, and do not expose its unauthenticated local HTTP control endpoint to an untrusted network. The ESP32 sketch has not been bench-tested against the physical system.

`src/hardware.js` defines the website-side adapter boundary for controller status, tank readings and health, pump status and commands. The default web adapter reports disconnected and refuses reads/commands. Implement an HTTP or MQTT adapter only after obtaining the actual controller firmware protocol. Do not forward simulation readings as hardware data. Preserve physical safety circuitry. GSM/SMS delivery is not implemented; the interface reports that honestly.

## Verification

Run `npm start`, then use the dashboard pages to verify navigation and current state. For requested scenarios:

1. Switch to manual mode and start/stop the pump; observe confirmation and activity history.
2. Load the empty-source demo and attempt a manual start; the server rejects it.
3. Set the upper tank to its configured capacity; a start request is rejected.
4. Set upper level below threshold and use automatic mode; a filling start is recorded, then stops at target or source depletion.
5. Change capacities and flow settings; the next state response shows saved values.
6. Export CSV from Activity history or Water analytics.
7. Resize to a narrow viewport; sidebar collapses to the menu and cards stack.
8. Open Devices to confirm the controller remains disconnected.

## Security and scope

This demo is intended for local academic presentation. It has no user accounts, remote authentication, multi-home isolation or internet-facing security hardening. Do not expose it to a network or connect hardware without adding appropriate authentication, deployment controls and verified hardware safety integration. `.env.example` contains placeholders only.
