# Congregation

Congregation is a local canvas editor built with the native iiSDK platform. Its application lifecycle and asynchronous services use iiSDKCore; its views use LVUI-owned native widgets hosted by iiGUI. The active application does not link LVRS, Qt, QML, a browser engine, or a WebView.

The [historical Windows build record](docs/WindowsBuildAndRun.md) describes the retired Qt/LVRS source at commit `773ff7e`. Current platform guidance is in [the build guide](docs/BUILD.md).

LVUI views use direct declarative syntax: `ApplicationWindow` or `Window` contains nested `HStack`, `VStack`, and native controls, with values and events connected to imported C++ view models. The views compile to C++23 during the build. macOS uses Cocoa and Metal; Vulkan is available through MoltenVK. Windows Win32/Direct3D and Linux X11/Vulkan adapters are implemented as source ports. Their execution is not verified by the macOS build.

The current Main window uses a 54 px vertical icon toolbar at the left window edge, a centered canvas with pixel rulers, a bottom timeline/layer dock, and a 352 px segmented inspector. The former 224 px asset sidebar is removed; the canvas and timeline share the recovered space. The rest of the layout follows the Congregation Figma design. The Tool panel exposes all 22 parameters through sliders and step buttons with a scrolling body and fixed preset/actions. See [the native Figma contract](docs/FIGMA_APPLICATION_WINDOW.md). The earlier [Vincent restoration](docs/VINCENT_UI.md) remains historical reference.

## Editing

- Finite canvases, pressure-aware painting and erasing, flow, opacity, hardness, spacing, stabilization, and pressure response.
- Native layer lists, selection, renaming, visibility, reordering, duplication, and deletion.
- Vector lines and shapes, native font text placement, imported images, undo/redo, and tile-based viewport rendering.
- Canonical `.iisc` documents, independent recovery files, and migration of earlier `.vrc` canvas containers.
- PNG/JPEG/BMP/GIF/TGA/WebP/TIFF, layered PSD, and OpenRaster input. PNG/JPEG/BMP/TGA/WebP/TIFF and layered PSD output.
- Native file dialogs, clipboard images, file/image drops, application menus, shortcuts, preferences, and collaboration windows.
- Browser sign-in at iisacc.com and online product-license checks use a device-scoped iiAccountManager session; the app never asks for a password or license key. The web-account migration and its update path are still being validated. LAN discovery and shared-canvas services remain native.

The standalone `CongregationAgent` exposes an isolated, headless document session for layer edits, pressure-aware strokes, filters, undo/redo, and explicit export. Its Python adapter offers a schema-validated JSON-lines CLI and MCP tools using the same available command catalogue. The GUI and the agent route these core edits through a shared application command boundary. See [the headless editing contract](docs/MASK_WORKFLOW.md) for startup, ownership, and supported operations.

The document SDK retains vector paths and exports them as PDF smart objects in PSD files. Unsupported foreign-document features fail explicitly. Migrated legacy text is rendered into an individual native bitmap layer. Undo history is bounded to 32 commands and 64 MiB of serialized snapshots.

UI colors and control styles use LVUI `Color` and `Metric` tokens, including the shared Figma-derived values migrated from LVRS. `App/Shared/Layout.lvui` contains product layout dimensions shared by the compiled views and the generated native C++ header; it defines no color palette. See [the styling contract](docs/UI_STYLE_TOKENS.md) for token selection, regeneration, data boundaries, and regression checks.

The editor's native view model exposes LVUI-compatible, revisioned list sources and a shared observable color alongside its existing commands. The current screens use those sources directly. See [the view-model contract](docs/LVUI_VIEWMODELS.md).

## Build

A C++23 compiler, CMake 3.31+, Python 3.9+, iiSDKBuilder, and a compatible native iiSDK kit are required. The standard entry point builds iiSDKCore, iiDocumentSession, iiSharedCanvas, iiPrint, iiColorManager, and iiPresetManager before the app; select a host or explicitly configured desktop kit:

```sh
iisdk-builder build --manifest iiSDKBuilder.json --platform host
```

`CONGREGATION_SDK_PREFIX` selects an installed aggregate kit; `CONGREGATION_DOCUMENT_SESSION_PREFIX` can select a separate iiDocumentSession installation. Configure these paths in the builder manifest when needed. All output stays in `build/`; the builder report identifies each isolated artifact. The compatibility scripts use `build/Congregation.app` for direct macOS builds. The packaging step closes the runtime dependency graph, includes third-party notices, checks the macOS 12.0 deployment declarations, and verifies an ad-hoc code signature. Notarization and Store publication are separate release steps.

The compatibility wrappers `build.sh` and `build-windows.ps1` remain available for existing configured kits. Windows and Linux builds require a kit and toolchain for the selected target architecture. Existing Qt-era Store/MSI authoring material remains historical and is not a verified release path for this native migration.

For a connected iPad, build the isolated iPhoneOS SDK kit with `python3 -B tools/build_ipados_sdk.py all`, then use `python3 -B tools/build_ipados.py --device <iPad-UDID> --install --launch`. The UIKit/Metal source shares the C++ document engine and LVUI views. The independent LVUI build was installed on an iPad on 2026-11-24; its runtime behavior was not checked. The same canonical `build/Congregation.app` output slot is used; the previous macOS bundle is preserved in a verified ZIP before switching platforms. See [the iPadOS build and device checks](docs/IPADOS.md).

See [the build guide](docs/BUILD.md), [native runtime contracts](docs/NATIVE_RUNTIME.md), and [migration verification](docs/NATIVE_VERIFICATION.md).

For a macOS installer, run `cmake --build build --target CongregationInstaller` after building and testing. It signs the canonical native app and creates `build/Congregation.pkg` for `/Applications/Congregation.app`, with a checksum and payload verification report. See [installer signing and notarization](docs/MACOS_INSTALLER.md); a signed package is ready for public distribution only after notarization and Gatekeeper validation pass.

## Test

```sh
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
```

The suite covers the Core engine, native services, document editing and file compatibility, and real native-window runs with Metal and forced Vulkan. GUI self-tests use an isolated directory under `resources/` (also linked from `build/native-tests` when available), close automatically, and do not use the user's saved credentials or canvases. Runtime library override variables are removed from the test environment.

The window tests verify the absence of the asset sidebar, the left-edge toolbar and tool selection, canvas/timeline expansion at full and minimum window sizes, 22 parameter controls, scroll clipping, time-based timeline navigation, and inspector tabs. Run `ctest --test-dir build -R figma_ui --output-on-failure` to reproduce the native-window captures. Tests use the original Figma artwork as document content; the whole-screen reference screenshot is never used as an implementation asset.

## Controls

The New canvas child window shares Dreamscapes’ catalogue, layout, search, units, PPI, and background controls while keeping the main editor interactive. See [the native chooser contract](docs/NEW_CANVAS_WINDOW.md).

Use B for brush, E for eraser, T for text, V for selection, and H for pan. Space or the middle pointer button temporarily pans the view. Selection drag moves a layer; Shift drag scales it and Alt drag rotates it. Text editors retain their own keyboard input instead of invoking canvas shortcuts.

Focus a timeline layer and press Enter to rename it; drag its name to reorder it. Drag the timeline playhead to scrub elapsed time, or hold Alt and drag its frame ticks vertically to change the document rate.

Navigation and selection do not change document revisions. Each finished stroke is one durable edit; focus loss or Escape cancels its preview. The recent-canvas preference records only regular recovery files inside the app's own managed directory.

## Source organization

`App/` groups application objects and their declarative LVUI views by domain, including `Canvas`, `Document`, `Tools`, `Timeline`, `Account`, and `Agent`. Shared contracts live in `App/Shared`; see [the domain map](docs/APP_DOMAINS.md). `tests/` contains executable contracts. `src/App` is preserved migration reference material and is excluded from every active build and runtime resource set.

Default source version: `0.2.2`; macOS bundle build: `5`. The default is declared in `CMakeLists.txt` and checked against [`tests/release_version.json`](tests/release_version.json). The checked-in named macOS distribution manifest has a separate distribution override: `0.2.3`; macOS bundle build: `6`, checked against its own [version contract](resources/iiSDKBuilder/macos-arm64-name-target-version.json). A configured build or installed bundle can differ; inspect its own metadata rather than inferring it from this README. The earlier [1.0.0 release](https://github.com/iisacc-Justmoong/Congregation/releases/tag/v1.0.0) is a published 2026 historical artifact. The current planned Congregation 1.0 launch target is not the version declared by either build contract.

A successful local build does not establish Windows/Linux runtime compatibility, physical-tablet validation, execution on an older macOS machine, or production account/update-server behavior.

<!-- workspace-docs:readme:start -->
## Documentation entry points

- Human overview: this English `README.md`.
- Agent instructions: [AGENT.md](AGENT.md).
- Human documentation: [documentation index](docs/README.md).
- Structured agent documentation: [agent index](docs/agent-index.json).
<!-- workspace-docs:readme:end -->

---

수정: Codex (GPT-6) · 2026-12-13 21:53 KST · 과거 Windows 빌드 기록의 적용 범위를 명시

## 작성·변경 기록

- 변경: Codex | 2026-12-09T22:41:44+09:00 | 현재 소스 버전과 기존 릴리스 이력을 구분하는 이슈 5 제안.
- 변경: Codex (GPT-6) | 2026-12-11T13:48:39+09:00 | 독립 편집 에이전트와 공통 명령 경계 안내 추가.
- 변경: Codex | 2026-12-13T10:42:00+09:00 | 기본 소스·배포 설정·출시 목표의 버전 기준을 구분.
- 변경: Codex | 2026-12-13T21:53:24+09:00 | 과거 Windows 빌드 기록의 적용 범위를 명시.
