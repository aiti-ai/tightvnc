# tightvnc-server (aiti fork, 2.8.91)

English · [简体中文](./README.zh-CN.md)

TightVNC **2.8.91** server source (the last GPL release of the 2.x line, from
<https://www.tightvnc.com/download/2.8.91/tightvnc-2.8.91-src-gpl.zip>), plus the
aiti patch series. GPLv2, see [LICENSE.txt](LICENSE.txt).

## Why we fork

The [aiti-ui-env](https://aiti.pw/extensions/aiti-ui-env.html) extension of the
[aiti](https://aiti.pw) workbench needs **one VNC endpoint per monitor on Windows**:
one server process exposes the whole virtual desktop on the main port and each
monitor on its own extra RFB port (`ExtraPorts = port:WxH+X+Y,...`). The stock
server does not support that setup correctly, and we also want a
registry-free, scriptable configuration.

### Behaviour patches

1. **Extra RFB servers keep their fixed view port.** Every client intersected
   its view port with the global dynamic view port changed by `-shareprimary`
   / `-sharedisplay N` / `-sharerect` / `-sharewindow`, so an extra server
   defined by its port mapping was cropped to a strip or to `0x0` (the
   connection was dropped). Clients accepted by a server with an explicit view
   port now skip the dynamic intersection; the main server keeps the old
   behaviour.
2. **Signed coordinates in `ExtraPorts`.** `PortMappingRect` required a literal
   `+` before x and y and could not write a negative origin back, so monitors
   left of or above the primary display (negative coordinates) were silently
   dropped.
3. **Absolute mouse coordinates across the virtual desktop.** The pointer
   mapping used the primary screen size without `MOUSEEVENTF_VIRTUALDESK`, so
   clicks on a secondary monitor landed on the primary one.

### Controlled configuration

Application mode reads and writes `<exe dir>\tvnserver.ini` by default instead
of the registry (the service keeps HKLM unless an INI is requested):

```
tvnserver.exe -run                      # app mode: tvnserver.ini next to the exe
tvnserver.exe -run -ini-file C:\cfg\a.ini
tvnserver.exe -run -registry           # legacy registry config
tvnserver.exe -run -set RfbPort=5960 -set ExtraPorts=5901:1920x1080-1920+1440
```

`-set NAME=VALUE` is repeatable and overrides one setting for this process
(names are the INI/registry keys). `IniFileSettingsManager` implements the
binary (hex) and long accessors the server configuration needs.

### Build

- **ARM64 configurations** for every project (the x64 blocks duplicated), so
  the server builds for Windows on Arm as well.

## Build

Windows, VS2022 Build Tools + a Windows 10/11 SDK (v143 toolset, ARM64 tools
for the ARM64 target):

```bat
build.cmd x64 Release     :: -> x64\Release\tvnserver.exe
build.cmd ARM64 Release   :: -> ARM64\Release\tvnserver.exe
```

The script locates MSBuild, `vcvarsall.bat` and the SDK with `vswhere`;
override with `MSBUILD`, `VCVARS`, `SDKVER`. `build-add-arm64.py` generated the
ARM64 project configurations (rerun it only when a project gains new x64
blocks).

## Releases

Pushing a `v*` tag runs `.github/workflows/release.yml`:

1. build `x64` and `ARM64` on windows-2022,
2. package `tvnserver-<tag>-win64.exe` / `tvnserver-<tag>-arm64.exe` (each also
   as a zip with README and LICENSE) and `SHA256SUMS.txt`,
3. publish the GitHub release,
4. mirror the assets to Gitee with `scripts/publish-gitee.mjs` when the
   `AITI_GITEE_TOKEN` secret is set.

Consumers (aiti-ui-env) download the asset on demand with justget: GitHub as
the primary source, Gitee as the mirror. Nothing is bundled into the npm
package.

This is our own maintenance fork: we do not depend on upstream accepting the
patches. TightVNC 2.x is still maintained upstream (2.8.91); the patches are
kept as separate commits so they stay upstreamable to the `vnc-tight-devel`
mailing list or the SourceForge tracker.
