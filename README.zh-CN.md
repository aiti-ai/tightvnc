# tightvnc-server（aiti fork，2.8.91）

TightVNC **2.8.91** 服务端源码（2.x 线最后一个 GPL 版本，来自
<https://www.tightvnc.com/download/2.8.91/tightvnc-2.8.91-src-gpl.zip>），加上 aiti 补丁系列。
GPLv2，见 [LICENSE.txt](LICENSE.txt)。

## 为什么 fork

[aiti](https://aiti.pw) 工作台里的 [aiti-ui-env](https://aiti.pw/extensions/aiti-ui-env.html) 扩展需要 **Windows 上每块屏一个 VNC 端点**：一个 server 进程在主端口暴露整个虚拟桌面，
每块屏在各自的额外 RFB 端口上（`ExtraPorts = port:WxH+X+Y,...`）。原版 server 无法正确支持这种用法，
而且我们还需要一套不依赖注册表、可脚本化的配置。

### 行为补丁

1. **额外 RFB server 保持自己的固定 view port。** 原版里每个客户端都会与全局动态 view port 求交，
   该值由 `-shareprimary` / `-sharedisplay N` / `-sharerect` / `-sharewindow` 改变，于是按端口映射
   定义的额外 server 被裁成一条或 `0x0`（连接被丢弃）。现在由带显式 view port 的 server 接受的客户端
   跳过这层交集；主 server 行为不变。
2. **`ExtraPorts` 支持带符号坐标。** 原版 `PortMappingRect` 要求 x、y 前有字面 `+`，且无法写回负原点，
   主屏左侧/上方（负坐标）的显示器会被静默丢弃。
3. **绝对鼠标坐标覆盖整个虚拟桌面。** 原版指针映射用的是主屏尺寸、且没有 `MOUSEEVENTF_VIRTUALDESK`，
   副屏上的点击会落到主屏。

### 受控配置

应用模式默认读写 `<exe 目录>\tvnserver.ini`，不再走注册表（服务仍用 HKLM，除非显式指定 INI）：

```
tvnserver.exe -run                      # 应用模式：同目录 tvnserver.ini
tvnserver.exe -run -ini-file C:\cfg\a.ini
tvnserver.exe -run -registry           # 旧的注册表配置
tvnserver.exe -run -set RfbPort=5960 -set ExtraPorts=5901:1920x1080-1920+1440
```

`-set NAME=VALUE` 可重复，覆盖本进程的单个设置（键名同 INI/注册表）。
`IniFileSettingsManager` 补齐了服务端配置需要的二进制（十六进制）与 long 读写。

### 构建

- **每个工程都有 ARM64 配置**（复制自 x64 块），因此也能为 Windows on Arm 构建。

## 构建

Windows，VS2022 Build Tools + Windows 10/11 SDK（v143 工具集；ARM64 目标需要 ARM64 工具）：

```bat
build.cmd x64 Release     :: -> x64\Release\tvnserver.exe
build.cmd ARM64 Release   :: -> ARM64\Release\tvnserver.exe
```

脚本用 `vswhere` 定位 MSBuild、`vcvarsall.bat` 和 SDK；可用 `MSBUILD`、`VCVARS`、`SDKVER` 覆盖。
ARM64 工程配置由 `build-add-arm64.py` 生成（仅当工程新增 x64 配置块时才需要重跑）。

## 发布

推送 `v*` tag 会触发 `.github/workflows/release.yml`：

1. 在 windows-2022 上构建 `x64` 与 `ARM64`；
2. 打包 `tvnserver-<tag>-win64.exe` / `tvnserver-<tag>-arm64.exe`（各附 README 与 LICENSE 的 zip）
   以及 `SHA256SUMS.txt`；
3. 发布 GitHub Release；
4. 配置了 `AITI_GITEE_TOKEN` secret 时，用 `scripts/publish-gitee.mjs` 把资产镜像到 Gitee。

消费方（aiti-ui-env）用 justget 按需下载：GitHub 为主源，Gitee 为镜像。npm 包里不内置任何二进制。

这是自维护 fork：不依赖上游接受补丁。TightVNC 2.x 上游仍在维护（2.8.91）；补丁按提交分开，
仍可提交到 `vnc-tight-devel` 邮件列表或 SourceForge tracker。
