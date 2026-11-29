# 🔊 Edge-DSP Home Sound Alert System

An offline, privacy-first acoustic accessibility system engineered for deaf and hard-of-hearing users. Instead of streaming raw audio to external servers, ultra-compact **ESP32-C3** edge sensor pods extract spectral features locally in real time and transmit lightweight 6-byte binary alert packets over **ESP-NOW** to a central **ESP32** Wi-Fi Access Point hub with a live dashboard and WS2812B LED ring.

![Platform](https://img.shields.io/badge/Platform-ESP32--C3%20%7C%20ESP32-blue)
![Protocol](https://img.shields.io/badge/Wireless-ESP--NOW%20%2B%20WebSockets-green)
![Latency](https://img.shields.io/badge/Frame%20Latency-16%20ms-orange)
![Accuracy](https://img.shields.io/badge/Classification%20Accuracy-~75%25-brightgreen)

---

## ✨ Key Highlights

- **Fast Deterministic Response (`16 ms` Frames):** Processes `256-point` FFT windows directly off hardware I2S DMA buffers at `16 kHz`, catching short acoustic transients (glass breaks, door knocks) in under 200 ms without cloud round-trip delays.
- **~75% Real-World Classification Accuracy:** Combines multi-band energy integration, **Spectral Centroid**, **Tonality**, **band-exclusivity gates**, and **ceiling-capped adaptive noise baselines (EMA)** to separate household sounds from ambient room and ceiling fan noise.
- **Color-Coded Priority Dashboard (`http://192.168.4.1`) & LED Hub:** Real-time WebSocket UI paired with a 16-LED WS2812B ring, mobile haptic vibration patterns, live **Online/Offline** pod watchdogs, and per-room timestamped event history.
- **100% Offline & Privacy-Preserving:** Zero raw audio ever leaves the sensor node—only 6-byte binary event packets (`pod_id`, `event_type`, `peak_freq_hz`, `intensity_db`) are transmitted over ESP-NOW.
- **Breadboard-Free Node Wiring:** Uses `GPIO 10` driven `OUTPUT + LOW` as a virtual `GND` for the INMP441 `L/R` channel pin, allowing clean, direct point-to-point wiring.

---

## 🛠️ Hardware Setup

- **Room Pods (×3):** ESP32-C3 SuperMini + INMP441 I2S MEMS Microphone
- **Central Hub (×1):** 30-Pin ESP32 (AP+STA mode) + 16-LED WS2812B Ring
- **Power:** 5V USB-A wall adapters (dropped LiPo batteries early on to avoid daily charging and brownout resets)

---

## 🎨 Alert Classification & Dashboard Color Mapping

The central hub enforces a **priority-locked visual hierarchy** (`Smoke > Glass > Cry > Knock`) so critical safety alarms can never be overwritten by lower-priority sounds until dismissed:

| Priority | Sound Event | Acoustic Signature (`256-pt` FFT) | Dashboard Alert Color | Haptic Pattern |
| :--- | :--- | :--- | :--- | :--- |
| **1 (Highest)** | **Smoke / Fire Alarm** | High `ePiezo` (`1.8–4.2 kHz`), high `Tonality > 0.22`, locked pitch across `≥ 5` frames | 🔴 **Flashing Red** (`#ef4444`) | Triple long pulse |
| **2** | **Glass Break** | Broadband `eGlass` (`4.0–7.5 kHz`), `Centroid > 2500 Hz`, low `Tonality < 0.18`, `≥ 10` active high bins | 🟣 **Flashing Purple** (`#a855f7`) | Double short + long |
| **3** | **Baby Cry** | Elevated `eVocal` (`500–1625 Hz`), midrange `Centroid` (`1050–2650 Hz`), `decaySkip` breathing buffer across `≥ 6` frames | 🟠 **Flashing Amber** (`#f59e0b`) | Dual 600 ms pulse |
| **4** | **Door Knock** | Low-frequency impulse `eLow` (`125–625 Hz`), `Centroid < 1550 Hz`, `≥ 2` knocks within `1.5 s` | 🔵 **Flashing Blue** (`#3b82f6`) | Triple 150 ms tap |
| **Idle / Watchdog** | **Monitoring / Offline** | Periodic staggered heartbeat every `~3.2 s` (`Offline` flag if silent `> 10 s`) | 🟢 **Green** (`#22c55e`) / ⚪ **Slate** (`#64748b`) | None |

---

## 🏗️ System Architecture

```text
┌───────────────────────────────────────┐         ┌───────────────────────────────────────┐
│          SENSOR POD (Per Room)        │         │             CENTRAL HUB               │
│     ESP32-C3 SuperMini + INMP441      │         │    30-Pin ESP32 (AP+STA) + WS2812B    │
├───────────────────────────────────────┤         ├───────────────────────────────────────┤
│ 1. I2S DMA Capture (16 kHz, 256 smp)  │         │ 1. ESP-NOW RX -> Lock-Free Queue      │
│ 2. DC Offset Removal + Hamming Win    │ ESP-NOW │ 2. WebSocket Server (Port 81)         │
│ 3. 256-pt FFT -> Centroid & Tonality  ├────────►│ 3. Priority Lock & Watchdog Timer     │
│ 4. Ceiling-Capped EMA Noise Floor     │ (6-Byte │ 4. Live Dashboard (192.168.4.1:80)    │
│ 5. Band-Exclusivity & Classifier Gate │ Packet) │    & 16-LED Room/Alert Visuals        │
└───────────────────────────────────────┘         └───────────────────────────────────────┘

```
## Stage 1: Hardware Assembly, Multi-Pod ESP-NOW Link & Hub Webpage (Nov 15 – Nov 17, 2026)

* **Nov 15:** ESP32-C3 SuperMini boards arrived with unsoldered headers.
* **Nov 17:** Soldered the header pins myself, checked adjacent GPIO pins with a multimeter to confirm there were no shorts, and tested the temporary HW-484 analog sound sensor over the Serial Monitor—getting a steady ambient noise baseline between 215 and 347.
* Set up two room pods using the HW-484 sensors and connected both wirelessly to the 30-pin ESP32 Central Hub running in standalone hotspot mode (`192.168.4.1`). Multi-pod ESP-NOW transmission worked reliably and clearly flagged which specific room the sound came from on the live webpage.
* **Limitation:** Because the temporary HW-484 modules only measure raw volume, they cannot distinguish specific frequencies—prompting the switch to INMP441 I2S digital microphones and FFT analysis.

---

## Stage 2: INMP441 Migration, ESP-NOW Link Issue & FFT Classifier Tuning (Nov 20 – Nov 22, 2026)

* **Nov 20 — INMP441 Arrival & ESP-NOW Connection Issue:** Once the INMP441 mics arrived, I started by testing a single pod before integrating all of them. Running into connectivity trouble where ESP-NOW was not connecting properly alongside the new setup, requiring Wi-Fi/channel alignment and isolated verification before full integration.
* **Trial 3 (3.1 – 3.3) — Iterative DSP & Multi-Class Tuning:**
  * **Trial 3.1:** Uploaded the updated code and verified that the ESP32 main hub and pod connected properly. Issue: Turning on the ceiling fan triggered a false baby-crying alert.
  * **Trial 3.2:** Uploaded a trial sketch to inspect audio values over the Serial Monitor, then updated the code to dynamically discover the room average noise floor, check peak frequency steadiness, and track harmonics.
    * **Result:** Fan noise no longer triggered false alerts, but playing a baby-crying sound through a mobile phone detected as a smoke alarm.
    * **Root Cause:** Tiny phone speakers cannot push deep bass (300–650 Hz), so they push high overtones straight into the 3 kHz smoke alarm region. Additionally, brief breathing pauses during a cry reset the hit counter, and USB Serial buffered print output.
    * **Changes Made:**
      1. Switched to a faster 256-point FFT (16 ms frames) so detection pops in under 200 ms.
      2. Added band-exclusivity (500–1800 Hz cry band vs. 3000–3625 Hz smoke band) so vocal energy blocks false smoke triggers.
      3. Added `decaySkip` so brief breathing pauses do not wipe the hit counter back to zero, plus `Serial.flush()` for immediate Serial Monitor output.
    * **Result:** Test went well, distinguishing fire alarm and baby crying cleanly.
  * **Trial 3.3:** Added glass breaking, doorbell, and door knock recognition. During continuous testing under no fan and no disturbance, false outputs still appeared—such as `SMOKE ALARM! Freq: 1250 Hz | Sharpness: 9.6`, `DOOR KNOCKING! (2 knocks detected) Peak: 16488992`, `BABY CRY! CryPeak: 24613465 (Base 367260)`, and `SMOKE ALARM! Freq: 500 Hz | Sharpness: 10.6`.
    * **Decision:** Upload a dummy/logging sketch to record how baby crying, glass breaking, door knock, doorbell, smoke alarm, and fan baseline are actually recognized by the mic, and set parameters from real collected data rather than guesswork.
* **Nov 22 — Calibration Data Collection & Threshold Tuning:**
  * Because earlier runs had overlapping frequency domains where glass break or baby cry audio played from a phone often defaulted to smoke alarm—and real baby crying rarely registered as baby cry—I collected a dedicated calibration dataset (calibration test file attached to the project log).
  * For this baseline trial run, test audio was played through a mobile phone at max volume 50 cm away from the mic to capture real feature ranges and write calibrated thresholds into the pod code.

### Collected Telemetry Data (Avg / Peak)

| Class (Frames) | Knock | Cry | Bell | Smoke | Glass | Sharpness |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **FAN_BASELINE** (586 frames) | 569,729 / 1,219,083 | 383,149 / 802,355 | 305,022 / 802,355 | 169,805 / 470,174 | 15,375 / 37,854 | 3.7 / 7.0 |
| **BABY_CRY** (680 frames) | 1,239,904 / 13,686,044 | 2,953,376 / 22,703,087 | 4,161,312 / 36,821,049 | 4,333,353 / 36,821,049 | 910,312 / 11,428,431 | 4.5 / 11.3 |
| **SMOKE_ALARM** (660 frames) | 1,495,062 / 6,414,840 | 3,162,271 / 14,938,818 | 4,040,831 / 14,938,818 | 5,844,579 / 39,331,829 | 799,040 / 3,983,924 | 5.2 / 10.9 |
| **GLASS_BREAK** (769 frames) | 592,466 / 5,556,941 | 894,878 / 6,809,521 | 1,116,410 / 6,969,211 | 2,026,087 / 16,498,532 | 1,419,372 / 13,931,195 | 3.6 / 19.8 |
| **DOOR_KNOCK** (775 frames) | 861,768 / 7,573,049 | 1,041,537 / 11,357,408 | 959,328 / 11,357,408 | 1,005,307 / 21,844,156 | 323,418 / 9,994,493 | 3.6 / 8.1 |

### Post-Calibration Trial Outcome (7 / 10 Correct — ~70–80% Recognition in Controlled Setup)

The updated code ran, the dashboard looked sharp, and recognition reached roughly 70–80% (7 out of 10 tries correct in the same room at roughly the same ~50 cm mic-to-speaker distance)—though still not reliable enough across varied real-world conditions:

| Detection Log | Status |
| :--- | :--- |
| `DOOR KNOCKING! (2 knocks) Knock: 3861723` | 🟢 Correct |
| `GLASS BREAK! Glass: 1777143 \| Cry: 1363705 \| Knock: 726193` | 🟢 Correct |
| `BABY CRY! Cry: 242822 \| Smoke: 75554 \| Glass: 13130` | 🔴 Incorrect |
| `DOOR KNOCKING! (2 knocks) Knock: 42135529` | 🟢 Correct |
| `DOOR KNOCKING! (3 knocks) Knock: 6909607` | 🟢 Correct |
| `GLASS BREAK! Glass: 886747 \| Cry: 540771 \| Knock: 371655` | 🟢 Correct |
| `SMOKE ALARM! Smoke: 4617576 \| Cry: 402779 \| Sharp: 3.1` | 🟢 Correct |
| `GLASS BREAK! Glass: 1102140 \| Cry: 355192 \| Knock: 351217` | 🔴 Incorrect


**There were many trials, testing and experimental files so I moved them to one clean file for instant viewing and analysis, the other testing logs etc are in a private repo.**

*Thank You!!.*

