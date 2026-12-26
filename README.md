# Alexa Remote — Flipper Zero + ESP32-S2

A Flipper Zero remote-control project targeting an Amazon Echo speaker, with an ESP32-S2 providing Wi-Fi connectivity.

> **Status: firmware and bundled factory-image pipeline implemented; Flipper-side ESP32-S2 ROM flasher compiles successfully; physical-board validation remains outstanding. Not yet tested on physical hardware or against a real Echo.** The project uses `alexa-remote2`, an unofficial integration that communicates with private Amazon interfaces. Amazon does not publish a general-purpose API for third-party apps to remotely operate an existing Echo's playback, volume, and announcements. This route may break or be restricted by Amazon.

## Target experience

- Flipper Zero provides the on-device menu and buttons.
- ESP32-S2 provides Wi-Fi, provisioning, and the HTTPS connection to the bridge.
- The intended target is the user's physical Echo speaker only.
- Planned controls: volume up/down, mute, play/pause, next/previous, announcements, and text commands.

## Current repository progress

- [x] Node.js bridge scaffold and Docker image.
- [x] API-key protected health, auth-status, device-list, and command routes.
- [x] Amazon browser-proxy sign-in lifecycle started from the bridge API.
- [x] Private session-file persistence and session restore path.
- [x] Initial command adapters for volume/mute, announcements, text commands, and media transport.
- [x] ESP32-S2 Wi-Fi provisioning and HTTPS bridge client.
- [x] Flipper FAP remote-control menu and UART command transport.
- [x] GitHub Actions builds for ESP32-S2 firmware and Flipper FAP.
- [x] Complete ESP32-S2 factory image assembled with bootloader, partition table, boot_app0, and application.
- [x] Factory image bundled into the FAP assets.
- [x] Initial Flipper-side ESP32-S2 ROM UART flashing implementation, including SLIP framing, flash blocks, and progress reporting.
- [x] Compile the latest bundled installer build in GitHub Actions.
- [ ] Verify ESP32-S2 flashing on the actual board.
- [ ] Verify Amazon login, Echo discovery, and each command against the real speaker.
- [ ] Deploy the bridge with the required public HTTPS endpoint and persistent private storage.
- [ ] Verify the full Flipper → ESP32-S2 → bridge → Echo workflow.

## Important hosting requirement

The Amazon sign-in proxy uses a separate port (default 3456) from the bridge API (default 8080). Any hosted deployment must expose/forward both ports, use a hostname that exactly matches `PROXY_OWN_IP`, and provide private persistent storage for the session file. A hosting platform that only exposes one HTTP port is not sufficient without extra proxy routing.

No hosting provider has been selected and nothing has been deployed. Do not enter Amazon credentials into GitHub, this repository, or ChatGPT. The eventual sign-in must happen directly on Amazon's login page through the private bridge proxy.

## Security

- Never commit Amazon credentials, cookies, refresh tokens, Wi-Fi passwords, or API keys.
- Keep the auth file outside the repository and build artifacts.
- Use a long random bridge API key and HTTPS.
- Treat the unofficial Amazon interface as unstable.

## Development notes

The bridge requires Node.js 22.19 or newer because `alexa-remote2@9` requires it. See [architecture and feasibility notes](docs/ARCHITECTURE.md), [bridge deployment guide](docs/DEPLOYMENT.md), and [bridge environment example](bridge/.env.example).

## References

- [alexa-remote2 on npm](https://www.npmjs.com/package/alexa-remote2)
- [Alexa Media Player (unofficial; Home Assistant integration)](https://github.com/alandtse/alexa_media_player)
- [Amazon Alexa developer documentation](https://developer.amazon.com/en-US/alexa/alexa-skills-kit)
