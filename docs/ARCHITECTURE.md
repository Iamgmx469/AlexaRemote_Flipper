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
Hosted bridge (not selected yet)
       │
       ▼
Amazon Echo account / Echo speaker
```

## Hard dependency

The project needs a bridge that can authenticate to the user's Amazon account and issue commands to an existing Echo. The public Alexa Skills Kit is not such a general-purpose remote-control interface. Alexa Media Player demonstrates that Echo media control is possible through an unofficial interface, but its documented implementation is a Home Assistant custom component.

A cloud-hosted service might remove the need for a home server, but it does not automatically solve authentication, account security, regional compatibility, or Amazon-side changes. We must validate those points before writing a command client or asking the user for credentials.

## Security requirements

- Never commit Amazon credentials, cookies, tokens, Wi-Fi passwords, or secrets.
- Do not print authentication material in serial logs.
- Do not ask the user to paste account cookies into chat or GitHub.
- Prefer OAuth or another documented authorization flow where available.
- Treat unofficial endpoints as unstable and clearly label the dependency.

## Acceptance criteria before calling it functional

- Pair/configure the ESP32-S2 without a PC.
- Authenticate without exposing long-lived account secrets in source or build artifacts.
- Discover/select the user's actual Echo speaker.
- Demonstrate each supported operation on the real Echo.
- Return actionable errors for authentication expiry, network loss, unsupported operations, and Amazon-side changes.
