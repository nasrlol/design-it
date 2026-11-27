# design-it

A handmade, ultra-fast software architecture & UML diagram maker for Wayland, built with the same architecture and design language as `mp3_player`: RAD Debugger-style dockable panels, watch-style tables, vim motions everywhere, a single instanced Vulkan 1.3 SDF pipeline, FreeType + HarfBuzz, live hot reload, and a built-in profiler.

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

- [**Designing Guide**](docs/DESIGNING.md) — docking panels, multi-camera canvases, all 9 node archetypes, custom compartments & badges, all 10 UML/architecture edge kinds, routing, member pinning, Focus Mode, layers, and auto-layout.
- [**Importing, Exporting & DSL Reference**](docs/IMPORT_AND_DSL.md) — `.dit.txt` text DSL specification, C/C++ header scanner (`--scan` / `:scan`), binary `.dit` files, headless SVG export, and writing custom importers.
- [**Example Diagram**](examples/sample_engine.dit.txt) — ready-to-open `.dit.txt` example (`design-it examples/sample_engine.dit.txt`).

## Build & Install

```sh
./compile.sh                             # debug build + hot reload
./reload.sh                              # rebuild only design_ui.so
DEBUG=0 ./compile.sh                     # release build
./install.sh                             # user install into ~/.local (binary, .desktop, icon, docs)
sudo PREFIX=/usr/local ./install.sh      # system-wide install into /usr/local
sudo PREFIX=/usr/local ./install.sh --uninstall
```

## Quick Start

```sh
design-it                                       # opens default architecture showcase
design-it examples/sample_engine.dit.txt        # open a readable DSL diagram
design-it --template=stress                     # 1,000-node / 1,935-edge benchmark
design-it --scan=/path/to/c_or_cpp/source       # visualize a real C/C++ codebase
design-it --export-svg=arch.svg                 # headless themed SVG export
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
