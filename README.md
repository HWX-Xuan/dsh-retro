# dsh-winxp

面向 Windows XP SP3 x86 和 Windows 2000 SP4 的非官方社区实验。程序用 C 和 Win32 重写桌面交互。旧电脑可以独立访问 DeepSeek，也可以连接一台运行官方 [DeepSeek Harness](https://github.com/deepseek-ai/deepseek-harness) 的现代电脑。

**0.1.0-preview 尚未在 XP 和 2000 上启动验证。** 当前通过的是现代 Windows 的 32 位程序测试。完整 Cordis 插件运行时、Electron 界面和原版动画没有移植到旧系统。

![客户端界面](docs/client.png)

## 选择运行方式

| 功能 | 直连模式 | Harness 主机模式 |
| --- | --- | --- |
| 旧电脑需要什么 | 客户端和 DeepSeek API Key | 客户端、主机地址、配对证书和临时令牌 |
| 推理请求 | 客户端向 DeepSeek 发起 | 主机的官方 DSH 发起 |
| 会话 | 内存多轮，手动保存或打开 JSON | 由主机管理，同一连接服务期间保持上下文 |
| 工具 | 逐次确认列目录、读取、新建文本 | 主机 ACP profile 提供的工具，需额外审批的请求自动拒绝 |
| 技能和插件 | 手动加载纯文本 SKILL.md | 由主机加载 ACP profile 兼容插件 |
| 输出 | 增量文本、工具记录 | ACP 提交的文本和工具状态 |

## 在旧电脑上试用

1. 将便携包解压到一个可写的短路径，如 `C:\DSHXP`。不用安装 Node、Python、.NET 或浏览器。先打开命令提示符，进入目录，运行 `test.exe`。看到 `PASS offline` 表示基本逻辑已通过。中文系统建议使用中文字体。
2. 双击 `dsh-winxp.exe`。选 Flash 或 Pro，填入 [DeepSeek API Key](https://platform.deepseek.com/)，也可通过进程环境变量 `DEEPSEEK_API_KEY` 提供。程序不会把密钥字段写入会话文件。模型服务会按账户计费。
3. 输入消息，用 Ctrl + Enter 发送，Enter 换行，Esc 停止。停止操作无法撤回已提交的请求、已创建的文件或已发生的费用。直连会把历史上下文一起发送，长对话可新建会话以节省流量。
4. 保存功能仅保留用户提问与最终答复，文件为明文，可能包含敏感信息。打开后再次发送时，这些问答也会提交。关闭窗口不会自动保存。

直连按 [DeepSeek Chat Completions](https://api-docs.deepseek.com/zh-cn/) 和 [工具调用](https://api-docs.deepseek.com/zh-cn/guides/tool_calls/) 实现，使用 `deepseek-flash` 或 `deepseek-v4-pro`，关闭思考模式。每轮最多 6 次模型请求，每次最多 8 个工具调用，序列化请求上限 1 MiB。采用 IPv4、TLS 1.2 和 HTTP/1.1。内置 DigiCert Global Root G2，检查服务器名称、证书链和时间。其他根签发的证书会被拒绝。系统代理、TLS 拦截代理和证书吊销查询未实现。

### 轻量文件助手和技能

选择文件助手后，模型可请求操作程序旁的 `workspace`。每次操作前都会询问。只处理顶层、至多 32 KiB 的 UTF-8 文本，后缀限 txt、md、csv，文件名主体限中英文、数字、空格、下划线和短横线。不会覆盖、删除或执行文件。读取或列出的内容会发给模型。请使用独立目录，避免链接、私密信息及其他程序并发改动。不要直接运行模型生成的内容。

输入 `/skills` 查看本地技能。试试 `/summary 这里是需要概括的内容`。将可信的纯文本技能放在 `skills/名称/SKILL.md`，名称为小写英文字母、数字或短横线。确认后把正文加入提示，不运行脚本，不解析依赖或引用文件。技能正文也会进入保存的会话。普通模式没有命令执行、屏幕控制或浏览器插件。

## 连接官方 Harness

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

前两项只需构建环境。集成测试还需要 OpenSSL。含 acp 的命令需要本机安装官方 Harness，GUI 自动测试需要 PowerShell 7。测试服务只绑定回环地址，使用隔离的 DSH_HOME 和本地模拟模型。实际端点探测为 `build\test.exe --probe`，只会使用无效凭证提交空请求，期望 HTTP 401。测试结果及虚拟机步骤见 [验证记录](docs/TESTING.md)。

## 来源和授权

本项目采用 [MIT](LICENSE)。参考了官方 [ACP 接口](https://github.com/deepseek-ai/deepseek-harness/tree/main/packages/acp/acp) 与技能目录约定，以及 [factfinding/dsh-win7](https://github.com/factfinding/dsh-win7) 的移植说明。项目独立开发，与 DeepSeek 无隶属关系。未分发上游客户端、模型、Windows 系统文件或 VMware 软件。

- [BearSSL 0.6](https://bearssl.org/) 用于 TLS，[许可证](vendor/BearSSL-LICENSE.txt)。
- [cJSON 1.7.19](https://github.com/DaveGamble/cJSON/tree/v1.7.19) 用于 JSON，[许可证](vendor/cjson/LICENSE)。
- 构建时从 Node.js 自带根证书集合提取 DigiCert Global Root G2。
