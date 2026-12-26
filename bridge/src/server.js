import express from "express";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import AlexaRemote from "alexa-remote2";

const app = express();
app.disable("x-powered-by");
app.use(express.json({ limit: "16kb" }));

const PORT = Number(process.env.PORT || 8080);
const API_KEY = process.env.BRIDGE_API_KEY;
const AUTH_FILE = process.env.ALEXA_AUTH_FILE || "/data/alexa-auth.json";
const AMAZON_DOMAIN = process.env.AMAZON_DOMAIN || "amazon.co.uk";
const ALEXA_HOST = process.env.ALEXA_SERVICE_HOST || "alexa.amazon.co.uk";
let alexa = null;
let ready = false;
let authState = "not_authenticated";
let authError = null;
let authStarting = false;

function saveAuth(value) {
  if (!value?.cookie || !value?.formerRegistrationData) return;
  fs.mkdirSync(path.dirname(AUTH_FILE), { recursive: true });
  const temp = AUTH_FILE + ".tmp";
  fs.writeFileSync(temp, JSON.stringify(value), { mode: 0o600 });
  fs.renameSync(temp, AUTH_FILE);
}
function loadAuth() {
  if (!fs.existsSync(AUTH_FILE)) return null;
  try { return JSON.parse(fs.readFileSync(AUTH_FILE, "utf8")); }
  catch { authError = "Saved authentication file is invalid JSON"; authState = "reauthentication_required"; return null; }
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
function callbackCall(target, method, args) {
  return new Promise((resolve, reject) => {
    if (typeof target?.[method] !== "function") return reject(new Error(`Unsupported library operation: ${method}`));
    target[method](...args, (err, result) => err ? reject(err) : resolve(result));
  });
}
function initAlexa(savedAuth) {
  return new Promise((resolve, reject) => {
    const client = new AlexaRemote();
    let settled = false;
    authState = savedAuth ? "restoring_session" : "waiting_for_amazon_login";
    authError = null;

    // alexa-remote2's proxy flow first calls back with an instruction to open
    // the proxy URL, then calls back again after Amazon login completes.
    client.init({
      authMethod: "proxy",
      cookie: savedAuth?.cookie || undefined,
      formerRegistrationData: savedAuth?.formerRegistrationData || undefined,
      amazonPage: AMAZON_DOMAIN,
      alexaServiceHost: ALEXA_HOST,
      acceptLanguage: "en-GB",
      proxyOwnIp: process.env.PROXY_OWN_IP || "127.0.0.1",
      proxyPort: Number(process.env.PROXY_PORT || 3456),
      bluetooth: false,
      logger: { info: (...args) => console.info("[alexa]", ...args), warn: (...args) => console.warn("[alexa]", ...args), error: (...args) => console.error("[alexa]", ...args), debug: () => {} }
    }, (err) => {
      if (err && /open http/i.test(String(err))) {
        authState = "waiting_for_amazon_login";
        console.info("Amazon login proxy is ready. Open the exact URL printed by alexa-remote2.");
        return;
      }
      if (err) {
        authError = String(err.message || err);
        authState = savedAuth ? "reauthentication_required" : "authentication_failed";
        if (!settled) { settled = true; reject(err); }
        return;
      }
      ready = true;
      alexa = client;
      authState = "authenticated";
      authError = null;
      if (!settled) { settled = true; resolve(client); }
    });

    client.on?.("cookie", (cookieData) => {
      // Keep the library's complete refreshed auth payload; never log it.
      // alexa-remote2 emits this again when its session is refreshed.
      try {
        const payload = {
          cookie: client.cookie || cookieData,
          formerRegistrationData: client.formerRegistrationData
        };
        saveAuth(payload);
      } catch (e) {
        console.error("Could not persist refreshed Alexa session:", e.message || e);
      }
    });
    client.on?.("ws-disconnect", () => console.warn("Alexa push connection disconnected"));
  });
}

app.get("/health", (_req, res) => res.json({
  ok: true,
  authenticated: ready,
  authState,
  authError: authError ? "Authentication needs attention; check private bridge logs." : null
}));

app.use("/api", requireKey);

app.post("/api/auth/start", (_req, res) => {
  if (ready) return res.json({ state: "authenticated" });
  if (authStarting) return res.status(202).json({ state: authState });
  authStarting = true;
  initAlexa(null).catch((e) => {
    console.error("Alexa sign-in failed:", e.message || e);
  }).finally(() => { authStarting = false; });
  // The proxy URL is printed by alexa-remote2 in the private server logs.
  // Do not return or expose session material through this API.
  res.status(202).json({
    state: "starting",
    instruction: "Open the Amazon login-proxy URL shown in the private bridge logs. Keep that exact host/IP and port; complete Amazon sign-in and app-based verification there."
  });
});

app.get("/api/auth/status", (_req, res) => res.json({
  authenticated: ready,
  state: authState,
  error: authError ? "Authentication needs attention; inspect private bridge logs." : null
}));

app.get("/api/devices", async (_req, res) => {
  if (!ready || !alexa) return res.status(503).json({ error: "not_authenticated", state: authState });
  try {
    const result = await callbackCall(alexa, "getDevices", []);
    const devices = result?.devices || [];
    // Echo device families vary by generation; omit app devices and smart-home accessories.
    const echoes = devices.filter(d => {
      const family = String(d.deviceFamily || "").toUpperCase();
      const type = String(d.deviceType || "").toLowerCase();
      return family === "ECHO" || family === "WHA" || type.includes("echo");
    });
    res.json({ devices: echoes.map(d => ({
      serialNumber: d.serialNumber,
      name: d.accountName || d.deviceName || d.serialNumber,
      family: d.deviceFamily || "ECHO"
    })) });
  } catch (e) {
    res.status(502).json({ error: "device_lookup_failed", detail: String(e.message || e) });
  }
});

app.post("/api/command", async (req, res) => {
  if (!ready || !alexa) return res.status(503).json({ error: "not_authenticated", state: authState });
  const { device, action, value, text: announcement } = req.body || {};
  if (typeof device !== "string" || !device.trim() || device.length > 128) return res.status(400).json({ error: "invalid_device" });

  try {
    let result;
    if (action === "set_volume" || action === "mute") {
      const volume = action === "mute" ? 0 : Number(value);
      if (!Number.isInteger(volume) || volume < 0 || volume > 100) return res.status(400).json({ error: "invalid_volume", expected: "integer 0-100" });
      result = await callbackCall(alexa, "sendSequenceCommand", [device, "Alexa.DeviceControls.Volume", volume]);
    } else if (action === "announce") {
      if (typeof announcement !== "string" || !announcement.trim() || announcement.length > 250) return res.status(400).json({ error: "invalid_announcement" });
      result = await callbackCall(alexa, "sendSequenceCommand", [device, "Alexa.Speak", announcement.trim()]);
    } else if (action === "text_command") {
      if (typeof announcement !== "string" || !announcement.trim() || announcement.length > 250) return res.status(400).json({ error: "invalid_text_command" });
      result = await callbackCall(alexa, "sendSequenceCommand", [device, "textCommand", announcement.trim()]);
    } else if (["play", "pause", "next", "previous"].includes(action)) {
      const type = { play: "PlayCommand", pause: "PauseCommand", next: "NextCommand", previous: "PreviousCommand" }[action];
      result = await callbackCall(alexa, "sendMessage", [device, { type }]);
    } else {
      return res.status(400).json({ error: "unsupported_action" });
    }
    res.json({ ok: true, result: result ?? null });
  } catch (e) {
    res.status(502).json({ error: "amazon_command_failed", detail: String(e.message || e) });
  }
});

const savedAuth = loadAuth();
if (savedAuth) {
  initAlexa(savedAuth).catch((e) => console.error("Saved Alexa session could not be restored:", e.message || e));
}
app.listen(PORT, "0.0.0.0", () => console.log(`Alexa Remote bridge listening on :${PORT}`));
