# tightvnc-server — aiti fork

TightVNC 2.7.10 server source, forked from
[DukeyToo/tightvnc-server](https://github.com/DukeyToo/tightvnc-server) tag
`v2.7.10` (itself a fork of GlavSoft's TightVNC 2.x). GPLv2, see
[LICENSE.txt](LICENSE.txt).

## Why we fork

We need **one VNC endpoint per monitor on Windows** for the aiti-ui-env
extension (multi-screen UI debugging): a single TightVNC server process
exposes the whole virtual desktop on the main port and each monitor on its own
extra RFB port (`ExtraPorts = port:WxH+X+Y,...`). The stock 2.7.10 server
cannot do that correctly:

1. **Extra ports get cropped by the "share only" selection.** Every client
   intersects its view port with the global dynamic view port changed by
   `-shareprimary` / `-sharedisplay N` / `-sharerect` / `-sharewindow`. An extra
   server is defined by its port mapping, so a selection made for the main
   server shrinks it to a strip or to `0x0` (the connection is dropped).
   *Fix:* clients accepted by an extra server skip the dynamic intersection;
   the main server keeps the old behaviour.
2. **Monitors at negative coordinates are silently dropped.** `PortMappingRect`
   required a literal `+` before x and y, and `toString()` could not write a
   negative origin back. Monitors left of or above the primary display have
   negative coordinates on Windows.
   *Fix:* parse with `%d` (sign-aware) and write with `%+d`.
3. **Absolute mouse coordinates only cover the primary display.** The pointer
   mapping used `SM_CXSCREEN`/`SM_CYSCREEN` without `MOUSEEVENTF_VIRTUALDESK`,
   so clicks on a secondary monitor landed on the primary one.
   *Fix:* map against the virtual desktop size and drop the double offset.

A build-environment patch (`winres.h` instead of the MFC-only `afxres.h`) lets
the server build with VS2022 Build Tools without MFC.

Details, observed before/after values and the completeness audit are in
[PATCHES.md](PATCHES.md).

## How it is used

The [aiti-ui-env](https://github.com/aiti-ai/aiti-ai) extension does **not**
bundle this binary. It downloads the release asset on demand (justget, GitHub
primary + Gitee mirror) into its own cache and runs it in application mode from
there. The system TightVNC install is only probed, never replaced.

## Build

Windows, VS2022 Build Tools + a Windows 10/11 SDK (v143 toolset):

```bat
build.cmd x64 Release
:: -> x64\Release\tvnserver.exe
```

`build-tvnserver.cmd <vcxproj>` builds a single project. Both scripts locate
MSBuild, `vcvarsall.bat` and the SDK through `vswhere`; override with the
`MSBUILD`, `VCVARS` and `SDKVER` environment variables.

## Tests

`_test/` holds live probes against a running server (RFB handshake, frame
buffer geometry, mouse mapping, delivered pixels). They rewrite a few HKCU
TightVNC values for the duration of a run and restore them afterwards; see
[_test/README.txt](_test/README.txt).

## Releases

Pushing a `v*` tag runs `.github/workflows/release.yml`: build, package
`tvnserver-<tag>-win64.exe` + `tightvnc-server-<tag>-win64.zip` (with
LICENSE.txt and PATCHES.md) + `SHA256SUMS.txt`, publish the GitHub release and
mirror it to Gitee (`scripts/publish-gitee.mjs`, needs `AITI_GITEE_TOKEN`).

This is our own maintenance fork: we do not depend on upstream accepting the
patches. The changes are kept as one commit per patch so they stay
upstreamable.
