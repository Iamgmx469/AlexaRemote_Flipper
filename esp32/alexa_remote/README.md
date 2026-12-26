# Alexa Remote ESP32-S2 firmware

Arduino framework target: ESP32-S2. The ESP32 acts as a Wi-Fi-to-serial bridge; it does not log in to Amazon. Amazon session handling stays on the private Node bridge.

## Build dependencies
- ESP32 Arduino core 3.x
- WiFiManager
- ArduinoJson 7.x

## Wiring
Connect Flipper GPIO UART TX to ESP32-S2 UART RX and Flipper GPIO UART RX to ESP32-S2 UART TX, plus GND. Default ESP32-S2 pins are GPIO16 (RX) and GPIO17 (TX); override `FLIPPER_RX_PIN` / `FLIPPER_TX_PIN` for the exact board pinout. Do not connect two TX pins together.

## First setup
1. Flash this firmware to the ESP32-S2.
2. Connect Flipper UART and power the board.
3. Join the `AlexaRemote-Setup` Wi-Fi setup network when it appears; enter your home Wi-Fi details.
4. Send a serial JSON `CONFIG` command containing your HTTPS bridge URL and a long random API key.

The Wi-fi setup portal is created only when the ESP32 cannot connect to a saved network. The bridge URL must use HTTPS. The CA constant in the source is a placeholder and must be replaced with the actual trusted CA chain for the deployed host before production use. Never use `setInsecure()`.

## Serial protocol
One JSON object per line, 115200 baud. Responses are one JSON object per line.

- `{"cmd":"PING"}`
- `{"cmd":"CONFIG","bridge":"https://your-host.example","key":"at-least-24-random-characters"}`
- `{"cmd":"AUTH_STATUS"}`
- `{"cmd":"DEVICE_LIST"}`
- `{"cmd":"COMMAND","device":"Echo name or serial","action":"set_volume","value":35}`
- `{"cmd":"COMMAND","device":"Echo name or serial","action":"mute"}`
- `{"cmd":"COMMAND","device":"Echo name or serial","action":"announce","text":"Hello"}`
- `{"cmd":"COMMAND","device":"Echo name or serial","action":"text_command","text":"Play BBC Radio 2"}`
- `{"cmd":"COMMAND","device":"Echo name or serial","action":"play"}`

The bridge API key is stored in ESP32 NVS. Treat physical access to the board as access to that key; use a dedicated key and rotate it if the board is lost.
