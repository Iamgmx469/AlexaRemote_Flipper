# Alexa Remote FAP

Early Flipper Zero UI for the Alexa Remote ESP32-S2 bridge. The app sends newline-delimited JSON over USART1 at 115200 baud.

## Wiring
- Flipper GPIO 13 (UART TX) -> ESP32-S2 UART RX (default GPIO16)
- Flipper GPIO 14 (UART RX) <- ESP32-S2 UART TX (default GPIO17)
- GND -> GND

The app currently uses the Echo account name `Echo` as a temporary target. Device discovery and selectable Echo names are the next UI integration step. Volume buttons are temporary fixed presets until relative volume and current-volume reading are implemented.
