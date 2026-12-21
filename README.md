# Smart Home Logging, Monitoring, and Remote Control Using ESP32 (ESP-IDF + FreeRTOS)

**Course:** BCA152 Microcontrollers, Mindanao State University – Iligan Institute of Technology (MSU-IIT), College of Computer Studies
**Project:** Project No. 3 (100 points)
**Section:** BCA186

### Group Members

| Member | Role | Main contributions |
|---|---|---|
| Rabbah Alawi | Project Lead / Firmware Developer | ESP-IDF code, FreeRTOS tasks, sensors, Wi-Fi, servo |
| Gazawe Casim | Hardware and Wiring Lead | Wiring the four nodes, pin tables, checking voltages, power supply |
| Abdul Haq Suba | MQTT and Integration Lead | EMQX broker, MQTTX tests, command validation, fault-recovery tests |

---

## Project Overview

This project is a four-node Internet of Things (IoT) system for a model smart home. Each room (kitchen, bathroom, bedroom, living room) has its own ESP32 board with a temperature and humidity sensor, a motion sensor, and a light sensor. Every node reads its sensors about once per second and uploads timestamped, room-tagged records over Wi-Fi to a cloud service. A single Grafana dashboard shows all four rooms.

The living-room node also simulates a main-door lock with a servo motor. A command sent from an MQTT client on a computer reaches the node through a cloud MQTT broker. The node checks the command, moves the servo to "unlocked", waits five seconds, and returns it to "locked" without interrupting sensor logging.

The firmware is written in C with the native Espressif IoT Development Framework (ESP-IDF 5.3.1) and its FreeRTOS kernel, built with PlatformIO in VS Code. The Arduino framework is not used.

> **Safety note:** The servo is a demonstration of remote actuation. It is not a security-rated lock and must not be connected to a real entrance.

## Features

- Four independent physical nodes, one ESP32 per room, built from one firmware codebase with a per-room build environment.
- Sensors read every second: DHT11 (temperature, humidity), PIR (motion), digital LDR module (light or dark).
- Rejected DHT11 reads (timeout, checksum, or out-of-range) are counted and logged, never uploaded as measurements.
- Separate FreeRTOS tasks for sensing, uploading, and door control, joined by queues.
- Timestamps from SNTP. No record is created before the clock is valid.
- Records uploaded over HTTPS with certificate verification, in batches, with retry.
- Wi-Fi reconnection with exponential backoff, and automatic MQTT reconnect and re-subscribe.
- MQTT over TLS (port 8883) with username and password, and strict topic and payload validation.
- Non-blocking MQTT handler: the servo moves in its own task.
- Grafana dashboard with five panels, a room legend, units, value mappings, a time-range picker, and a temperature alert.
- Secrets kept out of Git (`secrets.h` is ignored, `secrets.h.example` is provided).

## Learning Objectives

1. Interface digital sensors (single-wire DHT11, PIR, LDR module) and an SG90 servo (PWM) with ESP32 GPIOs, respecting 3.3 V logic.
2. Write modular native ESP-IDF firmware using `app_main`, the event loop, and FreeRTOS tasks, queues, event groups, and critical sections.
3. Send time-series data to a cloud service over authenticated, TLS-verified HTTP.
4. Control an actuator remotely through MQTT with input validation and reconnection.
5. Build a monitoring dashboard and alert in Grafana.
6. Test, document, and version-control an embedded system (Git and GitHub).

## System Architecture

```mermaid
flowchart LR
  subgraph Nodes
    K[Kitchen ESP32]
    B[Bathroom ESP32]
    BR[Bedroom ESP32-S3]
    L[Living room ESP32 and SG90]
  end
  K & B & BR & L -->|HTTPS, Influx line protocol| G[Grafana Cloud metrics]
  G --> D[Grafana dashboard and alert]
  M[MQTTX on a PC] -->|mqtts 8883, topic cmd| E[EMQX Cloud broker]
  E -->|cmd| L
  L -->|status| E
```

**Path A, monitoring:** sensors → ESP32 → Wi-Fi → HTTPS → Grafana Cloud → dashboard.
**Path B, control:** MQTTX → EMQX broker → living-room ESP32 → validation → servo.

### Cloud services

| Service | Role |
|---|---|
| Grafana Cloud (metrics endpoint that accepts Influx line protocol) | Stores and displays the room data, runs the alert |
| EMQX Cloud Serverless | MQTT broker for the door command and status messages |
| MQTTX (desktop app) | MQTT control client used to publish `UNLOCK` and `LOCK` |

### Data schema

Each record is one line of Influx line protocol:

```
home_env,room=<room>,device=<device>,chip=<chip> temperature=<C>,humidity=<%>,motion=<0|1>i,dark=<0|1>i,rssi=<dBm>i <timestamp>
```

| Item | Name | Type | Meaning |
|---|---|---|---|
| Measurement | `home_env` | – | All environment data |
| Tag | `room` | string | `kitchen`, `bathroom`, `bedroom`, `livingroom` |
| Tag | `device` | string | `esp32-<room>` |
| Tag | `chip` | string | `esp32` or `esp32s3` |
| Field | `temperature` | float | °C (omitted when the DHT11 read was rejected) |
| Field | `humidity` | float | % relative humidity (omitted when rejected) |
| Field | `motion` | int | 1 = detected, 0 = not detected |
| Field | `dark` | int | 1 = dark, 0 = bright (digital threshold) |
| Field | `rssi` | int | Wi-Fi signal strength in dBm |

In Grafana Cloud each field becomes its own series, for example `home_env_temperature{room="kitchen"}`.

## FreeRTOS Architecture

Every node runs the same two tasks. The living-room node adds a third task and the MQTT client.

```mermaid
flowchart LR
  S[sensor_task] -->|record queue| U[upload_task]
  U -->|HTTPS| C[Grafana Cloud]
  W[Wi-Fi events] -->|event group bit| U
  Q[MQTT event handler] -->|command queue| Dt[door_task]
  Dt --> SV[Servo PWM]
```

| Task | Runs on | Priority | Stack | Period or trigger |
|---|---|---|---|---|
| `sensor` | Core 1 | 5 | 4096 B | 1000 ms using `vTaskDelayUntil` |
| `upload` | Any core | 4 | 12288 B | Blocks on the record queue, 1 s timeout |
| `door` (living room only) | Any core | 4 | 3072 B | Blocks on the command queue, 5 s hold timeout |
| `app_main` | Core 0 | system | 4096 B | Starts everything and returns |
| Wi-Fi, MQTT, event loop, esp_timer | – | ESP-IDF system tasks | – | Event driven |

**Why these choices**
- The sensor task has the highest priority because the DHT11 read is timing-sensitive. It is pinned to core 1, away from the Wi-Fi stack on core 0.
- HTTPS and TLS need a large stack, so the upload task has the biggest stack.
- The door task is separate so that the servo movement and delay never block sensing or the MQTT handler.

## Hardware / Simulated Components

All hardware is physical. **No simulation is used** (see the Wokwi section).

| Room | Board | PlatformIO env |
|---|---|---|
| Kitchen | ESP-WROOM-32 (ESP32 Dev Module) | `kitchen` |
| Bathroom | ESP-WROOM-32 | `bathroom` |
| Bedroom | ESP32-S3-N16R8 (DevKitC-1 style) | `bedroom` |
| Living room | ESP-WROOM-32 | `livingroom` |

| Component | Qty | Function |
|---|---|---|
| ESP-WROOM-32 | 3 | Kitchen, bathroom, living-room nodes |
| ESP32-S3-N16R8 | 1 | Bedroom node |
| DHT11, 3-pin module | 4 | Temperature and humidity (module has a pull-up) |
| PIR motion sensor | 4 | Motion, digital output |
| Digital LDR light module | 4 | Light or dark, digital output (DO), threshold set by a potentiometer |
| SG90 servo | 1 | Simulated door lock (living room) |
| Breadboards, jumper wires, USB cables, 5 V supplies | – | Prototyping and power |

## Pin Configuration

The same pins are used on all four boards. They exist on both chips and avoid flash, PSRAM, strapping, USB, and UART0 pins.

| Component | Component pin | ESP32 pin | Type |
|---|---|---|---|
| DHT11 | + | 3V3 | Power 3.3 V |
| DHT11 | OUT / S | **GPIO 4** | Signal, single-wire data |
| DHT11 | − | GND | Ground |
| PIR | VCC | VIN (classic) or 5V (S3) | Power 5 V |
| PIR | OUT | **GPIO 13** | Signal, 3.3 V output |
| PIR | GND | GND | Ground |
| LDR module | VCC | 3V3 | Power 3.3 V |
| LDR module | DO | **GPIO 16** | Signal |
| LDR module | AO | not connected | Not used |
| LDR module | GND | GND | Ground |
| SG90 (living room only) | Red | VIN (5 V) | Power 5 V |
| SG90 (living room only) | Brown | GND | Ground |
| SG90 (living room only) | Orange | **GPIO 18** | PWM signal |

**Pins deliberately avoided**

| Board | Avoided | Reason |
|---|---|---|
| ESP32 classic | 6–11 | Flash chip |
| ESP32 classic | 0, 2, 5, 12, 15 | Strapping pins |
| ESP32 classic | 1, 3 | UART0 (log) |
| ESP32 classic | 14 | Outputs a signal at boot |
| ESP32 classic | 34–39 | Input only |
| ESP32-S3 N16R8 | 26–32, 35–37 | Flash and octal PSRAM |
| ESP32-S3 N16R8 | 0, 3, 45, 46 | Strapping pins |
| ESP32-S3 N16R8 | 19, 20, 43, 44 | USB and UART0 |

**Electrical notes**
- ESP32 GPIOs are not 5 V tolerant. The PIR output was checked to be 3.3 V.
- The servo is powered from the 5 V pin, never from 3V3, with a common ground. The living-room board uses a 5 V supply of 1 A or more.

## Task Design

### sensor_task (`main.c`)
Every second: reads the PIR and LDR pins, reads the DHT11 at most once every 2 s (`DHT11_MIN_INTERVAL_MS`), adds the Wi-Fi RSSI and a UTC timestamp, and sends one `sensor_record_t` to the record queue. A rejected DHT11 read is counted (`rejected_dht`) and the record is sent without temperature and humidity. If the clock is not yet synchronized, the record is not queued.

### upload_task (`main.c`)
Takes records from the queue and formats them as Influx line protocol. When 5 records are waiting (`UPLOAD_BATCH_SIZE`) or the oldest has waited 10 s (`UPLOAD_MAX_WAIT_MS`), it sends them in one HTTPS request. If Wi-Fi is down or the server fails, it keeps the batch and retries every 3 s. If the 4096-byte buffer fills, it drops the oldest batch and counts the loss.

### door_task (`door_control.c`, living room)
Waits on the command queue. On `UNLOCK` it moves the servo to 110°, publishes `UNLOCKED`, waits 5 s with no command, then returns to 20° and publishes `LOCKED`. The PWM is stopped after each move to prevent jitter.

### MQTT handler (`mqtt_service.c`, living room)
Runs in the MQTT client task. It only validates the message and posts a command to the queue, with no delays or servo movement.

### Wi-Fi manager (`wifi_manager.c`)
Starts Wi-Fi, reconnects with exponential backoff (1, 2, 4, 8, 16, then 30 s), starts SNTP once after the first IP address, and reports connection state through an event group bit.

## Inter-Task Communication

| Mechanism | From → To | Details |
|---|---|---|
| Queue `s_record_queue` | `sensor_task` → `upload_task` | 30 items of `sensor_record_t`. A full queue drops the new record and counts it. |
| Queue `s_cmd_queue` | MQTT handler → `door_task` | 4 items of `door_cmd_t`. Sent with timeout 0, so the handler never blocks. |
| Event group | Wi-Fi events → tasks | Bit `WIFI_CONNECTED_BIT`, set on `GOT_IP`, cleared on disconnect. |
| `esp_timer` (one-shot) | Wi-Fi event handler → reconnect | Implements the backoff delay without blocking the event loop. |
| Critical section (`portMUX_TYPE`) | `sensor_task` | Disables interrupts on the core for the ~5 ms DHT11 bit-timing window. |
| Volatile counters | tasks → logs | `s_dropped_records`, `s_invalid_dht_reads`. |

## State Machine

### Door lock

```mermaid
stateDiagram-v2
    [*] --> LOCKED : door task starts, servo to 20 deg
    LOCKED --> UNLOCKED : UNLOCK accepted, servo to 110 deg
    UNLOCKED --> UNLOCKED : UNLOCK again, hold timer restarts
    UNLOCKED --> LOCKED : LOCK accepted
    UNLOCKED --> LOCKED : 5 s hold time over
    LOCKED --> LOCKED : LOCK ignored, already locked
```

### Wi-Fi connection

```mermaid
stateDiagram-v2
    [*] --> Connecting : esp_wifi_start
    Connecting --> Connected : got IP address
    Connecting --> Backoff : disconnected
    Connected --> Backoff : disconnected
    Backoff --> Connecting : esp_timer expires
```

### MQTT command validation

```mermaid
flowchart TD
  A[Message received] --> B{Single complete message?}
  B -- no --> X[Ignore, log reason]
  B -- yes --> C{Topic equals cmd topic?}
  C -- no --> X
  C -- yes --> D{Payload 1 to 15 bytes?}
  D -- no --> X
  D -- yes --> E{UNLOCK or LOCK exact match?}
  E -- no --> X
  E -- yes --> F[Post to door queue]
```

## Repository Structure

```
smart-home-node/
├── platformio.ini          build settings, one environment per room
├── partitions.csv          flash layout with a 3 MB app slot
├── sdkconfig.defaults      ESP-IDF settings
├── CMakeLists.txt          generated by PlatformIO
├── .gitignore
├── README.md
├── docs/
│   ├── grafana_dashboard.json   dashboard export
│   ├── images/                  dashboard, MQTTX, and hardware photos
│   ├── logs/                    serial logs and analysis output
│   └── wiring/                  wiring diagrams
└── src/
    ├── CMakeLists.txt      source list and required components
    ├── app_config.h        pins, timings, node identity
    ├── secrets.h.example   placeholder credentials (copy to secrets.h)
    ├── main.c              app_main, sensor_task, upload_task
    ├── sensors.c / .h      DHT11, PIR, LDR drivers
    ├── wifi_manager.c / .h Wi-Fi, backoff reconnect, SNTP
    ├── influx_client.c / .h  line-protocol formatting and HTTPS upload
    ├── door_control.c / .h servo PWM and door task
    └── mqtt_service.c / .h MQTT client and command validation
```

`src/secrets.h` is created locally and is **not** in the repository.

## Getting Started

### Requirements
- Visual Studio Code with the PlatformIO IDE extension
- Python and Git
- USB data cables, a 2.4 GHz Wi-Fi network (or phone hotspot) with Internet
- Accounts: Grafana Cloud and EMQX Cloud (Serverless)

### 1. Clone
```
git clone https://github.com/rabbahalawi/smart-home-node.git
cd smart-home-node
```

### 2. Grafana Cloud
1. Create a stack and open the Cloud Portal.
2. Take the **Prometheus** host and your **instance ID** (the user name) from the Prometheus details page. The public host looks like `prometheus-prod-XX-prod-REGION.grafana.net`. Do not use the `internal` host.
3. Create a Cloud Access Policy with only the `metrics:write` scope and copy its token.
4. Test it:
   ```
   curl.exe -i -X POST -H "Authorization: Bearer INSTANCEID:TOKEN" -H "Content-Type: text/plain" "https://HOST/api/v1/push/influx/write" -d "test,room=pctest value=1"
   ```
   A `204` reply means it works.

### 3. EMQX Cloud
1. Create a Serverless deployment and note the address and TLS port `8883`.
2. Under authentication, create two users: one for the ESP32 and one for the control client.

### 4. Configure the secrets
```
copy src\secrets.h.example src\secrets.h
```
Edit `src/secrets.h`: Wi-Fi name and password, the Grafana URL, instance ID and token, and the MQTT address, user, password, a unique client ID, and a unique topic base. Never commit this file.

## Building the Project

Each room has its own environment. Plug in one board at a time.

| Room | Build | Upload | Monitor |
|---|---|---|---|
| Kitchen | `pio run -e kitchen` | `pio run -e kitchen -t upload` | `pio device monitor -e kitchen` |
| Bathroom | `pio run -e bathroom` | `pio run -e bathroom -t upload` | `pio device monitor -e bathroom` |
| Bedroom (S3) | `pio run -e bedroom` | `pio run -e bedroom -t upload` | `pio device monitor -e bedroom` |
| Living room | `pio run -e livingroom` | `pio run -e livingroom -t upload` | `pio device monitor -e livingroom` |

Notes: if the upload hangs on `Connecting....`, hold the **BOOT** button. For the S3 board, use the USB port marked UART or COM. Use `--upload-port COMx` when several boards are connected. Exit the monitor with Ctrl+C.

### Expected start-up log
```
=== Smart Home Node: kitchen (esp32-kitchen) ===
sensors: GPIO ready: DHT11=4 PIR=13 LDR=16
wifi: Wi-Fi CONNECTED. IP: ...
main: T=.. C  H=.. %  motion=..  dark=..
main: Uploaded 5 records (... bytes) | dropped=0 rejected_dht=..
```

### MQTT control (living room)
Control topics use a unique base, here written as `<base>`:

| Topic | Direction | Payload |
|---|---|---|
| `<base>/cmd` | client → ESP32 | `UNLOCK` or `LOCK` (exact, upper case). Publish with Retain **off**. |
| `<base>/status` | ESP32 → client | `ONLINE`, `UNLOCKED`, `LOCKED`, `OFFLINE` (retained) |

## Running the Wokwi Simulation

**Not applicable.** This project requires physical ESP32 hardware, and the assignment states that a simulation does not meet the requirements. The system was developed and tested only on the four boards listed above.

## Unit Testing

**Status: no automated unit tests have been written yet.** The system was verified with hardware functional tests (next sections). The code is split into modules so that pure functions can be tested later without hardware:

| Function | Planned test |
|---|---|
| `influx_format_record` | Valid record, rejected DHT11 record (no temperature or humidity), buffer too small returns 0 |
| MQTT payload validation | `UNLOCK`, `LOCK`, `unlock`, `OPEN`, too long, empty, trailing newline |
| `dht11_read` checksum logic | Good frame, bad checksum, out-of-range value |

Suggested tool: Unity through `pio test`.

## Static Code Analysis

The firmware was analyzed with cppcheck through PlatformIO:

```
pio check -e livingroom
pio check -e kitchen
pio check -e bedroom
```

**First run (`livingroom`):** 16 findings, all `low` severity, category `style`, and all of type `unusedFunction`. There were no medium or high severity findings.

**Assessment:** All 16 are false positives. The reported functions (for example `door_control_init`, `wifi_manager_start`, `dht11_read`) are defined in one source file and called from another, which cppcheck's per-file analysis does not see. `app_main` is called by the ESP-IDF startup code, outside the project sources. Each function was confirmed to have a caller with a text search of `src/` (output saved in `docs/logs/static_analysis_usage.txt`), and the code runs correctly on the hardware.

**Action taken:** The `unusedFunction` check is suppressed in `platformio.ini` (`check_flags = cppcheck: --suppress=unusedFunction`).

**Second run (after the suppression):** ⏳ Pending. To be recorded for each environment.

## Functional Verification

Status key: ✅ done and observed, 🟡 partly verified, ⏳ pending.

| Test | Criterion | Status | Evidence |
|---|---|---|---|
| Node identification | Four boards appear under distinct room tags | ✅ | Dashboard legend shows bathroom, kitchen, livingroom, bedroom |
| Sensor operation | Each node gives temperature, humidity, motion, light; changes are reflected | 🟡 | Serial logs and dashboard show readings and changes. Per-node induced-change tests still to be recorded. |
| Data logging | Tagged, timestamped records from all four nodes | ✅ | All four rooms appear in the dashboard panels. Explore table view to be added. |
| Dashboard | Current and historical data for all rooms; alert fires | 🟡 | Five panels live for all rooms. Alert test pending. |
| Remote actuation | `UNLOCK` moves servo and it returns; invalid commands ignored | 🟡 partly verified | MQTTX screenshot, log, video |
| RTOS operation | Sensor lines continue while the servo moves | ✅ | Log excerpt |
| Fault recovery | Wi-Fi and MQTT interruption recovers without manual reset | 🟡 | Automatic Wi-Fi retry with backoff observed at boot. Deliberate Wi-Fi and MQTT interruption tests pending. |
| Reproducibility | Builds and flashes with the documented steps | ✅ | Clean clone built by following this README |

### Observed during development
- The living-room node boots into `app_main`, joins Wi-Fi (first attempt failed, the backoff retry succeeded), syncs the clock, validates the EMQX certificate, connects and subscribes over MQTT, and uploads batches of 5 records with `dropped=0`.
- The dashboard showed data from all four rooms (humidity and Wi-Fi signal panels).
- A DHT11 on one board timed out on every read before its wiring was corrected, which showed that rejected reads are counted and never uploaded.

### Command tests

| Payload | Topic | Expected | Result |
|---|---|---|---|
| `UNLOCK` | `<base>/cmd` | Servo to 110°, back to 20° after 5 s | ✅ Servo moved to unlocked, then returned about 5 s later. Log: `ACCEPTED command 'UNLOCK'`, `UNLOCK -> servo 110 deg`, `Hold time over -> auto-relock, servo 20 deg`. |
| `LOCK` | `<base>/cmd` | Servo to 20° at once | ✅ Servo returned to locked immediately. Log: `LOCK -> servo 20 deg`. |
| `OPEN` | `<base>/cmd` | Ignored, reason logged | ✅ No movement, because the door was already locked. Log: `LOCK received but door already locked`. |
| `unlock` | `<base>/cmd` | Ignored | ✅ Servo did not move. Log: `IGNORED: unsupported payload 'unlock'`. |
| `UNLOCK` | `<base>/cmd/extra` | Ignored, unexpected topic | ✅ Servo did not move. Log: `IGNORED: unexpected topic 'bca152/.../cmd/extra'`. |

### Dashboard
Single dashboard "Smart Home - Four Rooms": Temperature (°C), Humidity (%), Motion (0 = not detected, 1 = detected), Light (digital: 0 = bright, 1 = dark), and Wi-Fi signal (dBm). The legend uses `{{room}}`. Export: `docs/grafana_dashboard.json`. Alert: `home_env_temperature` above 30 °C for 1 minute, with an email contact point. Alert test result: ⏳ Pending.

![Dashboard](docs/dashboard.png)

## Engineering Decisions

| Decision | Reason |
|---|---|
| Same GPIOs on all boards | GPIO 4, 13, 16, 18 are valid on classic ESP32 and ESP32-S3 N16R8, so one codebase serves all nodes. |
| One build environment per room | `-DNODE_ID` sets the room name, device name, and tags without editing code. |
| Sensor task pinned to core 1 | The DHT11 timing window does not disturb the Wi-Fi stack on core 0. |
| Critical section for the DHT11 | Its bit timing is measured in microseconds. |
| Record queue between sensing and upload | A slow network cannot delay the one-second sensor schedule. |
| Batches of 5 records | Fewer TLS handshakes. Every record still carries its own timestamp. |
| Time sync before queuing records | Records always have real timestamps, and TLS certificates need a correct clock. |
| Command queue between MQTT and servo | The MQTT callback never blocks, so sensing continues during door movement. |
| Re-subscribe on every MQTT connect | The broker forgets subscriptions after a reconnect. |
| Retained status with a last-will message | Clients can see whether the door node is online. |
| Certificate bundle verification | Required TLS verification for HTTPS and MQTT. |
| Secrets in an ignored header | Credentials stay out of Git. |
| Grafana Cloud endpoint instead of InfluxDB | InfluxDB Cloud was unavailable during development. The same line-protocol records are accepted by Grafana Cloud. **Instructor approval:** pending confirmation. To use InfluxDB, set `USE_GRAFANA_CLOUD_BACKEND` to `0` in `secrets.h` and fill in the InfluxDB values. |
| EMQX Cloud instead of HiveMQ Cloud | HiveMQ's free Serverless plan is closed to new users. |
| MQTTX on a PC as the control client | The assignment allows a computer-based client. |
| DHT11 and digital LDR | Components on hand. The effects of using these instead of a DHT22 and an analog LDR are described under Limitations. |

## Limitations

- **Sensor accuracy:** the DHT11 is about ±2 °C and ±5 % RH with 1-unit resolution. Four sensors read up to about 25 % apart in humidity in one dashboard capture. Board heat raises the temperature reading.
- **Light sensing:** the digital LDR gives only bright or dark. Its threshold is set by a potentiometer on each module, and `LDR_DARK_LEVEL` is a single setting for all boards.
- **PIR behavior:** about 30–60 s warm-up after power-up, and the hold time depends on the module's potentiometers and jumper.
- **Wi-Fi:** weak signal (RSSI around −70 dBm on one board) caused slow connections. In one boot, DNS took about 60 s to work, delaying time sync and MQTT.
- **Data loss in long outages:** only about 30 records (queue) plus one 4096-byte batch are buffered. Longer outages drop the oldest data.
- **Cloud dependence:** the system needs Internet, the free quotas of Grafana Cloud and EMQX, and the Grafana trial or free plan to stay active.
- **Dashboard behavior:** Prometheus-style queries hold the last value for several minutes, so an offline node's line ends late.
- **Credentials in firmware:** the Wi-Fi password and tokens are compiled into the binary, so anyone with a board can read them from flash.
- **Door lock:** a demonstration servo only. No physical security.
- **DHT11 timing:** the read is bit-banged inside a critical section. It was verified only by the valid readings and low rejection counts seen on the tested nodes, and an occasional rejected read (a few per hundred) is expected with this sensor.

## Future Improvements

- Replace the DHT11 with a DHT22 or SHT31 for better accuracy, and add a real analog light level through an ADC1 pin.
- Provision Wi-Fi and per-node settings through NVS or a captive portal instead of compiling them in.
- Per-node `LDR_DARK_LEVEL` setting.
- Buffer records in flash during long outages.
- Add automated unit tests and continuous integration with `pio test` and `pio check`.
- Enable the task watchdog on all tasks and report free heap and stack high-water marks to the dashboard.
- Over-the-air firmware updates.
- Use MQTT client certificates or stricter per-topic access rules.
- Add a physical enclosure and a stable power supply for every node.
- Alert when a node stops reporting.

## References and Acknowledgments

- Espressif Systems, *ESP-IDF Programming Guide* (v5.3.1): https://docs.espressif.com/projects/esp-idf/
- Espressif, *ESP32-S3-DevKitC-1 User Guide*: https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/
- FreeRTOS documentation: https://www.freertos.org/
- PlatformIO documentation: https://docs.platformio.org/
- Grafana Cloud documentation, sending Influx line-protocol metrics: https://grafana.com/docs/grafana-cloud/
- EMQX Cloud documentation: https://docs.emqx.com/en/cloud/latest/
- MQTTX: https://mqttx.app
- MQTT specification: https://mqtt.org/
- Manufacturer datasheets for the components used: DHT11 temperature and humidity sensor, PIR motion sensor module (HC-SR501 type), digital LDR light sensor module (LM393 comparator type), and SG90 micro servo.
- Project specification: BCA152 Project No. 3, MSU-IIT, Asst. Prof. Paul Rodolf P. Castor, M.Sc.
- Project team: Rabbah Alawi, Gazawe Casim, and Abdul Haq Suba.
- AI assistance: Claude (Anthropic) was used to help plan the design, review the firmware, and draft documentation. All code was built, tested, and verified on the physical hardware by the project team.
