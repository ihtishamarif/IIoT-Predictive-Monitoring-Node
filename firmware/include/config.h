#pragma once

// ── Network ──────────────────────────────────────────────────────────────────
#define WIFI_SSID        "YOUR_SSID"
#define WIFI_PASSWORD    "YOUR_PASSWORD"
#define WIFI_TIMEOUT_MS  10000

// ── MQTT Broker ──────────────────────────────────────────────────────────────
#define MQTT_BROKER      "192.168.1.100"   // laptop IP running Mosquitto
#define MQTT_PORT        1883
#define MQTT_CLIENT_ID   "iiot-node-01"
#define MQTT_USER        ""                // leave empty if broker has no auth
#define MQTT_PASSWORD    ""
#define MQTT_KEEPALIVE_S 60
#define MQTT_QOS         1

// ── MQTT Topics ───────────────────────────────────────────────────────────────
// All topics follow:  iiot/<node_id>/<stream>
#define NODE_ID          "node_01"
#define TOPIC_VIBRATION  "iiot/" NODE_ID "/vibration"
#define TOPIC_THERMAL    "iiot/" NODE_ID "/thermal"
#define TOPIC_STATUS     "iiot/" NODE_ID "/status"

// ── Hardware Pins ─────────────────────────────────────────────────────────────
#define DHT_PIN          4     // GPIO4  — DHT22 data line
#define DHT_TYPE         DHT22
#define I2C_SDA          21    // default ESP32 SDA
#define I2C_SCL          22    // default ESP32 SCL
#define LED_PIN          2     // onboard LED for heartbeat

// ── Sampling & Publish Intervals ─────────────────────────────────────────────
// Vibration: collect IMU_SAMPLE_COUNT samples at IMU_SAMPLE_RATE_HZ,
//            compute RMS + peak, publish one aggregated message.
#define IMU_SAMPLE_RATE_HZ   200           // 200 Hz accelerometer sampling
#define IMU_SAMPLE_COUNT     512           // window size  (~2.56 s at 200 Hz)
#define VIBRATION_PUBLISH_MS 3000          // publish aggregated result every 3 s
#define THERMAL_PUBLISH_MS   10000         // temperature/humidity every 10 s
#define STATUS_PUBLISH_MS    30000         // heartbeat every 30 s
