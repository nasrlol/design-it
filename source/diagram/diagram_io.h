#ifndef DIAGRAM_IO_H
#define DIAGRAM_IO_H

// NOTE: formats, zero external dependencies (plus mermaid / plantuml / png, see below):
//   1. .dit      — binary tagged chunks, microsecond save/load
//   2. .dit.txt  — human-readable DSL, live in the Source view, git-diffable
//   3. .svg      — standalone vector SVG matching the active color scheme
//   4. :scan     — C/C++ struct/class/enum/header analyzer -> instant live diagram

internal b32     diagram_save_binary(Diagram *d, const char *path);
internal b32     diagram_load_binary(Diagram *d, const char *path);

internal String8 diagram_to_dsl(Arena *arena, Diagram *d);

// NOTE: who wrote each part of the DSL: a mark covers the text from its offset to the next mark
typedef enum DslOwnerKind {
	DSL_OWNER_NONE,
	DSL_OWNER_DIAGRAM,
	DSL_OWNER_NODE,
	DSL_OWNER_SECTION,
	DSL_OWNER_MEMBER,
	DSL_OWNER_EDGE,
} DslOwnerKind;

typedef struct DslMark DslMark;
struct DslMark {
	u64 offset;
	u32 kind;  // DslOwnerKind
	s32 index; // node / section / member / edge
	s32 node;  // the node a section or member belongs to (-1 for edges)
};

typedef struct DslMarks DslMarks;
struct DslMarks {
	DslMark *items;
	u32      count;
	u32      cap;
};

internal String8 diagram_to_dsl_marked(Arena *arena, Diagram *d, DslMarks *out);
internal DslMark dsl_mark_at(DslMarks *marks, u64 offset);
internal String8 diagram_selection_to_dsl(Arena *arena, Diagram *d, s32 also_node, u32 *out_nodes);
internal b32     diagram_append_dsl(Diagram *d, String8 text); // paste: adds, never clears
internal const char *dsl_skip_ws(const char *p);
internal const char *dsl_read_quoted(const char *p, char *out, u32 cap);
internal s32     dsl_match_node_kind(const char *word);
internal s32     dsl_match_edge_sym(const char *sym);
internal b32     diagram_from_dsl(Diagram *d, String8 text);
internal b32     diagram_save_file(Diagram *d, const char *path);
internal b32     diagram_load_file(Diagram *d, const char *path);

internal b32     diagram_export_svg(Diagram *d, const char *path, const u32 *theme_colors);

//- source links (diagram_links.cpp)
internal b32     diagram_link_url(Diagram *d, const char *link, char *out, u32 cap);              // browser url, needs repo
internal b32     diagram_link_local(Diagram *d, const char *link, char *out, u32 cap, u32 *line); // file on disk
internal void    diagram_link_root(Diagram *d, char *out, u32 cap);
// NOTE: the same for a node's link: its nearest repo= (itself or a container up), else the diagram's.
// a node with its own repo and no link opens the repo itself (its url, its clone)
internal s32     diagram_node_repo_owner(Diagram *d, s32 node);                                              // -1 = the diagram's
internal b32     diagram_node_link_url(Diagram *d, s32 node, char *out, u32 cap);
internal b32     diagram_node_link_local(Diagram *d, s32 node, char *out, u32 cap, u32 *line);
internal void    diagram_node_link_root(Diagram *d, s32 node, char *out, u32 cap);
internal void    diagram_clone_dir(const char *repo, char *out, u32 cap); // where :clone puts a repo url
internal b32     diagram_detect_repo(Diagram *d, const char *dir, char *toplevel, u32 cap);
internal void    path_make_absolute(const char *path, char *out, u32 cap);
internal void    path_relative_to(const char *path, const char *root, char *out, u32 cap);
internal void    path_dirname(const char *path, char *out, u32 cap);

//- png (diagram_png.cpp)
internal b32     png_write_rgb(const char *path, const u8 *rgb, u32 width, u32 height, u32 ppi);

//- mermaid / plantuml (diagram_interop.cpp)
internal b32     diagram_import_text(Diagram *d, String8 text, const char *name_hint); // dit / mermaid / plantuml
internal b32     diagram_import_mermaid(Diagram *d, String8 text);
internal b32     diagram_import_plantuml(Diagram *d, String8 text);
internal b32     write_text_file(const char *path, String8 text);
internal u32     diagram_scan_cpp(Diagram *d, const char *path);

typedef struct DiagramTemplate DiagramTemplate;
struct DiagramTemplate {
	const char *name;
	const char *description;
};

internal u32                    diagram_template_count(void);
internal const DiagramTemplate *diagram_template_info(u32 index);
internal b32                    diagram_load_template(Diagram *d, const char *name);

#endif // DIAGRAM_IO_H
