// End-to-end check of the minimal agent loop against the REAL editor (it must be running on this project).
//   node KEngine/MCP/test/e2e.mjs                   12 steps, every write undone at the end, capture in Saved/MCP/e2e.png
//   node KEngine/MCP/test/e2e.mjs --expect-denied   editor in ReadOnly mode: reads succeed, actor_create gives PERMISSION_DENIED
// Never saves anything. Exit code 0 only if every step passes.
import { writeFileSync, mkdirSync } from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../../..");
const expectDenied = process.argv.includes("--expect-denied");

class ToolError extends Error { constructor(json) { super(json); this.json = json; } }

const client = new Client({ name: "krampus-e2e", version: "0.1.0" });
await client.connect(new StdioClientTransport({
  command: process.execPath, args: [path.join(root, "KEngine/MCP/dist/index.js")], cwd: root, stderr: "ignore" }));

async function call(name, args = {}) {
  const r = await client.callTool({ name, arguments: args });
  if (r.isError) throw new ToolError(r.content?.[0]?.text ?? JSON.stringify(r));
  return r;
}

let n = 0, failed = false;
async function step(name, args, check) {
  const label = `step ${++n} ${name}`;
  const t0 = performance.now();
  try {
    const r = await call(name, args);
    const extra = check ? await check(r.structuredContent ?? {}, r) : undefined;
    console.log(`${label} -> ok (${Math.round(performance.now() - t0)} ms)${extra ? "  " + extra : ""}`);
    return r.structuredContent ?? {};
  } catch (e) {
    failed = true;
    console.log(`${label} -> ERROR ${e instanceof ToolError ? e.json : e.stack ?? e}`);
    throw e;
  }
}
const must = (cond, what) => { if (!cond) throw new Error(what); };
// Before each undo: the step on top must be one of the agent's ("MCP — …"), never one of the user's.
async function mustUndoMcp() {
  const top = (await call("editor_get_state")).structuredContent.undo.at(-1);
  must(top?.startsWith("MCP"), `the last undo step is not from MCP: ${JSON.stringify(top)}`);
}

async function denied() {
  await step("editor_get_state", {}, s => { must(s.permissionMode === "ReadOnly", `permissionMode is ${s.permissionMode}`); return `mode=${s.permissionMode}`; });
  await step("project_get_info", {}, p => `name=${p.name}`);
  await step("class_list", { kind: "actor" }, c => `${c.classes.length} classes`);
  await step("actor_list", { limit: 1 }, a => `total=${a.total}`);
  const label = `step ${++n} actor_create (expect PERMISSION_DENIED)`;
  try {
    await call("actor_create", { class: "Actor", name: "McpE2E_denied" });
    failed = true;
    console.log(`${label} -> ERROR the write was accepted`);
  } catch (e) {
    const code = e instanceof ToolError ? JSON.parse(e.json).code : String(e);
    if (code !== "PERMISSION_DENIED") failed = true;
    console.log(`${label} -> ${code === "PERMISSION_DENIED" ? "ok" : "ERROR"} ${e.json ?? e}`);
  }
}

async function loop() {
  const name = `McpE2E_${Date.now()}`;
  let writes = 0, playing = false;
  try {
    await step("editor_get_state", {}, s => { must(!s.playing, "editor is in Play"); return `scene=${s.scene?.path} mode=${s.permissionMode} undo=${s.undo.length}`; });
    const before = (await call("actor_list", { limit: 1 })).structuredContent.total;
    await step("project_get_info", {}, p => `name=${p.name} scenes=${p.scenes.length}`);
    const actors = (await step("class_list", { kind: "actor" }, c => `${c.classes.length} classes`)).classes;
    const actorClass = (actors.find(c => c.name === "Actor") ?? actors.find(c => c.name === "EmptyActor") ?? actors[0]).name;
    const created = await step("actor_create", { class: actorClass, name }, a => `class=${actorClass} id=${a.id} name=${a.name}`);
    writes++;

    const comps = (await call("class_list", { kind: "component" })).structuredContent.classes;
    const comp = (comps.find(c => c.name === "SpriteComponent") ?? comps.find(c => /Sprite|Shape/.test(c.name)) ?? comps[0]).name;
    const props = (await call("class_describe", { name: comp })).structuredContent.properties.filter(p => !p.readOnly);
    await step("component_add", { actorId: created.id, class: comp }, () => `class=${comp}`);
    writes++;
    const prop = props.find(p => p.type === "Color") ?? props.find(p => p.type === "Float");
    const value = prop.type === "Color" ? [255, 60, 60, 255] : 42;
    await step("property_set", { actorId: created.id, component: comp, property: prop.name, value },
      r => `${prop.name}=${JSON.stringify(r.value)}`);
    writes++;
    await step("actor_set_transform", { id: created.id, rotation: 30, scale: [3, 3] },
      t => `position=${JSON.stringify(t.position)} rotation=${t.rotation} scale=${JSON.stringify(t.scale)}`);
    writes++;

    await step("viewport_capture", {}, (meta, r) => {
      const img = r.content.find(c => c.type === "image");
      must(img, "no image content");
      mkdirSync(path.join(root, "Saved/MCP"), { recursive: true });
      writeFileSync(path.join(root, "Saved/MCP/e2e.png"), Buffer.from(img.data, "base64"));
      return `${meta.width}x${meta.height} frame=${meta.frame} -> Saved/MCP/e2e.png`;
    });
    await step("play_start", {}, s => { must(s.playing, "not playing"); playing = true; return ""; });
    await step("log_get", { limit: 20 }, l => `${l.entries.length} entries, next=${l.next}`);
    await step("play_stop", {}, s => { must(!s.playing, "still playing"); playing = false; return ""; });

    await mustUndoMcp();
    await step("history_undo", {}, async first => {
      const undone = [first.undone];
      for (writes--; writes > 0; writes--) { await mustUndoMcp(); undone.push((await call("history_undo")).structuredContent.undone); }
      must(undone.every(l => l.startsWith("MCP")), "undid a step that is not from MCP");
      const total = (await call("actor_list", { limit: 1 })).structuredContent.total;
      const left = (await call("actor_list", { filter: name })).structuredContent.total;
      must(left === 0, `${name} still in actor_list`);
      must(total === before, `actor_list.total ${total} != ${before} before the run`);
      return `undone=${JSON.stringify(undone)} total=${total} (before ${before}), ${name} gone`;
    });
  } finally {
    // A failed step leaves no change behind: stop Play, then undo what this run wrote.
    if (playing) await call("play_stop").catch(() => {});
    for (; writes > 0; writes--) {
      try { await mustUndoMcp(); await call("history_undo"); }
      catch (e) { console.log(`cleanup stopped, nothing more undone -> ERROR ${e.json ?? e.message}`); break; }
    }
  }
}

try { await (expectDenied ? denied() : loop()); } catch { failed = true; }
await client.close();
console.log(failed ? "e2e FAILED" : "e2e ok");
process.exit(failed ? 1 : 0);
