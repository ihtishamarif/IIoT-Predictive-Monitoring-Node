"""
ROS 2 node: online anomaly detector for vibration data.

Listens on /iiot/+/vibration (via a configurable node_id parameter),
runs an Isolation Forest trained on the first WARMUP_SAMPLES messages,
then publishes anomaly scores + alerts on /iiot/<node_id>/anomaly.

Run:
    ros2 run iiot_monitor anomaly_detector --ros-args -p node_id:=node_01
"""

import json
import numpy as np
import rclpy
from rclpy.node import Node
from std_msgs.msg import String
from sklearn.ensemble import IsolationForest


WARMUP_SAMPLES = 100    # collect this many normal samples before fitting
CONTAMINATION  = 0.05   # expected fraction of anomalies


class AnomalyDetector(Node):
    def __init__(self):
        super().__init__("anomaly_detector")
        self.declare_parameter("node_id", "node_01")
        node_id = self.get_parameter("node_id").get_parameter_value().string_value

        self._sub = self.create_subscription(
            String,
            f"/iiot/{node_id}/vibration",
            self._on_vibration,
            10,
        )
        self._pub = self.create_publisher(String, f"/iiot/{node_id}/anomaly", 10)

        self._buffer: list[list[float]] = []
        self._model: IsolationForest | None = None
        self.get_logger().info(f"Anomaly detector ready for {node_id} (warmup={WARMUP_SAMPLES})")

    def _extract_features(self, payload: dict) -> list[float]:
        return [
            float(payload["rms_ax_g"]),
            float(payload["rms_ay_g"]),
            float(payload["rms_az_g"]),
            float(payload["rms_total_g"]),
            float(payload["peak_g"]),
        ]

    def _on_vibration(self, msg: String):
        try:
            payload = json.loads(msg.data)
        except json.JSONDecodeError:
            return

        features = self._extract_features(payload)

        if self._model is None:
            self._buffer.append(features)
            if len(self._buffer) >= WARMUP_SAMPLES:
                self._model = IsolationForest(
                    n_estimators=100,
                    contamination=CONTAMINATION,
                    random_state=42,
                )
                self._model.fit(np.array(self._buffer))
                self.get_logger().info("Isolation Forest fitted on warmup data")
            return

        X = np.array([features])
        score    = float(self._model.score_samples(X)[0])   # more negative = more anomalous
        is_anomaly = bool(self._model.predict(X)[0] == -1)

        out = String()
        out.data = json.dumps({
            "node_id":    payload.get("node_id"),
            "ts_ms":      payload.get("ts_ms"),
            "score":      round(score, 4),
            "is_anomaly": is_anomaly,
            "features":   dict(zip(
                ["rms_ax_g", "rms_ay_g", "rms_az_g", "rms_total_g", "peak_g"],
                [round(f, 4) for f in features],
            )),
        })
        self._pub.publish(out)

        if is_anomaly:
            self.get_logger().warn(f"ANOMALY detected  score={score:.4f}  peak={features[4]:.4f}g")


def main(args=None):
    rclpy.init(args=args)
    node = AnomalyDetector()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()
