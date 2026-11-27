#ifndef DIAGRAM_IO_H
#define DIAGRAM_IO_H

// NOTE: four formats, zero external dependencies:
//   1. .dit      — binary tagged chunks, microsecond save/load
//   2. .dit.txt  — human-readable DSL, live in the Source view, git-diffable
//   3. .svg      — standalone vector SVG matching the active color scheme
//   4. :scan     — C/C++ struct/class/enum/header analyzer -> instant live diagram

internal b32     diagram_save_binary(Diagram *d, const char *path);
internal b32     diagram_load_binary(Diagram *d, const char *path);

internal String8 diagram_to_dsl(Arena *arena, Diagram *d);
internal b32     diagram_from_dsl(Diagram *d, String8 text);
internal b32     diagram_save_file(Diagram *d, const char *path);
internal b32     diagram_load_file(Diagram *d, const char *path);

internal b32     diagram_export_svg(Diagram *d, const char *path, const u32 *theme_colors);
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
