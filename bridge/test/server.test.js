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

before(async () => {
  const portServer = createServer();
  await new Promise(resolve => portServer.listen(0, "127.0.0.1", resolve));
  const { port } = portServer.address();
  await new Promise(resolve => portServer.close(resolve));

  dataDir = await mkdtemp(path.join(tmpdir(), "alexa-bridge-test-"));
  baseUrl = `http://127.0.0.1:${port}`;
  child = spawn(process.execPath, ["src/server.js"], {
    cwd: process.cwd(),
    env: {
      ...process.env,
      PORT: String(port),
      BRIDGE_API_KEY: "test-bridge-key-with-sufficient-length",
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
    headers: { Authorization: "Bearer test-bridge-key-with-sufficient-length" }
  });
  const body = await response.json();
  assert.equal(response.status, 200);
  assert.equal(body.authenticated, false);
  assert.equal(body.state, "not_authenticated");
});
