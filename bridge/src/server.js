import express from "express";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import AlexaRemote from "alexa-remote2";

const app = express();
app.use(express.json({ limit: "16kb" }));

const PORT = Number(process.env.PORT || 8080);
const API_KEY = process.env.BRIDGE_API_KEY;
const AUTH_FILE = process.env.ALEXA_AUTH_FILE || "/data/alexa-auth.json";
const AMAZON_DOMAIN = process.env.AMAZON_DOMAIN || "amazon.co.uk";
const ALEXA_HOST = process.env.ALEXA_SERVICE_HOST || "alexa.amazon.co.uk";
const AUTH = fs.existsSync(AUTH_FILE) ? JSON.parse(fs.readFileSync(AUTH_FILE, "utf8")) : null;
let alexa = null;
let ready = false;

function saveAuth(value) {
  fs.mkdirSync(path.dirname(AUTH_FILE), { recursive: true });
  const temp = AUTH_FILE + ".tmp";
  fs.writeFileSync(temp, JSON.stringify(value), { mode: 0o600 });
  fs.renameSync(temp, AUTH_FILE);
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
function connect(cookie) {
  return new Promise((resolve, reject) => {
    const client = new AlexaRemote();
    let settled = false;
    client.init({
      cookie,
      amazonPage: AMAZON_DOMAIN,
      alexaServiceHost: ALEXA_HOST,
      acceptLanguage: "en-GB",
      proxyOwnIp: process.env.PROXY_OWN_IP || "127.0.0.1",
      proxyPort: Number(process.env.PROXY_PORT || 3456),
      bluetooth: false,
      logger: console
    }, (err) => {
      // alexa-cookie2 uses an initial "open this URL" callback while proxy auth is pending.
      if (err && /open http/i.test(String(err))) {
        console.log("Amazon sign-in proxy started; complete sign-in using the displayed URL.");
        return;
      }
      if (err) {
        if (!settled) { settled = true; reject(err); }
        return;
      }
      ready = true;
      alexa = client;
      if (!settled) { settled = true; resolve(client); }
    });
    client.on?.("cookie", (newCookie) => {
      if (newCookie) saveAuth(newCookie);
    });
  });
}

app.get("/health", (_req, res) => res.json({ ok: true, authenticated: ready }));
app.use("/api", requireKey);

app.get("/api/devices", async (_req, res) => {
  if (!ready || !alexa) return res.status(503).json({ error: "not_authenticated" });
  try {
    const devices = await new Promise((resolve, reject) => alexa.getDevices((err, result) => err ? reject(err) : resolve(result)));
    const echoes = (devices?.devices || []).filter(d => /echo/i.test(String(d.deviceFamily || d.deviceType || "")));
    res.json({ devices: echoes.map(d => ({ serialNumber: d.serialNumber, name: d.accountName || d.deviceName || d.serialNumber, family: d.deviceFamily || d.deviceType })) });
  } catch (e) { res.status(502).json({ error: "device_lookup_failed", detail: String(e.message || e) }); }
});

app.post("/api/command", async (req, res) => {
  if (!ready || !alexa) return res.status(503).json({ error: "not_authenticated" });
  const { device, action, value, text } = req.body || {};
  if (typeof device !== "string" || device.length > 128) return res.status(400).json({ error: "invalid_device" });
  const allowed = new Set(["volume_up", "volume_down", "mute", "unmute", "play", "pause", "next", "previous", "announce"]);
  if (!allowed.has(action)) return res.status(400).json({ error: "unsupported_action" });
  if (action === "announce" && (typeof text !== "string" || !text.trim() || text.length > 250)) return res.status(400).json({ error: "invalid_announcement" });
  // Command names are intentionally mapped only after verifying exact upstream method signatures.
  res.status(501).json({ error: "command_adapter_pending", message: "The upstream command method and device identifier mapping must be verified against a real Echo before enabling controls." });
});

if (AUTH) {
  try { await connect(AUTH); }
  catch (e) { console.error("Saved Alexa session could not be restored:", e.message || e); }
}
app.listen(PORT, "0.0.0.0", () => console.log(`Alexa Remote bridge listening on :${PORT}`));
