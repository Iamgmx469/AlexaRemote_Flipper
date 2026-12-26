import express from "express";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import AlexaRemote from "alexa-remote2";

const app = express();
app.disable("x-powered-by");
app.use(express.json({ limit: "16kb" }));
app.use(express.static(new URL("../public", import.meta.url).pathname));

const PORT = Number(process.env.PORT || 8080);
const API_KEY = process.env.BRIDGE_API_KEY || "";
const AUTH_FILE = process.env.ALEXA_AUTH_FILE || "/data/alexa-cookie-data.json";
const AMAZON_PAGE = process.env.AMAZON_PAGE || "amazon.co.uk";
const PROXY_OWN_IP = process.env.PROXY_OWN_IP || "127.0.0.1";
const PROXY_PORT = Number(process.env.PROXY_PORT || 3456);

let alexa = null;
let ready = false;
let authState = "not_authenticated";
let authError = null;
let authStarting = false;
let loginUrl = null;

function saveAuth(cookieData) {
  if (!cookieData || typeof cookieData !== "object") return;
  fs.mkdirSync(path.dirname(AUTH_FILE), { recursive: true, mode: 0o700 });
  const temp = AUTH_FILE + ".tmp";
  fs.writeFileSync(temp, JSON.stringify(cookieData), { mode: 0o600 });
  fs.renameSync(temp, AUTH_FILE);
  try { fs.chmodSync(AUTH_FILE, 0o600); } catch {}
}
function loadAuth() {
  if (!fs.existsSync(AUTH_FILE)) return null;
  try { return JSON.parse(fs.readFileSync(AUTH_FILE, "utf8")); }
  catch {
    authError = "Saved Amazon session data is unreadable";
    authState = "reauthentication_required";
    return null;
  }
}
function safeEqual(a, b) {
  if (typeof a !== "string" || typeof b !== "string") return false;
  const aa = Buffer.from(a), bb = Buffer.from(b);
  return aa.length === bb.length && crypto.timingSafeEqual(aa, bb);
}
function requireKey(req, res, next) {
  const supplied = req.get("authorization")?.replace(/^Bearer\s+/i, "");
  if (!API_KEY || !safeEqual(supplied, API_KEY)) return res.status(401).json({ error: "unauthorized" });
  next();
}
function callAlexa(method, ...args) {
  return new Promise((resolve, reject) => {
    if (typeof alexa?.[method] !== "function") return reject(new Error("Unsupported Alexa operation: " + method));
    alexa[method](...args, (err, result) => err ? reject(err) : resolve(result));
  });
}
function startAlexa(savedCookieData) {
  return new Promise((resolve, reject) => {
    const client = new AlexaRemote();
    let settled = false;
    ready = false;
    authState = savedCookieData ? "restoring_session" : "starting_amazon_login";
    authError = null;
    loginUrl = null;

    client.on("cookie", () => {
      // The upstream library documents cookieData as the complete refreshable
      // registration payload. Never log or return this value.
      try { saveAuth(client.cookieData); }
      catch (error) { console.error("Could not save Amazon session:", error.message); }
    });
    client.on("ws-error", () => console.warn("Alexa push connection reported an error"));
    client.on("ws-disconnect", () => console.warn("Alexa push connection disconnected"));

    client.init({
      cookie: savedCookieData?.localCookie || savedCookieData?.cookie || undefined,
      formerRegistrationData: savedCookieData || undefined,
      macDms: savedCookieData?.macDms || undefined,
      proxyOnly: !savedCookieData,
      setupProxy: !savedCookieData,
      proxyOwnIp: PROXY_OWN_IP,
      proxyPort: PROXY_PORT,
      amazonPage: AMAZON_PAGE,
      acceptLanguage: "en-GB",
      bluetooth: false,
      notifications: false,
      usePushConnection: false 
    }, (error) => {
      if (error) {
        const message = String(error.message || error);
        const url = message.match(/https?:\/\/[^\s]+/i)?.[0];
        if (url && !savedCookieData) {
          loginUrl = url;
          authState = "waiting_for_amazon_login";
          console.info("Amazon sign-in proxy ready:", url);
          return; // The documented proxy flow calls init callback again after login.
        }
        authError = "Amazon authentication failed; inspect private bridge logs.";
        authState = savedCookieData ? "reauthentication_required" : "authentication_failed";
        if (!settled) { settled = true; reject(error); }
        return;
      }
      alexa = client;
      ready = true;
      authState = "authenticated";
      authError = null;
      loginUrl = null;
      if (!settled) { settled = true; resolve(client); }
    });
  });
}

app.get("/health", (_req, res) => res.json({
  ok: true,
  authenticated: ready,
  authState,
  authError
}));
app.use("/api", requireKey);

app.post("/api/auth/start", (_req, res) => {
  if (ready) return res.json({ state: "authenticated" });
  if (authStarting) return res.status(202).json({ state: authState });
  authStarting = true;
  startAlexa(null).catch(error => console.error("Amazon sign-in failed:", error.message || error))
    .finally(() => { authStarting = false; });
  res.status(202).json({ state: "starting_amazon_login", proxyHost: PROXY_OWN_IP, proxyPort: PROXY_PORT });
});
const authStatus = (_req, res) => res.json({
  authenticated: ready,
  state: authState,
  loginUrl,
  error: authError
});
app.get("/api/auth/status", authStatus);
app.post("/api/auth/status", authStatus);

const listDevices = async (_req, res) => {
  if (!ready) return res.status(503).json({ error: "not_authenticated", state: authState });
  try {
    const result = await callAlexa("getDevices");
    const devices = Array.isArray(result?.devices) ? result.devices : [];
    const echoes = devices.filter(device => {
      const family = String(device.deviceFamily || "").toUpperCase();
      const type = String(device.deviceType || "").toLowerCase();
      return family === "ECHO" || family === "WHA" || type.includes("echo");
    });
    res.json({ devices: echoes.map(device => ({
      serialNumber: device.serialNumber,
      name: device.accountName || device.deviceName || device.serialNumber,
      family: device.deviceFamily || "ECHO"
    })) });
  } catch (error) {
    res.status(502).json({ error: "device_lookup_failed", detail: String(error.message || error) });
  }
};
app.get("/api/devices", listDevices);
app.post("/api/devices", listDevices);

app.post("/api/command", async (req, res) => {
  if (!ready) return res.status(503).json({ error: "not_authenticated", state: authState });
  const { device, action, value, text: phrase } = req.body || {};
  if (typeof device !== "string" || !device.trim() || device.length > 128) return res.status(400).json({ error: "invalid_device" });

  try {
    let targetDevice = device;
    if (device === "default") {
      const inventory = await callAlexa("getDevices");
      const echoes = (inventory?.devices || []).filter(item => {
        const family = String(item.deviceFamily || "").toUpperCase();
        const type = String(item.deviceType || "").toLowerCase();
        return family === "ECHO" || family === "WHA" || type.includes("echo");
      });
      if (!echoes.length) return res.status(404).json({ error: "no_echo_devices_found" });
      targetDevice = echoes[0].serialNumber;
    }
    let result;
    if (action === "set_volume" || action === "mute") {
      const volume = action === "mute" ? 0 : Number(value);
      if (!Number.isInteger(volume) || volume < 0 || volume > 100) return res.status(400).json({ error: "invalid_volume", expected: "integer 0-100" });
      result = await callAlexa("sendMessage", targetDevice, "volume", volume);
    } else if (action === "announce") {
      if (typeof phrase !== "string" || !phrase.trim() || phrase.length > 250) return res.status(400).json({ error: "invalid_announcement" });
      result = await callAlexa("sendSequenceCommand", targetDevice, "speak", phrase.trim(), undefined);
    } else if (action === "text_command") {
      if (typeof phrase !== "string" || !phrase.trim() || phrase.length > 250) return res.status(400).json({ error: "invalid_text_command" });
      result = await callAlexa("sendSequenceCommand", targetDevice, "textCommand", phrase.trim(), undefined);
    } else if (["play", "pause", "next", "previous"].includes(action)) {
      result = await callAlexa("sendMessage", targetDevice, action, null);
    } else {
      return res.status(400).json({ error: "unsupported_action" });
    }
    res.json({ ok: true, result: result ?? null });
  } catch (error) {
    res.status(502).json({ error: "amazon_command_failed", detail: String(error.message || error) });
  }
});

const savedCookieData = loadAuth();
if (savedCookieData) {
  // Prevent a parallel first-time login from racing session restoration.
  authStarting = true;
  startAlexa(savedCookieData)
    .catch(error => console.error("Saved Amazon session could not be restored:", error.message || error))
    .finally(() => { authStarting = false; });
}
if (PROXY_OWN_IP === "127.0.0.1" || PROXY_OWN_IP === "localhost") console.warn("Set PROXY_OWN_IP to the public hostname used for the Amazon sign-in proxy.");
app.listen(PORT, "0.0.0.0", () => console.log(`Alexa Remote bridge listening on :${PORT}`));
