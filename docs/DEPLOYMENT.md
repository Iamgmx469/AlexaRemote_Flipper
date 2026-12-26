# Bridge deployment

This project needs a small always-on Node.js host. It cannot run the bridge only on the Flipper or ESP32: Amazon sign-in and Echo commands are handled by the Node service.

## Required host features

- Docker Engine and Docker Compose.
- A public DNS hostname.
- Two reachable TCP ports: `8080` for the bridge API and `3456` for the Amazon browser-proxy login.
- Durable private storage for the `/data` volume.
- TLS/HTTPS in front of the bridge API on port 8080. The ESP32 firmware validates TLS using its embedded CA certificate.

A platform that only exposes one HTTP port will not work without additional routing for the Amazon proxy port.

## Prepare the host

1. Clone this repository onto the host.
2. Copy `bridge/.env.example` to `bridge/.env`.
3. Set `BRIDGE_API_KEY` to a long random secret (at least 32 random bytes).
4. Set `PROXY_OWN_IP` to the exact public DNS hostname used for the Amazon proxy link, without a scheme or path.
5. Keep `AMAZON_PAGE=amazon.co.uk` for a UK Amazon account.
6. Put a TLS reverse proxy in front of port 8080 so the bridge panel and API are available at `https://<hostname>`. Keep port 3456 reachable for the Amazon login proxy.
7. Start the service with `docker compose up -d --build`.

The Compose template maps both required ports and stores the Amazon session in a named private volume. Do not publish that volume or include it in backups accessible to others.

## First sign-in

1. Open `https://<hostname>` in a normal browser on a device that does not redirect Amazon login links into the Alexa app.
2. Enter the bridge API key in the setup panel and connect.
3. Start Amazon sign-in and follow the secure Amazon login link shown by the panel. Complete any verification directly with Amazon.
4. Wait for the panel to show `authenticated`, then discover Echo speakers.

The Amazon proxy URL must use the same hostname configured in `PROXY_OWN_IP`. Do not paste Amazon passwords, cookies, or tokens into ChatGPT, GitHub, or this repository.

## Connect the Flipper / ESP32

- The ESP32 captive portal asks for the bridge URL and API key as well as Wi-Fi details.
- Enter the HTTPS bridge base URL, for example `https://<hostname>`.
- The bridge API key is stored in ESP32 Preferences. Treat the ESP32 board as a secret-bearing device.
- The Flipper app's Connection status screen should report Wi-Fi and Amazon status once the board is provisioned.

## Before calling the system ready

A successful GitHub Actions build is not a hardware test. Confirm all of the following on the real setup:

- The ESP32-S2 ROM flasher completes successfully on the actual board.
- The ESP32 joins Wi-Fi and reaches the HTTPS bridge.
- Amazon sign-in completes and the session survives a bridge restart.
- The bridge lists the intended Echo speaker.
- Each supported command is tested against that speaker.
- The Flipper receives and displays real ESP32 replies.

No host has been selected or deployed by this repository. Do not deploy to a paid provider or create billable resources without the owner's explicit approval.
