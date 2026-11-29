/*
 * MAIN HUB FIRMWARE (Standard 30-Pin ESP32)
 * Hosts Wi-Fi AP (192.168.4.1) & Priority-Locked WebSocket Dashboard:
 *   1 = Smoke Alarm (Highest Priority)
 *   3 = Glass Break
 *   2 = Baby Cry
 *   4 = Door Knock
 */

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ESPAsyncWebServer.h>

// ================= USER CONFIGURATION =================
const char* AP_SSID = "HomeAlert_Hub";
const char* AP_PASS = "12345678";
const uint8_t WIFI_CHANNEL = 1; // Must match Sensor Pod WIFI_CHANNEL
// ======================================================

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

typedef struct __attribute__((packed)) {
  uint8_t pod_id;
  uint8_t event_type;     // 0=Heartbeat, 1=Smoke, 2=Cry, 3=Glass, 4=Knock
  uint16_t peak_freq_hz;
  uint8_t intensity_db;
} AlertPacket;

const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Home Sound Alert Hub</title>
  <style>
    body { font-family: system-ui, sans-serif; background: #0f172a; color: #f8fafc; margin: 0; padding: 20px; text-align: center; }
    h1 { font-size: 1.5rem; margin-bottom: 20px; color: #38bdf8; }
    .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(260px, 1fr)); gap: 16px; max-width: 900px; margin: auto; }
    .card { background: #1e293b; border: 2px solid #334155; border-radius: 14px; padding: 20px; transition: 0.2s; }
    .card.online { border-color: #22c55e; }
    .card.alert-smoke { border-color: #ef4444; background: #7f1d1d; animation: flash 0.4s infinite alternate; }
    .card.alert-cry   { border-color: #f59e0b; background: #78350f; animation: flash 0.6s infinite alternate; }
    .card.alert-glass { border-color: #a855f7; background: #581c87; animation: flash 0.4s infinite alternate; }
    .card.alert-knock { border-color: #3b82f6; background: #1e3a8a; animation: flash 0.7s infinite alternate; }
    @keyframes flash { from { opacity: 1; } to { opacity: 0.65; } }
    .room { font-size: 1.25rem; font-weight: bold; margin-bottom: 8px; }
    .status { font-size: 1.1rem; font-weight: 600; margin: 12px 0; }
    .meta { font-size: 0.85rem; color: #94a3b8; }
    button { margin-top: 14px; padding: 8px 16px; border: none; border-radius: 8px; background: #334155; color: #fff; font-weight: 600; cursor: pointer; }
  </style>
</head>
<body>
  <h1>Home Sound Alert Dashboard</h1>
  <div class="grid" id="pods"></div>

  <script>
    const grid = document.getElementById('pods');
    const PRIORITY = { 1: 4, 3: 3, 2: 2, 4: 1, 0: 0 };
    const activePriority = {};

    function getOrCreateCard(id) {
      let card = document.getElementById(`pod-${id}`);
      if (!card) {
        activePriority[id] = 0;
        card = document.createElement('div');
        card.id = `pod-${id}`;
        card.className = 'card online';
        card.innerHTML = `
          <div class="room">Room Pod #${id}</div>
          <div class="status" id="ev-${id}">Monitoring...</div>
          <div class="meta" id="meta-${id}">Waiting for data...</div>
          <button onclick="ack(${id})">Dismiss Alert</button>
        `;
        grid.appendChild(card);
      }
      return card;
    }

    function ack(id) {
      activePriority[id] = 0;
      const card = document.getElementById(`pod-${id}`);
      const evText = document.getElementById(`ev-${id}`);
      if (card) {
        card.className = 'card online';
        evText.innerText = 'Monitoring...';
      }
    }

    function connectWS() {
      const ws = new WebSocket(`ws://${location.host}/ws`);
      ws.onclose = () => setTimeout(connectWS, 1000);

      ws.onmessage = (event) => {
        const data = JSON.parse(event.data);
        const card = getOrCreateCard(data.pod);
        const evText = document.getElementById(`ev-${data.pod}`);
        const meta = document.getElementById(`meta-${data.pod}`);

        meta.innerText = `Peak: ${data.freq} Hz | Level: ${data.level}%`;

        if (data.event === 0) {
          if ((activePriority[data.pod] || 0) === 0) {
            card.className = 'card online';
            evText.innerText = 'Monitoring...';
          }
          return;
        }

        const incomingPrio = PRIORITY[data.event] || 0;
        const currentPrio = activePriority[data.pod] || 0;

        if (incomingPrio >= currentPrio) {
          activePriority[data.pod] = incomingPrio;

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

void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len != sizeof(AlertPacket)) return;
  AlertPacket pkt;
  memcpy(&pkt, incomingData, sizeof(pkt));

  Serial.printf("RX Pod %d | Event: %d | Freq: %d Hz | Level: %d%%\n",
                pkt.pod_id, pkt.event_type, pkt.peak_freq_hz, pkt.intensity_db);

  char json[96];
  snprintf(json, sizeof(json), "{\"pod\":%d,\"event\":%d,\"freq\":%d,\"level\":%d}",
           pkt.pod_id, pkt.event_type, pkt.peak_freq_hz, pkt.intensity_db);
  ws.textAll(json);
}

void setup() {
  Serial.begin(115200);
  delay(500);

  WiFi.mode(WIFI_AP_STA);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  WiFi.softAP(AP_SSID, AP_PASS, WIFI_CHANNEL);

  Serial.print("Hub STA MAC Address (copy to Sensor Pod): ");
  Serial.println(WiFi.macAddress());
  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.softAPIP());

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Init Failed!");
    return;
  }
  esp_now_register_recv_cb(OnDataRecv);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send_P(200, "text/html", index_html);
  });

  ws.onEvent([](AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {});
  server.addHandler(&ws);
  server.begin();
}

void loop() {
  ws.cleanupClients();
}
