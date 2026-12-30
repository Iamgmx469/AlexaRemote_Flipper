#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "bridge_ca.h"

#ifndef FLIPPER_RX_PIN
#define FLIPPER_RX_PIN 16
#endif
#ifndef FLIPPER_TX_PIN
#define FLIPPER_TX_PIN 17
#endif


static HardwareSerial FlipperSerial(1);
static Preferences prefs;
static String bridgeUrl;
static String apiKey;
static String lineBuffer;
static uint32_t lastWifiAttempt = 0;
static int trackedVolume = 30;
static bool forceWifiPortal = false;

void sendReply(JsonDocument &doc) {
  serializeJson(doc, FlipperSerial);
  FlipperSerial.println();
}
void sendError(const char *message) {
  JsonDocument doc;
  doc["ok"] = false;
  doc["error"] = message;
  sendReply(doc);
}
bool ensureWifi() {
  const bool needsBridgeSetup = bridgeUrl.isEmpty() || apiKey.length() < 24;
  if (WiFi.status() == WL_CONNECTED && !needsBridgeSetup && !forceWifiPortal) return true;
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setConfigPortalTimeout(300);
  WiFiManagerParameter bridgeField("bridge", "Bridge URL (phone IP)", bridgeUrl.c_str(), 180);
  WiFiManagerParameter keyField("bridgekey", "Bridge API key", apiKey.c_str(), 160);
  wm.addParameter(&bridgeField);
  wm.addParameter(&keyField);
  // If Wi-Fi is already saved but bridge credentials are missing, explicitly
  // open the portal; autoConnect() would otherwise return immediately.
  bool connected = forceWifiPortal || (needsBridgeSetup && WiFi.status() == WL_CONNECTED)
    ? wm.startConfigPortal("AlexaRemote-Setup")
    : wm.autoConnect("AlexaRemote-Setup");
  forceWifiPortal = false;
  if (connected && WiFi.status() == WL_CONNECTED) {
    String enteredUrl = bridgeField.getValue();
    String enteredKey = keyField.getValue();
    if ((enteredUrl.startsWith("https://") || enteredUrl.startsWith("http://")) && enteredKey.length() >= 24) {
      bridgeUrl = enteredUrl;
      while (bridgeUrl.endsWith("/")) bridgeUrl.remove(bridgeUrl.length()-1);
      apiKey = enteredKey;
      prefs.begin("alexa-remote", false);
      prefs.putString("bridge", bridgeUrl);
      prefs.putString("key", apiKey);
      prefs.end();
    }
  }
  return connected && WiFi.status() == WL_CONNECTED &&
         (bridgeUrl.startsWith("https://") || bridgeUrl.startsWith("http://")) && apiKey.length() >= 24;
}
bool postJson(const char *path, JsonDocument &payload, JsonDocument &response) {
  if (!ensureWifi()) { sendError("wifi_not_connected"); return false; }
  if (bridgeUrl.isEmpty() || apiKey.isEmpty()) { sendError("bridge_not_configured"); return false; }
  WiFiClient plainClient;
  WiFiClientSecure secureClient;
  HTTPClient http;
  String url = bridgeUrl + path;
  const bool useTls = bridgeUrl.startsWith("https://");
  if (useTls) secureClient.setCACert(ALEXA_REMOTE_ROOT_CA);
  const bool started = useTls ? http.begin(secureClient, url) : http.begin(plainClient, url);
  if (!started) { sendError("bridge_start_failed"); return false; }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + apiKey);
  String body;
  serializeJson(payload, body);
  int status = http.POST(body);
  String raw = http.getString();
  http.end();
  if (status < 200 || status >= 300) {
    response["ok"] = false;
    response["http_status"] = status;
    response["detail"] = raw.substring(0, 180);
    return false;
  }
  DeserializationError error = deserializeJson(response, raw);
  if (error) { response["ok"] = true; response["raw"] = raw.substring(0, 180); }
  return true;
}
void handleCommand(const String &line) {
  JsonDocument incoming;
  if (deserializeJson(incoming, line)) { sendError("invalid_json"); return; }
  const char *command = incoming["cmd"] | "";
  JsonDocument payload, response;
  if (!strcmp(command, "PING")) {
    response["ok"] = true; response["wifi"] = WiFi.status() == WL_CONNECTED;
    response["ip"] = WiFi.localIP().toString(); sendReply(response); return;
  }
  if (!strcmp(command, "WIFI_SETUP")) {
    forceWifiPortal = true;
    WiFi.mode(WIFI_STA);
    bool connected = ensureWifi();
    response["ok"] = connected;
    response["wifi"] = WiFi.status() == WL_CONNECTED;
    response["ip"] = WiFi.localIP().toString();
    response["configured"] = !bridgeUrl.isEmpty() && apiKey.length() >= 24;
    if (!connected) response["error"] = "wifi_setup_not_completed";
    sendReply(response);
    return;
  }
  if (!strcmp(command, "CONFIG")) {
    const char *url = incoming["bridge"] | "";
    const char *key = incoming["key"] | "";
    if ((strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || strlen(url) > 180 || strlen(key) < 24 || strlen(key) > 160) {
      sendError("invalid_bridge_config"); return;
    }
    bridgeUrl = url; while (bridgeUrl.endsWith("/")) bridgeUrl.remove(bridgeUrl.length()-1);
    apiKey = key;
    prefs.begin("alexa-remote", false); prefs.putString("bridge", bridgeUrl); prefs.putString("key", apiKey); prefs.end();
    response["ok"] = true; response["configured"] = true; sendReply(response); return;
  }
  const char *action = incoming["action"] | "";
  if (!strcmp(command, "DEVICE_LIST")) {
    if (!postJson("/api/devices", payload, response)) { sendReply(response); return; }
    sendReply(response); return;
  }
  if (!strcmp(command, "COMMAND")) {
    payload["device"] = incoming["device"] | "";
    if (!strcmp(action, "volume_up") || !strcmp(action, "volume_down")) {
      trackedVolume += !strcmp(action, "volume_up") ? 5 : -5;
      trackedVolume = constrain(trackedVolume, 0, 100);
      prefs.begin("alexa-remote", false);
      prefs.putInt("volume", trackedVolume);
      prefs.end();
      payload["action"] = "set_volume";
      payload["value"] = trackedVolume;
    } else {
      payload["action"] = action;
      if (!strcmp(action, "mute")) {
        trackedVolume = 0;
        prefs.begin("alexa-remote", false);
        prefs.putInt("volume", trackedVolume);
        prefs.end();
      }
      if (incoming["value"].is<int>()) payload["value"] = incoming["value"].as<int>();
    }
    if (incoming["text"].is<const char*>()) payload["text"] = incoming["text"].as<const char*>();
    if (!postJson("/api/command", payload, response)) { sendReply(response); return; }
    sendReply(response); return;
  }
  if (!strcmp(command, "AUTH_STATUS")) {
    if (!postJson("/api/auth/status", payload, response)) { sendReply(response); return; }
    sendReply(response); return;
  }
  sendError("unknown_command");
}
void setup() {
  Serial.begin(115200);
  FlipperSerial.begin(115200, SERIAL_8N1, FLIPPER_RX_PIN, FLIPPER_TX_PIN);
  prefs.begin("alexa-remote", true);
  bridgeUrl = prefs.getString("bridge", "");
  apiKey = prefs.getString("key", "");
  trackedVolume = prefs.getInt("volume", 30);
  prefs.end();
  WiFi.mode(WIFI_STA);
  FlipperSerial.println("{\"event\":\"ready\",\"firmware\":\"0.1.0\"}");
}
void loop() {
  while (FlipperSerial.available()) {
    char c = (char)FlipperSerial.read();
    if (c == '\n') {
      lineBuffer.trim();
      if (lineBuffer.length()) handleCommand(lineBuffer);
      lineBuffer = "";
    } else if (c != '\r' && lineBuffer.length() < 512) lineBuffer += c;
    else if (lineBuffer.length() >= 512) { lineBuffer = ""; sendError("line_too_long"); }
  }
  delay(2);
}
