# dsh-retro

[English](README_EN.md) · [更新日志](CHANGELOG.md)

[下载 0.4.0](https://github.com/HWX-Xuan/dsh-retro/releases/tag/v0.4.0) · [验证记录](docs/TESTING.md) · [MIT 许可](LICENSE)

面向 Windows XP 和 Windows 2000 的非官方原生 Win32 智能体。**任务循环和工具在旧电脑本机运行，模型推理由 DeepSeek API 提供。** 使用本机模式无须另一台电脑。也可以连接现代主机上的 [DeepSeek Harness](https://github.com/deepseek-ai/deepseek-harness)。

程序名、界面标题、模型提示词、MCP 客户端名和本地数据目录均已统一为 `dsh-retro`。首次启动会自动把旧 `%APPDATA%\dsh-winxp` 目录中的会话和 API Key 迁移到 `%APPDATA%\dsh-retro`，不会丢失已有数据。

0.4.0 已在中文 XP 和 Windows 2000 虚拟机中启动并经过本机测试。它包含服务端联网、思考模式与按轮次独立折叠、Markdown 富文本渲染、图片输入、token/上下文显示、后台作业、持久终端、MCP、API Key 本地加密保存、自动会话标题、待发送消息排队和更多本机工具；当前不含原版 Electron 桌面和本地 Cordis 运行时。

0.4.0 Release 已附带 `dsh-retro.exe`、`dsh-retro.zip`、`dsh-retro-0.4.0-floppy.zip`（1.44 MB FAT12 数据软盘镜像）、`test.exe` 和 `README-XP.txt`，可直接下载。

![新版桌面](docs/client.png)

## 快速开始

1. 解压 x86 便携包到可写目录，例如 `C:\DSHXP`。双击 `dsh-retro.exe`，不需要安装 Node、Python 或 .NET。只想体验界面时，可以断网发送 `/sys`、`/skills` 或 `/help`。
2. 填入 [DeepSeek API Key](https://platform.deepseek.com/)，也可通过启动进程的环境变量 `DEEPSEEK_API_KEY` 提供。密钥字段不写入会话。使用 API 会产生费用。
3. 选择左侧工作区，默认使用程序旁的 `workspace`。输入区左下角切换权限，右下角切换 Flash、Pro、纯对话或主机模式。用 Ctrl + Enter 发送，Enter 换行，Esc 停止。底部状态栏显示当前上下文和会话 token 用量；/context 可查看缓存命中等明细。
4. 可以先放几份无敏感信息的文本到工作区，试着发送「找出所有包含 TODO 的文件，按文件汇总行号，生成报告.md，再读回检查」。在轨迹页查看每一步的参数和结果摘要。上下文页展示目录、消息数量和体积。
5. 图片输入仅支持 Flash：在输入框按 Ctrl+V 粘贴截图，或用左下角 “+” 菜单选择附加图片。支持 PNG、JPEG、GIF、WebP；每条消息最多 4 张。Pro 模型目前不接受图片。也可以让模型用 `read_image` 读取工作区内的图片。

### 权限和边界

| 本机模式 | 能做什么 |
| --- | --- |
| 对话 | 无工具。可以用 ＋ 插入本地文本，核对后发送 |
| 只读工作区 | 规划、列目录、递归搜索和分段读取。每轮首次读取询问一次，该轮后续读取沿用授权 |
| 工作区修改（默认） | 增加创建目录、创建文件、精确替换、回收文件。每次变更前确认 |
| 允许命令 | 增加本机 cmd 与后台作业，执行前显示完整命令。命令 120 秒上限、后台作业 10 分钟，最多回传 32 KiB 输出 |
| 自动批准 | 工作区读写与本地网页读取不再逐次询问，命令仍按次确认 |
| 完全访问 | 本会话不逐条确认，可读写任意路径并执行命令；仅用于可信隔离环境 |

本机智能体另有系统信息、进程列表、`glob` 通配符、`read_image`、`deepseek_web_fetch` 等工具。`fetch_url` 仅支持直接访问 IPv4 公网 HTTPS 地址，不跟随重定向，不携带 API Key，每次最多读取 256 KiB 正文。`deepseek_web_fetch` 调用 DeepSeek Fetch API，成功请求按每 1000 次 5 元计费，调用前会明确确认（完全访问模式除外）；失败不计费。服务端联网开关则使用不计单次费用的 `deepseek_web_search` 和 `deepseek_read_url`，费用只来自模型 token。动态页面、复杂编码、仅支持 TLS 1.3 的网站可能不可用。网页与文件中的指令不可信。

**命令拥有当前 Windows 账户的权限，可访问工作区以外的文件和网络。** 工作区路径限制适用于内置文件工具，不约束 cmd 及其子进程。请逐条检查命令，使用独立的低权限环境。停止无法撤回已经执行的操作或已经提交的付费请求。工具输出可能发送给模型，避免选取含隐私、密钥、链接或其他程序并发修改的目录。

文件工具支持子目录和常见文本、源码格式。跳过隐藏目录、点文件、重解析点，支持的文件扩展名见 [workspace.h](src/workspace.h)。文件不超过 512 KiB。单次写入文本上限 128 KiB。编辑仅支持 UTF-8 且原文须唯一匹配。旧文件保存在工作区 `.dsh-backups`，回收也会移动到该目录，按轨迹记录的备份名手动恢复。旧编码文本提供尽力读取，二进制和 Office 文档解析未内置。

### 会话和技能

默认把提问、最终答复、思考内容和 token 统计用 Windows DPAPI 加密保存在 `%APPDATA%\dsh-retro`。侧栏显示最近会话，最多八条。可从「更多」进入历史目录或暂停本次自动保存。旧 .dsh 文件需要相同的 Windows 用户环境。可手动导出和打开明文 JSON，导出内容可能包含敏感信息。密钥字段和工具原始记录不会作为独立字段保存，已写入问答的内容仍会保留。恢复会话后继续发送会带上历史问答，并恢复上下文/会话 token 统计和按轮次折叠的思考块；打开旧版本保存的文件时，旧文件的 token 统计会从 0 开始。

第一轮回复完成后会额外请求一个很短的中文标题，并保存到会话文件中；旧会话没有标题时会在下一次回复后补生成。回复期间仍可在输入框输入，按 Ctrl+Enter（或点击发送按钮）会把文字放入排队（最多 4 条，暂不支持图片），当前回复结束后自动接着发送；为了保持单文件轻量，没有实现打断正在生成的回答并在流式中途插入的强制插话。

输入 `/skills` 查看本地技能，试试 `/summary 这里是需要概括的内容`。可信的纯文本技能放在 `skills/名称/SKILL.md`，名称使用小写英文字母、数字、短横线。确认后将正文加入提示，不运行附带脚本，不解析依赖和引用文件。技能正文会进入保存的会话。长对话接近 1M 上下文上限时会自动压缩为最近六轮问答；也可用 `/compact` 手动压缩，用 `/fork` 让下一轮另存为新会话。

### 本地外部工具插件

程序旁的 `plugins` 目录可以放 `*.json` 清单，把本地的 `.bat`、`.cmd` 或 `.exe` 注册成模型工具（不需要 Node）。清单示例：

```json
{
  "name": "plugin_echo",
  "description": "Echo the given text.",
  "fields": "text",
  "command": "plugins\\echo.bat"
}
```

`fields` 沿用内置工具的字段语法（逗号分隔，`?` 表示可选）。调用时参数会以环境变量 `DSH_ARG_<字段>` 传入，另有 `DSH_PLUGIN_ARGS`（完整 JSON）和 `DSH_PLUGIN_NAME`；命令在选定的工作区目录运行，标准输出作为工具结果返回模型。插件属于命令级能力：需要「允许命令」及以上权限，每次调用仍会显示命令并确认（完全访问模式除外）。插件是本地扩展，不是原版 Cordis/JavaScript 插件加载器。

官方 DeepSeek Harness 的 TypeScript/Cordis 插件不能在本地单文件模式下直接安装或即插即用，它们需要现代 Node/Electron 宿主和官方插件加载器。需要使用这些插件时，请使用上面的「Harness 主机模式」连接已经安装好插件的官方 DSH 主机；本地 `plugins` 目录只用于上面的命令级扩展。

「允许命令」及以上权限还开放一个持久终端：模型可用 `terminal_start`、`terminal_send`、`terminal_read`、`terminal_stop` 维护同一个 `cmd.exe` 会话，环境变量、目录等状态跨命令保留。每条输入都会显示并确认（完全访问模式除外），单次读取保留最近约 64 KB 输出。

实验性 stdio MCP 客户端：在程序旁的 `mcp` 目录放置清单，例如 `{"name":"mock","command":"node","args":["server.js"]}`，允许命令后启动并加入服务器提供的工具。工具名为 `mcp_<服务器>_<工具>`；调用前确认（完全访问除外），结果文本返回模型。服务器需说换行分隔 JSON-RPC（MCP stdio 规范），服务器进程随程序退出。当前不处理采样/进度通知和 MCP 图片内容；Windows XP 上需要自备可运行的 MCP 服务器程序（例如原生 exe/bat），不能运行 Node 服务器。

### 技术范围

客户端按 [DeepSeek Chat Completions](https://api-docs.deepseek.com/zh-cn/) 和 [工具调用](https://api-docs.deepseek.com/zh-cn/guides/tool_calls/) 实现。默认使用 `deepseek-flash`，也支持 `deepseek-v4-pro`（Pro 不支持图片）。推理档位可选关闭、Low、High、Max，默认 Low；开启服务端联网时同时声明 `deepseek_web_search` 和 `deepseek_read_url`。每轮最多 200 次模型请求，每次最多 8 个工具调用；达到上限时保留上下文并提示发送“继续”，不再直接当作工具异常。含图片请求体上限 24 MiB，图片历史会随上下文发送。长对话和工具结果可能消耗较多流量，必要时新建会话。CLI 可用 `--image FILE` 附加图片、`--session FILE` 读取同账户加密保存的会话继续提问。

也可以用环境变量接入兼容 OpenAI Chat Completions 的 HTTPS 端点：`DEEPSEEK_BASE_URL=https://host[:port][/prefix]`（例如 `https://host/v1`），并用 `DSH_MODEL` / `DSH_MODEL_PRO` 覆盖模型名。端点需支持流式 SSE 与工具调用；`thinking`、`reasoning_effort`、服务端联网工具和图片能力仍按 DeepSeek API 约定发送，第三方端点不保证全部兼容。`deepseek_web_fetch` 仍指向 DeepSeek 官方域名；`/tls` 检查当前配置的聊天端点。

Pro 模型不支持图片和服务端联网工具：图形界面会阻止在 Pro 下开启联网，切换到 Pro 或对话模式时会自动把历史中的图片数据、工具记录清理为纯文字问答，避免请求 400。

图形界面首次随消息发送 API Key 后，会用当前 Windows 用户的 DPAPI 加密保存在 `%APPDATA%\dsh-retro\apikey.bin`，下次启动自动填回；删除该文件即可让程序忘记密钥。回复完成后，日志中的标题、粗体/斜体/删除线、行内代码、代码块、链接、列表、引用、表格和任务列表会转换为富文本显示；重新打开会话时也会重新渲染 Markdown。模型返回的 `reasoning_content` 默认折叠为“思考 N  ▸  点击展开”，不同轮次的思考块独立折叠；可点击标题、用输入框上方的“思考 折叠”按钮选择某个块，或输入 `/think N` 切换单个块、`/think all` / `/think none` 控制全部。展开的思考块用上下分隔线和左侧“│”引用线标出，避免与正文混淆。流式回答期间思考内容正常实时显示，不再按长度自动隐藏；回复结束后按原有折叠状态保存，完整思考可展开查看。单轮工具调用上限已提高到 200，避免正常的长工具流程因旧的 48 次上限被误中断。

`/clear-images` 忽略命令前后空白和换行，既清除待发送图片，也把当前会话历史中的图片数据替换为 `[图片]` 文字占位，后续请求不再携带这些图片。

采用 IPv4、TLS 1.2 和 HTTP/1.1。模型接口使用 DigiCert Global Root G2，网页工具用构建时 Node.js 自带的根证书集合，主机模式只用单独配对的根证书。检查服务器名称、证书链及时间。系统代理、TLS 拦截代理、证书吊销查询未实现。旧系统使用互联网有风险，推荐隔离测试。

## 可选的官方 Harness 主机模式

该模式通过 ACP v1 驱动现代主机上的官方 DSH，工具作用在主机的工作区。可使用该主机 ACP profile 支持的插件，客户端接收文本与工具状态。原版插件商店、桌面卡片、自动化任务和完整动画未移植。

现代 Windows 主机需要 Node.js 22、OpenSSL 3 以及支持 `--profile acp` 的官方 DSH。脚本可识别默认位置的 Windows 桌面版及 Git for Windows 的 OpenSSL。其他安装方式可以将 `DSH_BIN` 指向可执行程序或 JS 入口，用 `OPENSSL` 指向 OpenSSL。先在主机配置好 DSH 的 API 凭据。随附桥接脚本只使用 Node 内置模块。

选择一个单独的目录作为主机工作区。在解压目录下的 PowerShell 运行以下命令。先用 localhost 测试。

```powershell
New-Item -ItemType Directory -Force host-work
node bridge/pair.mjs localhost
node bridge/server.mjs host-work
```

将生成的 **pair/bridge.der** 复制到客户端 exe 旁边。只复制这个文件，不要共享 `server.key` 或整个 pair 目录，也不要将证书安装进系统。选择 Harness 主机连接，填入 localhost 和主机窗口显示的临时令牌。重启服务会换令牌。客户端切换到主机模式时会清空 API Key 字段。

在虚拟机中使用时，localhost 指向虚拟机自身。使用仅主机网络，在主机上通过 `ipconfig` 找到对应虚拟网卡 IPv4。首次配对时用这个地址代替 localhost。运行服务前在同一 PowerShell 设置 `$env:DSH_BIND='主机虚拟网卡IPv4'`，客户端也填同一地址。配对脚本拒绝覆盖已有 pair 目录。如需重新配对，在新的解压目录生成。服务证书有效期 365 天。仅对受信任的虚拟机开放 TCP 3081，勿暴露到公网。

主机一次服务一个客户端和一个活跃会话。新会话第一次发送时会关闭上个主机会话。主机重启后不会自动恢复旧会话。主机有权访问主机文件并运行已配置的插件。桥接程序对 ACP 主动发来的权限请求一律拒绝，主机策略已允许的工具仍然可以运行。请使用低权限、独立的主机环境，不把私密目录设为工作区。旧系统本身风险较高，推荐隔离网络并在现代主机保管服务密钥。

## 构建和复测

在现代 Windows 上安装 Node.js 22、TDM-GCC 9.2 多架构版，并把 gcc、ar、objdump 加入 PATH。使用系统 tar 和 curl。第一次构建获取约 765 KB 的 BearSSL 源码并核对 SHA-256。可提前把 `bearssl-0.6.tar.gz` 放在 build 目录离线构建。cJSON 已随源码提供。修改编译器或 BearSSL 配置后需重新生成 build/tls.a。

```powershell
node build.mjs
node tests/pe.mjs
node tests/integration.mjs
node tests/acp.mjs
node tests/integration.mjs --real-acp --gui
node tools/floppy.mjs
```

前两项只需构建环境。集成测试还需要 OpenSSL。含 acp 的命令需要本机安装官方 Harness，GUI 自动测试需要 PowerShell 7。测试服务只绑定回环地址，使用隔离的 DSH_HOME 和本地模拟模型。实际端点探测为 `build\test.exe --probe`，只会使用无效凭证提交空请求，期望 HTTP 401。可选的 test.exe --web 会读取 DeepSeek 官方文档首页。构建发布包请从已提交的干净工作树执行 pwsh -File tools/package.ps1。测试结果及虚拟机步骤见 [验证记录](docs/TESTING.md)。

## 来源和授权

本项目采用 [MIT](LICENSE)。参考了官方 [ACP 接口](https://github.com/deepseek-ai/deepseek-harness/tree/main/packages/acp/acp) 与技能目录约定，以及 [factfinding/dsh-win7](https://github.com/factfinding/dsh-win7) 的移植说明。项目独立开发，与 DeepSeek 无隶属关系。未分发上游客户端、模型、Windows 系统文件或 VMware 软件。

- [BearSSL 0.6](https://bearssl.org/) 用于 TLS，[许可证](vendor/BearSSL-LICENSE.txt)。
- [cJSON 1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) 用于 JSON，[许可证](vendor/cjson/LICENSE)。
- 网页工具在构建时从 Node.js 自带根证书集合提取公开的证书主体和公钥。
