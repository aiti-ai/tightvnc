Patch review and fork maintenance notes
========================================

Base: DukeyToo/tightvnc-server, tag v2.7.10 (commit a48d6f6), GPLv2.
Toolchain used: VS2022 BuildTools 17.14, MSVC 14.44, Windows SDK 10.0.26100,
x64 Release only (see build.cmd).

All changes below are committed on top of upstream v2.7.10 (one commit per patch).


1. Patch inventory
------------------

P1  Extra RFB servers must not be cropped by the "share only" selection
    files: rfb-sconn/RfbClient.{h,cpp}
           tvnserver-app/RfbClientManager.{h,cpp}
           tvnserver-app/RfbServer.{h,cpp}
    kind:  behaviour fix
    size:  ~35 lines

    Every RFB client intersects its own view port with the global "dynamic"
    view port (m_dynViewPort), which the control application changes with
    -shareprimary / -sharedisplay N / -sharerect / -sharewindow / -shareapp.
    Extra RFB servers are bound to a fixed rectangle from the port mapping,
    so a selection made for the main server crops them away: a region that
    lies below the primary display becomes 0x0 (the connection is dropped) or
    a thin strip (1920x360 in the reported case).

    The patch passes useDynViewPort=false for connections accepted by an
    RfbServer that was created with an explicit view port, keeps it in
    RfbClient and skips the dynamic intersection (and the share-application
    region) for those clients.  The main server keeps the previous behaviour.

    Observed before:  -shareprimary  -> extra port 2880x1440 became 0x0
                      -sharedisplay 2 -> extra port became 1920x360
    Observed after:   both stay at their configured size, main port still
                      follows the selection (2160x1440 / 1920x1080).

P2  Mouse position normalization for multi-monitor desktops
    files: desktop/WindowsUserInput.cpp
    kind:  bug fix
    size:  ~10 lines

    Absolute mouse coordinates only span the whole virtual desktop when
    MOUSEEVENTF_VIRTUALDESK is set, and the divisor must be the virtual screen
    size.  The old code used SM_CXSCREEN/SM_CYSCREEN (primary display) without
    that flag and added the virtual screen offset although the position is
    already frame buffer relative.  With more than one monitor, clicks on a
    secondary monitor (typical for an extra RFB port) land on the primary one.

    Observed before: pointer event at (100,100) on a port mapped to monitor 2
                     -> cursor at (0,1439), i.e. bottom-left of the primary
    Observed after:  -> cursor at (-2730,2310), the expected position

P3  Signed coordinates in the ExtraPorts geometry string
    files: server-config-lib/PortMappingRect.cpp
    kind:  bug fix
    size:  ~10 lines
    note:  this change was already present in the working tree when the review
           started (concurrent work); it is kept because it is required for
           negative screen coordinates such as "1920x1080-1920+1440".

    parse() required a literal '+' before x and y, so any mapping for a
    monitor left of or above the primary display was silently dropped (only a
    log line).  toString() could not write them back either.  Now "%d"
    consumes the sign and toString() uses "%+d".

P4  tvnserver.rc: #include "afxres.h" -> "winres.h"
    files: tvnserver/tvnserver.rc
    kind:  build environment only
    size:  1 line

    afxres.h belongs to MFC, which VS2022 BuildTools does not ship.
    winres.h is part of the Windows SDK and provides the same symbols.
    Not needed when building with MFC installed (the original VS2010 setup).


2. Build and test
-----------------

  build.cmd x64 Release        # libjpeg + tvnserver -> x64\Release\tvnserver.exe

  python _test/verify.py       # port geometry, share-display isolation
  python _test/mouse_probe.py  # pointer mapping
  python _test/content_probe.py# delivered pixels vs. screen capture

The test scripts need an idle TightVNC instance slot; see _test/README.txt.

Build notes:
  * The SDK detection in Microsoft.Cpp.WindowsSDK.targets fails on this
    installation (no DesignTime UAP.props), hence /p:WindowsSDKInstalled=true
    and friends plus /p:UseEnv=true after vcvarsall.
  * libjpeg.vcxproj only declares Win32 configurations; it is built with
    Platform=x64 anyway, which means MSBuild uses default compiler settings
    instead of the project's Release|Win32 ones.  It links fine, but adding an
    x64 configuration to libjpeg.vcxproj in the fork would be cleaner.
  * $(SolutionDir) has to be passed when building a single vcxproj.


3. Completeness audit
---------------------

Verified end to end on the final binary:
  [x] Release|x64 builds from a clean tree with build.cmd
  [x] 1 main port + up to 5 extra ports at the same time
  [x] arbitrary regions, negative coordinates, regions outside the primary
      screen height, full desktop
  [x] -shareprimary / -sharedisplay N / -sharefull still control the main port
      and no longer crop the extra ports (17/17 checks)
  [x] mouse mapping on an extra port
  [x] delivered pixels equal the screen capture (delta 0.0)

Not covered / known gaps:
  [ ] Debug|x64 and Win32 builds are not configured in this tree
      (libjpeg has Win32 configurations only; this machine's SDK install has
      no x86 import libraries, so x86 cannot link here).
  [ ] tvnviewer.rc and setup-helper.rc still include afxres.h, and
      viewer-core does not compile with MSVC 14.44 (C2338/C2664 in
      RemoteViewerCore.cpp, std::vector of const elements).  Only the server
      is buildable with the current toolset.
  [ ] No automated unit tests for PortMappingRect::parse (covered indirectly
      by the configuration round trip in the live test).
  [ ] Coordinate space: the ExtraPorts rectangle is normalized with
      GetSystemMetrics, which on mixed-DPI hosts does not always match the
      frame buffer (the process is system DPI aware).  On this machine the
      server sees 6000x3600 while a per-monitor aware process sees
      7920x5400.  A PerMonitorV2 manifest was tried, it changed nothing here
      (there is a HIGHDPIAWARE compatibility layer for these executables) and
      was reverted.
  [ ] A view port that resolves to 0x0 makes the server close the connection
      without any error message to the client.
  [x] Patches committed (one commit per patch).


4. Upstreaming
--------------

Reality check: TightVNC 2.x upstream (GlavSoft) has been dormant for years;
the DukeyToo fork is itself a fork of it.  A pull request may never be
reviewed, therefore the fork must not depend on upstream accepting anything.

P2 (mouse) - best candidate.  Plain bug on any multi-monitor system, no
   behaviour change for a single monitor, self contained.  A patch mail / PR
   with the before/after cursor positions would be easy to justify.

P3 (signed coordinates) - good candidate.  Small, backwards compatible for
   reading ("+x+y" still parses), and it fixes a silent config drop.  Only
   caveat: an older binary reading a config written with negative values
   fails to parse those entries, so it is a one-way upgrade.

P1 (extra server view port) - medium.  It changes the meaning of the global
   "share only" selection for extra servers; upstream may consider the
   current behaviour intentional ("share display applies to the whole
   server").  To upstream it, argue from the port mapping contract: an extra
   server is defined by its rectangle, and the intersection makes the
   feature unusable whenever a share selection is active.  Keeping it in the
   fork is the safe default.

P4 (.rc include) - not worth upstreaming on its own; it only matters for
   MFC-less builds.  It can ride along with another patch.

Practical effort: P2+P3 as one or two PRs is a few hours each (patch, test
notes, maybe a mailing list post).  P1 needs a design discussion first.


5. Maintaining our own fork
---------------------------

Recommended layout:

  origin    = our fork (private or public)
  upstream  = DukeyToo/tightvnc-server      (fetch only)
  upstream2 = TightVNC original, if wanted  (fetch only)

  master        : tracks upstream tag, no local changes
  aitifixes     : our patch series, rebased on each upstream release

Rules that keep the fork cheap to maintain:
  * One commit per patch, each with its rationale, the observed before/after
    behaviour and the test that covers it (P1..P4 above).
  * Never mix build environment changes (P4, build.cmd) with behaviour
    changes, so the behaviour patches stay upstreamable.
  * Keep the series short and touch few files: currently 9 files (8 source
    files plus the .rc).  Conflicts will appear in RfbClient.cpp /
    RfbServer.cpp if
    upstream changes the view port code, so re-check those on every rebase.
  * Re-run the three test scripts after every rebase.
  * Document the toolchain in the fork (build.cmd, this file) instead of
    modifying project files for every configuration.
  * Add a CI job (windows-latest, MSBuild + build.cmd, then verify.py with a
    fake/mocked desktop if a real desktop is not available in CI).

Effort: with ~50 lines of behaviour changes the fork is cheap; the expensive
part is the build environment (SDK detection, MFC-less .rc, libjpeg x64), and
that is already scripted in build.cmd.

6. Release
---------

Tagging `v*` runs `.github/workflows/release.yml` on windows-2022:

  1. `build.cmd x64 Release` (vswhere resolves MSBuild/vcvars; the highest
     installed Windows 10/11 SDK is used unless SDKVER is set).
  2. Package: `tvnserver-<tag>-win64.exe`, `tightvnc-server-<tag>-win64.zip`
     (exe + LICENSE.txt + PATCHES.md) and `SHA256SUMS.txt`.
  3. Publish them as GitHub release assets.
  4. Mirror the release to Gitee (`scripts/publish-gitee.mjs`, needs the
     `AITI_GITEE_TOKEN` repository secret; the job is skipped without it).

Consumers download the exe on demand (justget: GitHub primary, Gitee
mirror) instead of bundling it. The patched TightVNC is GPLv2: every release
ships the license and this document, and the source is this repository.
