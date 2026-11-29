/*
 * HOME SOUND ALERT — MAIN HUB (Standard 30-Pin ESP32)
 * Wi-Fi AP: HomeAlert_Hub | Pass: 12345678 | Dashboard: http://192.168.4.1
 */

#include <esp_now.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>

const char* AP_SSID = "HomeAlert_Hub";
const char* AP_PASS = "12345678";
#define WIFI_CHANNEL 1

WebServer server(80);
WebSocketsServer webSocket = WebSocketsServer(81);

typedef struct __attribute__((packed)) {
  uint8_t pod_id;
  uint8_t event_type;     // 0=Heartbeat, 1=Smoke, 2=Cry, 3=Glass, 4=Knock
  uint16_t peak_freq_hz;
  uint8_t intensity_db;
} AlertPacket;

#define QUEUE_SIZE 32
AlertPacket pktQueue[QUEUE_SIZE];
volatile uint8_t qHead = 0;
volatile uint8_t qTail = 0;

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Home Sound Alert Hub</title>
  <style>
    body { font-family: system-ui, sans-serif; background: #0f172a; color: #f8fafc; margin: 0; padding: 20px; text-align: center; }
    h1 { font-size: 1.5rem; margin-bottom: 6px; color: #38bdf8; }
    .sub { font-size: 0.85rem; color: #94a3b8; margin-bottom: 20px; }
    .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(290px, 1fr)); gap: 16px; max-width: 1000px; margin: auto; }
    .card { background: #1e293b; border: 2px solid #334155; border-radius: 14px; padding: 18px; transition: 0.2s; text-align: left; }
    .card.online { border-color: #22c55e; }
    .card.offline { border-color: #64748b; opacity: 0.72; }
    .card.alert-smoke { border-color: #ef4444; background: #7f1d1d; animation: flash 0.4s infinite alternate; opacity: 1; }
    .card.alert-cry   { border-color: #f59e0b; background: #78350f; animation: flash 0.6s infinite alternate; opacity: 1; }
    .card.alert-glass { border-color: #a855f7; background: #581c87; animation: flash 0.4s infinite alternate; opacity: 1; }
    .card.alert-knock { border-color: #3b82f6; background: #1e3a8a; animation: flash 0.7s infinite alternate; opacity: 1; }
    @keyframes flash { from { opacity: 1; } to { opacity: 0.68; } }

    .header-row { display: flex; justify-content: space-between; align-items: center; margin-bottom: 8px; }
    .room { font-size: 1.2rem; font-weight: bold; }
    .badge { font-size: 0.75rem; font-weight: 700; padding: 3px 9px; border-radius: 999px; text-transform: uppercase; }
    .badge.on { background: #14532d; color: #4ade80; border: 1px solid #22c55e; }
    .badge.off { background: #334155; color: #cbd5e1; border: 1px solid #64748b; }

    .status { font-size: 1.15rem; font-weight: 700; margin: 10px 0 4px; text-align: center; }
    .meta { font-size: 0.82rem; color: #cbd5e1; text-align: center; margin-bottom: 12px; }

    .btn-row { display: flex; gap: 8px; margin-bottom: 12px; }
    button { flex: 1; padding: 8px 12px; border: none; border-radius: 8px; background: #334155; color: #fff; font-weight: 600; font-size: 0.82rem; cursor: pointer; }
    button:hover { background: #475569; }

    .hist-title { font-size: 0.78rem; font-weight: 700; text-transform: uppercase; color: #94a3b8; margin-bottom: 6px; letter-spacing: 0.04em; }
    .history { background: rgba(15, 23, 42, 0.65); border: 1px solid #334155; border-radius: 8px; padding: 8px; max-height: 135px; overflow-y: auto; font-size: 0.8rem; }
    .hist-item { display: flex; justify-content: space-between; padding: 4px 0; border-bottom: 1px solid rgba(51, 65, 85, 0.6); }
    .hist-item:last-child { border-bottom: none; }
    .hist-empty { color: #64748b; font-style: italic; text-align: center; padding: 6px 0; }
    .tag-1 { color: #fca5a5; font-weight: 700; }
    .tag-3 { color: #d8b4fe; font-weight: 700; }
    .tag-2 { color: #fcd34d; font-weight: 700; }
    .tag-4 { color: #93c5fd; font-weight: 700; }
  </style>
</head>
<body>
  <h1>Home Sound Alert Dashboard</h1>
  <div class="sub" id="hub-status">Connecting to Hub...</div>
  <div class="grid" id="pods"></div>

  <script>
    const grid = document.getElementById('pods');
    const hubStatus = document.getElementById('hub-status');
    const PRIORITY = { 1: 4, 3: 3, 2: 2, 4: 1, 0: 0 };
    const EVENT_NAMES = {
      1: 'Smoke / Fire Alarm',
      2: 'Baby Cry',
      3: 'Glass Break',
      4: 'Door Knock'
    };

    const activePriority = {};
    const lastSeen = {};
    const podHistory = {};

    function formatTime(dateObj) {
      return dateObj.toTimeString().split(' ')[0];
    }

    function getOrCreateCard(id) {
      let card = document.getElementById(`pod-${id}`);
      if (!card) {
        activePriority[id] = 0;
        lastSeen[id] = Date.now();
        podHistory[id] = [];

        card = document.createElement('div');
        card.id = `pod-${id}`;
        card.className = 'card online';
        card.innerHTML = `
          <div class="header-row">
            <div class="room">Room Pod #${id}</div>
            <span class="badge on" id="badge-${id}">Online</span>
          </div>
          <div class="status" id="ev-${id}">Monitoring...</div>
          <div class="meta" id="meta-${id}">Waiting for telemetry...</div>
          <div class="btn-row">
            <button onclick="ack(${id})">Dismiss Alert</button>
            <button onclick="clearHistory(${id})">Clear Log</button>
          </div>
          <div class="hist-title">Alert History</div>
          <div class="history" id="hist-${id}">
            <div class="hist-empty">No alerts recorded yet</div>
          </div>
        `;
        grid.appendChild(card);
      }
      return card;
    }

    function renderHistory(id) {
      const box = document.getElementById(`hist-${id}`);
      if (!box) return;
      const items = podHistory[id] || [];
      if (items.length === 0) {
        box.innerHTML = `<div class="hist-empty">No alerts recorded yet</div>`;
        return;
      }
      box.innerHTML = items.map(item => `
        <div class="hist-item">
          <span class="tag-${item.type}">${item.label}</span>
          <span>${item.freq} Hz · ${item.time}</span>
        </div>
      `).join('');
    }

    function addHistory(id, type, freq) {
      if (!podHistory[id]) podHistory[id] = [];
      podHistory[id].unshift({
        type: type,
        label: EVENT_NAMES[type] || 'Alert',
        freq: freq,
        time: formatTime(new Date())
      });
      if (podHistory[id].length > 25) podHistory[id].pop();
      renderHistory(id);
    }

    function clearHistory(id) {
      podHistory[id] = [];
      renderHistory(id);
    }

    function ack(id) {
      activePriority[id] = 0;
      const card = document.getElementById(`pod-${id}`);
      const evText = document.getElementById(`ev-${id}`);
      const isOnline = (Date.now() - (lastSeen[id] || 0)) <= 10000;
      if (card) {
        card.className = isOnline ? 'card online' : 'card offline';
        evText.innerText = isOnline ? 'Monitoring...' : 'Pod Offline';
      }
    }

    setInterval(() => {
      const now = Date.now();
      Object.keys(lastSeen).forEach(id => {
        const ageSec = Math.floor((now - lastSeen[id]) / 1000);
        const card = document.getElementById(`pod-${id}`);
        const badge = document.getElementById(`badge-${id}`);
        const evText = document.getElementById(`ev-${id}`);
        if (!card || !badge) return;

        if (ageSec > 10) {
          badge.className = 'badge off';
          badge.innerText = `Offline (${ageSec}s)`;
          if ((activePriority[id] || 0) === 0) {
            card.className = 'card offline';
            evText.innerText = 'Pod Offline';
          }
        } else {
          badge.className = 'badge on';
          badge.innerText = 'Online';
          if ((activePriority[id] || 0) === 0 && card.classList.contains('offline')) {
            card.className = 'card online';
            evText.innerText = 'Monitoring...';
          }
        }
      });
    }, 1500);

    function connectWS() {
      const ws = new WebSocket(`ws://${location.hostname}:81/`);
      ws.onopen = () => { hubStatus.innerText = 'Connected to Hub (Live)'; };
      ws.onclose = () => {
        hubStatus.innerText = 'Reconnecting to Hub...';
        setTimeout(connectWS, 1000);
      };

      ws.onmessage = (event) => {
        const data = JSON.parse(event.data);
        const id = data.pod;
        const card = getOrCreateCard(id);
        const evText = document.getElementById(`ev-${id}`);
        const meta = document.getElementById(`meta-${id}`);
        const badge = document.getElementById(`badge-${id}`);

        lastSeen[id] = Date.now();
        badge.className = 'badge on';
        badge.innerText = 'Online';

        meta.innerText = `Peak: ${data.freq} Hz | Level: ${data.level}% | Updated ${formatTime(new Date())}`;

        if (data.event === 0) {
          if ((activePriority[id] || 0) === 0) {
            card.className = 'card online';
            evText.innerText = 'Monitoring...';
          }
          return;
        }

        addHistory(id, data.event, data.freq);

        const incomingPrio = PRIORITY[data.event] || 0;
        const currentPrio = activePriority[id] || 0;

        if (incomingPrio >= currentPrio) {
          activePriority[id] = incomingPrio;

          if (data.event === 1) {
            card.className = 'card alert-smoke';
            evText.innerText = 'SMOKE / FIRE ALARM!';
            if (navigator.vibrate) navigator.vibrate([400, 150, 400, 150, 400]);
          } else if (data.event === 2) {
            card.className = 'card alert-cry';
            evText.innerText = 'BABY CRY DETECTED';
            if (navigator.vibrate) navigator.vibrate([600, 200, 600]);
          } else if (data.event === 3) {
            card.className = 'card alert-glass';
            evText.innerText = 'GLASS BREAK DETECTED!';
            if (navigator.vibrate) navigator.vibrate([200, 100, 200, 100, 500]);
          } else if (data.event === 4) {
            card.className = 'card alert-knock';
            evText.innerText = 'DOOR KNOCKING';
            if (navigator.vibrate) navigator.vibrate([150, 150, 150, 150, 150]);
          }
        }
      };
    }

    connectWS();
  </script>
</body>
</html>
)rawliteral";

void OnDataRecv(const esp_now_recv_info *info, const uint8_t *incomingData, int len) {
  if (len != sizeof(AlertPacket)) return;

  uint8_t nextHead = (qHead + 1) & (QUEUE_SIZE - 1);
  if (nextHead != qTail) {
    memcpy(&pktQueue[qHead], incomingData, sizeof(AlertPacket));
    __sync_synchronize();
    qHead = nextHead;
  }
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void setup() {
  Serial.begin(115200);
  delay(300);

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS, WIFI_CHANNEL);
  esp_wifi_set_ps(WIFI_PS_NONE);

  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.softAPIP());

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Init Failed!");
    return;
  }
  esp_now_register_recv_cb(OnDataRecv);

  server.on("/", handleRoot);
  server.begin();
  webSocket.begin();
}

void loop() {
  server.handleClient();
  webSocket.loop();

  while (qTail != qHead) {
    __sync_synchronize();
    AlertPacket pkt = pktQueue[qTail];
    qTail = (qTail + 1) & (QUEUE_SIZE - 1);

    Serial.printf("RX Pod %d | Event: %d | Freq: %d Hz | Level: %d%%\n",
                  pkt.pod_id, pkt.event_type, pkt.peak_freq_hz, pkt.intensity_db);

    char json[96];
    int len = snprintf(json, sizeof(json), "{\"pod\":%d,\"event\":%d,\"freq\":%d,\"level\":%d}",
                       pkt.pod_id, pkt.event_type, pkt.peak_freq_hz, pkt.intensity_db);
    webSocket.broadcastTXT(json, len);
  }
}
