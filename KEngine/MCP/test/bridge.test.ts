import { test } from "node:test";
import assert from "node:assert/strict";
import net from "node:net";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { BridgeClient } from "../src/bridge.js";

let counter = 0;

type Msg = { id: string; op: string; token?: string; args?: unknown; v?: number; deadlineMs?: number };

function send(sock: net.Socket, obj: object) {
  const body = Buffer.from(JSON.stringify(obj), "utf8");
  const head = Buffer.alloc(4);
  head.writeUInt32LE(body.length);
  sock.write(Buffer.concat([head, body]));
}

class FakeBridge {
  server = net.createServer();
  pipe = `\\\\.\\pipe\\krampus-mcp-test-${process.pid}-${++counter}`;
  token = "tok-" + counter;
  received: Msg[] = [];
  sockets: net.Socket[] = [];
  silent = false; // do not answer non-hello requests
  onRequest: ((s: net.Socket, m: Msg) => void) | null = null; // replaces the answer to non-hello requests
  constructor(readonly root = fs.mkdtempSync(path.join(os.tmpdir(), "krampus-mcp-"))) {}

  async start() {
    this.server.on("connection", (s) => {
      this.sockets.push(s);
      let buf = Buffer.alloc(0);
      s.on("error", () => {});
      s.on("data", (d: Buffer) => {
        buf = Buffer.concat([buf, d]);
        while (buf.length >= 4 && buf.length >= 4 + buf.readUInt32LE(0)) {
          const n = buf.readUInt32LE(0);
          const m: Msg = JSON.parse(buf.subarray(4, 4 + n).toString("utf8"));
          buf = buf.subarray(4 + n);
          this.received.push(m);
          if (m.op === "hello") {
            if (m.token === this.token) send(s, { id: m.id, ok: true, result: { bridgeProtocol: 1 } });
            else s.destroy();
          } else if (this.onRequest) {
            this.onRequest(s, m);
          } else if (!this.silent) {
            send(s, { id: m.id, ok: true, result: { playing: false }, warnings: [], durationMs: 1, revision: 0 });
          }
        }
      });
    });
    await new Promise<void>((r) => this.server.listen(this.pipe, r));
    this.writeJson();
  }
  writeJson() {
    fs.mkdirSync(path.join(this.root, "Saved", "MCP"), { recursive: true });
    fs.writeFileSync(path.join(this.root, "Saved", "MCP", "bridge.json"),
      JSON.stringify({ pipe: this.pipe, token: this.token, pid: process.pid, bridgeProtocol: 1 }));
  }
  removeJson() { fs.rmSync(path.join(this.root, "Saved", "MCP", "bridge.json"), { force: true }); }
  /** Like McpBridge::Stop during a hot reload: EDITOR_RELOADING, pipe closed, bridge.json deleted. */
  reloadOnRequest() {
    this.onRequest = (s, m) => {
      this.server.close(); // the old pipe takes no new connection
      send(s, { id: m.id, ok: false, error: { code: "EDITOR_RELOADING", message: "reloading", retryable: true } });
      setTimeout(() => { s.destroy(); this.removeJson(); }, 20);
    };
  }
  dropClients() { this.sockets.forEach((s) => s.destroy()); this.sockets = []; }
  async stop() {
    this.dropClients();
    await new Promise<void>((r) => this.server.close(() => r()));
    fs.rmSync(this.root, { recursive: true, force: true });
  }
}

test("rejects when bridge.json is missing", async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), "krampus-mcp-"));
  const c = new BridgeClient(root);
  const t0 = Date.now();
  const r = await c.call("editor_get_state", {});
  c.close();
  fs.rmSync(root, { recursive: true, force: true });
  assert.equal(r.ok, false);
  if (!r.ok) {
    assert.equal(r.error.code, "EDITOR_NOT_CONNECTED");
    assert.equal(r.error.retryable, true);
  }
  assert.ok(Date.now() - t0 < 3000);
});

test("sends hello then the request", async () => {
  const b = new FakeBridge();
  await b.start();
  const c = new BridgeClient(b.root);
  try {
    const r = await c.call("editor_get_state", {});
    assert.equal(r.ok, true);
    assert.equal(b.received[0].op, "hello");
    assert.equal(b.received[0].token, b.token);
    assert.equal(b.received[0].v, 1);
    assert.equal(b.received[1].op, "editor_get_state");
    assert.deepEqual(b.received[1].args, {});
    assert.equal(b.received[1].v, 1);
  } finally { c.close(); await b.stop(); }
});

test("reconnects after the pipe closes", async () => {
  const b = new FakeBridge();
  await b.start();
  const c = new BridgeClient(b.root);
  try {
    assert.equal((await c.call("editor_get_state", {})).ok, true);
    b.dropClients();
    b.token = "new-token"; // like a hot reload: new token in bridge.json
    b.writeJson();
    const r = await c.call("editor_get_state", {});
    assert.equal(r.ok, true);
    assert.equal(b.received.filter((m) => m.op === "hello").length, 2);
  } finally { c.close(); await b.stop(); }
});

test("times out", async () => {
  const b = new FakeBridge();
  b.silent = true;
  await b.start();
  const c = new BridgeClient(b.root);
  try {
    const t0 = Date.now();
    const r = await c.call("play_start", {}, 300);
    assert.equal(r.ok, false);
    if (!r.ok) { // a write that may have run is never "retryable"
      assert.equal(r.error.code, "TIMEOUT"); assert.equal(r.error.retryable, false);
      assert.deepEqual(r.error.details, { mayHaveRun: true });
    }
    assert.ok(Date.now() - t0 < 2000);
    const read = await c.call("editor_get_state", {}, 300);
    assert.equal(read.ok, false);
    if (!read.ok) { assert.equal(read.error.code, "TIMEOUT"); assert.equal(read.error.retryable, true); }
  } finally { c.close(); await b.stop(); }
});

test("a write whose connection is lost after sending is not retried nor retryable", async () => {
  const b = new FakeBridge();
  b.onRequest = (s) => s.destroy();
  await b.start();
  const c = new BridgeClient(b.root);
  try {
    const r = await c.call("actor_create", { class: "EmptyActor" }, 3000);
    assert.equal(r.ok, false);
    if (!r.ok) {
      assert.equal(r.error.code, "EDITOR_NOT_CONNECTED"); assert.equal(r.error.retryable, false);
      assert.deepEqual(r.error.details, { mayHaveRun: true });
    }
    assert.equal(b.received.filter((m) => m.op === "actor_create").length, 1);
  } finally { c.close(); await b.stop(); }
});

test("a read answered EDITOR_RELOADING is retried once bridge.json is back", async () => {
  const a = new FakeBridge();
  a.reloadOnRequest();
  await a.start();
  const b = new FakeBridge(a.root); // the reloaded editor: new pipe, new token, same project
  b.token = "after-reload";
  const c = new BridgeClient(a.root);
  const started = new Promise<void>((r) => setTimeout(() => r(b.start()), 500));
  try {
    const r = await c.call("editor_get_state", {});
    assert.equal(r.ok, true);
    assert.equal(a.received.filter((m) => m.op === "editor_get_state").length, 1);
    assert.equal(b.received.filter((m) => m.op === "editor_get_state").length, 1);
  } finally { c.close(); await a.stop(); await started; await b.stop(); }
});

test("a read answered EDITOR_RELOADING stays EDITOR_RELOADING when bridge.json does not come back", async () => {
  const a = new FakeBridge();
  a.reloadOnRequest();
  await a.start();
  const c = new BridgeClient(a.root);
  try {
    const t0 = Date.now();
    const r = await c.call("editor_get_state", {});
    assert.equal(r.ok, false);
    if (!r.ok) { assert.equal(r.error.code, "EDITOR_RELOADING"); assert.equal(r.error.retryable, true); }
    assert.ok(Date.now() - t0 < 6000);
  } finally { c.close(); await a.stop(); }
});

test("a read after the editor dropped a live connection is EDITOR_RELOADING, not EDITOR_NOT_CONNECTED", async () => {
  const a = new FakeBridge();
  await a.start();
  const c = new BridgeClient(a.root);
  try {
    assert.equal((await c.call("editor_get_state", {})).ok, true);
    a.dropClients(); // McpBridge::Stop closes idle connections without a word
    a.removeJson();
    await new Promise((r) => setTimeout(r, 50));
    const r = await c.call("editor_get_state", {});
    assert.equal(r.ok, false);
    if (!r.ok) assert.equal(r.error.code, "EDITOR_RELOADING");
  } finally { c.close(); await a.stop(); }
});
