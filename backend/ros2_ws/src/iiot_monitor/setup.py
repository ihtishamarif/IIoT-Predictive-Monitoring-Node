from setuptools import find_packages, setup

package_name = "iiot_monitor"

setup(
    name=package_name,
    version="0.1.0",
    packages=find_packages(exclude=["test"]),
    data_files=[
        ("share/ament_index/resource_index/packages", [f"resource/{package_name}"]),
        (f"share/{package_name}", ["package.xml"]),
    ],
    install_requires=["setuptools"],
    zip_safe=True,
    maintainer="Ihtisham Arif",
    maintainer_email="ihtishamarif855@gmail.com",
    description="ROS 2 nodes for IIoT sensor bridging and anomaly detection",
    license="MIT",
    entry_points={
        "console_scripts": [
            "mqtt_ros_bridge = iiot_monitor.mqtt_ros_bridge:main",
            "anomaly_detector = iiot_monitor.anomaly_detector:main",
        ],
    },
)
