import { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import { BridgeClient, BridgeReply } from "./bridge.js";

const id = z.string().describe("Actor id, a decimal string as returned by actor_list/actor_create");
const vec2 = z.array(z.number()).length(2).describe("[x, y]");
const UNDO = " One editor Undo step; refused with INVALID_EDITOR_STATE during Play.";

type Def = { name: string; title: string; description: string; shape: z.ZodRawShape; write?: boolean; runtime?: boolean };

const defs: Def[] = [
  { name: "editor_get_state", title: "Editor state", description: "Current scene (path, dirty), play state, permission mode, selection (actor id strings), undo/redo labels and revision.", shape: {} },
  { name: "project_get_info", title: "Project info", description: "Project name, root, scene names and enabled plugins.", shape: {} },
  { name: "class_list", title: "List classes", description: "Reflected classes of a kind (name, parent, category, description), optionally filtered by a case-insensitive substring.",
    shape: { kind: z.enum(["actor", "component", "widget"]), filter: z.string().optional() } },
  { name: "class_describe", title: "Describe class", description: "Properties of a class: type, category, tooltip, unit, min/max, readOnly, enumNames.",
    shape: { name: z.string() } },
  { name: "actor_list", title: "List actors", description: "Actors of the open scene (id string, name, class). total counts matches before paging.",
    shape: { filter: z.string().optional().describe("Matches name or class"), offset: z.number().int().min(0).optional(), limit: z.number().int().min(1).max(500).optional().describe("Default 100, max 500") } },
  { name: "actor_get", title: "Get actor", description: "One actor: transform and components; with properties=true also its own properties.",
    shape: { id, properties: z.boolean().optional() } },
  { name: "actor_create", title: "Create actor", description: "Create an actor of a reflected class (position defaults to the editor camera center) and select it." + UNDO,
    shape: { class: z.string(), name: z.string().optional(), position: vec2.optional() }, write: true },
  { name: "component_add", title: "Add component", description: "Add a component class to an actor (one component per class)." + UNDO,
    shape: { actorId: id, class: z.string() }, write: true },
  { name: "property_set", title: "Set property", description: "Set a property of an actor or of one of its components (value in JSON, validated against min/max/enum by the editor); returns the value read back." + UNDO,
    shape: { actorId: id, component: z.string().optional().describe("Component class; omit for the actor itself"), property: z.string(), value: z.unknown() }, write: true },
  { name: "actor_set_transform", title: "Set transform", description: "Set position, rotation (degrees) and/or scale of an actor; at least one." + UNDO,
    shape: { id, position: vec2.optional(), rotation: z.number().optional(), scale: vec2.optional() }, write: true },
  { name: "viewport_capture", title: "Capture viewport", description: "PNG of the editor Viewport, rendered after the request (frame number returned). Takes about 2 frames.",
    shape: { maxWidth: z.number().int().min(16).max(8192).optional().describe("Default 1024") } },
  { name: "play_start", title: "Start Play", description: "Start Play mode in the editor (the scene is snapshotted; Stop restores it). Side effect: runs game code.", shape: {}, runtime: true },
  { name: "play_stop", title: "Stop Play", description: "Stop Play mode and restore the edited scene. Actor ids from before Stop may become invalid (ACTOR_NOT_FOUND).", shape: {}, runtime: true },
  { name: "log_get", title: "Read logs", description: "Engine log entries. With since: entries after that position (dropped=true if some were lost); without: the newest ones. Use next as the next since.",
    shape: { since: z.number().int().min(0).optional(), minLevel: z.string().optional().describe("VeryVerbose..Fatal"), category: z.string().optional().describe("e.g. Physics or LogPhysics"), limit: z.number().int().min(1).max(500).optional().describe("Default 100") } },
  { name: "history_undo", title: "Undo", description: "Undo the last editor step (including non-MCP ones). Ids may become invalid afterwards. Refused with INVALID_EDITOR_STATE during Play.",
    shape: {}, write: true },
];

function toToolResult(name: string, r: BridgeReply) {
  if (!r.ok) return { isError: true as const, content: [{ type: "text" as const, text: JSON.stringify({
    code: r.error.code, message: r.error.message, retryable: r.error.retryable, details: r.error.details ?? null }) }] };
  const result = (r.result ?? {}) as Record<string, any>;
  const warnings = r.warnings?.length ? { _warnings: r.warnings } : {};
  if (name === "viewport_capture") {
    const { pngBase64, ...meta } = result;
    return { content: [{ type: "image" as const, data: String(pngBase64), mimeType: "image/png" },
      { type: "text" as const, text: JSON.stringify(meta) }], structuredContent: { ...meta, ...warnings } };
  }
  return { content: [{ type: "text" as const, text: JSON.stringify({ ...result, ...warnings }) }], structuredContent: { ...result, ...warnings } };
}

export function registerTools(server: McpServer, bridge: BridgeClient) {
  for (const d of defs) {
    const readOnly = !d.write && !d.runtime;
    server.registerTool(d.name, {
      title: d.title,
      description: d.description,
      inputSchema: d.shape,
      annotations: readOnly
        ? { readOnlyHint: true }
        : { readOnlyHint: false, destructiveHint: false, idempotentHint: false, openWorldHint: false },
    }, async (args: Record<string, unknown>) => toToolResult(d.name, await bridge.call(d.name, args ?? {})));
  }
}
