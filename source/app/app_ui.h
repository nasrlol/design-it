#ifndef APP_UI_H
#define APP_UI_H

// NOTE: RAD Debugger-style dockable UI (identical architecture to mp3_player) extended with
// an infinite hardware-accelerated Vulkan diagram canvas view. every view (Canvas, Outline,
// Inspector, Edges, Layers, Palette, Source, Settings, Profiler, Views, Status) lives in a
// fixed pool and can be docked, split, tabbed, resized, or dragged anywhere.

#define UI_THEME_COLOR(color) (ui_theme.colors[(color)])
#define COLOR_BG          UI_THEME_COLOR(UI_COLOR_BG)
#define COLOR_PANEL       UI_THEME_COLOR(UI_COLOR_PANEL)
#define COLOR_PANEL_EDGE  UI_THEME_COLOR(UI_COLOR_PANEL_EDGE)
#define COLOR_FOCUS_EDGE  UI_THEME_COLOR(UI_COLOR_FOCUS_EDGE)
#define COLOR_TAB         UI_THEME_COLOR(UI_COLOR_TAB)
#define COLOR_TAB_ACTIVE  UI_THEME_COLOR(UI_COLOR_TAB_ACTIVE)
#define COLOR_HEADER      UI_THEME_COLOR(UI_COLOR_HEADER)
#define COLOR_HOVER       UI_THEME_COLOR(UI_COLOR_HOVER)
#define COLOR_SELECTED    UI_THEME_COLOR(UI_COLOR_SELECTED)
#define COLOR_ZEBRA       UI_THEME_COLOR(UI_COLOR_ZEBRA)
#define COLOR_TEXT        UI_THEME_COLOR(UI_COLOR_TEXT)
#define COLOR_TEXT_DIM    UI_THEME_COLOR(UI_COLOR_TEXT_DIM)
#define COLOR_TEXT_FAINT  UI_THEME_COLOR(UI_COLOR_TEXT_FAINT)
#define COLOR_ACCENT      UI_THEME_COLOR(UI_COLOR_ACCENT)
#define COLOR_TRACK       UI_THEME_COLOR(UI_COLOR_TRACK)
#define COLOR_DROP        UI_THEME_COLOR(UI_COLOR_DROP)
#define COLOR_ON_ACCENT   UI_THEME_COLOR(UI_COLOR_ON_ACCENT)
#define COLOR_MARKED      UI_THEME_COLOR(UI_COLOR_MARKED)

#define UI_GAP            (ui_theme.gap)
#define UI_TAB_H          (ui_theme.tab_height)
#define UI_COLUMN_H       (ui_theme.show_columns ? ui_theme.column_height : 0.0f)
#define UI_ROW_H          (ui_theme.row_height)
#define UI_STATUS_H       (ui_theme.status_height)
#define UI_FONT           (ui_theme.font_size)
#define UI_FONT_SMALL     (ui_theme.font_size_small)

#define UI_WIDTH          1400
#define UI_HEIGHT         860
#define UI_MIN_WIDTH      720
#define UI_MIN_HEIGHT     480
#define UI_ZOOM_DEFAULT   1.05f

//- views

typedef enum ViewKind {
	VIEW_NONE,
	VIEW_CANVAS,    // infinite 2D Vulkan diagram canvas (multiple independent cameras allowed!)
	VIEW_OUTLINE,   // watch-style tree of modules -> nodes -> sections -> members
	VIEW_INSPECTOR, // editable properties & members of the active node / edge
	VIEW_EDGES,     // watch-style table of every edge
	VIEW_LAYERS,    // tags / layers visibility & dimming controls
	VIEW_PALETTE,   // one-key node archetypes & architecture templates
	VIEW_SOURCE,    // live text DSL mirror of the diagram
	VIEW_SETTINGS,  // appearance, colors, canvas, layout, behaviour, performance, info
	VIEW_PROFILER,  // frame, memory, heap, arenas, threads, process, gpu, fonts, diagram
	VIEW_VIEWS,     // catalog of every openable view
	VIEW_STATUS,    // bottom status bar (itself a view!)
	VIEW_HELP,      // the user manual (help.txt, baked into the binary)
	VIEW_DOCS,      // documentation + source link of the selection (or the diagram)
	VIEW_KIND_COUNT,
} ViewKind;

typedef struct ScrollList ScrollList;
struct ScrollList {
	f32 offset;
	f32 target;
};

#define VIEW_EXPANDED_WORDS 64 // bitset over node indices (4096 nodes)
#define UI_MAX_COLUMNS      6

typedef struct View View;
struct View {
	u32        kind;
	u32        group;
	s32        cursor;
	ScrollList scroll;
	u64        expanded[VIEW_EXPANDED_WORDS];
	u32        first_visible;
	u32        visible_rows;
	u32        row_count;

	//- per-canvas camera (each VIEW_CANVAS has its own independent pan/zoom!)
	f32        cam_x, cam_y;
	f32        cam_zoom;
	f32        cam_target_x, cam_target_y;
	f32        cam_target_zoom;
	b32        cam_init;
	b32        cam_fit_pending;
	f32        drawn_x, drawn_y, drawn_zoom; // the camera the canvas was last drawn with: did it move
	u64        ease_ns;  // the camera ease's last step (0 = not easing): its own clock, not the idle gap
	f32        key_vx, key_vy; // hjkl panning velocity, screen px/s
	u64        key_ns;   // its last step (0 = at rest)

	//- table column layout
	u8         column_order[UI_MAX_COLUMNS];
	f32        column_weight[UI_MAX_COLUMNS];
	u32        column_hidden;
	u32        column_count;
};

//- panels

typedef enum PanelKind {
	PANEL_FREE,
	PANEL_LEAF,
	PANEL_SPLIT,
} PanelKind;

#define UI_MAX_PANELS 32
#define UI_MAX_VIEWS  32
#define UI_MAX_TABS   16

typedef struct Panel Panel;
struct Panel {
	u32  kind;
	s32  parent;
	u32  axis;
	s32  children[2];
	f32  ratio;
	u32  tab_count;
	u32  active_tab;
	u8   tabs[UI_MAX_TABS];
	Rect rect;
};

typedef struct Layout Layout;
struct Layout {
	u32   version;
	s32   root;
	s32   focused;
	Panel panels[UI_MAX_PANELS];
	View  views[UI_MAX_VIEWS];
};

#define UI_LAYOUT_VERSION 2
#define UI_MESSAGE_LOG    64
#define UI_CMD_HISTORY    16

//- overlays & canvas interactions

typedef enum UIOverlay {
	UI_OVERLAY_NONE,
	UI_OVERLAY_SEARCH,  // '/' and '?' fuzzy search over nodes, members, edges, tags
	UI_OVERLAY_COMMAND, // ':' command bar with live completion
	UI_OVERLAY_EDIT,    // inline text edit for inspector / settings / node rename
	UI_OVERLAY_DOC,     // multi-line documentation editor
	UI_OVERLAY_MESSAGES,// :messages, the message history
	UI_OVERLAY_MENU,    // a popup menu: right click, a pick list, colors
	UI_OVERLAY_LINKS,   // auto-link review after :clone / :relink: check the proposed source links
} UIOverlay;

typedef enum EditTargetKind {
	EDIT_SETTING,
	EDIT_NODE_NAME,
	EDIT_NODE_STEREO,
	EDIT_NODE_TAG,
	EDIT_NODE_NOTE,
	EDIT_NODE_COLOR,
	EDIT_EDGE_LABEL,
	EDIT_EDGE_SRC_MULT,
	EDIT_EDGE_DST_MULT,
	EDIT_EDGE_TAG,
	EDIT_EDGE_COLOR,
	EDIT_SECTION_TITLE,
	EDIT_MEMBER_LINE,   // "[vis] name : type [badge]"
	EDIT_DIAGRAM_TITLE,
	EDIT_NODE_LINK,     // "path/in/repo.c:42" or a url
	EDIT_NODE_REPO,     // the node's own repo: url [ref]
	EDIT_DIAGRAM_REPO,  // repo url (or a template with {path} {line} {ref})
	EDIT_DIAGRAM_REF,   // branch / tag / commit
	EDIT_DIAGRAM_ROOT,  // local checkout links resolve against
	EDIT_NODE_FILL,
	EDIT_NODE_TEXT_COLOR,
	EDIT_NODE_FONT,
	EDIT_NODE_STROKE,
	EDIT_NODE_RADIUS,
	EDIT_EDGE_WIDTH,
} EditTargetKind;

typedef enum CanvasDragMode {
	CANVAS_DRAG_NONE,
	CANVAS_DRAG_PAN,
	CANVAS_DRAG_NODES,
	CANVAS_DRAG_RESIZE,
	CANVAS_DRAG_CONNECT,
	CANVAS_DRAG_MARQUEE,
	CANVAS_DRAG_MINIMAP,
	CANVAS_DRAG_BEND,     // moving one bend (waypoint) of the selected edge
	CANVAS_DRAG_MESSAGE,  // moving a sequence message up / down
	CANVAS_DRAG_ENDPOINT, // dragging the selected edge's src (canvas_drag_bend 1) or dst (2) end to another node
	CANVAS_DRAG_PEN,      // pen tool: a freehand stroke
	CANVAS_DRAG_LINE,     // line tool: a line from the press to the release, loose ends become points
	CANVAS_DRAG_LABEL,    // moving an edge's label (canvas_drag_edge)
} CanvasDragMode;

// NOTE: what a left drag on the canvas does. select is the normal mode, the others stay on until esc
typedef enum CanvasTool {
	TOOL_SELECT,
	TOOL_LINE,
	TOOL_PEN,
	TOOL_PLACE,   // the next click puts place_kind (a shape: shape_tool) there, then back to select
} CanvasTool;

#define PEN_MAX_POINTS 4096

typedef enum DocTargetKind {
	DOC_TARGET_DIAGRAM,
	DOC_TARGET_NODE,
	DOC_TARGET_EDGE,
} DocTargetKind;

#define DOC_EDIT_CAP KiB(64)

// NOTE: the multi-line doc editor. text is utf-8, cursor a byte offset
typedef struct DocEditor DocEditor;
struct DocEditor {
	char *text;
	u32   size;
	u32   cursor;
	u32   kind;         // DocTargetKind
	s32   index;        // node / edge index
	u32   target_id;    // the node / edge id, so an undo or delete under us is caught
	f32   scroll;       // first visual line
	b32   changed;
	b32   discard_armed; // esc once with changes: the next esc throws them away
	f32   want_x;        // column kept across up / down
};

typedef enum PngExportState {
	PNG_IDLE,
	PNG_PENDING,  // set by :export x.png, the next frame starts drawing tiles
	PNG_TILES,    // one tile per frame, read back after the frame is presented
} PngExportState;

// NOTE: a png larger than the window is drawn as a grid of window sized tiles, one per frame
typedef struct PngExport PngExport;
struct PngExport {
	u32  state;      // PngExportState
	char path[512];
	f32  scale;      // device pixels per world unit
	Rect world;      // what the image shows
	u32  width, height;
	u32  tile_w, tile_h; // device pixels, the swapchain size when the export started
	u32  tiles_x, tiles_y;
	u32  tile;       // the tile drawn last frame (its pixels arrive after vk_render)
	b32  drawn;      // a tile was drawn this frame and will be captured
	u8  *rgb;
	b32  quit_after; // --export=x.png
	char result[256];
};

// NOTE: what the mouse is over in any view (a canvas node, an outline row, a source line), so every
// other view can light up the same thing. written during a frame into hover_next, read from hover
typedef enum HoverKind {
	HOVER_NONE,
	HOVER_NODE,
	HOVER_SECTION,
	HOVER_MEMBER,
	HOVER_EDGE,
} HoverKind;

typedef struct HoverRef HoverRef;
struct HoverRef {
	u32 kind;  // HoverKind
	s32 index; // node / section / member / edge
	s32 node;  // owning node (section, member), the node itself for HOVER_NODE, -1 for edges
};

// NOTE: one popup menu at a time: the right click menu on the canvas, the pick list of a choice
// field (kind, shape, line ends ...), the color swatches of a color field
typedef enum MenuAction {
	MENU_NONE,        // a header or a separator
	MENU_FN,          // value = MenuFn
	MENU_PREFILL,     // opens the command bar with text typed
	MENU_COMMAND,     // runs text as a command
	MENU_CHOICE,      // the field (menu.field) of menu.target gets value
	MENU_COLOR,       // the color field gets color
	MENU_CUSTOM_COLOR,// types a #rrggbb for the color field
} MenuAction;

typedef enum MenuFn {
	FN_RENAME, FN_DELETE, FN_DUPLICATE, FN_COPY, FN_PASTE, FN_OPEN_SOURCE, FN_SET_LINK, FN_DOC,
	FN_ADD_NODE, FN_ADD_SHAPE, FN_ADD_TEXT, FN_ADD_ENTITY, FN_SELECT_ALL, FN_FIT, FN_REVERSE,
	FN_EDIT_LABEL, FN_TOOL_LINE, FN_TOOL_PEN, FN_STRAIGHTEN, FN_FRONT, FN_BACK, FN_PLACE_SHAPE, FN_LABEL_RESET,
	FN_CLONE, FN_SET_REPO, FN_RELINK,
} MenuFn;

typedef struct MenuItem MenuItem;
struct MenuItem {
	char label[48];
	char key[24];     // the shortcut, shown on the right
	char text[64];    // MENU_PREFILL / MENU_COMMAND
	u32  action;      // MenuAction
	s32  value;
	u32  color;       // swatch (MENU_COLOR), 0 none
	b32  checked;     // the current value of a pick list
};

#define MENU_MAX_ITEMS 40

typedef struct Menu Menu;
struct Menu {
	f32      x, y;    // where it opened (screen)
	f32      wx, wy;  // the world point under it (adds go there)
	u32      field;   // MENU_CHOICE / MENU_COLOR: InspField
	s32      target;  // node / edge index
	u32      count;
	s32      cursor;
	MenuItem items[MENU_MAX_ITEMS];
	Rect     rect;    // last drawn
	b32      from_card; // a pick list of the floating card's: the card stays up with it
};

typedef struct SearchResult SearchResult;
struct SearchResult {
	u32 kind; // 0 = node, 1 = edge, 2 = member
	s32 index;
	s32 parent_node;
};

#define UI_MAX_RESULTS 48

// NOTE: setting a source link: every file under the link root (git ls-files, else a capped walk),
// fuzzy matched against what is typed. the pool and the offsets are allocated once, on first use
#define LINK_PICKER_MAX_FILES (1u << 15)
#define LINK_PICKER_POOL      (4u << 20)
#define LINK_PICKER_MAX_PICKS 200
#define LINK_PICKER_SHOWN     10

typedef struct LinkPicker LinkPicker;
struct LinkPicker {
	b32  active;
	char root[1024];
	char *pool;
	u32  pool_used;
	u32 *files;       // offsets into pool, each a 0 terminated path relative to root
	u32  file_count;
	b32  truncated;   // stopped at a cap: the list is not everything
	b32  from_git;
	u32  matches[LINK_PICKER_MAX_PICKS]; // file indices, best first
	u32  match_count;
	s32  cursor;      // -1 = nothing picked, enter keeps what is typed
	s32  first;       // first row shown
	u64  loaded_ns;   // when the list was read (0 = read it again)
};

// NOTE: one background job at a time (app_repo.cpp): a clone or fetch, then the auto-link scan, or the
// file dialog. the worker thread owns everything but state until it sets JOB_DONE and wakes the loop
typedef enum JobKind { JOB_NONE, JOB_CLONE, JOB_SCAN, JOB_FILE_DIALOG } JobKind;
typedef enum JobState { JOB_IDLE, JOB_RUNNING, JOB_DONE } JobState;

#define REPO_SCAN_MAX_NODES 256

typedef struct LinkProposal LinkProposal;
struct LinkProposal {
	u32  node_id;          // DiagramNode.id: the node may move in the array while the job runs
	char name[80];
	char link[DIAGRAM_LINK_SIZE]; // "" = nothing found
	char why[64];          // "struct MergeQueue", "file merge_queue.rs", ...
	u32  score;
	u32  alternatives;     // other places that matched as well (ambiguous: unchecked)
	b32  checked;
};

typedef struct BgJob BgJob;
struct BgJob {
	u32          state;    // JobState, atomic
	JobKind      kind;
	char         cmd[3072];
	char         fallback[3072]; // run when cmd fails (https clone -> ssh)
	char         output[1024];   // the last lines the command printed
	int          status;
	char         root[1024];     // the clone
	char         label[128];     // for messages: the repo
	u32          owner_id;       // the node whose repo it is
	b32          scan_after;     // clone, then scan
	u32          files_scanned;
	u32          count;          // nodes to link, then their proposals
	LinkProposal proposals[REPO_SCAN_MAX_NODES];
};

typedef struct App App;
struct App {
	Arena   *arena;
	Arena   *scratch;
	AppArgs  args;
	String8  data_dir;
	u32      ui_generation;

	//- core diagram engine
	Diagram *diagram;

	//- platform & rendering
	PlatformWindow *window;
	VulkanRenderer  renderer;
	FontSystem      fonts;
	DrawList        draw;
	u32             width, height, scale;
	f32             ui_scale; // fractional display scale on top of the integer scale (win32 150% = 2 * 0.75)

	Profiler *profiler;
	Settings  settings;
	Layout    layout;
	String8   font_files[UI_FONT_CHOICES];

	//- shared selection (RAD style: Outline, Canvas, Inspector, Edges all follow!)
	s32 active_node; // -1 none
	s32 active_edge; // -1 none
	b32 pan_to_active;
	HoverRef hover;      // last frame's, what views highlight
	HoverRef hover_next; // filled while this frame draws
	b32      hover_from_source, hover_next_from_source; // the hover is a source view line
	u64      hover_since_ns;     // when hover last changed
	b32      hover_scrolled;     // the source view already scrolled to this hover

	//- canvas interaction state
	CanvasDragMode canvas_drag;
	s32            canvas_drag_view;
	s32            canvas_drag_node;
	s32            canvas_hover_node;
	s32            canvas_hover_edge;
	s32            canvas_hover_view; // the canvas the mouse is over (-1), where canvas_mouse_x / y are
	f32            canvas_mouse_x, canvas_mouse_y;
	s32            canvas_near_node;  // mouse just outside this node's border: its port dots show
	u32            canvas_connect_kind; // EdgeKind for newly dragged edges
	f32            canvas_drag_start_x, canvas_drag_start_y;
	f32            canvas_drag_last_wx, canvas_drag_last_wy;
	f32            canvas_marquee_x0, canvas_marquee_y0, canvas_marquee_x1, canvas_marquee_y1;
	f32            canvas_last_wx, canvas_last_wy; // last world mouse pos (for 'a' add node at cursor)
	b32            canvas_space_held;
	s32            canvas_drag_edge;  // CANVAS_DRAG_BEND / CANVAS_DRAG_MESSAGE
	s32            canvas_drag_bend;  // waypoint index
	f32            canvas_press_wy;   // world y of the press (where a dragged message goes)
	s32            canvas_hover_marker; // node whose doc marker the mouse is over (tooltip)
	b32            exporting;         // drawing a png tile: no selection, hover or handles
	f32            canvas_press_x, canvas_press_y; // where the last canvas button press started
	u32            canvas_cursor;
	// NOTE: node drags start past a few pixels (a click selects, it never nudges), move by the
	// total offset from the press so guides can snap it, and a click into a multi selection
	// without moving narrows it to that node on release
	b32            canvas_drag_moved;
	b32            canvas_drag_narrow;
	b32            canvas_drag_guided_x, canvas_drag_guided_y;
	f32            canvas_drag_applied_x, canvas_drag_applied_y;
	f32            canvas_drag_grab_x, canvas_drag_grab_y; // resize: where the press was (world)
	u32            resize_edges;      // resize: which sides move, 1 left 2 right 4 top 8 bottom
	f32            resize_x0, resize_y0, resize_x1, resize_y1; // resize: the box when it started
	u8             canvas_marquee_base[DIAGRAM_MAX_NODES]; // shift+marquee adds to this selection
	u32            canvas_tool;       // CanvasTool
	Rect           label_rects[DIAGRAM_MAX_EDGES]; // each edge's label on screen, last frame (0 size: none)
	s32            label_rects_view;  // the canvas they belong to
	Rect           label_placed[256]; // labels placed this frame on this canvas, so the next one avoids them
	u32            label_placed_count;
	u32            shape_tool;        // NodeShape that s adds (the last one used)
	u32            place_kind;        // TOOL_PLACE: NodeKind (NODE_SHAPE: shape_tool, text: place_text)
	b32            place_text;
	u32            add_kind;          // NodeKind a double click adds (the last kind added; NODE_SHAPE: shape_tool)
	s32            edit_new_node;     // the node the running rename just created: esc takes it back
	u64            new_armed_ns;      // ctrl+n with unsaved edits: a second one within a few seconds discards
	b32            canvas_connect_right; // the connect drag started with the right button (a click opens the menu)
	s32            canvas_press_edge;    // the edge under a right press on no node (its click opens the edge menu)
	s32            line_start_node;   // line tool: the node under the press, -1 = a loose end
	f32            line_start_x, line_start_y;
	Vec2f          pen_points[PEN_MAX_POINTS];
	u32            pen_count;
	u64            pen_last_move_ns;  // timestamp of last pen movement (for draw-and-hold shape snap)
	f32            pen_pressure_avg;  // smoothed Apple Pencil pressure across the stroke
	u32            pen_pressure_samples;

	//- file watch (auto revert): the open file's stamp as last loaded / saved / seen
	char           watch_path[512];
	u64            watch_stamp;
	u64            watch_next_ns;

	//- vim state
	u32  count;
	u32  pending;
	char message[160];
	u64  message_ns;
	char message_log[UI_MESSAGE_LOG][160]; // :messages, a ring
	u32  message_log_total;

	//- session: window title, nudge undo grouping, the recovery copy of unsaved edits
	char title_last[256];
	u64  nudge_ns;
	b32  recovery_offered; // told about a recovery copy this run, a clean exit drops it

	//- overlays
	UIOverlay      overlay;
	b32            overlay_opened;
	char           input[512];
	u32            input_size;
	u32            input_cursor; // byte offset, kept <= input_size (input_clamp)
	// NOTE: the command bar's completion menu. tab cycles: the text before the first tab is kept in
	// complete_base (esc goes back to it) and the list keeps showing its matches
	char           complete_base[512];
	u32            complete_base_size;
	b32            complete_cycling;
	b32            complete_picked; // the highlight was moved on purpose: enter takes it
	s32            complete_first;  // first row shown (the list scrolls)
	char           cmd_history[UI_CMD_HISTORY][128]; // newest first
	u32            cmd_history_count;
	b32            search_backward;
	char           last_search[64];
	u32            last_search_size;
	SearchResult   results[UI_MAX_RESULTS];
	u32            result_count;
	s32            result_cursor;
	EditTargetKind edit_kind;
	s32            edit_index;  // node / edge / section / member / setting index
	b32            edit_inline; // drawn inside the floating inspector's row instead of the modal box
	b32            edit_drawn;  // the card drew the inline field this frame (else draw_overlay falls back)
	LinkPicker     link_picker; // the file list under the link box while a source link is edited
	BgJob          job;         // clone / scan / file dialog in the background
	s32            links_cursor; // the auto-link review list
	s32            links_first;

	Menu           menu;
	f32            anchor_x, anchor_y; // under the focused table's cursor row: where a pick list opens

	//- documentation editor, clipboard, png export
	DocEditor      doc;
	char          *clip;           // the yank register (DSL text), malloc'd
	u64            clip_size;
	u64            clip_system_hash; // hash of what we last put on the system clipboard
	Diagram       *clip_diagram;   // scratch diagram for pasting mermaid / plantuml text
	PngExport      png;

	//- floating inspector: the Inspector's rows in a small card next to the selection on the canvas.
	// card_view is never in the layout, it only owns a cursor and a scroll.
	View card_view;
	Rect card_rect;      // this frame's screen rect, valid while card_visible
	Rect canvas_rect;    // the focused canvas's screen rect, last frame (--input-test aims with it)
	b32  card_visible;
	b32  card_focused;   // keys go to the card: enter on the canvas, esc / tab leave
	u32  card_target;    // node + 1, or (edge + 1) | CARD_EDGE_BIT. a change resets the cursor
	u32  card_dismissed; // target closed with the x, stays closed until the selection changes
	b32  card_moved;     // dragged by its header: it sits at the anchor plus card_off until the selection changes
	f32  card_off_x, card_off_y;
	b32  card_dragging;
	f32  card_anchor_x, card_anchor_y; // this frame's anchor corner (the offset is from it)
	f32  card_grab_x, card_grab_y;

	//- panel & column mouse state
	s32 column_drag_view;
	u32 column_drag_column;
	b32 column_drag_active;
	f32 column_drag_x;
	s32 column_resize_view;
	u32 column_resize_index;
	u32 table_cursor;

	s32 drag_view;
	s32 drag_panel;
	b32 drag_active;
	f32 drag_x, drag_y;
	s32 resize_panel;
	u64 last_click_ns;
	f32 last_click_x, last_click_y;
	u32 cursor_shape;

	//- frame timing
	u64 last_frame_ns;
	f32 dt;
	f32 time;
	f32 frame_ms;
	f32 fps;
	b32 animating;
	b32 activating_card; // the floating card's row is being activated / changed (its pick lists belong to it)
	b32 connect_live; // a connection drag is really under way (a right press on a node becomes one only once it moves)
	//- canvas scrolling: the touchpad gesture's canvas, its speed, and the glide after it (views + 1, 0 = none)
	s32 scroll_capture;
	u64 scroll_capture_ns; // the last scroll it took: a capture left behind (the view went away) times out
	f32 scroll_vx, scroll_vy;
	u64 scroll_last_ns;
	f32 drag_vx, drag_vy;
	u64 drag_last_ns;
	s32 glide_view;
	f32 glide_vx, glide_vy;
	u64 glide_last_ns;
	b32 ticking;
	b32 quit;
};

internal void ui_frame(App *app, PlatformInput *input);
internal void ui_layout_default(Layout *layout);
internal void app_message(App *app, const char *format, ...);
internal void app_apply_settings(App *app);
internal void canvas_fit_view(App *app, View *view, b32 selection_only);
internal void canvas_pan_to_node(App *app, View *view, s32 node_index);
internal void start_edit(App *app, EditTargetKind kind, s32 index, const char *initial);
internal void canvas_move_selection(App *app, f32 dx, f32 dy);
internal s32  canvas_add_node_at(App *app, f32 wx, f32 wy);
internal u32  app_insert_dsl(App *app, String8 text, b32 at_mouse, f32 wx, f32 wy);
internal b32  card_place(App *app, PlatformInput *input, s32 view_index, View *view, Rect rect);
internal void card_draw(App *app, PlatformInput *input, s32 panel, Rect canvas, b32 owns_mouse);
internal void doc_edit_open(App *app, DocTargetKind kind, s32 index);
internal void app_open_link(App *app, s32 node, b32 online);
internal void png_export_begin(App *app, const char *path, f32 scale);
internal void png_export_collect(App *app); // after vk_render: takes the tile the renderer read back

#define CARD_EDGE_BIT 0x80000000u

//- hot reload abi
typedef void DesignUiFrame(App *app, PlatformInput *input, int wake_fd);
#define DESIGN_UI_FRAME_SYMBOL "design_ui_frame"
#define DESIGN_UI_SIZE_SYMBOL  "design_ui_app_size"
#define DESIGN_UI_SIGNATURE ((u64)sizeof(App) * 31 + (u64)sizeof(Profiler) * 1009 + (u64)sizeof(Diagram) * 7919 + \
                             (u64)sizeof(DiagramNode) * 104729 + (u64)sizeof(DiagramEdge) * 1299709 + (u64)sizeof(DrawInstance) * 86028121)

#endif // APP_UI_H
