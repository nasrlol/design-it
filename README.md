# design-it

A handmade, ultra-fast software architecture & UML diagram maker for **Linux (Wayland + X11), Windows and macOS, on x86-64 and ARM64**, built with the same architecture and design language as `mp3_player`: RAD Debugger-style dockable panels, watch-style tables, vim motions everywhere, a single instanced Vulkan 1.3 SDF pipeline, FreeType + HarfBuzz, live hot reload, and a built-in profiler.

Designed to visualize software structures like UML — **without** UML's rigidity or sluggishness.

## Highlights

- **Single Instanced Vulkan 1.3 SDF Pipeline (131k instances):** Every node card, dashed container, anti-aliased arbitrary-angle line, UML open chevron, hollow inheritance triangle, composition/aggregation diamond, and shaped glyph renders in the same single instanced pipeline. Completely static at rest (0% CPU when idle — only redraws on input/dragging) and handles 1,000+ node graphs smoothly via automatic zoom LOD and viewport culling.
- **More Flexible Than Rigid UML:**
  - **9 Node Archetypes** (freely switchable anytime): `struct`, `class`, `interface`, `enum`, `module` (real collapsible containers that frame & move child nodes), `system`, `storage` (ring buffers / arenas / databases), `state`, and `note`.
  - **Arbitrary Custom Compartments:** Add any number of collapsible sections (`fields`, `methods`, `memory layout`, `ports`, `invariants`, `topics`, etc.) with visibility (`+ - # ~ @ *`), types, and inline badges (`[0x10]`, `[atomic]`, `[O(1)]`, `[hot]`).
  - **10 Edge Kinds + 3 Routing Modes + Member-Row Pinning:** `->` association, `..>` dependency, `-|>` inheritance, `..|>` implements, `*->` composition, `o->` aggregation, `==>` animated dataflow, `~>` async, `<->` bidirectional, `--` link; `orthogonal`, `straight`, or `bezier` routing; pin edges directly to specific struct fields!
  - **Layers / Tags & Focus Mode (`F`):** Tag nodes/edges and hide/dim layers in real time, or press `F` to dim everything outside the 1-hop/2-hop neighborhood of the selected node.
- **Dual-Modality (Visual + Readable DSL + C/C++ Code Scanner + SVG Export):**
  - Direct manipulation on the infinite canvas (drag nodes with smart alignment guides & grid snap, drag ports or right-drag a node to connect, drag corner to resize, box marquee select, interactive minimap, `u`/`^r` undo/redo).
  - Live readable **Source (DSL)** view, binary `.dit` & git-friendly `.dit.txt` save/load, themed vector **SVG export** (`:export out.svg`), and a **real C/C++ header scanner** (`:scan /path/to/source`) that extracts structs, classes, enums, inheritance, and field relationships into an auto-laid-out interactive diagram!
- **RAD-Style Dockable Workspace:** `Canvas` (open multiple canvases with independent cameras!), `Outline`, `Inspector`, `Edges`, `Layers`, `Palette`, `Source`, `Views`, all `Settings` groups (8 color schemes + custom), all `Profiler` groups, and the `Status` bar. Drag tabs onto edges to split, drag gaps to resize, middle-click to close.
- **Hot Reload:** Debug builds load the UI from `build/design_ui.so`; `./reload.sh` swaps new UI code into the running app without losing your diagram.

## Documentation

- [**User Manual (help.txt)**](help.txt) — everything a user needs, also built into the app: press **F1**, type `:help <topic>`, or run `design-it --manual`.
- [**Designing Guide**](docs/DESIGNING.md) — docking panels, multi-camera canvases, all 9 node archetypes, custom compartments & badges, all 10 UML/architecture edge kinds, routing, member pinning, Focus Mode, layers, and auto-layout.
- [**Importing, Exporting & DSL Reference**](docs/IMPORT_AND_DSL.md) — `.dit.txt` text DSL specification, C/C++ header scanner (`--scan` / `:scan`), binary `.dit` files, headless SVG export, and writing custom importers.
- [**Example Diagram**](examples/sample_engine.dit.txt) — ready-to-open `.dit.txt` example (`design-it examples/sample_engine.dit.txt`).

## Platforms

| | Window system | Drag & drop | Arch | Release artifact |
|---|---|---|---|---|
| Linux | Wayland, X11 fallback (picked at runtime, `DESIGN_IT_BACKEND=x11\|wayland`) | `text/uri-list` (wl_data_device / XDND) | x86_64, aarch64 | `build/release/design-it` |
| Windows 10+ | Win32 | `WM_DROPFILES` | x64, ARM64 | `build\release\design-it.exe` |
| macOS 11+ | Cocoa (MoltenVK on a `CAMetalLayer`) | window, dock icon, Finder "Open With" | universal arm64 + x86_64 | `build/release/design-it` (+ `design-it.app`) |

Every **release build is a single executable**: FreeType and HarfBuzz are linked statically (built from pinned sources by `scripts/deps.sh` / `build.bat`), the fonts and the manual are embedded, the shaders are compiled in, and **Vulkan is loaded at runtime** from the GPU driver, so a machine without Vulkan gets a clear message instead of a missing-DLL error. Remaining dependencies are the OS itself: Windows system DLLs; libc ≥ glibc 2.35, libwayland-client, libxkbcommon and libX11 on Linux; system frameworks on macOS (with `libMoltenVK.a` from the Vulkan SDK linked in).

Drop a `.dit` / `.dit.txt` onto the window to open it (undoable with `u`); drop a folder to scan its C/C++ headers.

## Build & Install

No Vulkan SDK is needed to build: the Vulkan headers are vendored (`source/third_party`) and the SPIR-V is checked in (`source/render/shaders/prebuilt`, regenerated when `glslc` is installed).

### Linux

```sh
./compile.sh                             # debug build + hot reload (build/design-it, build/design_ui.so)
./reload.sh                              # rebuild only design_ui.so, the running app swaps it in
DEBUG=0 ./compile.sh                     # release: single portable binary in build/release/
DEBUG=0 NATIVE=1 ./compile.sh            # release tuned for this cpu (won't run on older ones)
./install.sh                             # user install into ~/.local (binary, .desktop, icon, docs)
sudo PREFIX=/usr/local ./install.sh      # system-wide install into /usr/local
sudo PREFIX=/usr/local ./install.sh --uninstall
```

Debug builds need the dev packages of wayland, libX11, xkbcommon, freetype and harfbuzz; the release build compiles its own static freetype + harfbuzz (needs `cmake` and `curl` once).

### Windows

```bat
build.bat                                &rem debug build + hot reload (build\design_ui.dll)
build.bat ui                             &rem rebuild only design_ui.dll, the running app swaps it in
build.bat release                        &rem single self contained build\release\design-it.exe
build.bat release arm64                  &rem the same for Windows on ARM
set TOOLCHAIN=mingw & build.bat release  &rem MSYS2 gcc instead of clang
```

The default toolchain is LLVM clang + lld against the MSVC ABI with the static CRT: it needs the Visual Studio Build Tools (C++ workload, found with `vswhere`) and clang (LLVM or the "C++ Clang tools for Windows" component). The first build compiles static FreeType + HarfBuzz with the CMake/Ninja that ship with Visual Studio (`DEPS_DIR` points at prebuilt ones instead, e.g. vcpkg's `x64-windows-static`). Settings live in `%APPDATA%\design-it`.

### macOS

```sh
./build_macos.sh                         # debug build + hot reload (build/design_ui.dylib)
DEBUG=0 ./build_macos.sh                 # release: universal single binary + design-it.app
```

Needs the Xcode command line tools, `cmake`, and MoltenVK: with the [Vulkan SDK](https://vulkan.lunarg.com) installed (`VULKAN_SDK`), `libMoltenVK.a` is linked in and the binary is self contained; otherwise it loads `libMoltenVK.dylib` at runtime (`brew install molten-vk`). Settings live in `~/Library/Application Support/design-it`.

## Quick Start

```sh
design-it                                       # opens default architecture showcase
design-it examples/sample_engine.dit.txt        # open a readable DSL diagram
design-it --template=stress                     # 1,000-node / 1,935-edge benchmark
design-it --scan=/path/to/c_or_cpp/source       # visualize a real C/C++ codebase
design-it --export-svg=arch.svg                 # headless themed SVG export
design-it --manual                              # print the user manual (F1 inside the app)
design-it --set="color scheme=nord"             # switch color scheme
```

## Keybindings

| Key | Action |
|---|---|
| `h j k l` / arrows (Canvas) | Pan camera (Shift+`HJKL` nudges selected node) |
| `+` `-` `0` `f` `Z` | Zoom in / out / 100% / fit diagram / fit selection |
| `a` | Add node at cursor and rename |
| `e` | Cycle edge kind (`->` `..>` `-\|>` `..\|>` `*->` `o->` `==>` `~>` `<->` `--`) |
| Right-drag node / drag port | Rubber-band connect an edge to another node |
| Left-drag empty / Middle-drag | Marquee box select / Pan canvas |
| `L` | Run hierarchical Sugiyama auto-layout |
| `r` / `G` / `S` / `m` / `F` | Cycle routing / grid style / toggle snap / minimap / Focus Mode |
| `c` / `Enter` / `yy` / `dd` | Collapse / rename / duplicate / delete |
| `u` / `^r` | Undo / Redo |
| `/` | Fuzzy search nodes, members, and edges |
| `:` | Command bar with live completion (`:layout`, `:scan`, `:tpl`, `:export`, `:save`, `:open`, `:view`, `:set`, `:align`, ...) |
| `^h ^j ^k ^l` / `^w v` `^w s` `^w c` `gt` `gT` | Panel focus, split, close, cycle tabs |
