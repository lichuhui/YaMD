<div align="center">

# YaMD

**Native C99 desktop Markdown editor · Typora as the feature baseline**

Open and write; markup hides itself; files stay plain Markdown.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · **English** · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **Early development (v0.3.23, status as of 2027-01-01).** Installers are available for Windows x64, macOS arm64 and Linux x86_64; core editing, workspace, export/import and preferences are usable, while in-app auto-update currently supports Windows only. M7 formula/diagram source editing, reference layout snapshots, 100-million-iteration fuzzing and human reference review are all complete; M9 manual reference-sample review and 1.0 performance/stability acceptance are still in progress. Features and behavior may change.

## Download and install

Get the latest build from [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest):

| File | Description |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Windows 10 1809+ / 11 x64 installer: installs to `%LOCALAPPDATA%\Programs\YaMD` (no admin rights), creates Start Menu shortcut, optional desktop shortcut and uninstaller; does not register `.md` associations |
| `YaMD-0.3.23-win64-portable.zip` | Windows portable build: extract and run `yamd.exe` |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64 (Ubuntu 20.04+ etc.) package: `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb`; installs `/usr/bin/yamd`, `.desktop` entry and PNG/SVG icons |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux x86_64 portable archive: extract and run `usr/bin/yamd`; includes desktop entry, icons and docs |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon disk image: drag `YaMD.app` to Applications; ad-hoc signed, right-click → Open on first launch |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon portable archive: run `bin/yamd` or `YaMD.app/Contents/MacOS/yamd` |

Both Windows packages bundle `vcruntime140.dll`. v0.1.0 has no updater, so upgrading to 0.3.23 is manual; starting with 0.2.0, updates can be checked and installed in-app on Windows. Linux/macOS require manual downloads for upgrades; all release assets carry SHA-256 digests for verification.

## What is YaMD

YaMD is a desktop Markdown editor written in C99 on top of [CUI](https://github.com/yappologistic/CUI). It uses Typora 1.14.18 as its feature baseline, aiming to keep "open and write, markup hides itself, files are plain files" while treating startup speed, memory use and stability as hard requirements.

It ships no browser engine, runs no background daemon and collects no telemetry; apart from fetching remote images referenced by a document once into a local cache, it makes no network requests (except manual update checks or auto-update when enabled). Documents stay plain text on disk; layout, cursor and selection are derived from the source, so saving never loses formatting.

**For**: people writing books, papers, technical docs and knowledge bases in local folders; people migrating from Typora who want files and themes without conversion; people who care about startup speed and large-document responsiveness.

**Not for**: mobile, web, cloud sync/accounts, native-code plugins, embedded scripts, telemetry.

## What works today

| Area | Delivered capabilities |
|---|---|
| Writing | WYSIWYG editing (rendered / expanded / edit states), source view, read-only mode; autosave, recovery snapshot every 10 s, external-change detection and save conflict prompt, crash recovery |
| Markdown | All 652 CommonMark 0.31.2 examples pass; GFM tables, task lists, strikethrough, autolinks, tagfilter; Typora extensions including Front Matter, callouts, sub/sup and highlight, emoji, footnotes, TOC |
| Tables and code blocks | Create/edit tables, cell navigation, insert/delete rows and columns, drag column widths, drag row/column reordering, hover toolbar and drag handles; fenced code syntax highlighting (30+ built-in languages, incremental per-line session and background chunking, line numbers, soft wrap, language input and completion, custom grammars and theme colors) |
| Images | Insert, resize, update references, broken-image placeholder and trash integration; local and cached remote images; PNG (Wuffs), JPEG (libjpeg-turbo), WebP, AVIF (dav1d), SVG (resvg), GIF/BMP/TGA; upload presets and cancellable upload |
| Math and diagrams | Formula typesetting (fractions, roots, matrices, numbering and `\ref`) and diagrams (flowcharts, sequence diagrams), rendered in reading view, PDF export, image export and HTML (inline SVG) export; editing interactions still being completed |
| Files and workspace | Multiple tabs with drag reordering, unsaved-close prompt, session and window state restore, sidebar with file tree / file list / outline / search / backlinks, quick open (`Ctrl+P`), new window, file-tree operations (new/rename/duplicate/trash/copy path/reveal in file manager), CLI `--new` / `--reopen-file` / `--new-window` |
| Export and import | Export HTML, PDF, PNG/JPEG images, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki with export settings, background jobs and cancellation, selection cropping, custom export menu and external-command export; built-in import for HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile |
| Customization and localization | Nine preference sections (General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts); custom keybindings (`keybindings.jsonc`) with conflict detection; auto-pair and smart punctuation; `themes/` theme files (CSS subset, `<theme>.css` → `base.user.css` → `<theme>.user.css` cascade and hot reload); built-in Simplified Chinese and English (693 strings), `<config dir>/lang/<id>.json` language packs and system-language auto selection |
| Auto-update | **Help > Check for Updates...** checks GitHub Releases, shows release notes, download progress and cancel; verifies the installer against the release asset's SHA-256 digest and writes it atomically; **Restart and Install** exits, installs silently and restarts (Windows). Auto-check on startup can be enabled in Preferences > General (off by default) |

## Auto-update

- Startup check is off by default; enable **Preferences > General > Check for updates automatically**. When enabled it checks quietly at startup and only notifies when a newer version exists; up-to-date and failure cases stay silent.
- Manual check: **Help > Check for Updates...**. The dialog covers checking, up to date, update available (with release notes), download progress/cancel, ready to restart and install, and error with retry.
- The updater prefers the `*setup.exe` asset in the release and ignores the portable zip; the release asset must carry a SHA-256 digest (GitHub `digest` field). Size and SHA-256 are verified after download; failures never overwrite the previous file. Releases without a digest are refused.
- Silent installation runs through a separate PowerShell helper: it waits for the current process to exit, runs the installer with `/S`, then relaunches `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`. macOS/Linux builds report the platform as unsupported.

## Platforms and requirements

| Platform | Status |
|---|---|
| Windows 10 1809+ / 11 x64 | Installer and portable packages; full editing, export, import and auto-update |
| macOS 12+ (Apple Silicon) | `.dmg` and `.tar.gz` packages (`.app` bundle with icns icon); full editing, export and import; no in-app auto-update yet |
| Linux x86_64 (Ubuntu 20.04+) | `.deb` and `.tar.gz` packages (desktop entry and icons); full editing, export and import; no in-app auto-update yet |

## Quality and verification

- Test suite: local `yamd_tests` **533 cases / 44,012 assertions, all passing** (counts change during development).
- Parsing: CommonMark 0.31.2 **652/652**; UAX #29 grapheme tests; 10 million text fuzz iterations and 1 million edit-model fuzz iterations; 24-hour ASan soak (86,503.7 s cumulative / 163.15 million operations, no failed assertions, no sanitizer reports).
- Performance: numeric gates for warm start, first frame, large-document edit/open/save, export and scrolling; harnesses and baselines live in `tools/bench/` and `tests/data/`.
- CI: Windows MSVC, Linux GCC/Clang and macOS Clang build and test, plus sanitizer builds and performance gates; the release workflow builds, verifies and uploads desktop packages for all three platforms to GitHub Releases.

These are current workspace records; see [docs/05-nfr.md](docs/05-nfr.md) and `docs/verification/` for 1.0 gates and evidence.

## Design principles

1. **Files are the data.** Documents remain plain text on disk; no private database, no modifying what the user did not ask to change.
2. **Source is the single source of truth.** Layout, cursor and selection derive from source offsets; every action is an undoable source transaction; saving has no format loss.
3. **Never lose or corrupt user files.** Data safety first, features second, performance third, appearance last.
4. **Never wait.** Open, typing, scrolling and search never stall as documents grow; unfinished work is sliced to the background.
5. **Do not burden the system.** No background daemon, no system-setting changes; only necessary local file I/O and explicit network actions.
6. **Measured means done.** Every feature has acceptance tests; every non-functional requirement has a numeric threshold.

## Architecture

```text
UI layer        shell · editor · render · ui_cui        (only layer calling CUI)
   ↓
Core layer      cmd · model · md · text · layout · font  (window-free, testable)
   ↓
Service layer   file · workspace · io · search · config
   ↓
Platform layer  Win32 · Cocoa · X11 · fonts · clipboard
```

| Design | Approach | Why it matters |
|---|---|---|
| Source as sole truth | The document model stores only source; layout, cursor and selection derive from source offsets | No format loss on save; undo is a source transaction; interoperates with Typora files |
| Piece table + ordered line index | Original and inserted text stored as pieces; line index rebuilt lazily after edits | Editing does not move the whole document; line lookup in large files is logarithmic |
| Viewport layout | Only blocks near the viewport are parsed, laid out and drawn; others use estimated heights | Per-frame work decouples from document length |
| Incremental parse and highlight | Re-parse dirty blocks by edit range; code highlighting increments per block and chunks in the background | Input latency does not grow with document size |
| Native C99 + CUI | CUI for windows, menus and tabs; in-house layout, editor and parser | No Chromium/Node; controlled startup path and crash surface |
| Atomic save | Temp file in same directory → flush → atomic replace; periodic recovery snapshot | Interruptions never corrupt the original file |
| Testable architecture | Core layer does not call CUI; tests inject input, read rendered output and screenshot hidden windows | Spec tests, fuzzing and CI gates run automatically |

Third-party components are pinned under `third_party/`; versions, licenses and build targets are listed in [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Roadmap

| Milestone | Status |
|---|---|
| M0 baseline · M1 text core · M2 Markdown parsing | Done (M1 functionality and verification done, pending final acceptance) |
| M3 layout/render · M4 WYSIWYG · M5 files/workspace · M6 tables/code/images/preferences | Main body complete: text layout and image rendering, editing state machine, command and IME commit path, file/workspace loops, tables/code highlighting/image interactions, nine preference sections and i18n |
| M7 math/diagrams · M8 editing efficiency | M7 typesetting core, source editing with live preview, error hints, 300/60 reference snapshots, 100M fuzz iterations and human reference sign-off all complete. M8 auto-pair and smart punctuation done |
| M9 import/export · M10 customization | Nine export formats (including images), ten built-in import formats, external-command export, custom keybindings, UI languages and language packs done; M9 manual reference-software review in progress |
| M11 hardening and release | Windows installer/portable packages, macOS `.app`/`.dmg`, Linux `.deb`/`.tar.gz`, app icon/About dialog and Windows in-app auto-update done; Linux/macOS auto-update and remaining hardening to do |

## Build and run

### Dependencies

- CMake 3.20 or newer
- C99 compiler: MSVC 2022, GCC or Clang
- Rust 1.89+ and Cargo: builds the static C ABI for resvg (`third_party/resvg-capi`)
- Linux: iconv (included in glibc)
- No NASM/Meson/pkg-config: dav1d is built from C sources, libjpeg-turbo disables SIMD and uses its ExternalProject build
- Tests need a Chinese system font: Microsoft YaHei on Windows, PingFang on macOS; minimal Linux installs `fonts-wqy-microhei` or `fonts-noto-cjk`
- CUI and all image decoders are pinned in `third_party/`; no separate install or network access needed

### Windows (MSVC + Ninja)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Run

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

With Ninja on Windows the binary is at `build\bin\yamd.exe`; with multi-config generators (e.g. Visual Studio) it is at `build\bin\RelWithDebInfo\yamd.exe`.

On noisy machines set `YAMD_TEST_TIMING=0` to keep frame-time output without P99/dropped-frame verdicts, `-DYAMD_BENCH_GATE=OFF` to disable performance gates, and `-DYAMD_SANITIZE=ON` for sanitizer builds.

## Configuration locations

- Config: `%APPDATA%\YaMD\config.jsonc` (`$XDG_CONFIG_HOME/yamd/config.jsonc` or `~/.config/yamd/config.jsonc` on Linux/macOS; `YAMD_CONFIG` overrides)
- Language packs: `<config dir>/lang/<id>.json`
- Themes: `<config dir>/themes/`
- Image cache: default `<config dir>/cache/images/`; changeable in Preferences or `image_cache_dir`
- Downloaded updates: `<config dir>/updates/`

## Project layout

```text
src/
  core/       text core, document model, Markdown parser, command table, layout, fonts, math and diagrams
  service/    file I/O, settings, themes, syntax highlighting, image decoding/cache, import/export, updater and SHA-256
  shell/      UI: window shell, canvas editor, update dialog, preferences
  app/        app lifecycle, tabs, workspace and background tasks
  support/    memory pools, clock, logging, path and platform helpers
tests/        unit, integration, spec and interaction tests plus fixtures
  data/       CommonMark 0.31.2, UAX #29, performance baselines
tools/        benchmarks, datasets, fuzzing, release packaging (NSIS) and mutation suites
third_party/  CUI 1.6.0 and image decoders (pinned versions)
docs/         product, feature matrix, interaction, architecture, NFR, TDD, risks and verification reports
```

## Documentation

| Document | Contents |
|---|---|
| [01 Product scope](docs/01-product-scope.md) | Audience, scope, non-goals, documented differences from Typora |
| [02 Feature matrix](docs/02-feature-matrix.md) | Per-feature comparison of 159 features, priorities and milestones |
| [03 Interaction and layout](docs/03-interaction-layout.md) | Window structure, display states, menus and shortcuts |
| [04 Architecture and data model](docs/04-architecture.md) | Layers, data model, threading, CUI gaps, themes and extensions |
| [05 Non-functional requirements](docs/05-nfr.md) | Numeric thresholds for startup, latency, memory, stability and security |
| [06 TDD plan](docs/06-tdd-plan.md) | Red-green-refactor sequences and acceptance criteria per milestone |
| [07 Risks and priorities](docs/07-risks-and-priorities.md) | Priority rules, cut order, risks and mitigations |
| [Verification reports](docs/verification/) | M0–M7 progress, coverage, performance and acceptance records |

Feature IDs are `FR-area-nnn`, non-functional IDs `NFR-area-nnn`, test case IDs `TC-area-nnn`, milestones M0–M11. See [06 §6.3](docs/06-tdd-plan.md) for numbering and test levels.

## Contributing

The project is early and interfaces/docs are still changing quickly. Before submitting, read [04 §4.1](docs/04-architecture.md) and [06 §6.2](docs/06-tdd-plan.md) and make sure:

- `ctest` passes locally;
- bug fixes include a test that fails first and passes after the fix;
- the core layer does not call CUI; new UI calls to CUI live in the `ui_cui` adapter layer.

## License

YaMD is released under the [MIT License](LICENSE), Copyright (c) 2026 YaMD contributors. You are free to use, modify and redistribute it, including commercially, as long as copies keep the copyright and license notice. `third_party/cui/` is CUI 1.6.0 (pinned commit `29d34e4`), also MIT licensed; sources, versions and licenses of the other third-party components are listed in [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## References

- [CUI](https://github.com/yappologistic/CUI): windows, widgets, custom-drawn canvas and test interfaces
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/): Markdown parsing acceptance references
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0: grapheme cluster segmentation
- [Typora documentation](https://support.typora.io/): feature baseline
