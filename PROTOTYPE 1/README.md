# 🔊 Edge-DSP Home Sound Alert System

An offline, privacy-first acoustic accessibility system engineered for deaf and hard-of-hearing users. Instead of streaming raw audio to external servers, ultra-compact **ESP32-C3** edge sensor pods extract spectral features locally in real time and transmit lightweight binary alert packets over **ESP-NOW** to a central **ESP32** Wi-Fi Access Point hub.

![Platform](https://img.shields.io/badge/Platform-ESP32--C3%20%7C%20ESP32-blue)
![Protocol](https://img.shields.io/badge/Wireless-ESP--NOW%20%2B%20WebSockets-green)
![Latency](https://img.shields.io/badge/Frame%20Latency-16%20ms-orange)
![Accuracy](https://img.shields.io/badge/Classification%20Accuracy-~75%25-brightgreen)

---

## ✨ Key Highlights

* **Fast Deterministic Response (`16 ms` Frames):** Processes `256-point` FFT windows directly off hardware I2S DMA buffers at `16 kHz`, catching short acoustic transients (glass breaks, door knocks) in milliseconds without cloud round-trip delays.
* **~75% Real-World Classification Accuracy:** Combines multi-band energy integration, **Spectral Centroid**, **Tonality**, and **ceiling-capped adaptive noise baselines (EMA)** to distinguish household sounds under ambient room/fan noise.
* **Color-Coded Priority Dashboard (`http://192.168.4.1`):** Real-time WebSocket UI with distinct visual alert states, mobile haptic vibration patterns, live **Online/Offline** pod watchdogs, and per-room timestamped event history.
* **100% Offline & Privacy-Preserving:** Zero raw audio leaves the sensor node—only 6-byte binary event packets (`pod_id`, `event_type`, `peak_freq_hz`, `intensity_db`) are transmitted over ESP-NOW.
* **Breadboard-Free Node Wiring:** Uses `GPIO 10` driven `OUTPUT + LOW` as a virtual `GND` for the INMP441 `L/R` channel pin, enabling direct point-to-point wiring.

---

## 🎨 Alert Classification & Dashboard Color Mapping

The central hub enforces a **priority-locked visual hierarchy** (`Smoke > Glass > Cry > Knock`) so critical safety alarms can never be overwritten by lower-priority sounds until dismissed:

| Priority | Sound Event | Acoustic Signature (`256-pt` FFT) | Dashboard Alert Color | Haptic Pattern |
| :--- | :--- | :--- | :--- | :--- |
| **1 (Highest)** | **Smoke / Fire Alarm** | High `ePiezo` (`1.8–4.2 kHz`), high `Tonality > 0.22`, locked pitch across `≥ 5` frames | 🔴 **Flashing Red** (`#ef4444`) | Triple long pulse |
| **2** | **Glass Break** | Broadband `eGlass` (`4.0–7.5 kHz`), `Centroid > 2500 Hz`, low `Tonality < 0.18`, `≥ 10` active high bins | 🟣 **Flashing Purple** (`#a855f7`) | Double short + long |
| **3** | **Baby Cry** | Elevated `eVocal` (`500–1625 Hz`), midrange `Centroid` (`1050–2650 Hz`), sustained `≥ 6` frames | 🟠 **Flashing Amber** (`#f59e0b`) | Dual 600 ms pulse |
| **4** | **Door Knock** | Low-frequency impulse `eLow` (`125–625 Hz`), `Centroid < 1550 Hz`, `≥ 2` knocks within `1.5 s` | 🔵 **Flashing Blue** (`#3b82f6`) | Triple 150 ms tap |
| **Idle / Watchdog** | **Monitoring / Offline** | Periodic staggered heartbeat every `~3.2 s` (`Offline` flag if silent `> 10 s`) | 🟢 **Green** (`#22c55e`) / ⚪ **Slate** (`#64748b`) | None |

---

## 🏗️ System Architecture

```text
┌───────────────────────────────────────┐         ┌───────────────────────────────────────┐
│        SENSOR POD (Per Room)          │         │            CENTRAL HUB                │
│     ESP32-C3 SuperMini + INMP441      │         │          30-Pin ESP32 (AP+STA)        │
│                                       │         │                                       │
│  1. I2S DMA Capture (16 kHz, 256 smp) │         │  1. ESP-NOW RX -> Lock-Free Queue     │
│  2. DC Offset Removal + Hamming Win   │ ESP-NOW │  2. WebSocket Server (Port 81)        │
│  3. 256-pt FFT -> Centroid & Tonality ├────────►│  3. Priority Lock & Watchdog Timer    │
│  4. Ceiling-Capped EMA Noise Floor    │ (6-Byte │  4. Live Dashboard (192.168.4.1:80)   │
│  5. Multi-Frame Classifier Gate       │ Packet) │     • Color-Coded Flashing Cards      │
└───────────────────────────────────────┘         │     • Per-Pod Timestamped History     │
                                                  └───────────────────────────────────────┘
