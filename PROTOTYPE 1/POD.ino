/*
 * HOME SOUND ALERT — SENSOR POD (ESP32-C3 SuperMini + INMP441)
 * Wiring (Breadboard-Free):
 *   VDD -> 3.3V | GND -> GND | L/R -> GPIO 10 (Virtual GND)
 *   WS  -> GPIO 5 | SCK -> GPIO 6 | SD -> GPIO 7 | LED -> GPIO 8
 */

#include <esp_now.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <driver/i2s.h>
#include <arduinoFFT.h>

// ================= USER CONFIGURATION =================
#define POD_ID       1      // Set 1, 2, 3 per room
#define WIFI_CHANNEL 1      // Must match Main Hub
#define LED_PIN      8
#define LR_GND_PIN   10     // Virtual GND for INMP441 L/R pin

#define I2S_WS       5
#define I2S_SCK      6
#define I2S_SD       7
#define I2S_PORT     I2S_NUM_0

#define SAMPLE_RATE  16000
#define SAMPLES      256    // 16ms frame, 62.5 Hz per bin

// ================= ADAPTIVE BASELINE & THRESHOLDS =================
double baseTotal = 1500000.0;
double baseLow   = 500000.0;
double baseVocal = 350000.0;
double basePiezo = 200000.0;
double baseGlass = 30000.0;
bool baselineSeeded = false;

#define GATE_MULT    2.2
#define KNOCK_MULT   4.2
#define CRY_MULT     3.6
#define SMOKE_MULT   4.8
#define GLASS_MULT   7.5

#define FLOOR_LOW    380000.0
#define FLOOR_VOCAL  320000.0
#define FLOOR_PIEZO  280000.0
#define FLOOR_GLASS  140000.0

#define CAP_TOTAL    4500000.0
#define CAP_LOW      900000.0
#define CAP_VOCAL    600000.0
#define CAP_PIEZO    500000.0
#define CAP_GLASS    120000.0
// ==================================================================

double vReal[SAMPLES];
double vImag[SAMPLES];
ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, SAMPLES, SAMPLE_RATE);

typedef struct __attribute__((packed)) {
  uint8_t pod_id;
  uint8_t event_type;     // 0=Heartbeat, 1=Smoke, 2=Cry, 3=Glass, 4=Knock
  uint16_t peak_freq_hz;
  uint8_t intensity_db;
} AlertPacket;

uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

int smokeHits = 0;
int cryHits   = 0;
int glassHits = 0;
int decaySkip = 0;
uint16_t prevDomHz = 0;

int knockCount = 0;
unsigned long firstKnockTime = 0;
unsigned long lastKnockTime  = 0;

unsigned long lastHeartbeat = 0;
unsigned long lastAlertSent = 0;
unsigned long lastSmokeSent = 0;
unsigned long lastDiagPrint = 0;
unsigned long ledOffTime    = 0;
uint8_t lastEventSent       = 0;

void setupI2S() {
  const i2s_config_t i2s_config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4,
    .dma_buf_len = SAMPLES,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0
  };

  const i2s_pin_config_t pin_config = {
    .bck_io_num = I2S_SCK,
    .ws_io_num = I2S_WS,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_SD
  };

  i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
  i2s_set_pin(I2S_PORT, &pin_config);
  i2s_zero_dma_buffer(I2S_PORT);
}

void sendPacket(uint8_t eventType, uint16_t freq, uint8_t level) {
  AlertPacket pkt;
  pkt.pod_id = POD_ID;
  pkt.event_type = eventType;
  pkt.peak_freq_hz = freq;
  pkt.intensity_db = level;
  esp_now_send(broadcastAddress, (uint8_t *)&pkt, sizeof(pkt));

  if (eventType != 0) {
    digitalWrite(LED_PIN, LOW); // Active-low LED ON
    ledOffTime = millis() + 400;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  pinMode(LR_GND_PIN, OUTPUT);
  digitalWrite(LR_GND_PIN, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Init Failed!");
    return;
  }

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = WIFI_CHANNEL;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  setupI2S();
  sendPacket(0, 0, 0);
  lastHeartbeat = millis();
  Serial.printf("Pod #%d Ready | WS:%d SCK:%d SD:%d L/R:%d\n",
                POD_ID, I2S_WS, I2S_SCK, I2S_SD, LR_GND_PIN);
}

void loop() {
  unsigned long now = millis();
  if (ledOffTime > 0 && now >= ledOffTime) {
    digitalWrite(LED_PIN, HIGH);
    ledOffTime = 0;
  }

  int32_t rawSamples[SAMPLES];
  size_t bytesRead = 0;
  i2s_read(I2S_PORT, &rawSamples, sizeof(rawSamples), &bytesRead, portMAX_DELAY);
  if ((bytesRead / sizeof(int32_t)) < SAMPLES) return;

  // 1. Remove DC offset & scale 24-bit audio
  double mean = 0;
  for (int i = 0; i < SAMPLES; i++) {
    vReal[i] = (double)(rawSamples[i] >> 11);
    mean += vReal[i];
  }
  mean /= SAMPLES;
  for (int i = 0; i < SAMPLES; i++) {
    vReal[i] -= mean;
    vImag[i] = 0.0;
  }

  // 2. Compute 256-Point FFT
  FFT.windowing(FFTWindow::Hamming, FFTDirection::Forward);
  FFT.compute(FFTDirection::Forward);
  FFT.complexToMagnitude();

  // 3. Extract Multi-Band Energies, Spectral Centroid & Tonality
  double eLow   = 0; // 125 - 625 Hz
  double eVocal = 0; // 500 - 1625 Hz
  double ePiezo = 0; // 1750 - 4000 Hz
  double eGlass = 0; // 4062 - 7500 Hz

  double totalMag = 0;
  double weightedFreqSum = 0;
  double maxMag = 0;
  double piezoPeak = 0;
  uint16_t domHz = 0;
  int activeHighBins = 0;

  for (int i = 2; i <= 120; i++) {
    double m = vReal[i];
    double freq = i * 62.5;

    totalMag += m;
    weightedFreqSum += freq * m;

    if (m > maxMag) {
      maxMag = m;
      domHz = (uint16_t)freq;
    }

    if (i >= 2 && i <= 10)   eLow   += m;
    if (i >= 8 && i <= 26)   eVocal += m;
    if (i >= 28 && i <= 64) {
      ePiezo += m;
      if (m > piezoPeak) piezoPeak = m;
    }
    if (i >= 65 && i <= 120) {
      eGlass += m;
      if (m > 220000.0) activeHighBins++;
    }
  }

  double centroid = (totalMag > 0) ? (weightedFreqSum / totalMag) : 0;
  double tonality = (totalMag > 0) ? (piezoPeak / totalMag) : 0;
  int pitchShiftHz = abs((int)domHz - (int)prevDomHz);
  prevDomHz = domHz;

  uint8_t relLevel = constrain((int)(maxMag / 250000.0), 0, 100);

  // 4. Adaptive Room Noise Baseline (Ceiling-Capped EMA)
  if (!baselineSeeded) {
    baseTotal = min(max(totalMag, 500000.0), CAP_TOTAL);
    baseLow   = min(max(eLow, 150000.0),   CAP_LOW);
    baseVocal = min(max(eVocal, 150000.0), CAP_VOCAL);
    basePiezo = min(max(ePiezo, 100000.0), CAP_PIEZO);
    baseGlass = min(max(eGlass, 20000.0),  CAP_GLASS);
    baselineSeeded = true;
  }

  double dynamicGate = max(baseTotal * GATE_MULT, 1100000.0);

  if (totalMag < dynamicGate) {
    baseTotal = min((0.985 * baseTotal) + (0.015 * totalMag), CAP_TOTAL);
    baseLow   = min((0.985 * baseLow)   + (0.015 * eLow),     CAP_LOW);
    baseVocal = min((0.985 * baseVocal) + (0.015 * eVocal),   CAP_VOCAL);
    basePiezo = min((0.985 * basePiezo) + (0.015 * ePiezo),   CAP_PIEZO);
    baseGlass = min((0.985 * baseGlass) + (0.015 * eGlass),   CAP_GLASS);

    smokeHits = max(0, smokeHits - 1);
    cryHits   = max(0, cryHits - 1);
    glassHits = 0;

    if (now - lastHeartbeat > (3000 + POD_ID * 150)) {
      sendPacket(0, domHz, relLevel);
      lastHeartbeat = now;
    }
    return;
  }

  // Live diagnostic telemetry every 300ms during loud sounds
  if (now - lastDiagPrint > 300) {
    lastDiagPrint = now;
    Serial.printf("[DIAG] Hz:%4d | Cent:%4.0f | Ton:%.2f | Low:%.0fk Voc:%.0fk Pzo:%.0fk Gls:%.0fk | HiBins:%d\n",
                  domHz, centroid, tonality, eLow/1000.0, eVocal/1000.0, ePiezo/1000.0, eGlass/1000.0, activeHighBins);
  }

  double dynKnockThresh = max(baseLow * KNOCK_MULT,   FLOOR_LOW);
  double dynCryThresh   = max(baseVocal * CRY_MULT,   FLOOR_VOCAL);
  double dynSmokeThresh = max(basePiezo * SMOKE_MULT, FLOOR_PIEZO);
  double dynGlassThresh = max(baseGlass * GLASS_MULT, FLOOR_GLASS);

  // ================= 1. SMOKE ALARM =================
  bool isSmoke = (ePiezo > dynSmokeThresh) &&
                 (tonality > 0.22) &&
                 (ePiezo > eVocal * 1.35) &&
                 (domHz >= 1800 && domHz <= 4200) &&
                 (pitchShiftHz <= 125);

  if (isSmoke) {
    smokeHits++;
    cryHits = 0;
  } else {
    smokeHits = max(0, smokeHits - 1);
  }

  bool canSendSmoke = (lastEventSent != 1 && (now - lastSmokeSent > 700)) ||
                      (now - lastSmokeSent > 2500);

  if (smokeHits >= 5 && canSendSmoke) {
    Serial.printf(">>> ALERT: SMOKE ALARM | Hz:%d | Ton:%.2f\n", domHz, tonality);
    sendPacket(1, domHz, relLevel);
    smokeHits = cryHits = glassHits = knockCount = 0;
    lastAlertSent = lastSmokeSent = lastHeartbeat = now;
    lastEventSent = 1;
    return;
  }

  // ================= 2. GLASS BREAK =================
  bool isGlass = (!isSmoke) &&
                 (eGlass > dynGlassThresh) &&
                 (tonality < 0.18) &&
                 (centroid > 2500.0) &&
                 (eGlass > eLow * 1.35) &&
                 (activeHighBins >= 10);

  if (isGlass) {
    glassHits++;
  } else {
    glassHits = 0;
  }

  if (glassHits >= 2 && (now - lastAlertSent > 2200)) {
    Serial.printf(">>> ALERT: GLASS BREAK | Cent:%.0f | HiBins:%d\n", centroid, activeHighBins);
    sendPacket(3, domHz, relLevel);
    glassHits = smokeHits = cryHits = knockCount = 0;
    lastAlertSent = lastHeartbeat = now;
    lastEventSent = 3;
    return;
  }

  // ================= 3. DOOR KNOCK =================
  bool isKnock = (!isSmoke && !isGlass) &&
                 (eLow > dynKnockThresh) &&
                 (centroid < 1550.0) &&
                 (eLow > eGlass * 2.0) &&
                 (tonality < 0.20);

  if (isKnock && (now - lastKnockTime > 180)) {
    if (knockCount == 0 || (now - firstKnockTime > 1500)) {
      knockCount = 1;
      firstKnockTime = now;
    } else {
      knockCount++;
    }
    lastKnockTime = now;

    if (knockCount >= 2 && (now - lastAlertSent > 2200)) {
      Serial.printf(">>> ALERT: DOOR KNOCK (%d) | Cent:%.0f\n", knockCount, centroid);
      sendPacket(4, domHz, relLevel);
      knockCount = 0;
      lastAlertSent = lastHeartbeat = now;
      lastEventSent = 4;
      return;
    }
  }
  if (knockCount > 0 && (now - firstKnockTime > 1500)) {
    knockCount = 0;
  }

  // ================= 4. BABY CRY =================
  bool isCry = (!isSmoke && !isGlass && !isKnock) &&
               (eVocal > dynCryThresh) &&
               (centroid >= 1050.0 && centroid <= 2650.0) &&
               (tonality < 0.22);

  decaySkip = (decaySkip + 1) % 3;
  if (isCry) {
    cryHits++;
  } else if (decaySkip == 0) {
    cryHits = max(0, cryHits - 1);
  }

  if (cryHits >= 6 && (now - lastAlertSent > 2200)) {
    Serial.printf(">>> ALERT: BABY CRY | Cent:%.0f | Ton:%.2f\n", centroid, tonality);
    sendPacket(2, domHz, relLevel);
    cryHits = 0;
    lastAlertSent = lastHeartbeat = now;
    lastEventSent = 2;
  }

  if (now - lastHeartbeat > (3000 + POD_ID * 150)) {
    sendPacket(0, domHz, relLevel);
    lastHeartbeat = now;
  }
}
