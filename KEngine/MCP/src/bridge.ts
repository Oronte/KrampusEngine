import net from "node:net";
import fs from "node:fs";
import path from "node:path";
import { randomUUID } from "node:crypto";

export type BridgeError = { code: string; message: string; retryable: boolean; details?: unknown };
export type BridgeReply =
  | { ok: true; result: unknown; warnings?: string[] }
  | { ok: false; error: BridgeError };

const MAX_MESSAGE = 16 * 1024 * 1024;
const CONNECT_MS = 2000;
const RELOAD_WAIT_MS = 3000;   // a hot reload brings bridge.json back within about this
const RELOAD_GRACE_MS = 20000; // after a reload or a lost connection, a missing editor is reported as reloading for this long
const READ_OPS = new Set(["editor_get_state", "project_get_info", "class_list", "class_describe",
  "actor_list", "actor_get", "viewport_capture", "log_get"]);

const fail = (code: string, message: string, retryable: boolean, details?: unknown): BridgeReply =>
  ({ ok: false, error: { code, message, retryable, details } });

const notConnected = (why: string) => fail("EDITOR_NOT_CONNECTED",
  `Krampus editor not reachable (${why}). Open the Krampus editor on this project with the MCP bridge enabled in Editor Preferences.`, true);

type Pending = (r: BridgeReply) => void;

class Conn {
  private buf = Buffer.alloc(0);
  readonly pending = new Map<string, Pending>();
  closed = false;
  constructor(readonly sock: net.Socket, onClose: () => void) {
    sock.on("data", (d: Buffer) => this.onData(d));
    sock.on("error", () => {});
    sock.on("close", () => {
      this.closed = true;
      // Sent, no answer: the operation may have run (call() makes that final for writes).
      for (const p of this.pending.values()) p(fail("EDITOR_NOT_CONNECTED", "connection to the editor was lost", true, { mayHaveRun: true }));
      this.pending.clear();
      onClose();
    });
  }
  private onData(d: Buffer) {
    this.buf = Buffer.concat([this.buf, d]);
    while (this.buf.length >= 4) {
      const n = this.buf.readUInt32LE(0);
      if (n > MAX_MESSAGE) { this.sock.destroy(); return; }
      if (this.buf.length < 4 + n) return;
      const body = this.buf.subarray(4, 4 + n).toString("utf8");
      this.buf = this.buf.subarray(4 + n);
      let m: any;
      try { m = JSON.parse(body); } catch { console.error("bridge: bad JSON from editor"); continue; }
      const p = this.pending.get(m?.id);
      if (!p) continue;
      this.pending.delete(m.id);
      p(m.ok ? { ok: true, result: m.result ?? {}, warnings: m.warnings } : { ok: false, error: {
        code: m.error?.code ?? "INTERNAL_ERROR", message: m.error?.message ?? "", retryable: !!m.error?.retryable, details: m.error?.details } });
    }
  }
  request(op: string, args: object, extra: object, timeoutMs: number): Promise<BridgeReply> {
    if (this.closed || this.sock.destroyed) return Promise.resolve(fail("EDITOR_NOT_CONNECTED", "connection to the editor is closed", true));
    return new Promise((resolve) => {
      const id = randomUUID();
      const timer = setTimeout(() => {
        this.pending.delete(id);
        resolve(fail("TIMEOUT", `no answer from the editor within ${timeoutMs} ms (the operation may still have run)`, true, { mayHaveRun: true }));
      }, timeoutMs);
      this.pending.set(id, (r) => { clearTimeout(timer); resolve(r); });
      const body = Buffer.from(JSON.stringify({ v: 1, id, op, ...extra, args }), "utf8");
      const head = Buffer.alloc(4);
      head.writeUInt32LE(body.length);
      this.sock.write(Buffer.concat([head, body]));
    });
  }
}

export class BridgeClient {
  private conn: Conn | null = null;
  private connecting: Promise<Conn | BridgeReply> | null = null;
  private lostAt = -Infinity; // when the editor last answered EDITOR_RELOADING or dropped a live connection
  constructor(private projectRoot: string) {}

  close() { const c = this.conn; this.conn = null; c?.sock.destroy(); }

  private drop(conn: Conn) { if (this.conn === conn) this.conn = null; conn.sock.destroy(); }

  /** Connects; just after a reload, waits up to RELOAD_WAIT_MS for bridge.json to come back, else EDITOR_RELOADING. */
  private async connectOrWait(): Promise<Conn | BridgeReply> {
    const reloading = Date.now() - this.lostAt < RELOAD_GRACE_MS;
    const end = Date.now() + RELOAD_WAIT_MS;
    for (;;) {
      const c = await this.connect();
      if (c instanceof Conn || !reloading) return c;
      if (Date.now() >= end) return fail("EDITOR_RELOADING",
        "The editor closed its MCP bridge (hot reload, or the editor was closed) and it is not back yet: retry in a moment.", true);
      await new Promise((r) => setTimeout(r, 100));
    }
  }

  private connect(): Promise<Conn | BridgeReply> {
    return (this.connecting ??= this.doConnect().finally(() => { this.connecting = null; }));
  }

  private async doConnect(): Promise<Conn | BridgeReply> {
    let info: { pipe: string; token: string };
    try {
      info = JSON.parse(fs.readFileSync(path.join(this.projectRoot, "Saved", "MCP", "bridge.json"), "utf8"));
      if (!info.pipe || !info.token) throw new Error("incomplete bridge.json");
    } catch { return notConnected("Saved/MCP/bridge.json missing or unreadable"); }

    const sock = await new Promise<net.Socket | null>((resolve) => {
      const s = net.connect(info.pipe);
      const t = setTimeout(() => { s.destroy(); resolve(null); }, CONNECT_MS);
      s.once("connect", () => { clearTimeout(t); resolve(s); });
      s.once("error", () => { clearTimeout(t); resolve(null); });
    });
    if (!sock) return notConnected("pipe refused the connection");

    const conn = new Conn(sock, () => { if (this.conn === conn) { this.conn = null; this.lostAt = Date.now(); } });
    const hello = await conn.request("hello", {}, { token: info.token }, CONNECT_MS);
    if (!hello.ok) { sock.destroy(); return notConnected("handshake failed (bad token or editor reloading)"); }
    this.conn = conn;
    return conn;
  }

  /** Never throws. timeoutMs = total wait; the editor-side deadline is timeoutMs - 2000 (min 1). */
  async call(op: string, args: object, timeoutMs = 12000): Promise<BridgeReply> {
    const deadlineMs = timeoutMs > 2000 ? timeoutMs - 2000 : timeoutMs;
    const read = READ_OPS.has(op); // writes are never replayed: a lost reply is not proof the op did not run
    for (let attempt = 0; ; attempt++) {
      let conn = this.conn && !this.conn.closed ? this.conn : null;
      if (!conn) {
        const c = await this.connectOrWait();
        if (!(c instanceof Conn)) return c; // nothing was sent: safe to report as-is
        conn = c;
      }
      const r = await conn.request(op, args, { deadlineMs }, timeoutMs);
      if (r.ok) return r;
      if (r.error.code === "EDITOR_RELOADING") { this.lostAt = Date.now(); this.drop(conn); } // the editor is closing this pipe
      if ((r.error.details as { mayHaveRun?: boolean } | undefined)?.mayHaveRun && !read)
        return { ok: false, error: { ...r.error, retryable: false,
          message: r.error.message + "; check with editor_get_state before repeating the write" } };
      if (!read || attempt > 0 || !(r.error.code === "EDITOR_RELOADING" || r.error.code === "EDITOR_NOT_CONNECTED")) return r;
    }
  }
}
