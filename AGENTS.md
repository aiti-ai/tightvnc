# AGENTS.md — tightvnc-server fork maintenance rules

This repository is a self-maintained fork of the [TightVNC](https://www.tightvnc.com/) 2.x GPL
source (GPLv2, see `LICENSE.txt`). Upstream has no GitHub repository: the official source is
only published as `tightvnc.com/download/<ver>/tightvnc-<ver>-src-gpl.zip`, and the community
channels are the SourceForge `vnc-tight-list` / `vnc-tight-devel` mailing lists and the bug
tracker.

## Branch model

| Branch | Content | Rule |
|---|---|---|
| `up` | **Pristine upstream snapshot**, none of our changes | On every upstream version, **replace the whole tree** (no cherry-picks) and tag `up-v<upstream version>` |
| `main` | Our patch line, merged from `up` | All our work is committed here; every release is tagged `v<upstream version>-aiti.<n>` |
| `master` | The old 2.7.10 line (frozen) | No development, kept for reference |

Tag naming:

- `up-v2.8.91` = pristine upstream 2.8.91 snapshot (on the `up` branch).
- `v2.8.91-aiti.1` = our first release based on 2.8.91.

## Tracking a new upstream version (fixed procedure)

1. **Get the source**: download the GPL source zip of that version from tightvnc.com (there is
   no upstream git to fetch).
2. **Replace `up` completely**:

   ```
   git checkout up
   git rm -rq .
   # extract the new source into the working tree (keep .git)
   git add -A
   git commit -m "up: TightVNC <version>"
   git tag -a up-v<version> -m "TightVNC <version> GPL source"
   ```

   Never mix our patches or build scripts into this commit.
3. **Merge into `main`**:

   ```
   git checkout main
   git merge up
   ```

   Keep our patches when resolving conflicts (see below) and adapt them to new upstream APIs
   (for example 2.8.91 added `idleTimeout` to the `RfbClient` constructor and reworked the
   socket error handling in `addNewConnection`).
4. **Regenerate the ARM64 project configurations**: `python build-add-arm64.py $(find . -name '*.vcxproj')`.
   The script is not idempotent (it duplicates the x64 blocks again), so run it once after the
   merge; restore `*.vcxproj` with `git checkout --` first if it has to be rerun, then review the diff.
5. **Build both architectures**: `build.cmd x64 Release` and `build.cmd ARM64 Release`, and check
   the PE machine type (AMD64 = 0x8664, ARM64 = 0xAA64).
6. **Verify on the machine**: at least ExtraPorts (one port per monitor, negative coordinates,
   fixed view port) and the controlled INI / `-set` configuration.
7. **Tag our release**: `git tag -a v<version>-aiti.<n> -m "..."`.
8. **Push**: per the global red line, ask the user first. CI (`.github/workflows/release.yml`)
   builds x64 + ARM64, publishes the GitHub release and mirrors it to Gitee (needs
   `AITI_GITEE_TOKEN`).

## The patch series on `main`

One commit per concern, so the series stays upstreamable and cheap to rebase:

1. **fix(rfb)**: an extra RFB server's fixed view port is not cropped by the main server's
   share-only selection (`RfbClient` / `RfbClientManager` / `RfbServer`).
2. **fix(input)**: absolute mouse coordinates are normalized over the virtual desktop
   (`MOUSEEVENTF_VIRTUALDESK`, `SM_CXVIRTUALSCREEN`).
3. **fix(config)**: the `ExtraPorts` geometry string accepts and writes negative origins
   (`PortMappingRect`).
4. **feat(config)**: controlled configuration — application mode uses an INI file by default
   (`<exe dir>\tvnserver.ini`), plus `-ini` / `-ini-file PATH` / `-registry` / `-set NAME=VALUE`;
   `IniFileSettingsManager` implements the binary (hex) and long accessors.
5. **build**: ARM64 project configurations, MSBuild scripts, ignored build outputs.

Behaviour patches (1–3) stay upstreamable: each commit states before/after and the motivation.
Build/environment patches must not be mixed into behaviour patches.

## Language discipline

- The public surface is English: code comments, `AGENTS.md`, `README.md`, commit messages.
- User-facing Chinese copy lives in `README.zh-CN.md` (a translation of the English README);
  both READMEs link to each other. Do not translate code comments or AGENTS.md.

## Repository hygiene (check before a release)

- **Never commit**: `x64/`, `ARM64/`, `Release/`, `*.exe/*.dll/*.lib/*.pdb/*.obj/*.tlog`, packaged
  output `dist/`, generated message files (`win-event-log/MessageProvider.{h,rc}`, `MSG00409.bin`),
  local test state (registry backups, `__pycache__`, `.aiti-trace/`). All of these are in `.gitignore`.
- No real home directories, internal addresses or credentials; test fixtures use placeholders.
- Never bundle the exe into the aiti-ui-env extension package: the extension downloads it from
  this repository's release assets on demand (justget, GitHub primary + Gitee mirror).
- GPLv2: every release ships `LICENSE.txt` and the README; the source is this repository.
