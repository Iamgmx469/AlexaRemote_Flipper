# Architecture and feasibility notes

## Intended topology

```
Flipper Zero
  └─ FAP: menu, controls, setup, status
       │ serial link (transport to be validated)
       ▼
ESP32-S2
  └─ Wi-Fi, provisioning, HTTPS client
       │ outbound TLS
       ▼
Hosted bridge (Node.js)
       │ unofficial alexa-remote2 session
       ▼
Amazon Echo speaker
```

## Current bridge implementation

The Node bridge now has:
- API-key protected device, auth-status, and command routes.
- A one-time Amazon login start route that starts the upstream library's browser proxy flow.
- Session restore and refresh persistence to a private file path.
- Echo-only device filtering.
- Initial command adapters for absolute volume/mute, spoken announcements, text commands, and media transport.

The bridge uses `alexa-remote2` 9.x. Its upstream documentation confirms the library's browser-proxy login flow, the need for the proxy host/IP to match the URL opened by the user, and a Node.js 22.19+ requirement. The library uses private Amazon interfaces; this is not an official Amazon API and may break or be restricted by Amazon. These command adapters are implementation candidates, not yet verified against the user's physical Echo.

## Authentication and hosting constraints

- The Amazon login proxy listens on `PROXY_PORT` (default 3456) separately from the bridge API (default 8080). A hosted deployment must expose/forward both ports.
- `PROXY_OWN_IP` must exactly match the hostname/IP the user opens in the browser. A generic reverse proxy or platform that cannot expose the second port will not work without additional proxy routing.
- Persist `ALEXA_AUTH_FILE` on private durable storage. Losing this file can require Amazon sign-in again.
- Never log, commit, or expose the saved session payload. Keep it outside the repository and build artifacts.
- Use a long random bridge API key and HTTPS for the bridge API. Do not expose the API to the public internet without TLS and access controls.
- Amazon's current app-based verification may be required. The upstream library warns that SMS/email OTP may no longer work in its proxy flow.
- Do not use the Flipper/ESP32 as the Amazon sign-in browser. Complete sign-in in a normal browser on a device without the Alexa app intercepting the login URL.

## Security requirements

- Never commit Amazon credentials, cookies, tokens, Wi-Fi passwords, or secrets.
- Do not print authentication material in serial logs or return it from API routes.
- Do not ask the user to paste account cookies into chat or GitHub.
- Keep the auth file in a private persistent volume with restrictive file permissions.
- Treat unofficial endpoints as unstable and clearly label the dependency.

## Acceptance criteria before calling it functional

- Deploy a bridge host that can expose both 8080 and 3456 and retain private persistent storage.
- Complete Amazon sign-in using the exact public proxy host.
- Restore the session after a restart and list the user's physical Echo speaker.
- Verify each command against the real Echo; reject unsupported device types.
- Pair/configure the ESP32-S2 without a PC.
- Connect the ESP32-S2 to the bridge using HTTPS and an API key.
- Return actionable errors for authentication expiry, network loss, unsupported operations, and Amazon-side changes.
- Build the Flipper FAP with the complete ESP32-S2 factory image as a GitHub Actions artifact.

## Known gaps

- No live Amazon account or Echo has been used to verify the new auth lifecycle or command adapters yet.
- The bridge is not deployed; no hosting provider or domain has been selected.
- The Flipper-side ESP32-S2 ROM UART flasher has been added, including SLIP framing, sync, flash begin/data/end, image validation, and progress reporting; it still needs a successful latest FAP build and physical-board validation.
- Volume up/down still needs a reliable current-volume read/relative-step implementation; the current API accepts an absolute volume and mute.
- There is no microphone or voice-assistant feature.
