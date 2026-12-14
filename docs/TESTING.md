# 验证记录

2026-12-14，0.1.0-preview。编译器为 TDM-GCC 9.2.0，Node.js 22.20.0。参考仓库为 DeepSeek Harness 的 bb6cdc382 和 dsh-win7 的 2418d27。验证对象为当前 Windows 上运行的独立 32 位程序及本机已安装的官方 Harness。

| 项目 | 结果 |
| --- | --- |
| 主程序和测试程序 | i386 PE32，OS 与 subsystem 均为 5.0。导入表只含系统 DLL，反汇编筛查没有发现 XMM、YMM、ZMM、AES-NI、RDRAND 等指令 |
| 真实网络 | 对 api.deepseek.com 完成 TLS 1.2 和 HTTP 401 探测。曾出现网络中断和证书链不受信任，改为在提交前尝试其他解析地址，所有候选地址均校验证书 |
| 本地 HTTPS | 验证错误主机名被拒绝、分块传输、SSE、中文、分段工具参数、拒绝授权、两轮上下文 |
| 文件与技能 | 创建、拒绝覆盖、列目录、读取中文内容、拒绝越界文件名、加载文本技能 |
| 官方 ACP v1 | initialize、session/new、session/list、session/prompt、session/close。使用真实 Harness 及本地模拟模型，检查第二轮请求含第一轮回答 |
| 原生界面 | 真实窗口控件测试通过，覆盖欢迎信息、空凭证、模式切换、提交中文、收取回答和输入框清空 |
| Windows XP SP3 x86 | 待安装系统并实测 |
| Windows 2000 SP4 x86 | 待 XP 验证之后实测 |
| 付费模型回复、跨机器局域网、第三方插件 | 未验证 |

以下是现代 Windows 上的窗口绘制结果，回复来自本地模拟模型。

![ACP 测试](acp.png)

## VMware 离线测试

如有自己的授权安装盘，优先使用现成的 ISO。也可在 [Visual Studio 订阅下载](https://my.visualstudio.com/downloads) 搜索相应版本，[可用性取决于订阅和产品目录](https://learn.microsoft.com/zh-cn/visualstudio/subscriptions/software-download-list)。每张安装光盘镜像可达数百 MB。项目没有自动下载镜像的步骤。

已生成的虚拟机在 build/vm-xp 和 build/vm-2000 下。也可以在新的源码目录构建后用 PowerShell 7 生成。脚本调用本机 VMware Workstation 的 vmware-vdiskmanager，只创建新目录和 8 GB 按需增长的 IDE 磁盘。默认 512 MB 内存，BIOS，单核，网卡断开。不含操作系统，不自动启动。

```powershell
node tools/floppy.mjs
pwsh -File tools/vm.ps1 -System xp -Iso "D:\ISO\XP.iso"
pwsh -File tools/vm.ps1 -System 2000 -Iso "D:\ISO\2000.iso"
```

1. 在 VMware 中打开 .vmx。若没有预配光驱，在关机时添加 IDE CD/DVD，挂载 ISO 并设为启动时连接。保持软驱、网络断开，安装系统并核对系统时间。
2. 进入桌面后连接软驱，选择 client.flp 或最新 dist/dsh-winxp.flp。它是 FAT12 数据盘。运行 `A:\COPYDSH.BAT` 可将文件复制到临时目录、执行基本测试并启动程序。如需长期保留，请复制到独立目录。重复测试时请留意旧文件。
3. 记录 winver、test.exe 的退出码、缺少的 DLL 或入口点、中文显示、输入法、动画和窗口缩放结果。离线测试只看最后的 PASS offline，控制台编码可能影响中文。
4. 连接仅主机网络，用主机地址配对，确认两轮回复、停止、断开重连和工具状态。在隔离环境内测试。不要对公网开放旧系统或主机端口。
5. 需要直连时再配置网络，先验证 `test.exe --probe` 返回 HTTP 401。此项可确认无效密钥被拒绝。用自己的限额凭据验证实际对话、文件助手、取消、保存及重新打开后，再进行下一系统测试。测试前后使用快照，别在快照里保留真实密钥。

## 错误定位

| 返回值 | 检查项 |
| --- | --- |
| -2 | 检查程序旁的 bridge.der，勿使用服务器私钥 |
| -3 或 -4 | DNS 解析、主机 IPv4 地址、网络和端口 |
| -1031 | TLS 收发失败或超时。检查代理、线路及主机日志 |
| -1054 | 时间或证书有效期 |
| -1056 | 地址和配对证书中的主机名不一致 |
| -1062 | 证书链未连到受信根，检查证书轮换或网络拦截。不要关闭验证 |
| 401 | 测试探测的预期结果。正式使用时检查凭据 |
| 409 | 上一轮主机任务还没有结束 |
