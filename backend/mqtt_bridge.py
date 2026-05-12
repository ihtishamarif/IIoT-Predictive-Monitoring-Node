"""
MQTT → InfluxDB bridge.

Subscribes to all iiot/# topics, parses JSON payloads,
and writes time-series points to InfluxDB 2.x via the Flux API.

Run:
    python backend/mqtt_bridge.py
"""

import json
import os
import time
import logging
from datetime import datetime, timezone

import paho.mqtt.client as mqtt
from influxdb_client import InfluxDBClient, Point, WritePrecision
from influxdb_client.client.write_api import SYNCHRONOUS
from dotenv import load_dotenv

load_dotenv()
logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s")
log = logging.getLogger(__name__)

# ── Config ────────────────────────────────────────────────────────────────────
MQTT_BROKER  = os.getenv("MQTT_BROKER", "localhost")
MQTT_PORT    = int(os.getenv("MQTT_PORT", 1883))
INFLUX_URL   = os.getenv("INFLUX_URL", "http://localhost:8086")
INFLUX_TOKEN = os.getenv("INFLUX_TOKEN", "my-super-secret-token-change-me")
INFLUX_ORG   = os.getenv("INFLUX_ORG", "iiot_org")
INFLUX_BUCKET = os.getenv("INFLUX_BUCKET", "iiot_sensors")

# ── InfluxDB client ───────────────────────────────────────────────────────────
influx = InfluxDBClient(url=INFLUX_URL, token=INFLUX_TOKEN, org=INFLUX_ORG)
write_api = influx.write_api(write_options=SYNCHRONOUS)

# ── Payload handlers ──────────────────────────────────────────────────────────
def handle_vibration(node_id: str, payload: dict) -> None:
    ts = datetime.now(timezone.utc)
    point = (
        Point("vibration")
        .tag("node_id", node_id)
        .field("rms_ax_g",    float(payload["rms_ax_g"]))
        .field("rms_ay_g",    float(payload["rms_ay_g"]))
        .field("rms_az_g",    float(payload["rms_az_g"]))
        .field("rms_total_g", float(payload["rms_total_g"]))
        .field("peak_g",      float(payload["peak_g"]))
        .field("n_samples",   int(payload["n_samples"]))
        .time(ts, WritePrecision.NANOSECONDS)
    )
    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=point)
    log.info("[VIB] %s  rms=%.4fg  peak=%.4fg", node_id, payload["rms_total_g"], payload["peak_g"])


def handle_thermal(node_id: str, payload: dict) -> None:
    ts = datetime.now(timezone.utc)
    point = (
        Point("thermal")
        .tag("node_id", node_id)
        .field("temperature_c", float(payload["temperature_c"]))
        .field("humidity_pct",  float(payload["humidity_pct"]))
        .time(ts, WritePrecision.NANOSECONDS)
    )
    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=point)
    log.info("[DHT] %s  %.1f°C  %.1f%%", node_id, payload["temperature_c"], payload["humidity_pct"])


def handle_status(node_id: str, payload: dict) -> None:
    ts = datetime.now(timezone.utc)
    point = (
        Point("node_status")
        .tag("node_id", node_id)
        .tag("status",  payload.get("status", "unknown"))
        .field("uptime_s",  int(payload.get("uptime_s", 0)))
        .field("free_heap", int(payload.get("free_heap", 0)))
        .field("rssi_dbm",  int(payload.get("rssi_dbm", 0)))
        .time(ts, WritePrecision.NANOSECONDS)
    )
    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=point)
    log.info("[STATUS] %s  %s  uptime=%ds", node_id, payload.get("status"), payload.get("uptime_s", 0))


HANDLERS = {
    "vibration": handle_vibration,
    "thermal":   handle_thermal,
    "status":    handle_status,
}

# ── MQTT callbacks ────────────────────────────────────────────────────────────
def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        log.info("MQTT connected → subscribing to iiot/#")
        client.subscribe("iiot/#", qos=1)
    else:
        log.error("MQTT connect failed rc=%s", reason_code)


def on_message(client, userdata, msg):
    # Topic format: iiot/<node_id>/<stream>
    parts = msg.topic.split("/")
    if len(parts) != 3:
        return

    _, node_id, stream = parts

    try:
        payload = json.loads(msg.payload)
    except json.JSONDecodeError:
        log.warning("Bad JSON on %s: %s", msg.topic, msg.payload[:80])
        return

    handler = HANDLERS.get(stream)
    if handler:
        try:
            handler(node_id, payload)
        except Exception as exc:
            log.error("Handler %s error: %s", stream, exc)
    else:
        log.debug("No handler for stream '%s'", stream)


# ── Main ──────────────────────────────────────────────────────────────────────
def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="iiot-bridge")
    client.on_connect = on_connect
    client.on_message = on_message

    log.info("Connecting to MQTT broker %s:%d …", MQTT_BROKER, MQTT_PORT)
    client.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)
    client.loop_forever()


if __name__ == "__main__":
    main()
