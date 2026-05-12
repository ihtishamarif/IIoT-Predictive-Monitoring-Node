/*
 * IIoT Predictive Monitoring Node — ESP32 Firmware
 *
 * Sensors : MPU6050 (accel + gyro, I2C) · DHT22 (temp + humidity)
 * Transport: MQTT over WiFi, JSON payloads
 *
 * Vibration pipeline
 *   1. Sample IMU at ~200 Hz into a rolling window (IMU_SAMPLE_COUNT)
 *   2. Compute per-axis RMS, combined 3-axis RMS, peak-g
 *   3. Publish one aggregated JSON message per window
 *
 * Thermal pipeline
 *   Read DHT22 every THERMAL_PUBLISH_MS, publish JSON with temp + humidity.
 */

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <math.h>

#include "config.h"

// ── Globals ───────────────────────────────────────────────────────────────────
WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);
Adafruit_MPU6050 mpu;
DHT dht(DHT_PIN, DHT_TYPE);

// Vibration window buffers (float32, heap-allocated in setup)
float *buf_ax = nullptr, *buf_ay = nullptr, *buf_az = nullptr;
uint16_t  bufIdx          = 0;
bool      bufFull         = false;

uint32_t lastVibrationPub = 0;
uint32_t lastThermalPub   = 0;
uint32_t lastStatusPub    = 0;
uint32_t lastImuSample    = 0;

uint32_t publishCount     = 0;
uint32_t uptimeSeconds    = 0;

// ── WiFi ──────────────────────────────────────────────────────────────────────
static void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;

    Serial.printf("[WiFi] Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - t0 > WIFI_TIMEOUT_MS) {
            Serial.println("\n[WiFi] Timeout — will retry");
            return;
        }
        delay(500);
        Serial.print('.');
    }
    Serial.printf("\n[WiFi] Connected  IP=%s\n", WiFi.localIP().toString().c_str());
}

// ── MQTT ──────────────────────────────────────────────────────────────────────
static void connectMQTT() {
    if (mqtt.connected()) return;
    if (WiFi.status() != WL_CONNECTED) return;

    Serial.printf("[MQTT] Connecting to %s:%d … ", MQTT_BROKER, MQTT_PORT);

    // Last-will: mark node offline if connection drops unexpectedly
    const char *lwt = "{\"status\":\"offline\"}";
    bool ok = (strlen(MQTT_USER) > 0)
        ? mqtt.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASSWORD,
                       TOPIC_STATUS, MQTT_QOS, true, lwt)
        : mqtt.connect(MQTT_CLIENT_ID, nullptr, nullptr,
                       TOPIC_STATUS, MQTT_QOS, true, lwt);

    if (ok) {
        Serial.println("OK");
        // Announce online
        mqtt.publish(TOPIC_STATUS, "{\"status\":\"online\"}", true);
    } else {
        Serial.printf("FAILED rc=%d\n", mqtt.state());
    }
}

// ── Feature computation ───────────────────────────────────────────────────────
struct VibFeatures {
    float rms_ax, rms_ay, rms_az;   // per-axis RMS (g)
    float rms_combined;              // sqrt(rmsX²+rmsY²+rmsZ²)
    float peak_g;                    // max instantaneous |a| over window
    uint16_t n_samples;
};

static VibFeatures computeFeatures() {
    VibFeatures f = {};
    float sumSqX = 0, sumSqY = 0, sumSqZ = 0;
    float peak = 0;
    uint16_t n = bufFull ? IMU_SAMPLE_COUNT : bufIdx;

    for (uint16_t i = 0; i < n; i++) {
        sumSqX += buf_ax[i] * buf_ax[i];
        sumSqY += buf_ay[i] * buf_ay[i];
        sumSqZ += buf_az[i] * buf_az[i];

        float mag = sqrtf(buf_ax[i]*buf_ax[i] + buf_ay[i]*buf_ay[i] + buf_az[i]*buf_az[i]);
        if (mag > peak) peak = mag;
    }

    if (n > 0) {
        f.rms_ax       = sqrtf(sumSqX / n);
        f.rms_ay       = sqrtf(sumSqY / n);
        f.rms_az       = sqrtf(sumSqZ / n);
        f.rms_combined = sqrtf(f.rms_ax*f.rms_ax + f.rms_ay*f.rms_ay + f.rms_az*f.rms_az);
        f.peak_g       = peak;
        f.n_samples    = n;
    }
    return f;
}

// ── Publish helpers ───────────────────────────────────────────────────────────
static void publishVibration() {
    VibFeatures f = computeFeatures();
    if (f.n_samples == 0) return;

    StaticJsonDocument<256> doc;
    doc["node_id"]      = NODE_ID;
    doc["ts_ms"]        = (uint32_t)millis();     // relative; backend adds wall clock
    doc["rms_ax_g"]     = serialized(String(f.rms_ax, 4));
    doc["rms_ay_g"]     = serialized(String(f.rms_ay, 4));
    doc["rms_az_g"]     = serialized(String(f.rms_az, 4));
    doc["rms_total_g"]  = serialized(String(f.rms_combined, 4));
    doc["peak_g"]       = serialized(String(f.peak_g, 4));
    doc["n_samples"]    = f.n_samples;
    doc["sample_hz"]    = IMU_SAMPLE_RATE_HZ;

    char buf[256];
    serializeJson(doc, buf);
    if (mqtt.publish(TOPIC_VIBRATION, buf, false)) {
        publishCount++;
        Serial.printf("[VIB] rms=%.3fg  peak=%.3fg  n=%u\n",
                      f.rms_combined, f.peak_g, f.n_samples);
    }
}

static void publishThermal() {
    float humidity    = dht.readHumidity();
    float temperature = dht.readTemperature();   // Celsius

    if (isnan(humidity) || isnan(temperature)) {
        Serial.println("[DHT] Read failed");
        return;
    }

    StaticJsonDocument<128> doc;
    doc["node_id"]       = NODE_ID;
    doc["ts_ms"]         = (uint32_t)millis();
    doc["temperature_c"] = serialized(String(temperature, 2));
    doc["humidity_pct"]  = serialized(String(humidity, 2));

    char buf[128];
    serializeJson(doc, buf);
    if (mqtt.publish(TOPIC_THERMAL, buf, false)) {
        publishCount++;
        Serial.printf("[DHT] %.1f°C  %.1f%%RH\n", temperature, humidity);
    }
}

static void publishStatus() {
    uptimeSeconds = millis() / 1000;

    StaticJsonDocument<128> doc;
    doc["node_id"]      = NODE_ID;
    doc["status"]       = "online";
    doc["uptime_s"]     = uptimeSeconds;
    doc["pub_count"]    = publishCount;
    doc["free_heap"]    = (uint32_t)ESP.getFreeHeap();
    doc["rssi_dbm"]     = WiFi.RSSI();

    char buf[128];
    serializeJson(doc, buf);
    mqtt.publish(TOPIC_STATUS, buf, true);   // retained
    Serial.printf("[STATUS] uptime=%us  heap=%u  rssi=%ddBm\n",
                  uptimeSeconds, ESP.getFreeHeap(), WiFi.RSSI());
}

// ── IMU sampling (called as fast as possible in loop) ─────────────────────────
static void sampleIMU() {
    uint32_t intervalUs = 1000000UL / IMU_SAMPLE_RATE_HZ;
    uint32_t nowUs = micros();
    if (nowUs - lastImuSample < intervalUs) return;
    lastImuSample = nowUs;

    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);

    // Convert m/s² → g  (1g ≈ 9.80665 m/s²)
    constexpr float MS2_TO_G = 1.0f / 9.80665f;
    buf_ax[bufIdx] = a.acceleration.x * MS2_TO_G;
    buf_ay[bufIdx] = a.acceleration.y * MS2_TO_G;
    buf_az[bufIdx] = a.acceleration.z * MS2_TO_G;

    bufIdx++;
    if (bufIdx >= IMU_SAMPLE_COUNT) {
        bufIdx = 0;
        bufFull = true;
    }
}

// ── setup ─────────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== IIoT Predictive Monitoring Node ===");

    pinMode(LED_PIN, OUTPUT);

    // Allocate window buffers on heap
    buf_ax = new float[IMU_SAMPLE_COUNT];
    buf_ay = new float[IMU_SAMPLE_COUNT];
    buf_az = new float[IMU_SAMPLE_COUNT];
    memset(buf_ax, 0, sizeof(float) * IMU_SAMPLE_COUNT);
    memset(buf_ay, 0, sizeof(float) * IMU_SAMPLE_COUNT);
    memset(buf_az, 0, sizeof(float) * IMU_SAMPLE_COUNT);

    // I2C + MPU6050
    Wire.begin(I2C_SDA, I2C_SCL);
    if (!mpu.begin()) {
        Serial.println("[MPU6050] NOT FOUND — halting");
        while (true) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    // Bandwidth ≈ 94 Hz LPF → clean signal up to ~47 Hz (Nyquist for 200 Hz sampling)
    mpu.setFilterBandwidth(MPU6050_BAND_94_HZ);
    Serial.println("[MPU6050] OK  range=±8g  bw=94Hz");

    // DHT22
    dht.begin();
    Serial.println("[DHT22] OK");

    // WiFi + MQTT
    connectWiFi();
    mqtt.setServer(MQTT_BROKER, MQTT_PORT);
    mqtt.setKeepAlive(MQTT_KEEPALIVE_S);
    mqtt.setBufferSize(512);
    connectMQTT();

    Serial.println("[BOOT] Ready\n");
}

// ── loop ──────────────────────────────────────────────────────────────────────
void loop() {
    // Keep connections alive
    if (WiFi.status() != WL_CONNECTED) connectWiFi();
    if (!mqtt.connected())             connectMQTT();
    mqtt.loop();

    // IMU — sample as fast as the rate allows
    sampleIMU();

    uint32_t now = millis();

    // Vibration aggregated publish
    if (now - lastVibrationPub >= VIBRATION_PUBLISH_MS) {
        lastVibrationPub = now;
        publishVibration();
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));  // blink on publish
    }

    // Thermal publish
    if (now - lastThermalPub >= THERMAL_PUBLISH_MS) {
        lastThermalPub = now;
        publishThermal();
    }

    // Heartbeat / status publish
    if (now - lastStatusPub >= STATUS_PUBLISH_MS) {
        lastStatusPub = now;
        publishStatus();
    }
}
