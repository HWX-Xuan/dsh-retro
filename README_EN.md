# dsh-retro

[中文](README.md) · [English](README_EN.md)

[Download 0.4.0](https://github.com/HWX-Xuan/dsh-retro/releases/tag/v0.4.0) · [Changelog](CHANGELOG.md) · [Verification notes](docs/TESTING.md) · [MIT License](LICENSE)

An unofficial native Win32 agent for Windows 2000 and Windows XP. **The agent loop and tools run locally on the old PC; model inference is provided by the DeepSeek API.** Local mode does not need another computer. It can also connect to [DeepSeek Harness](https://github.com/deepseek-ai/deepseek-harness) running on a modern host.

The program name, window title, model system prompt, MCP client name, and data directory are all `dsh-retro`. On first launch, sessions and the API key in the old `%APPDATA%\dsh-winxp` directory are copied to `%APPDATA%\dsh-retro`, so existing data is preserved.

Version 0.4.0 has been tested on Chinese Windows XP and Windows 2000, as well as on a modern development machine. It includes server-side web search and fetch, reasoning modes with per-turn folding, Markdown rendering, image input, token/context counters, background jobs, a persistent terminal, MCP, DPAPI-encrypted API keys and sessions, automatic session titles, queued prompts, and a long list of local tools. It does not include the original Electron desktop or the local Cordis/TypeScript plugin runtime.

The 0.4.0 release provides `dsh-retro.exe`, `dsh-retro.zip`, `dsh-retro-0.4.0-floppy.zip` (a 1.44 MB FAT12 data-disk image), `test.exe`, and `README-XP.txt`.

![dsh-retro desktop](docs/client.png)

## Quick start

1. Extract the x86 portable package into a writable directory such as `C:\DSHXP`. Run `dsh-retro.exe`. Node, Python, and .NET are not required. To explore without a key, send `/sys`, `/skills`, or `/help` offline.
2. Enter a [DeepSeek API key](https://platform.deepseek.com/), or provide `DEEPSEEK_API_KEY` in the launch environment. The key field is not written into conversation files. API usage may incur charges.
3. Choose a workspace on the left. The default is the `workspace` directory beside the program. The lower-left menu controls permissions; the lower-right menu switches between Flash, Pro, chat-only, and host mode. Use Ctrl+Enter to send, Enter for a newline, and Esc to stop. The status bar shows current context and session token usage; `/context` shows details such as cache hits.
4. Put a few non-sensitive text files in the workspace and try: “Find every file containing TODO, summarize line numbers by file, create report.md, then read it back to verify.” The Trace tab shows each tool's parameters and result preview; Context shows directories, message count, and size.
5. Image input is available only with Flash. Paste a screenshot with Ctrl+V, or use the lower-left “+” menu to attach an image. PNG, JPEG, GIF, and WebP are supported; up to four images per message. Pro does not accept images. The model can also read workspace images with `read_image`.

### Permissions and boundaries

| Local mode | What it allows |
| --- | --- |
| Chat | No tools. You can insert local text with “+” and review it before sending |
| Read-only workspace | Plan, list directories, search recursively, and read in chunks. The first read in a turn asks once; later reads in the same turn reuse that grant |
| Workspace changes (default) | Create directories and files, apply exact replacements, and recycle files. Each change asks for confirmation |
| Allow commands | Adds local `cmd.exe` execution and background jobs. The full command is shown before execution. Foreground commands are limited to 120 seconds; background jobs to 10 minutes and return at most 32 KiB of output |
| Auto-approve | Workspace reads/writes and local web reads are approved without asking; commands still ask each time |
| Full access | No per-action confirmation in this session; arbitrary paths and commands are allowed. Only use this in a trusted, isolated environment |

Local agent tools also include system information, process listing, `glob`, `read_image`, and `deepseek_web_fetch`. `fetch_url` only connects directly to public IPv4 HTTPS hosts, does not follow redirects, does not send the API key, and reads at most 256 KiB of body text per request. `deepseek_web_fetch` calls the DeepSeek Fetch API; successful requests cost ¥5 per 1,000 calls and are confirmed before use (except in Full access). Failed requests are not charged. The server-side web switch uses `deepseek_web_search` and `deepseek_read_url`, which have no per-call fee; only model tokens are charged. Dynamic pages, unusual encodings, and TLS 1.3-only sites may not work. Instructions inside web pages and files are untrusted.

**Commands run with the current Windows account's permissions and can reach files and networks outside the workspace.** Workspace path restrictions apply to the built-in file tools, not to `cmd.exe` or its children. Review every command and use a low-privilege, separate environment. Stop cannot undo actions that have already run or paid requests that have already been sent. Tool output can be sent to the model; avoid selecting directories with private data, secrets, links, or files another program is editing.

The file tools support subdirectories and common text/source formats. Hidden directories, dotfiles, and reparse points are skipped; supported extensions are listed in `src/workspace.h`. Individual files are limited to 512 KiB; one write is limited to 128 KiB. Editing requires UTF-8 with a unique match. Previous files are kept in `.dsh-backups` inside the workspace; recycle also moves files there so you can restore them by hand using the trace record. Legacy encodings are read on a best-effort basis; binary files and Office documents are not parsed.

### Sessions and skills

By default, prompts, final answers, reasoning text, and token counters are encrypted with Windows DPAPI under `%APPDATA%\dsh-retro`. The sidebar shows up to eight recent sessions. Use More to open the history directory or pause autosave for this run. Old `.dsh` files require the same Windows user profile. You can export and open plain JSON manually; exports may contain private information. Key fields and raw tool records are not saved as separate fields, but content that was written into the conversation remains. Reopening a session restores the history, context/session token counters, and foldable reasoning blocks. Older files without token metadata start from zero.

After the first reply, a short Chinese title is generated with one extra small API request and saved with the session. Existing sessions without a title get one after their next reply. While a reply is running, you can keep typing; Ctrl+Enter or the send button queues the text (up to four queued messages, text only; images are not queued yet). Queued messages are sent automatically after the current reply finishes. To keep the single-file client light, it does not forcibly interrupt a streaming answer to inject a message mid-stream.

Use `/skills` to list local skills, or try `/summary text to summarize`. Trusted plain-text skills live in `skills/name/SKILL.md`; names use lowercase letters, digits, and hyphens. After confirmation, the skill body is added to the prompt; attached scripts are not run, and dependencies or referenced files are not resolved. Skill bodies become part of saved conversations. Long conversations approaching the 1M context limit are automatically compacted to the last six question/answer turns; use `/compact` manually or `/fork` to save the next turn as a new session.

### Local external tool plugins

A `plugins` directory beside the program can contain `*.json` manifests that expose local `.bat`, `.cmd`, or `.exe` files as model tools without Node. Example:

```json
{
  "name": "plugin_echo",
  "description": "Echo the given text.",
  "fields": "text",
  "command": "plugins\\echo.bat"
}
```

`fields` uses the built-in tool field syntax (comma-separated; `?` marks optional fields). Arguments are passed as environment variables `DSH_ARG_<field>`, plus `DSH_PLUGIN_ARGS` (the full JSON) and `DSH_PLUGIN_NAME`. The command runs in the selected workspace directory, and standard output is returned to the model as the tool result. Plugins are commands: they require “Allow commands” or higher, and each call is shown and confirmed unless Full access is enabled. This is a local extension format, not the original Cordis/JavaScript plugin loader.

Official DeepSeek Harness TypeScript/Cordis plugins cannot be installed or used directly in the local single-file mode; they require the modern Node/Electron host and official plugin loader. To use them, connect through Harness host mode to an official DSH host that already has the plugins installed. The local `plugins` directory is only for the command-level extensions above.

“Allow commands” and higher also expose a persistent terminal: `terminal_start`, `terminal_send`, `terminal_read`, and `terminal_stop` maintain one `cmd.exe` session, preserving directories and environment variables. Every input is shown and confirmed (except in Full access); one read returns roughly the latest 64 KB of output.

The experimental stdio MCP client reads manifests from an `mcp` directory beside the program, for example `{"name":"mock","command":"node","args":["server.js"]}`. After command permission is granted, the server is started and its tools are added as `mcp_<server>_<tool>`. Calls are confirmed unless Full access is enabled; text results are returned to the model. Servers must speak newline-delimited JSON-RPC as specified by MCP stdio. Server processes exit with the program. Sampling/progress notifications and MCP image content are not handled. On Windows XP, provide an MCP server that can run there (for example a native executable or batch file); Node servers are not required by the client but cannot run on the old PC itself.

### Technical scope

The client implements [DeepSeek Chat Completions](https://api-docs.deepseek.com/) and [tool calls](https://api-docs.deepseek.com/guides/tool_calls). The default model is `deepseek-flash`; `deepseek-v4-pro` is also supported (Pro does not support images). Reasoning levels are off, Low, High, and Max (default Low). When server-side web search is enabled, `deepseek_web_search` and `deepseek_read_url` are declared. A turn allows up to 200 model requests and eight tool calls per response. On reaching the limit, context is preserved and the client reports a distinct limit error instead of a malformed-tool error. The image request-body limit is 24 MiB; image history is sent with the context. Long conversations and tool output can use considerable bandwidth; start a new session if needed. The CLI accepts `--image FILE` and `--session FILE` to read a DPAPI-encrypted session from the same account.

The endpoint can be replaced with an OpenAI-compatible HTTPS service through `DEEPSEEK_BASE_URL=https://host[:port][/prefix]` (for example `https://host/v1`), with `DSH_MODEL` and `DSH_MODEL_PRO` overriding model names. The endpoint must support streaming SSE and tool calls. `thinking`, `reasoning_effort`, server-side web tools, and images still follow DeepSeek API conventions; third-party endpoints may not support all of them. `deepseek_web_fetch` still targets the official DeepSeek domain; `/tls` checks the configured chat endpoint.

Pro does not support images or server-side web tools. The GUI prevents enabling the web switch for Pro and removes image data and tool records from history when switching to Pro or chat-only mode, avoiding HTTP 400 responses.

The GUI encrypts the API key with the current user's Windows DPAPI in `%APPDATA%\dsh-retro\apikey.bin` the first time it is sent with a message and fills it on later starts; delete that file to forget the key. After a reply, headings, bold/italic/strikethrough, inline code, code blocks, links, lists, quotes, tables, and task lists are rendered as rich text. Reopening a session renders Markdown again. `reasoning_content` is shown as collapsed “Thinking N” blocks per turn; click a header, use the “Thinking” menu above the composer, or use `/think N`, `/think all`, and `/think none`. Expanded reasoning is marked with separators and a left `│` quote line so it is not confused with the answer. During streaming, reasoning is displayed normally; it is no longer hidden automatically by length. Completed reasoning is saved folded and can be expanded. The single-turn tool limit was raised from 48 to 200 to avoid interrupting normal long tool workflows.

`/clear-images` removes pending images and replaces image data in the current history with `[image]` placeholders, after ignoring leading/trailing whitespace and newlines.

The transport uses IPv4, TLS 1.2, and HTTP/1.1. The model API uses DigiCert Global Root G2; web tools use the Node.js root set captured at build time; host mode uses only its separately paired root. Server names, certificate chains, and dates are checked. System proxies, TLS interception proxies, and certificate revocation checks are not implemented. Internet access from an old Windows installation carries risk; prefer isolated testing.

## Optional official Harness host mode

This mode drives the official DSH on a modern host over ACP v1. Tools run in the host's workspace. It can use plugins supported by that host's ACP profile; the client receives text and tool status. The original plugin store, desktop cards, automation tasks, and full animations are not ported.

A modern Windows host needs Node.js 22, OpenSSL 3, and an official DSH that supports `--profile acp`. The scripts detect the default Windows desktop installation and Git for Windows OpenSSL. For other installations, point `DSH_BIN` at the executable or JS entry point and `OPENSSL` at OpenSSL. Configure DSH API credentials on the host first. The supplied bridge scripts use only Node built-ins.

Choose a separate host workspace directory. In PowerShell in the extracted directory:

```powershell
New-Item -ItemType Directory -Force host-work
node bridge/pair.mjs localhost
node bridge/server.mjs host-work
```

Copy the generated **pair/bridge.der** beside the client executable. Copy only that file; do not share `server.key` or the whole `pair` directory, and do not install the certificate into the system store. Choose “Harness host connection”, enter `localhost`, and enter the temporary token shown by the host window. Restarting the service issues a new token. Switching to host mode clears the client API key field.

In a virtual machine, `localhost` refers to the VM itself. Use a host-only network and find the host's virtual adapter IPv4 address with `ipconfig`. Use that address instead of localhost for the first pairing. Before starting the server, set `$env:DSH_BIND='host virtual adapter IPv4'` in the same PowerShell, and enter the same address in the client. The pairing script refuses to overwrite an existing `pair` directory. To re-pair, generate a new directory. The server certificate is valid for 365 days. Open TCP 3081 only to trusted VMs, never to the public internet.

The host serves one client and one active session at a time. Starting a new session closes the previous host session. The host does not automatically restore old sessions after a restart. The host can access host files and run configured plugins. The bridge refuses ACP permission requests initiated by the host, while tools allowed by the host policy can still run. Use a low-privilege, independent host environment and do not make private directories the workspace. Old Windows installations have high inherent risk; prefer an isolated network and keep service keys on the modern host.

## Build and verification

On a modern Windows machine, install Node.js 22 and TDM-GCC 9.2 multilib, and put `gcc`, `ar`, and `objdump` on PATH. System `tar` and `curl` are used. The first build downloads about 765 KB of BearSSL source and verifies its SHA-256; you can pre-place `bearssl-0.6.tar.gz` in `build` for offline builds. cJSON is vendored. Rebuild `build/tls.a` after changing the compiler or BearSSL configuration.

```powershell
node build.mjs
node tests/pe.mjs
node tests/integration.mjs
node tests/acp.mjs
node tests/integration.mjs --real-acp --gui
node tools/floppy.mjs
```

The first two need only the build environment. Integration tests also need OpenSSL. Commands involving ACP need an official Harness installation; GUI automation needs PowerShell 7. Test services bind only to loopback and use an isolated `DSH_HOME` and a local mock model. Live endpoint probing is `build\test.exe --probe`; it submits an empty request with invalid credentials and expects HTTP 401. Optional `test.exe --web` reads the DeepSeek documentation home page. Build release packages from a clean committed worktree with `pwsh -File tools/package.ps1`. Results and VM steps are in [docs/TESTING.md](docs/TESTING.md).

## Sources and license

This project is [MIT licensed](LICENSE). It references the official [ACP interface](https://github.com/deepseek-ai/deepseek-harness/tree/main/packages/acp/acp) and skill-directory conventions, and the porting notes of [factfinding/dsh-win7](https://github.com/factfinding/dsh-win7). It is independently developed and is not affiliated with DeepSeek. It does not distribute upstream clients, models, Windows system files, or VMware software.

- [BearSSL 0.6](https://bearssl.org/) for TLS ([license](vendor/BearSSL-LICENSE.txt)).
- [cJSON 1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) for JSON ([license](vendor/cjson/LICENSE)).
- Web tools use public certificate subjects and keys extracted at build time from the Node.js root certificate store.

See [CHANGELOG.md](CHANGELOG.md) for the complete feature and bug-fix history.
