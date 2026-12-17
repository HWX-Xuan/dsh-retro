# Changelog

All notable changes to dsh-retro. This project is independently developed and is not affiliated with DeepSeek.

## [0.4.0] - 2026-12-17

The first stable `dsh-retro` release. It includes all features from 0.3.0-preview plus the additions and fixes below.

### Added

- Automatic session titles: after the first successful reply, a short Chinese title (up to 12 characters) is generated with a small model request and stored in the session file. Sessions without a title get one after their next reply. If title generation fails, the first user message remains the fallback title.
- Queued prompts while a reply is running: the composer stays editable, Ctrl+Enter or the send button queues text (up to four messages, text only), and the next queued prompt is sent automatically after the current reply finishes.
- The composer clears immediately after sending, so a new message can be prepared or queued while the current reply is still running.
- Complete `dsh-retro` identity: executable `dsh-retro.exe`, window class `DshRetro`, window title `dsh-retro / 0.4.0`, CLI version `0.4.0`, MCP/ACP client names, HTTPS User-Agent, certificate CN, model system prompt, README files, scripts, and release assets.
- Automatic data migration: on first launch, sessions and `apikey.bin` from `%APPDATA%\dsh-winxp` are copied to `%APPDATA%\dsh-retro`; existing data is not deleted.
- A 1.44 MB FAT12 data-disk image (`dsh-retro.flp`) and `dsh-retro-0.4.0-floppy.zip` release asset, containing the desktop client, CLI, test program, skill, licenses, and copy/test batch files.
- English README (`README_EN.md`) alongside the Chinese README.
- This changelog.
- The new `docs/client.png` screenshot shows the current `dsh-retro` interface.

### Changed

- Single-turn tool-call limit raised from 48 to 200 model requests. Reaching the limit now preserves conversation history and returns a distinct `-9` status with a “send 继续 to continue” message instead of being reported as a malformed tool call.
- The temporary length-based hiding of streaming reasoning was removed after the tool-round root cause was fixed. During streaming, reasoning is shown normally; completed reasoning is still saved folded and can be expanded.
- Input is cleared immediately on send; failure messages no longer claim the old input was retained.
- README rewritten with current features, limits, data migration, queue behavior, release contents, and changelog links.
- Release packaging now uses `dsh-retro` names and includes the floppy image.

### Fixed

- **HTTP 400 with tools/server-side web enabled**: history assistant messages now carry a `reasoning_content` field (possibly empty) where required, avoiding DeepSeek API 400 responses.
- **Answers incorrectly treated as thinking**: an open reasoning block from a tool-call round was no longer closed when the next round started with final content. Content now always closes any open reasoning block, and reasoning is closed at the start of each new model round.
- **Reasoning and token counts lost after reopening**: saved sessions now preserve reasoning text and token statistics (`context`, `session`, prompt/completion totals, cache hits, rounds); reopening restores them and re-renders Markdown.
- **Scroll position jumping**: toggling reasoning blocks now preserves the RichEdit scroll position, and unchanged controls are not redundantly moved.
- **“你” and “DeepSeek” looking identical after restore**: user turns now have a separator and distinct bold styling.
- **Abrupt stop message**: hitting a tool-call limit no longer looks like a malformed tool-call error; the two cases have separate error codes.
- **Fetch limit too small**: `fetch_url` body limit raised from 64 KiB to 256 KiB, and the `deepseek_web_fetch` truncation limit from 24 KiB to 200 KiB.
- **Unnecessary API-key wording in fetch confirmation**: the fetch dialog no longer says “without API Key”; it only states the size limit and warns about sensitive URLs.
- **Pro online mode**: switching to Pro with server-side web enabled is blocked; Pro/chat-only history is cleaned of images and tool records to avoid API 400 errors.
- **Repeated context totals**: token/context counters are restored correctly and no longer reset when a saved session is reopened.

## [0.3.0-preview] - 2026-12-15

### Added

- Native Windows 2000/XP GUI shell with a dark theme, sidebar, workspace picker, model/effort/permission menus, context page, trace page, export/open, and status bar.
- Markdown rendering after replies and when reopening sessions: headings, bold/italic/strikethrough, inline code, code blocks, links, lists, task lists, blockquotes, tables, and horizontal rules.
- Per-turn `reasoning_content` blocks with click/button/`/think` folding, expand-all/collapse-all, and distinct expanded styling.
- Context/session token counters and `/context`, `/compact`, and `/fork`.
- Image input for Flash (PNG/JPEG/GIF/WebP, up to four images), clipboard paste, attach menu, `read_image`, and `/clear-images`.
- Server-side web search/fetch tools, `fetch_url`, and `deepseek_web_fetch`.
- Background jobs, persistent `cmd.exe` terminal (`terminal_start/send/read/stop`), and workspace file tools.
- Experimental stdio MCP client.
- Local command-level plugins through `plugins/*.json`.
- Skills and `/skills`, `/summary`.
- Permission levels: read-only workspace, workspace changes, allow commands, auto-approve, and full access.
- DPAPI-encrypted API key storage and encrypted session files.
- Harness host mode using ACP v1, pairing with `bridge.der`.
- CLI (`dsh.exe`) with `--image` and `--session`.
- Floppy data-disk build for offline XP testing.

### Fixed

- TLS/HTTPS compatibility issues on Windows XP/2000 by using BearSSL and TLS 1.2.
- API key persistence across restarts.
- Model selection and Pro image/server-side-web validation.
- Various tool parsing, session restore, and UI layout issues found during XP/2000 testing.

## [0.2.0-preview] - 2026-12-14

- Initial native Win32 agent prototype for Windows XP/2000.
- Local agent loop with safe file tools, command execution, DPAPI-protected sessions, CLI, and optional ACP host mode.
- Verified startup and a five-step local task with a mock model on Chinese Windows XP and Windows 2000.
- Initial floppy data-disk and portable x86/source release assets.

## [0.1.0-preview]

- Initial proof-of-concept, source, and x86 preview package.
