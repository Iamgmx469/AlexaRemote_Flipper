import test, { before, after } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createServer } from "node:net";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";

let child;
let baseUrl;
let dataDir;
let apiKey = "test-bridge-key-with-sufficient-length";

async function freePort() {
  const server = createServer();
  await new Promise(resolve => server.listen(0, "127.0.0.1", resolve));
  const { port } = server.address();
  await new Promise(resolve => server.close(resolve));
  return port;
}

before(async () => {
  const port = await freePort();
  const proxyPort = await freePort();
  dataDir = await mkdtemp(path.join(tmpdir(), "alexa-bridge-test-"));
  baseUrl = `http://127.0.0.1:${port}`;
  child = spawn(process.execPath, ["src/server.js"], {
    cwd: process.cwd(),
    env: {
      ...process.env,
      PORT: String(port),
      PROXY_PORT: String(proxyPort),
      BRIDGE_API_KEY: apiKey,
      ALEXA_AUTH_FILE: path.join(dataDir, "auth.json"),
      PROXY_OWN_IP: "127.0.0.1"
    },
    stdio: "ignore"
  });

  let started = false;
  for (let attempt = 0; attempt < 50; attempt++) {
    if (child.exitCode !== null) throw new Error("Bridge exited before starting");
    try {
      const response = await fetch(`${baseUrl}/health`);
      if (response.ok) { started = true; break; }
    } catch {}
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  assert.equal(started, true, "bridge should start and expose health endpoint");
});

after(async () => {
  if (child && child.exitCode === null) child.kill("SIGTERM");
  if (dataDir) await rm(dataDir, { recursive: true, force: true });
});

test("health endpoint is public and reports unauthenticated state", async () => {
  const response = await fetch(`${baseUrl}/health`);
  const body = await response.json();
  assert.equal(response.status, 200);
  assert.equal(body.ok, true);
  assert.equal(body.authenticated, false);
  assert.equal(body.authState, "not_authenticated");
});

test("API rejects requests without a valid bearer key", async () => {
  const response = await fetch(`${baseUrl}/api/auth/status`);
  assert.equal(response.status, 401);
  assert.deepEqual(await response.json(), { error: "unauthorized" });
});

test("API accepts the configured key but reports Amazon as not yet authenticated", async () => {
  const response = await fetch(`${baseUrl}/api/auth/status`, {
    headers: { Authorization: `Bearer ${apiKey}` }
  });
  const body = await response.json();
  assert.equal(response.status, 200);
  assert.equal(body.authenticated, false);
  assert.equal(body.state, "not_authenticated");
});

test("Amazon sign-in starts its local proxy and exposes the login URL", async () => {
  const started = await fetch(`${baseUrl}/api/auth/start`, {
    method: "POST",
    headers: { Authorization: `Bearer ${apiKey}`, "Content-Type": "application/json" },
    body: "{}"
  });
  assert.equal(started.status, 202);

  let status;
  for (let attempt = 0; attempt < 30; attempt++) {
    const response = await fetch(`${baseUrl}/api/auth/status`, {
      headers: { Authorization: `Bearer ${apiKey}` }
    });
    status = await response.json();
    if (status.state === "waiting_for_amazon_login") break;
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  assert.equal(status.state, "waiting_for_amazon_login");
  assert.match(status.loginUrl, /^http:\/\/127\.0\.0\.1:\d+\/?$/);
});

test("setup panel is served without exposing the bridge API key", async () => {
  const response = await fetch(baseUrl + "/");
  const html = await response.text();
  assert.equal(response.status, 200);
  assert.match(html, /Start Amazon sign-in/);
  assert.match(html, /Sign-in link host did not match this bridge/);
  assert.equal(html.includes(apiKey), false);
});

test("device discovery and commands stay unavailable until Amazon authentication", async () => {
  const headers = { Authorization: `Bearer ${apiKey}`, "Content-Type": "application/json" };
  const devices = await fetch(baseUrl + "/api/devices", { headers });
  assert.equal(devices.status, 503);
  assert.deepEqual(await devices.json(), { error: "not_authenticated", state: "waiting_for_amazon_login" });

  const command = await fetch(baseUrl + "/api/command", {
    method: "POST",
    headers,
    body: JSON.stringify({ device: "default", action: "play" })
  });
  assert.equal(command.status, 503);
  assert.deepEqual(await command.json(), { error: "not_authenticated", state: "waiting_for_amazon_login" });
});
