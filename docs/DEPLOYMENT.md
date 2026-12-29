# Bridge deployment

This project needs a small always-on Node.js host. It cannot run the bridge only on the Flipper or ESP32: Amazon sign-in and Echo commands are handled by the Node service.

## Recommended host: Fly.io

A Fly.io deployment configuration is included at the repository root in `fly.toml`. It runs the existing bridge Dockerfile, keeps the Amazon session in a private 1 GB volume, serves the API over HTTPS, and exposes the Amazon login proxy on TCP port 3456.

The configuration uses the London region (`lhr`) and a small 256 MB shared machine. Fly's current published base prices put this at approximately **US$4.34/month** before outbound traffic: US$2.19 compute, US$0.15 for a 1 GB volume, and US$2 for the dedicated IPv4 address required for the extra public TCP port. Fly currently includes US$5 monthly usage on its Free plan, but requires a payment card for that monthly allowance; usage beyond the allowance is billed. Check the live [Fly.io pricing page](https://fly.io/pricing/) before proceeding.

### Deploy

1. Create/sign in to a Fly.io account and install `flyctl` on a computer with a terminal.
2. From the repository root, create the app using the name in `fly.toml`. If that name is unavailable, choose another unique app name and update `fly.toml`.
3. Create the persistent session volume: `fly volumes create alexa_auth --region lhr --size 1`.
4. Allocate a dedicated IPv4 address: `fly ips allocate-v4`. This is needed because the Amazon login proxy uses public TCP port 3456.
5. Set the two private environment secrets, replacing the hostname with the app's actual `.fly.dev` hostname:
   - `BRIDGE_API_KEY`: generate a random secret of at least 32 bytes (for example, `openssl rand -hex 32`).
   - `PROXY_OWN_IP`: the app hostname only, with no scheme or path.
6. Deploy with `fly deploy`.
7. Open `https://<app-name>.fly.dev`, enter the API key, start Amazon sign-in, and complete the sign-in directly with Amazon. Then discover the Echo speaker.

The Fly configuration exposes HTTPS on 443 for the bridge panel/API and raw TCP 3456 for the Amazon sign-in proxy. The app's hostname is used for both. Do not paste Amazon passwords, cookies, or tokens into ChatGPT, GitHub, or this repository.

## Alternative: self-managed Docker host

If using another provider, it must support Docker, a public DNS hostname, two reachable TCP ports (8080 and 3456), durable private storage mounted at `/data`, and TLS/HTTPS in front of port 8080. A platform that only exposes one HTTP port will not work without additional routing for the Amazon proxy port.

1. Clone this repository onto the host.
2. Copy `bridge/.env.example` to `bridge/.env`.
3. Set `BRIDGE_API_KEY` to a long random secret (at least 32 random bytes).
4. Set `PROXY_OWN_IP` to the exact public DNS hostname used for the Amazon proxy link, without a scheme or path.
5. Keep `AMAZON_PAGE=amazon.co.uk` for a UK Amazon account.
6. Put a TLS reverse proxy in front of port 8080 so the bridge panel and API are available at `https://<hostname>`. Keep port 3456 reachable for the Amazon login proxy.
7. Start the service with `docker compose up -d --build`.

The Compose template maps both required ports and stores the Amazon session in a named private volume. Do not publish that volume or include it in backups accessible to others.

## First sign-in

1. Open the bridge panel in a normal browser on a device that does not redirect Amazon login links into the Alexa app.
2. Enter the bridge API key in the setup panel and connect.
3. Start Amazon sign-in and follow the secure Amazon login link shown by the panel. Complete any verification directly with Amazon.
4. Wait for the panel to show `authenticated`, then discover Echo speakers.

The Amazon proxy URL must use the same hostname configured in `PROXY_OWN_IP`. Do not paste Amazon passwords, cookies, or tokens into ChatGPT, GitHub, or this repository.

## Connect the Flipper / ESP32

- The ESP32 captive portal asks for the bridge URL and API key as well as Wi-Fi details.
- Enter the HTTPS bridge base URL, for example `https://<app-name>.fly.dev`.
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

No account, paid resource, or deployment is created by this repository change. Do not deploy to a paid provider or create billable resources without the owner's explicit approval.
