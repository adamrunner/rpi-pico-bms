# Pico W Smart Battery Monitor

A C/C++ project for the Raspberry Pi Pico W that reads data from a Smart Battery (via SMBus/I2C) and hosts a real-time web dashboard.

## Features

- **Smart Battery Integration**: Communicates with batteries following the Smart Battery Data Specification (SBS) via SMBus/I2C.
- **Real-time Web Dashboard**: Hosted directly on the Pico W, featuring live updates of battery metrics.
- **WiFi Connectivity**: Connects to your local network to serve the data.
- **Comprehensive Metrics**:
    - Voltage, Current, and Power
    - State of Charge (SOC) and State of Health (SOH)
    - Temperature
    - Remaining and Full Capacity
    - Cycle Count and Serial Number
    - Min/Max tracking for Voltage and Current

## Hardware Requirements

- **Raspberry Pi Pico W**
- **Smart Battery** (e.g., U1LiFe or any SBS-compliant battery)
- **Wiring**:
    - **GP20**: I2C0 SDA
    - **GP21**: I2C0 SCL
    - **GND**: Common ground between Pico and Battery

## Prerequisites

- **ARM GCC Toolchain**: `arm-none-eabi-gcc`
- **CMake**: Version 3.13 or higher
- **Ninja** (recommended) or Make
- **Pico SDK**: Set up at `~/code/pico-sdk`

### macOS Installation

```bash
brew install cmake ninja arm-none-eabi-gcc
```

## Environment Setup

Set the `PICO_SDK_PATH` environment variable:

```bash
export PICO_SDK_PATH=~/code/pico-sdk
```

## Building

Configure and build the project, providing your WiFi credentials:

```bash
# Create and enter build directory
mkdir -p build && cd build

# Configure with CMake
cmake -G Ninja \
      -DWIFI_SSID="your-network-name" \
      -DWIFI_PASSWORD="your-password" \
      -DMQTT_BROKER="homeassistant.local" \
      -DMQTT_USER="mqtt-user" \
      -DMQTT_PASSWORD="your-mqtt-password" \
      -DPICO_BOARD=pico_w \
      -S ../ \
      -B .

## Home Assistant Integration

This project supports **Home Assistant MQTT Auto Discovery**. Once connected to your broker, the device will automatically appear in Home Assistant under the "MQTT" integration.

### Features
- **Plug & Play**: No manual YAML configuration required in Home Assistant.
- **Sensors**: Reports Voltage, Current, SOC, Temperatures, Capacity, SOH, etc.
- **Controls**:
    - **Relay Switch**: Remotely toggle the charging relay (ON/OFF).
    - **Relay Mode**: Select between Auto, Manual On, Manual Off.
    - **Thresholds**: Adjust Low/High SOC cutoffs via slider.
- **Diagnostics**: Reports WiFi RSSI, Memory usage, and connection status.

### Configuration
The following CMake options are available:
- `MQTT_BROKER`: Hostname or IP of your MQTT broker (default: `homeassistant.localdomain`)
- `MQTT_PORT`: Broker port (default: `1883`)
- `MQTT_USER`: MQTT username (optional)
- `MQTT_PASSWORD`: MQTT password (optional)
- `MQTT_Device_Name`: Custom device name (default: "Pico BMS")

# Build
ninja
```

The build will generate a `rpi-pico-test.uf2` file in the `build/` directory.

## Flashing

1. Hold the **BOOTSEL** button on your Pico W.
2. Connect it to your computer via USB.
3. Release the button - a drive called `RPI-RP2` will appear.
4. Copy the `.uf2` file to the drive:

```bash
cp build/rpi-pico-test.uf2 /Volumes/RPI-RP2/
```

## Usage

Once flashed, the Pico W will connect to WiFi and start the web server. You can find the IP address by monitoring the serial output:

```bash
# Find the serial device
ls /dev/tty.usbmodem*

# Connect (replace with your device name)
screen /dev/tty.usbmodem* 115200
```

Visit the displayed IP address in your browser (e.g., `http://192.168.1.50`) to view the battery dashboard.

## Project Structure

- `src/main.c`: Application logic, WiFi/HTTP server setup, and SSI handlers.
- `src/bms.c` / `src/bms.h`: Smart Battery (SMBus) driver.
- `src/content/`: Web server assets (HTML/SHTML).
- `CMakeLists.txt`: Build configuration.

## Resources

- [Smart Battery Data Specification](http://smartbattery.org/specs/sbdat110.pdf)
- [Pico SDK Documentation](https://raspberrypi.github.io/pico-sdk-doxygen/)
- [Pico W Datasheet](https://datasheets.raspberrypi.com/picow/pico-w-datasheet.pdf)
- [Pico Examples](https://github.com/raspberrypi/pico-examples)
