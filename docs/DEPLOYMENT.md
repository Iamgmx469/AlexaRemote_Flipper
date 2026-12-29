# Run the Alexa bridge on your Android phone (free)

The bridge runs locally on the Android phone used for Amazon sign-in. No cloud host, domain, subscription, payment card, or public server is required.

## One-time Android setup

1. Install Termux from F-Droid (not the outdated Play Store build).
2. Open Termux and run:
   ```sh
   pkg update -y && pkg upgrade -y
   pkg install nodejs-lts git -y
   git clone https://github.com/Iamgmx469/AlexaRemote_Flipper.git
   cd AlexaRemote_Flipper/bridge
   chmod +x start-android.sh
   ./start-android.sh
   ```
3. Keep Termux running. The script installs dependencies, creates a private API key, and stores the Amazon session in Termux's private home directory.
4. On the same phone, open http://127.0.0.1:8080. Enter the API key printed by the script and tap Connect to bridge.
5. Tap Start Amazon sign-in and complete sign-in on Amazon. Wait for the panel to report authenticated.

The login proxy listens on 127.0.0.1:3456 on the phone. The Amazon sign-in page opens on that same phone and returns to the local proxy. Never share the API key or Amazon session file.

## Connect the ESP32-S2

1. Keep the phone and ESP32 on the same Wi-Fi network. The S23 hotspot can be used.
2. Find the phone's local Wi-Fi/hotspot IP address in Android settings.
3. Open the ESP32 setup portal and enter:
   - Bridge URL: http://PHONE_LOCAL_IP:8080 (replace with the phone's actual local IP).
   - API key: the key printed in Termux.
4. Save and reconnect. The Flipper reaches the bridge through the ESP32.

HTTP is intended only for this private local Wi-Fi link. Do not forward ports 8080 or 3456 to the internet, and do not use this mode on public Wi-Fi.

## Starting it later

Open Termux, return to AlexaRemote_Flipper/bridge, and run ./start-android.sh. The API key and Amazon session persist in Termux's private storage. Keep Termux open while using the remote and disable Android battery optimisation for Termux.

## Troubleshooting

- If the Amazon callback does not return, confirm the bridge is running and reopen the sign-in link from the local panel.
- If ESP32 cannot connect, verify both devices are on the same Wi-Fi and the bridge URL uses the phone's current local IP.
- If the phone's local IP changes, update the bridge URL in the ESP32 setup portal.
- Amazon's unofficial private interfaces may stop working if Amazon changes them.

CI success does not prove real Amazon login or Echo control. Those still require a live test with the phone, ESP32-S2, Flipper, and Echo.
