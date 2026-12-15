#!/usr/bin/env node
import path from "node:path";
import { dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { StdioServerTransport } from "@modelcontextprotocol/sdk/server/stdio.js";
import { BridgeClient } from "./bridge.js";
import { registerTools } from "./tools.js";

// dist/index.js -> KEngine/MCP/dist -> repo root
const root = process.env.KRAMPUS_PROJECT_ROOT ?? path.resolve(dirname(fileURLToPath(import.meta.url)), "../../..");
const bridge = new BridgeClient(root);
const server = new McpServer({ name: "krampus-engine", version: "0.1.0" });
registerTools(server, bridge);

const shutdown = () => { bridge.close(); process.exit(0); };
process.stdin.on("end", shutdown);
process.stdin.on("close", shutdown);
process.on("SIGINT", shutdown);
process.on("SIGTERM", shutdown);

await server.connect(new StdioServerTransport());
console.error(`krampus-mcp ready (project root: ${root})`);
