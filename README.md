# IIoT Predictive Monitoring Node

Portfolio project demonstrating predictive maintenance concepts for an embedded/robotics role.

```
ESP32 + MPU6050 + DHT22
        │  MQTT / WiFi
        ▼
  Mosquitto broker  (Docker)
        │
        ├─► Python MQTT bridge ──► InfluxDB 2.x (Docker) ──► Grafana (Docker)
        │
        └─► ROS 2 nodes
               ├── mqtt_ros_bridge  (MQTT → /iiot/… ROS topics)
               └── anomaly_detector (Isolation Forest, online learning)
```

## Stack

| Layer | Technology |
|---|---|
| Firmware | ESP32 · Arduino (PlatformIO) · MPU6050 · DHT22 |
| Transport | MQTT (Mosquitto 2.x) |
| Storage | InfluxDB 2.x (Flux API) |
| Robotics middleware | ROS 2 Humble |
| ML | scikit-learn Isolation Forest |
| Dashboard | Grafana 10 |

## Quick start

### 1 — Backend services (Docker)

```bash
cd docker
docker compose up -d
```

Services:
- Mosquitto MQTT: `localhost:1883`
- InfluxDB UI: `http://localhost:8086`  (admin / adminpassword)
- Grafana: `http://localhost:3000`  (admin / admin)

### 2 — Python MQTT bridge

```bash
cd backend
cp .env.example .env          # edit MQTT_BROKER to your laptop IP if needed
pip install -r requirements.txt
python mqtt_bridge.py
```

### 3 — ROS 2 package

```bash
cd backend/ros2_ws
colcon build --packages-select iiot_monitor
source install/setup.bash

# Terminal A
ros2 run iiot_monitor mqtt_ros_bridge

# Terminal B
ros2 run iiot_monitor anomaly_detector --ros-args -p node_id:=node_01
```

### 4 — ESP32 firmware

1. Copy `firmware/include/config.h` and fill in your WiFi credentials and broker IP.
2. Open the `firmware/` folder with VS Code + PlatformIO.
3. `PlatformIO: Build` → `PlatformIO: Upload`.
4. Open Serial Monitor at 115200 baud.

## MQTT topic schema

| Topic | QoS | Retained | Description |
|---|---|---|---|
| `iiot/node_01/vibration` | 1 | No | Aggregated IMU window: RMS + peak |
| `iiot/node_01/thermal` | 1 | No | Temperature (°C) + humidity (%) |
| `iiot/node_01/status` | 1 | Yes | Heartbeat: uptime, heap, RSSI |

## Vibration payload example

```json
{
  "node_id": "node_01",
  "ts_ms": 123456,
  "rms_ax_g": "0.0312",
  "rms_ay_g": "0.0289",
  "rms_az_g": "1.0041",
  "rms_total_g": "1.0056",
  "peak_g": "1.0821",
  "n_samples": 512,
  "sample_hz": 200
}
```

## Wiring

| Signal | ESP32 GPIO |
|---|---|
| MPU6050 SDA | 21 |
| MPU6050 SCL | 22 |
| DHT22 DATA | 4 |
| DHT22 VCC | 3.3 V |
| MPU6050 VCC | 3.3 V |

## Project structure

```
iiot-predictive-monitoring/
├── firmware/
│   ├── include/config.h        # WiFi / MQTT / pin config
│   ├── src/main.cpp            # ESP32 firmware
│   └── platformio.ini
├── backend/
│   ├── mqtt_bridge.py          # MQTT → InfluxDB (standalone Python)
│   ├── requirements.txt
│   ├── .env.example
│   └── ros2_ws/src/iiot_monitor/
│       ├── mqtt_ros_bridge.py  # MQTT → ROS 2 topics
│       └── anomaly_detector.py # Isolation Forest node
├── docker/
│   ├── docker-compose.yml
│   ├── mosquitto/mosquitto.conf
│   └── grafana/provisioning/datasources/
└── README.md
```
