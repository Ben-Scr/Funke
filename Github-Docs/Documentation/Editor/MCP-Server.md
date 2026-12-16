# MCP Server (`funke mcp`)

`funke mcp` makes the [Editor Bridge](Editor-Bridge.md) available to AI agents as a [Model Context Protocol](https://modelcontextprotocol.io) server. An agent such as Claude Code, Claude Desktop, Cursor or VS Code can then play your game in the open editor, tap and type into it, see screenshots, read the log, recompile scripts and make undoable scene edits. It calls tools for this instead of shell commands.

Like `funke editor`, it never moves or focuses a window and sends no OS input. Screenshots are rendered offscreen, so the editor may stay minimized while the agent works.

## Setup

`funke mcp` talks MCP over stdin/stdout and ships with the `funke` command-line tool. Register it with your agent. Pass `--project` so the server drives that project's editor:

**Claude Code**

```powershell
claude mcp add funke -- funke mcp --project C:\Games\MyGame
```

To share the server with a team, add it to `.mcp.json` in the project folder instead:

```json
{ "mcpServers": { "funke": { "command": "funke", "args": ["mcp"] } } }
```

Without `--project`, the server uses the project containing its working directory. In `.mcp.json` that is the project itself.

**Claude Desktop, Cursor** (`claude_desktop_config.json`, `.cursor/mcp.json`)

```json
{
  "mcpServers": {
    "funke": { "command": "C:\\Program Files\\Funke\\funke.exe", "args": ["mcp", "--project", "C:\\Games\\MyGame"] }
  }
}
```

**VS Code** (`.vscode/mcp.json`)

```json
{ "servers": { "funke": { "type": "stdio", "command": "funke", "args": ["mcp"] } } }
```

Use the full path to `funke.exe` if `funke setup-path` has not put it on your PATH. Use the `funke` from the editor's own installation. A `funke` that speaks a different bridge protocol version names the mismatch.

## Which editor it drives

A tool call uses the editor for the server's `--project` (or `--pid`), or else the only editor running. Every editor tool also accepts `pid` or `project` to pick another one, and `timeoutSeconds` to wait longer than the tool's default. `list_editors` shows what is running. `open_editor` starts the editor for a project and waits until it has loaded. It opens behind your other windows and never takes focus unless you pass `background: false`. If the project is already open, `open_editor` returns that editor instead.

## Tools

| Tool | Does |
|---|---|
| `list_editors`, `open_editor`, `editor_status` | Running editors; start one for a project; project, scenes, edit/play state, script build errors, game surface, busy reason |
| `close_editor` | Closes an editor that `open_editor` started in this session and waits until the process has ended. Play mode is stopped first. Unsaved scenes or prefabs are refused and listed unless `save` or `discard` says what to do |
| `play`, `stop`, `pause`, `resume`, `step`, `wait` | Play mode control. `play` takes `size` (e.g. `1080x2400` for a phone layout), `fixedStep`, `seconds`/`frames` to run first, and `scene` |
| `screenshot` | Renders the game camera offscreen and returns the **image**. `maxDimension` (default 1280) scales the returned picture, `format` png/jpeg, `path` keeps the full-size PNG in the project |
| `tap`, `click`, `drag`, `key` | One gesture or key press. Positions are 0..1 of the game surface from the top-left, or surface pixels with `pixels: true` |
| `run_input` | A timed [input script](Testing.md#input-scripts) with touches, mouse, wheel, keys, text, gamepad, console commands and screenshots; up to `attachScreenshots` of them come back as images |
| `exec` | A [developer console](Testing.md#developer-console) line, including your `[DevCommand]`s and `editor.undo`, `editor.brush`, `package.install` |
| `recompile` | Rebuilds C# and native scripts and returns compiler errors |
| `logs` | Editor and game log lines. Pass the returned `next` as `since` to read only newer lines |
| `set_surface`, `open_scene`, `save_scene`, `select` | Game surface size; open or save scenes; select an entity for the Inspector |
| `list_scenes`, `list_entities`, `inspect_entity`, `component_schema` | Structured scene queries (format version 1) |
| `apply_changes`, `apply_status` | Validated, undoable batches of scene edits, including placing, reverting and unpacking prefab instances; the batch format is in [Transactional scene changes](Editor-Bridge.md#transactional-scene-changes) |
| `apply_prefab` | Writes a prefab instance's overrides into its `.prefab` file, like the Inspector's Apply All (not undoable); see [Prefab instances](Editor-Bridge.md#prefab-instances) |
| `prefab_mode` | `action` open (with `prefab`), save, close or status of Prefab Mode; while it is open, `list_scenes` shows the prefab as a scene of kind `prefab` that `apply_changes` edits ([Prefab instances](Editor-Bridge.md#prefab-instances)) |
| `create_prefab` | Saves an entity and its children as a new `.prefab` and links them as its instance (optional `path`) |
| `create_prefab_variant` | Creates a variant of a prefab (optional `path`) |

The server sends the agent short instructions for the usual loop: status, play, screenshot, input, logs, then recompile after script changes.

**Results.** A tool returns the editor's answer as JSON text, and also as `structuredContent` for clients on protocol 2025-06-18 or later. When a command fails (a script error, a console command that failed, the editor is busy, no editor answers), the result has `isError: true` and a message the agent can act on. The server checks arguments against each tool's schema before it contacts an editor. A misspelled argument, a wrong type or a missing value is reported by name.

**Protocol.** JSON-RPC 2.0, one message per line. The server supports protocol versions 2024-11-05 through 2025-11-25 and offers only tools: no resources, prompts or sampling. Calls run one at a time, because the bridge serves one client at a time. Diagnostics go to stderr; stdout carries only protocol messages, even if engine code prints something.

## Security

The server has the same access as `funke editor`: the editor's local, user-only channel with its per-session token ([How it works](Editor-Bridge.md#how-it-works-and-how-it-is-protected)). It opens no network port. Anything an agent can do through it, you could do in the editor yourself, including saving scenes and running console commands. Give it only to agents you would let work in your project.

## Limits

- `close_editor` closes only editors this server process started. Editors you opened yourself, or ones an earlier server session started, stay open and are yours to close (by hand or with `funke editor quit`).
- A long call (`play` with `seconds`, `run_input`, `recompile`) blocks the server until it returns. `ping` is answered afterwards.
- The bridge's own [limits](Editor-Bridge.md#limits) apply. For example, your own mouse over a visible Game View also moves the game's pointer.

## Checking it

`python scripts/dev/McpSmoke.py` (in the engine repository) starts `funke mcp` and creates a template project under `bin-int/_agent`. It opens that project in a background editor and checks the protocol and every tool: it adds a sprite with `apply_changes`, plays, checks the screenshot pixels, sends input and undoes the edit. It also places a prefab instance by path, overrides it, writes the override into the `.prefab` with `apply_prefab`, then reverts, unpacks and undoes. Finally it closes the editor with `close_editor`, after checking that unsaved work and an editor the server didn't open are refused.
