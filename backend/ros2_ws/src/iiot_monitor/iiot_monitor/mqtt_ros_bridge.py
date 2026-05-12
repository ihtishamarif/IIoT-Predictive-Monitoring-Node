"""
ROS 2 node: MQTT → ROS topic bridge.

Subscribes to MQTT iiot/# and republishes on:
  /iiot/<node_id>/vibration   std_msgs/String  (JSON)
  /iiot/<node_id>/thermal     std_msgs/String  (JSON)
  /iiot/<node_id>/status      std_msgs/String  (JSON)

Run:
    ros2 run iiot_monitor mqtt_ros_bridge
"""

import json
import threading
import rclpy
from rclpy.node import Node
from std_msgs.msg import String
import paho.mqtt.client as mqtt


MQTT_BROKER = "localhost"
MQTT_PORT   = 1883


class MqttRosBridge(Node):
    def __init__(self):
        super().__init__("mqtt_ros_bridge")
        self._publishers: dict[str, rclpy.publisher.Publisher] = {}
        self._lock = threading.Lock()

        self._mqtt = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="ros2-bridge")
        self._mqtt.on_connect = self._on_connect
        self._mqtt.on_message = self._on_message
        self._mqtt.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)
        self._mqtt.loop_start()
        self.get_logger().info("MQTT bridge started")

    def _on_connect(self, client, userdata, flags, rc, props):
        self.get_logger().info(f"MQTT connected rc={rc}")
        client.subscribe("iiot/#", qos=1)

    def _on_message(self, client, userdata, msg):
        parts = msg.topic.split("/")
        if len(parts) != 3:
            return
        _, node_id, stream = parts
        ros_topic = f"/iiot/{node_id}/{stream}"

        with self._lock:
            if ros_topic not in self._publishers:
                self._publishers[ros_topic] = self.create_publisher(String, ros_topic, 10)

        out = String()
        out.data = msg.payload.decode("utf-8", errors="replace")
        self._publishers[ros_topic].publish(out)

    def destroy_node(self):
        self._mqtt.loop_stop()
        self._mqtt.disconnect()
        super().destroy_node()


def main(args=None):
    rclpy.init(args=args)
    node = MqttRosBridge()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()
