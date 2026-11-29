/*
 * SENSOR POD FIRMWARE (ESP32-C3 SuperMini + INMP441)
 * Empirically Calibrated from Real INMP441 Telemetry Table:
 *   1 = Smoke Alarm (Smoke > 3.5M, Smoke > 1.55x Cry, Sharpness > 5.0)
 *   2 = Baby Cry    (Cry > 1.8M, broadband vocal energy)
 *   3 = Glass Break (Glass > 600k, Glass > 1.15x Knock & > 0.85x Cry)
 *   4 = Door Knock  (Knock > 2.2M, Knock > 2.5x Glass, 2+ knocks in 1.5s)
 */

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <driver/i2s.h>
#include <arduinoFFT.h>

// ================= USER CONFIGURATION =================
#define POD_ID 1                                                  // Change to 1, 2, 3 per room
uint8_t HUB_MAC_ADDRESS[] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF}; // Replace with Main Hub MAC
const uint8_t WIFI_CHANNEL = 1;                                   // Must match Main Hub channel

// INMP441 Pinout on ESP32-C3 SuperMini
#define I2S_WS  4
#define I2S_SCK 5
#define I2S_SD  6
#define I2S_PORT I2S_NUM_0

// Fast Audio & FFT Constants (16ms per frame, 62.5 Hz per bin)
#define SAMPLE_RATE 16000
#define SAMPLES     256

// ================= EMPIRICAL THRESHOLDS (FROM YOUR DATA) =================
// Fan Baseline Maxes: Knock=1.22M, Cry=802k, Smoke=470k, Glass=38k
#define KNOCK_MIN_MAG      2200000.0  // Safely above 1.22M fan max; catches 7.57M knock peaks
#define CRY_MIN_MAG        1800000.0  // Safely above 802k fan max; catches 2.95M avg / 22.7M peak cries
#define SMOKE_MIN_MAG      3500000.0  // Safely above 470k fan max; catches 5.84M avg / 39.3M peak alarms
#define GLASS_MIN_MAG      600000.0   // 15x above 38k fan max; catches 1.42M avg / 13.9M peak shatter

#define SMOKE_HITS_REQ     7          // ~112ms sustained piezo tone
#define CRY_HITS_REQ       8          // ~128ms sustained vocal cry
#define GLASS_HITS_REQ     2          // ~32ms high-freq shatter burst
// =========================================================================

double vReal[SAMPLES];
double vImag[SAMPLES];
ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, SAMPLES, SAMPLE_RATE);

typedef struct __attribute__((packed)) {
  uint8_t pod_id;
  uint8_t event_type;     // 0=Heartbeat, 1=Smoke, 2=Cry, 3=Glass, 4=Knock
  uint16_t peak_freq_hz;
  uint8_t intensity_db;
} AlertPacket;

// State Counters
int smokeHitCounter = 0;
int cryHitCounter   = 0;
int glassHitCounter = 0;
int decaySkip       = 0;

// Door Knock Cadence Tracker
int knockCount = 0;
unsigned long firstKnockTime = 0;
unsigned long lastKnockTime  = 0;

unsigned long lastHeartbeat = 0;
unsigned long lastAlertSent = 0;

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
  esp_now_send(HUB_MAC_ADDRESS, (uint8_t *)&pkt, sizeof(pkt));
}

void setup() {
  Serial.begin(115200);
  delay(500);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Init Failed!");
    Serial.flush();
    return;
  }

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, HUB_MAC_ADDRESS, 6);
  peerInfo.channel = WIFI_CHANNEL;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  setupI2S();
  Serial.printf("Pod %d Ready (Data-Calibrated Classifier Active)\n", POD_ID);
  Serial.flush();
}

void loop() {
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

  // 2. Compute 256-point FFT
  FFT.windowing(FFTWindow::Hamming, FFTDirection::Forward);
  FFT.compute(FFTDirection::Forward);
  FFT.complexToMagnitude();

  // 3. Extract Exact Telemetry Bands (62.5 Hz per bin)
  // Bins 2-9    => 125 Hz - 562 Hz   (Door Knock)
  // Bins 8-24   => 500 Hz - 1500 Hz  (Baby Cry)
  // Bins 24-64  => 1500 Hz - 4000 Hz (Smoke Alarm)
  // Bins 80-120 => 5000 Hz - 7500 Hz (Glass Break)
  double knock = 0, cry = 0, smoke = 0, smokeSum = 0, glass = 0;
  double maxMag = 0;
  uint16_t domHz = 0;

  for (int i = 2; i <= 120; i++) {
    double m = vReal[i];
    if (m > maxMag) {
      maxMag = m;
      domHz = (uint16_t)(i * 62.5);
    }
    if (i >= 2 && i <= 9 && m > knock)   knock = m;
    if (i >= 8 && i <= 24 && m > cry)    cry = m;
    if (i >= 24 && i <= 64) {
      smokeSum += m;
      if (m > smoke) smoke = m;
    }
    if (i >= 80 && i <= 120 && m > glass) glass = m;
  }

  double sharpness = (smokeSum > 0) ? (smoke / (smokeSum / 41.0)) : 0;
  uint8_t relLevel = constrain((int)(maxMag / 250000.0), 0, 100);
  unsigned long now = millis();

  // ================= 1. GLASS BREAK CHECK =================
  // In your data: Glass (1.42M avg) > Knock (592k avg), whereas Baby Cry has Knock (1.24M) > Glass (910k)
  bool isGlassFrame = (glass > GLASS_MIN_MAG) &&
                      (glass > knock * 1.15) &&
                      (glass > cry * 0.85);

  if (isGlassFrame) {
    glassHitCounter++;
  } else {
    glassHitCounter = 0;
  }

  if (glassHitCounter >= GLASS_HITS_REQ && (now - lastAlertSent > 2500)) {
    Serial.printf(">>> GLASS BREAK! Glass: %.0f | Cry: %.0f | Knock: %.0f\n", glass, cry, knock);
    Serial.flush();
    sendPacket(3, domHz, relLevel);
    glassHitCounter = smokeHitCounter = cryHitCounter = knockCount = 0;
    lastAlertSent = now;
    return;
  }

  // ================= 2. DOOR KNOCK CHECK =================
  // In your data: Knock peaks up to 7.57M while Glass stays low (323k avg)
  bool isKnockThud = (knock > KNOCK_MIN_MAG) &&
                     (knock > glass * 2.5) &&
                     (knock > smoke * 0.8);

  if (isKnockThud && (now - lastKnockTime > 180)) {
    if (knockCount == 0 || (now - firstKnockTime > 1500)) {
      knockCount = 1;
      firstKnockTime = now;
    } else {
      knockCount++;
    }
    lastKnockTime = now;

    if (knockCount >= 2 && (now - lastAlertSent > 2500)) {
      Serial.printf(">>> DOOR KNOCKING! (%d knocks) Knock: %.0f\n", knockCount, knock);
      Serial.flush();
      sendPacket(4, domHz, relLevel);
      knockCount = 0;
      lastAlertSent = now;
      return;
    }
  }
  if (knockCount > 0 && (now - firstKnockTime > 1500)) {
    knockCount = 0;
  }

  // ================= 3. SMOKE ALARM vs. BABY CRY =================
  // Smoke Alarm: Intense 1.5-4kHz tone dominating Cry band by >1.55x with high sharpness
  bool isSmokeFrame = (smoke > SMOKE_MIN_MAG) &&
                      (smoke > cry * 1.55) &&
                      (sharpness > 5.0);

  // Baby Cry: Strong 500-1500 Hz vocal energy that isn't a sharp piezo smoke alarm
  bool isCryFrame = !isSmokeFrame &&
                    (cry > CRY_MIN_MAG);

  decaySkip = (decaySkip + 1) % 3;

  if (isSmokeFrame) {
    smokeHitCounter++;
    cryHitCounter = max(0, cryHitCounter - 2);
  } else if (decaySkip == 0) {
    smokeHitCounter = max(0, smokeHitCounter - 1);
  }

  if (isCryFrame) {
    cryHitCounter++;
    smokeHitCounter = max(0, smokeHitCounter - 2);
  } else if (decaySkip == 0) {
    cryHitCounter = max(0, cryHitCounter - 1);
  }

  // Trigger Sustained Alerts
  if (now - lastAlertSent > 2500) {
    if (smokeHitCounter >= SMOKE_HITS_REQ) {
      Serial.printf(">>> SMOKE ALARM! Smoke: %.0f | Cry: %.0f | Sharp: %.1f\n", smoke, cry, sharpness);
      Serial.flush();
      sendPacket(1, domHz, relLevel);
      smokeHitCounter = cryHitCounter = 0;
      lastAlertSent = now;
    } else if (cryHitCounter >= CRY_HITS_REQ) {
      Serial.printf(">>> BABY CRY! Cry: %.0f | Smoke: %.0f | Glass: %.0f\n", cry, smoke, glass);
      Serial.flush();
      sendPacket(2, domHz, relLevel);
      smokeHitCounter = cryHitCounter = 0;
      lastAlertSent = now;
    }
  }

  // Heartbeat every 5 seconds
  if (now - lastHeartbeat > 5000) {
    sendPacket(0, domHz, relLevel);
    lastHeartbeat = now;
  }
}
