# dsh-retro 视频制作交接说明

这份说明是给视频创作者的**事实与素材清单**，不是分镜脚本。请大胆发挥：风格、时长、叙事、视觉语言、配音、节奏都可以自由决定。下面只约束事实准确性和素材安全。

## 项目是什么

- 项目名：**dsh-retro**，当前版本 **0.4.0**（正式版，非 preview）。
- GitHub：https://github.com/HWX-Xuan/dsh-retro
- Release：https://github.com/HWX-Xuan/dsh-retro/releases/tag/v0.4.0
- 一句话：面向 **Windows 2000 / XP** 的非官方原生 Win32 智能体；任务循环和工具在老电脑本机运行，模型推理由 DeepSeek API 提供。
- 核心卖点：单文件、约 295 KB、解压即用，不需要安装 Node、Python、.NET 或 Electron；可以离线查看界面，联网后直接调用模型。
- 它和“远程控制旧电脑”的区别：旧电脑自己思考、自己执行文件/命令/终端/网页等工具，不是只当终端。
- 真实现状：支持对话、本机工具、cmd、持久终端、文件读写、图片输入、网页抓取/服务端联网、MCP、本地命令级插件、会话加密保存、自动会话标题、忙碌时消息排队、思考模式与折叠、主机模式。
- 重要边界：
  - 不是 DeepSeek 官方产品。
  - 本机模式不含原版 Electron 桌面、Cordis 运行时，也不能直接加载官方 DSH 的 TypeScript/Cordis 插件；官方插件只能在连接现代 DSH 主机的“Harness 主机模式”中使用。
  - 支持 Windows 2000/XP，不支持 Windows 98。
  - 模型能力需要网络和 DeepSeek API Key，不是本地离线大模型。

## 适合视频的素材位置

仓库里的文件：

- `README.md`：功能、权限、安装方式、配置说明
- `docs/client.png`：当前桌面界面截图
- `docs/win2000.png`：Windows 2000 运行截图
- `docs/xp.png`：Windows XP 运行截图
- `docs/TESTING.md`：验证记录
- `src/`：C 源码；`src/agent.h` 是任务循环/系统提示词，`src/view.h` 是界面与思考折叠，`src/window.h` 是窗口/工作线程/标题与排队，`src/sessions.h` 是会话加密和迁移
- `LICENSE`：MIT

本机工作副本（目录名仍是旧的，里面已经是 dsh-retro）：

```text
C:\Users\HWX\AppData\Local\cx\work\dsh-winxp
```

可运行文件：

```text
C:\Users\HWX\AppData\Local\cx\work\dsh-winxp\latest\dsh-retro.exe
C:\Users\HWX\AppData\Local\cx\work\dsh-winxp\latest\dsh-retro.zip
```

Win2000 虚拟机共享目录：

```text
\\vmware-host\Shared Folders\dsh-winxp\latest\dsh-retro.exe
```

更多录屏截图（工作过程素材，不一定都是最终版界面）：

```text
build\xp-vnc-*.png
build\2000.png
build\xp.png
```

## 怎么运行/调试

在 Windows 上解压 `dsh-retro.zip` 到可写目录，运行 `dsh-retro.exe` 即可。程序需要网络和 API Key；如果没有 Key，可以断网试用 `/help`、`/sys`、`/skills` 查看界面和系统信息。

开发构建（PowerShell 7）：

```powershell
$env:Path='C:\Program Files (x86)\Embarcadero\Dev-Cpp\TDM-GCC-64\bin;C:\Users\HWX\AppData\Local\cx\work\buildkit\node-v22.20.0-win-x64;'+$env:Path
Set-Location 'C:\Users\HWX\AppData\Local\cx\work\dsh-winxp'
node build.mjs
```

输出为 `build\dsh-retro.exe`。测试：

```powershell
node tests\pe.mjs
node tests\integration.mjs
node tests\acp.mjs
```

真实 API 界面测试脚本：`build\test-live.ps1`。它通过环境变量读取 `DSH_TEST_KEY`（临时测试 Key），不是仓库内置密钥；没有自己的 Key 时不要运行真实 API 测试。测试时 API Key 不会放进会话文件。

调试/排错：

- 界面底部状态栏显示当前请求状态、错误码、上下文和会话 token 数。
- 运行日志可从界面「更多」打开历史目录；本机数据位于 `%APPDATA%\dsh-retro`，会话 `.dsh` 和 `apikey.bin` 都是 DPAPI 加密的。
- 工具调用轮次上限为 200；达到上限会保留上下文并提示发送“继续”，不再当成工具异常。
- 回复中途若出现错误，优先看底部错误码；`-9` 表示工具轮次上限，`-1031` 表示连接中断/超时。

## 建议但完全可以不采用的叙事方向

- “旧电脑不退役”：把 Windows 2000/XP 重新变成一个能处理文件、命令和网页的本地智能体。
- “把它塞进一张软盘时代”：约 295 KB 单文件，对比现代 Electron 桌面体积。
- 一段真实使用演示：自动标题 → 思考折叠 → 文件工具 → 排队插话 → 会话恢复。
- 一个轻量开发/复古计算故事，而不是功能清单广告。

请优先选一个清楚、有情绪或有趣的主线，不必把全部功能都塞进视频。画面可以使用真实截图、录屏、代码片段、动态图形、拟物 UI、复古电脑视觉或完全原创的创意。

## 必须遵守的事实边界

1. 不要展示真实 API Key、账号、密钥文件、私人会话内容。
2. 不要把 `dsh-retro` 说成 DeepSeek 官方产品。
3. 不要声称它能在本机直接运行官方 DSH 插件；需要主机模式。
4. 不要声称支持 Windows 98；目标是 Windows 2000/XP。
5. 不要把它描述成离线本地大模型；本地是 agent/工具，模型需要 API。
6. 不要虚构尚未实现的功能。可以用“当前版本 0.4.0”的口吻，但不添加未经证实的性能、价格或兼容性承诺。
7. 发布前请自己核对 GitHub Release 和 README 的当前状态。

祝你创作顺利，欢迎按你的想法重构叙事、视觉和声音。
