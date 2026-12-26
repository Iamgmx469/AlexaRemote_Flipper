# Alexa Remote — Flipper Zero + ESP32-S2

A Flipper Zero remote-control project targeting an Amazon Echo speaker, with an ESP32-S2 providing Wi-Fi connectivity.

> **Status: architecture validation / prototype scaffold.** This repository does not yet control an Echo. Amazon does not publish a general-purpose API for third-party apps to remotely operate Echo playback, volume, mute, and announcements. The best-known broad-control route, Alexa Media Player, uses an unofficial Amazon interface and is normally hosted inside Home Assistant. This project is intentionally not claiming that an ESP32-only implementation can already do those things.

## Target experience

- Flipper Zero provides the on-device menu and buttons.
- ESP32-S2 provides Wi-Fi and the network transport.
- The intended target is the user's physical Echo speaker only.
- Desired controls, subject to a verified working integration: volume up/down, mute, play/pause, next/previous, and text announcements.

## Design rule

Do not put Amazon passwords, session cookies, refresh tokens, or other account secrets in Flipper app source, ESP32 firmware, GitHub, or build artifacts. Any eventual account-linking design must use a secure, documented flow and must be validated before implementation.

## Current technical position

Amazon's public Alexa developer interfaces are primarily for building Alexa skills and integrating third-party smart-home/entertainment devices; they are not a general remote-control API for Echo devices. Unofficial integrations can expose Echo media-player controls, but they can change or stop working when Amazon changes its private endpoints.

Because this project must not depend on a permanently running Home Assistant host or laptop, the main engineering task is to validate a viable hosted/cloud bridge before promising device controls.

## Planned milestones

1. **Protocol and feasibility** — establish a supported or responsibly maintainable cloud route for controlling an existing Echo account without a home server.
2. **ESP32-S2 connectivity** — Wi-Fi provisioning, connection status, diagnostics, and a safe command transport.
3. **Flipper FAP** — device status, setup, and the remote-control UI.
4. **Verified controls** — implement only operations proven to work against a real Echo.
5. **Build automation** — publish the FAP and ESP32 firmware as GitHub Actions artifacts.

## What is deliberately not included yet

- No microphone or voice-assistant feature.
- No smart-plug, light, or general Alexa smart-home control.
- No claim that playback, mute, announcements, or any other Echo operation works until tested end-to-end.

## References

- [Alexa developer documentation](https://developer.amazon.com/en-US/alexa/alexa-skills-kit)
- [Alexa Media Player (unofficial; Home Assistant integration)](https://github.com/alandtse/alexa_media_player)
- [Home Assistant Alexa Devices integration](https://www.home-assistant.io/integrations/alexa_devices/)
