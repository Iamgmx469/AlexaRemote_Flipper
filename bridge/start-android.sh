#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
command -v node >/dev/null || { echo "Install Node.js first: pkg install nodejs-lts"; exit 1; }
if [ ! -d node_modules ]; then npm install --omit=dev; fi
STATE_DIR="$HOME/.alexa-remote-flipper"
mkdir -p "$STATE_DIR"
chmod 700 "$STATE_DIR"
KEY_FILE="$STATE_DIR/api-key"
if [ ! -s "$KEY_FILE" ]; then
  node -e 'process.stdout.write(require("node:crypto").randomBytes(32).toString("hex"))' > "$KEY_FILE"
  chmod 600 "$KEY_FILE"
fi
export PORT=8080
export BRIDGE_API_KEY="$(cat "$KEY_FILE")"
export AMAZON_PAGE=amazon.co.uk
export PROXY_OWN_IP=127.0.0.1
export PROXY_PORT=3456
export ALEXA_AUTH_FILE="$STATE_DIR/alexa-cookie-data.json"
echo "Alexa bridge is starting."
echo "Open http://127.0.0.1:8080 on this phone."
echo "API key (enter this in ESP32 setup): $BRIDGE_API_KEY"
echo "Keep Termux running while using the Flipper."
exec node src/server.js
