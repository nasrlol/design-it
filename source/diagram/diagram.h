#ifndef DIAGRAM_H
#define DIAGRAM_H

// NOTE: data-oriented software structure graph. everything lives in flat pools addressed by
// index/id (never pointers), so diagrams are cache-friendly, trivially serializable, fast to
// snapshot for undo/redo, and survive hot reloads of the ui .so.

#define DIAGRAM_MAX_NODES     4096
#define DIAGRAM_MAX_EDGES     8192
#define DIAGRAM_MAX_SECTIONS  8192
#define DIAGRAM_MAX_MEMBERS   32768
#define DIAGRAM_MAX_TAGS      64
#define DIAGRAM_MAX_WAYPOINTS 8
#define DIAGRAM_TEXT_CAP      MiB(4) // doc text heap (node / edge / diagram docs)
#define DIAGRAM_LINK_SIZE     192
#define DIAGRAM_UNDO_LEVELS   32

typedef enum NodeKind {
	NODE_STRUCT,    // data layout / C struct / value type
	NODE_CLASS,     // OOP class / controller / manager
	NODE_INTERFACE, // trait / protocol / abstract interface
	NODE_ENUM,      // enum / tagged union / variant
	NODE_MODULE,    // container / package / subsystem (frames child nodes)
	NODE_SYSTEM,    // service / engine / worker / thread / process
	NODE_STORAGE,   // database / ring buffer / arena / queue / cache
	NODE_STATE,     // FSM state / lifecycle phase
	NODE_NOTE,      // architecture note / invariant / ADR
	NODE_LIFELINE,  // sequence diagram participant: header box + dashed lifeline down
	NODE_ACTOR,     // sequence diagram actor: stick figure + lifeline
	NODE_SHAPE,     // free drawing: a plain shape (NodeShape) with centred text, no header
	NODE_POINT,     // an invisible anchor: the loose end of a free line
	NODE_SKETCH,    // a freehand stroke, its points scale with the node
	NODE_ENTITY,    // er entity: header + attribute rows (PK / FK in the badge)
	NODE_KIND_COUNT,
} NodeKind;

typedef enum NodeShape {
	SHAPE_RECT,
	SHAPE_ROUNDED,
	SHAPE_ELLIPSE,
	SHAPE_CIRCLE,
	SHAPE_DIAMOND,
	SHAPE_HEXAGON,
	SHAPE_PARALLELOGRAM,
	SHAPE_CYLINDER,
	SHAPE_TEXT,         // just the text: no border, no fill
	SHAPE_COUNT,
} NodeShape;

typedef enum TextAlign {
	TEXT_ALIGN_AUTO,   // centred in shapes, left elsewhere
	TEXT_ALIGN_LEFT,
	TEXT_ALIGN_CENTER,
	TEXT_ALIGN_RIGHT,
	TEXT_ALIGN_COUNT,
} TextAlign;

// NOTE: what an edge end looks like. HEAD_DEFAULT takes it from the edge kind. the last six are
// crow's foot (information engineering) cardinalities for er diagrams
typedef enum EdgeHead {
	HEAD_DEFAULT,
	HEAD_NONE,
	HEAD_ARROW,        // open chevron
	HEAD_FILLED,       // filled triangle
	HEAD_TRIANGLE,     // hollow triangle (inheritance)
	HEAD_DIAMOND,      // filled diamond (composition)
	HEAD_ODIAMOND,     // hollow diamond (aggregation)
	HEAD_CIRCLE,       // hollow circle
	HEAD_DOT,          // filled circle
	HEAD_ONE,          // |   exactly one (single bar)
	HEAD_ONLY_ONE,     // ||  one and only one
	HEAD_ZERO_ONE,     // o|  zero or one
	HEAD_MANY,         // <   many (crow's foot)
	HEAD_ONE_MANY,     // |<  one or many
	HEAD_ZERO_MANY,    // o<  zero or many
	EDGE_HEAD_COUNT,
} EdgeHead;

typedef enum LineStyle {
	LINE_DEFAULT,
	LINE_SOLID,
	LINE_DASHED,
	LINE_DOTTED,
	LINE_STYLE_COUNT,
} LineStyle;

typedef enum NodeBorderStyle {
	BORDER_SOLID,
	BORDER_DASHED,
	BORDER_DOUBLE,
	BORDER_STYLE_COUNT,
} NodeBorderStyle;

typedef enum EdgeKind {
	EDGE_ASSOCIATION, // ->   solid, open chevron
	EDGE_DEPENDENCY,  // ..>  dashed, open chevron
	EDGE_INHERITANCE, // -|>  solid, hollow triangle
	EDGE_IMPLEMENTS,  // ..|> dashed, hollow triangle
	EDGE_COMPOSITION, // *->  solid, filled diamond at src + chevron at dst
	EDGE_AGGREGATION, // o->  solid, hollow diamond at src + chevron at dst
	EDGE_DATAFLOW,    // ==>  thick accent line, filled triangle, optional pulse
	EDGE_ASYNC,       // ~>   dashed, filled triangle
	EDGE_BIDIR,       // <->  solid, chevrons at both ends
	EDGE_LINK,        // --   undirected solid line
	EDGE_MESSAGE,     // ->>  sequence call: solid, filled triangle, horizontal at msg_y
	EDGE_REPLY,       // -->> sequence return: dashed, open chevron, horizontal at msg_y
	EDGE_KIND_COUNT,
} EdgeKind;

typedef enum EdgeRouting {
	ROUTE_AUTO,       // inherit diagram default
	ROUTE_ORTHOGONAL, // Manhattan / circuit-board elbows
	ROUTE_STRAIGHT,   // direct clipped segment
	ROUTE_BEZIER,     // smooth cubic S-curve
	ROUTE_COUNT,
} EdgeRouting;

typedef enum PortSide {
	PORT_AUTO,
	PORT_NORTH,
	PORT_SOUTH,
	PORT_EAST,
	PORT_WEST,
	PORT_COUNT,
} PortSide;

typedef struct NodeMember NodeMember;
struct NodeMember {
	b32  alive;
	s32  section;       // parent section index
	s32  next;          // next member in section (-1 end)
	char visibility;    // '+', '-', '#', '~', '@', '*', or 0
	char name[64];
	char type[80];
	char badge[24];     // e.g. "atomic", "0x10", "const", "hot", "O(1)"
};

typedef struct NodeSection NodeSection;
struct NodeSection {
	b32  alive;
	s32  node;          // parent node index
	s32  next;          // next section in node (-1 end)
	s32  first_member;  // -1 empty
	s32  last_member;
	u32  member_count;
	b32  collapsed;
	char title[40];     // e.g. "fields", "methods", "ports", "invariants"
};

typedef struct DiagramNode DiagramNode;
struct DiagramNode {
	b32  alive;
	u32  id;            // stable unique id (>0)
	u32  kind;          // NodeKind
	u32  border_style;  // NodeBorderStyle
	s32  parent;        // container node index (-1 = top-level)
	b32  collapsed;     // hide compartments (or collapse children for MODULE)
	b32  pinned;        // locked against auto-layout
	b32  selected;      // multi-select flag

	// world-space geometry (computed w/h updated from content unless manual_size)
	f32  x, y;
	f32  w, h;
	b32  manual_size;
	f32  min_w, min_h;

	u32  color;         // 0 = use theme/kind default, else 0xRRGGBBAA accent
	s32  first_section; // -1 none
	s32  last_section;
	u32  section_count;

	char key[48];       // short DSL identifier (e.g. "draw_list")
	char name[80];      // display title (e.g. "DrawList")
	char stereotype[48];// optional subtitle/stereotype (e.g. "vulkan 1.3", "lock-free")
	char tag[32];       // layer/tag name (e.g. "render", "core")
	char note[128];     // optional inline description/summary
	char link[DIAGRAM_LINK_SIZE]; // source link: "path/in/repo.c:42" (relative to the repo) or a full url
	char repo[160];     // this node's own repo ("" = its container's, else the diagram's): links of it
	char repo_ref[48];  // and everything inside resolve there, locally in its clone (:clone)

	// long form documentation, multi-line, lives in Diagram.text (doc_len 0 = none)
	u32  doc_off;
	u32  doc_len;

	// transient per-frame metrics for member-level edge anchoring
	f32  header_h;

	// NOTE: drawing style, appended so .dit files from older builds still load (zero = default)
	u32  shape;         // NodeShape (NODE_SHAPE)
	u32  fill;          // 0 = theme, else 0xRRGGBBAA body fill
	u32  text_color;    // 0 = theme
	f32  font_size;     // 0 = default
	u32  text_align;    // TextAlign
	f32  border_width;  // 0 = default
	f32  radius;        // corner radius, 0 = default
	u32  sketch_off;    // NODE_SKETCH: "x,y x,y ..." in Diagram.text, 0..1000 across the node box
	u32  sketch_len;
	u32  text_off;      // NODE_SHAPE: the whole text in Diagram.text when it has line breaks or is
	u32  text_len;      // longer than name (name then holds its first line)
};

typedef struct Vec2f Vec2f;
struct Vec2f {
	f32 x, y;
};

typedef struct DiagramEdge DiagramEdge;
struct DiagramEdge {
	b32   alive;
	u32   id;
	s32   src;          // node index
	s32   dst;          // node index
	u32   kind;         // EdgeKind
	u32   routing;      // EdgeRouting
	u32   src_port;     // PortSide
	u32   dst_port;     // PortSide
	s32   src_member;   // member pool index to pin to (-1 = whole node)
	s32   dst_member;   // member pool index to pin to (-1 = whole node)
	b32   selected;
	u32   color;        // 0 = theme default

	u32   waypoint_count;
	Vec2f waypoints[DIAGRAM_MAX_WAYPOINTS];

	char  label[64];
	char  src_mult[16]; // e.g. "1"
	char  dst_mult[16]; // e.g. "0..*"
	char  tag[32];

	f32   msg_y;        // sequence messages (EDGE_MESSAGE / EDGE_REPLY / between lifelines): world y
	u32   doc_off;      // documentation in Diagram.text
	u32   doc_len;

	// NOTE: style, appended (zero = what the kind says)
	u32   src_head;     // EdgeHead
	u32   dst_head;
	u32   line_style;   // LineStyle
	f32   width;        // line width, 0 = default
	b32   label_moved;  // the label was dragged: it sits at label_pos + (label_dx, label_dy)
	f32   label_dx, label_dy;
};

// NOTE: an edge's look with the kind's defaults filled in
typedef struct EdgeStyle EdgeStyle;
struct EdgeStyle {
	u32 src_head;
	u32 dst_head;
	u32 line;  // LINE_SOLID / LINE_DASHED / LINE_DOTTED
	f32 width; // world units
};

typedef struct TagState TagState;
struct TagState {
	char name[32];
	b32  hidden;
	b32  dimmed;
	u32  node_count;
	u32  edge_count;
};

// NOTE: compact undo snapshot stored in a ring arena (only the live arrays, no wasted slots)
typedef struct DiagramSnapshot DiagramSnapshot;
struct DiagramSnapshot {
	u32          node_count;
	u32          edge_count;
	u32          section_count;
	u32          member_count;
	u32          next_id;
	u32          text_size;
	u32          doc_off;
	u32          doc_len;
	char        *text;
	DiagramNode *nodes;
	DiagramEdge *edges;
	NodeSection *sections;
	NodeMember  *members;
};

typedef struct Diagram Diagram;
struct Diagram {
	Arena       *arena;
	char         title[96];
	char         file_path[512];
	b32          dirty;         // unsaved changes
	u32          version;       // bumped on any structural edit (invalidates caches)
	u32          next_id;
	u32          default_routing; // EdgeRouting (default ROUTE_ORTHOGONAL)

	//- documentation & source links
	u32          doc_off;       // diagram level doc in text
	u32          doc_len;
	char         repo[256];     // "https://github.com/user/project" (or a template with {path} {line})
	char         repo_ref[64];  // branch / tag / commit for repo urls, default "main"
	char         repo_root[512];// local checkout that node links are relative to ("" = find .git up from the file)

	//- doc text heap: append only, compacted when full. nodes / edges refer to it by offset
	char        *text;
	u32          text_size;
	u32          text_cap;

	DiagramNode *nodes;
	u32          node_cap;
	u32          node_count;    // high-water mark of used slots
	u32          live_nodes;

	DiagramEdge *edges;
	u32          edge_cap;
	u32          edge_count;
	u32          live_edges;

	NodeSection *sections;
	u32          section_cap;
	u32          section_count;

	NodeMember  *members;
	u32          member_cap;
	u32          member_count;

	TagState     tags[DIAGRAM_MAX_TAGS];
	u32          tag_count;
	b32          focus_mode;    // dim everything outside N-hop neighborhood of selected node
	u32          focus_hops;    // 1 or 2

	//- undo/redo ring (heap-free arena slots)
	Arena           *undo_arenas[DIAGRAM_UNDO_LEVELS];
	DiagramSnapshot  undo_ring[DIAGRAM_UNDO_LEVELS];
	u32              undo_head;
	u32              undo_count;
	char             undo_what[96];   // what the last undo / redo changed ("moved 3 nodes")
	u32              redo_count;

	//- transient: where each edge end sits along its node side (diagram_update_slots), 2 per edge
	f32             *end_slot;
	u64              slot_sig;
	u32              slot_epoch;
	u32              route_epoch;     // bumped by the app every frame: slots are checked once per epoch

	//- transient: parallel edges between the same two nodes (diagram_update_parallel), per edge
	// rank | total << 16. rebuilt when (alive, src, dst) of any edge changes, not scanned per route
	u32             *par_slot;
	u64              par_sig;
	u32              par_epoch;
	u32              par_version;
	u32              par_count;

	//- stats for profiler view
	u32              visible_nodes;
	u32              visible_edges;
	f32              layout_ms;
};

//- names & defaults
internal const char *node_kind_name(u32 kind);
internal const char *node_kind_badge(u32 kind);
internal const char *border_style_name(u32 style);
internal const char *edge_kind_name(u32 kind);
internal const char *edge_kind_symbol(u32 kind);
internal const char *edge_routing_name(u32 routing);
internal const char *port_side_name(u32 port);
internal b32         node_kind_is_lifeline(u32 kind);
internal b32         edge_kind_is_message(u32 kind);
internal b32         diagram_edge_is_message(Diagram *d, s32 edge_index);
internal const char *node_shape_name(u32 shape);
internal const char *text_align_name(u32 align);
internal const char *edge_head_name(u32 head);
internal const char *line_style_name(u32 style);
internal s32         node_shape_parse(const char *name);
internal s32         edge_head_parse(const char *name);
internal EdgeStyle   edge_style(DiagramEdge *e);
internal b32         node_kind_is_drawing(u32 kind); // shape / point / sketch: no header, no sections
internal f32         node_section_bar(DiagramNode *n);
internal String8     node_text(Diagram *d, DiagramNode *n);             // a shape's whole text (else the name)
internal void        diagram_set_node_text(Diagram *d, s32 node_index, const char *text, u64 size); // height of a section's title bar (0: entities show rows only)

//- lifecycle
internal void diagram_init(Arena *arena, Diagram *d);
internal void diagram_clear(Diagram *d);
internal void diagram_init_scratch(Arena *arena, Diagram *d); // no undo ring
internal b32  diagram_is_descendant(Diagram *d, s32 node_index, s32 ancestor);

//- mutations
internal s32  diagram_add_node(Diagram *d, NodeKind kind, const char *name, f32 x, f32 y);
internal void diagram_delete_node(Diagram *d, s32 node_index);
internal s32  diagram_duplicate_node(Diagram *d, s32 node_index, f32 dx, f32 dy);
internal s32  diagram_add_section(Diagram *d, s32 node_index, const char *title);
internal void diagram_delete_section(Diagram *d, s32 section_index);
internal s32  diagram_add_member(Diagram *d, s32 section_index, char vis, const char *name, const char *type, const char *badge);
internal void diagram_delete_member(Diagram *d, s32 member_index);
internal s32  diagram_add_edge(Diagram *d, s32 src, s32 dst, EdgeKind kind, const char *label);
internal void diagram_delete_edge(Diagram *d, s32 edge_index);
internal void diagram_prune_point(Diagram *d, s32 node_index); // a point no line uses is deleted
internal void diagram_set_parent(Diagram *d, s32 child, s32 parent);
internal void diagram_move_node(Diagram *d, s32 node_index, f32 dx, f32 dy); // moves container children too
internal s32  diagram_find_node_by_key(Diagram *d, const char *key);
internal s32  diagram_find_node_by_id(Diagram *d, u32 id);

//- documentation text
internal String8 diagram_doc(Diagram *d, u32 off, u32 len);
internal b32     diagram_set_doc(Diagram *d, u32 *off, u32 *len, const char *text, u64 size);
internal void    diagram_compact_text(Diagram *d);

//- sequence diagrams
internal void diagram_fit_lifelines(Diagram *d);
internal f32  diagram_next_message_y(Diagram *d);

//- selection & filtering
internal void diagram_clear_selection(Diagram *d);
internal u32  diagram_selected_node_count(Diagram *d);
internal u32  diagram_selected_edge_count(Diagram *d);
internal void diagram_rebuild_tags(Diagram *d);
internal b32  diagram_tag_hidden(Diagram *d, const char *tag);
internal b32  diagram_tag_dimmed(Diagram *d, const char *tag);
internal b32  diagram_node_hidden(Diagram *d, s32 node_index);
internal b32  diagram_edge_hidden(Diagram *d, s32 edge_index);
internal b32  diagram_node_in_focus(Diagram *d, s32 node_index, s32 focus_node);

//- auto-sizing & container fitting
internal void diagram_measure_node(Diagram *d, s32 node_index);
internal void diagram_measure_all(Diagram *d);
internal void diagram_fit_containers(Diagram *d);

//- undo / redo
internal void diagram_push_undo(Diagram *d);
internal b32  diagram_undo(Diagram *d);
internal b32  diagram_redo(Diagram *d);

#endif // DIAGRAM_H
