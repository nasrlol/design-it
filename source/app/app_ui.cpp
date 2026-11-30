//- small helpers (same discipline as mp3_player: zero heap allocs per frame)

internal b32 ui_hovered(PlatformInput *input, Rect rect)
{
	return input->mouse_in_window && rect_contains(rect, input->mouse_x, input->mouse_y);
}

internal b32 ui_clicked(PlatformInput *input, Rect rect)
{
	return ButtonPressed(input->mouse[0]) && ui_hovered(input, rect);
}

internal f32 ui_baseline(App *app, FontKind kind, f32 size, f32 y0, f32 height)
{
	f32 line   = font_line_height(&app->fonts, kind, size);
	f32 ascent = font_ascent(&app->fonts, kind, size);
	return floorf(y0 + (height - line) * 0.5f + ascent + 0.5f);
}

internal String8 ui_format(Arena *arena, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	char buffer[256];
	int  length = vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	length  = Clamp(length, 0, (int)sizeof(buffer) - 1);
	u8 *out = PushArray(arena, u8, (u64)length + 1);
	MemCpy(out, buffer, (u64)length);
	out[length] = 0; // also a c string
	return ToString8Size(out, (u64)length);
}

internal void format_bytes(char *out, u32 size, f64 bytes)
{
	const char *units[] = {"B", "KB", "MB", "GB", "TB"};
	u32         unit    = 0;
	while(bytes >= 1024.0 && unit + 1 < ArrayCount(units)) {
		bytes /= 1024.0;
		++unit;
	}
	snprintf(out, size, "%.1f %s", bytes, units[unit]);
}

internal void app_message(App *app, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	vsnprintf(app->message, sizeof(app->message), format, args);
	va_end(args);
	app->message_ns = time_now_ns();
	snprintf(app->message_log[app->message_log_total % UI_MESSAGE_LOG], sizeof(app->message_log[0]), "%s", app->message);
	++app->message_log_total;
}

internal b32 str8_contains_nocase(String8 haystack, const char *needle, u32 needle_size)
{
	if(needle_size == 0) return true;
	for(u64 start = 0; start + needle_size <= haystack.size; ++start) {
		u32 index = 0;
		for(; index < needle_size; ++index) {
			u8 a = haystack.data[start + index], b = (u8)needle[index];
			if(a >= 'A' && a <= 'Z') a += 32;
			if(b >= 'A' && b <= 'Z') b += 32;
			if(a != b) break;
		}
		if(index == needle_size) return true;
	}
	return false;
}

internal void scroll_update(ScrollList *scroll, f32 content, f32 view, f32 dt, b32 *animating)
{
	(void)dt;
	(void)animating;
	f32 max_offset = Max(content - view, 0.0f);
	scroll->target = Clamp(scroll->target, 0.0f, max_offset);
	scroll->offset = scroll->target;
}

internal void app_apply_settings(App *app)
{
	settings_clamp(&app->settings);
	if(app->diagram) {
		app->diagram->default_routing = app->settings.default_routing;
		app->diagram->focus_hops      = app->settings.focus_hops;
	}
}

//- layout pool (identical RAD-style binary split tree to mp3_player)

internal s32 layout_alloc_panel(Layout *layout)
{
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		if(layout->panels[index].kind == PANEL_FREE) {
			MemSetZero(&layout->panels[index], sizeof(Panel));
			layout->panels[index].kind   = PANEL_LEAF;
			layout->panels[index].parent = -1;
			return index;
		}
	}
	return -1;
}

internal s32 layout_alloc_view(Layout *layout, ViewKind kind)
{
	for(s32 index = 0; index < UI_MAX_VIEWS; ++index) {
		if(layout->views[index].kind == VIEW_NONE) {
			MemSetZero(&layout->views[index], sizeof(View));
			layout->views[index].kind            = (u32)kind;
			layout->views[index].cam_zoom        = 1.0f;
			layout->views[index].cam_target_zoom = 1.0f;
			layout->views[index].cam_fit_pending = (kind == VIEW_CANVAS);
			return index;
		}
	}
	return -1;
}

internal s32 layout_leaf(Layout *layout, s32 parent, ViewKind *kinds, u32 count)
{
	s32    panel = layout_alloc_panel(layout);
	Panel *p     = &layout->panels[panel];
	p->kind      = PANEL_LEAF;
	p->parent    = parent;
	for(u32 index = 0; index < count && p->tab_count < UI_MAX_TABS; ++index) {
		s32 view = layout_alloc_view(layout, kinds[index]);
		if(view >= 0) p->tabs[p->tab_count++] = (u8)view;
	}
	return panel;
}

internal s32 layout_split(Layout *layout, s32 parent, u32 axis, f32 ratio)
{
	s32    panel = layout_alloc_panel(layout);
	Panel *p     = &layout->panels[panel];
	p->kind      = PANEL_SPLIT;
	p->parent    = parent;
	p->axis      = axis;
	p->ratio     = ratio;
	return panel;
}

internal void layout_add_status_bar(Layout *layout)
{
	ViewKind kinds[] = {VIEW_STATUS};
	s32 old_root     = layout->root;
	s32 split        = layout_split(layout, -1, 1, -1.0f);
	s32 bar          = layout_leaf(layout, split, kinds, 1);
	layout->panels[split].children[0] = old_root;
	layout->panels[split].children[1] = bar;
	layout->panels[old_root].parent   = split;
	layout->root                      = split;
}

internal void ui_layout_default(Layout *layout)
{
	MemSetZero(layout, sizeof(*layout));
	layout->version = UI_LAYOUT_VERSION;

	// [ Canvas (72%) ] | [ Outline | Palette | Layers ] / [ Inspector | Edges | Source | Views ]
	ViewKind canvas_kinds[] = {VIEW_CANVAS};
	ViewKind top_kinds[]    = {VIEW_OUTLINE, VIEW_PALETTE, VIEW_LAYERS};
	ViewKind bot_kinds[]    = {VIEW_INSPECTOR, VIEW_EDGES, VIEW_SOURCE, VIEW_VIEWS};

	s32 root   = layout_split(layout, -1, 0, 0.70f);
	s32 left   = layout_leaf(layout, root, canvas_kinds, ArrayCount(canvas_kinds));
	s32 right  = layout_split(layout, root, 1, 0.46f);
	s32 top    = layout_leaf(layout, right, top_kinds, ArrayCount(top_kinds));
	s32 bottom = layout_leaf(layout, right, bot_kinds, ArrayCount(bot_kinds));

	layout->panels[root].children[0]  = left;
	layout->panels[root].children[1]  = right;
	layout->panels[right].children[0] = top;
	layout->panels[right].children[1] = bottom;
	layout->root                      = root;
	layout->focused                   = left;
	layout_add_status_bar(layout);
}

internal b32 layout_valid(Layout *layout)
{
	if(layout->version != UI_LAYOUT_VERSION || layout->root < 0 || layout->root >= UI_MAX_PANELS) return false;
	if(layout->panels[layout->root].kind == PANEL_FREE) return false;
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind == PANEL_SPLIT) {
			for(u32 c = 0; c < 2; ++c) {
				s32 child = p->children[c];
				if(child < 0 || child >= UI_MAX_PANELS || layout->panels[child].kind == PANEL_FREE || layout->panels[child].parent != index) return false;
			}
		} else if(p->kind == PANEL_LEAF) {
			if(p->tab_count > UI_MAX_TABS) return false;
			for(u32 t = 0; t < p->tab_count; ++t) {
				if(p->tabs[t] >= UI_MAX_VIEWS || layout->views[p->tabs[t]].kind == VIEW_NONE || layout->views[p->tabs[t]].kind >= VIEW_KIND_COUNT) return false;
			}
		} else if(p->kind != PANEL_FREE) {
			return false;
		}
	}
	return layout->focused >= 0 && layout->focused < UI_MAX_PANELS && layout->panels[layout->focused].kind == PANEL_LEAF;
}

internal s32 layout_first_leaf(Layout *layout, s32 panel)
{
	while(layout->panels[panel].kind == PANEL_SPLIT) panel = layout->panels[panel].children[0];
	return panel;
}

internal s32 panel_active_view(Layout *layout, s32 panel)
{
	Panel *p = &layout->panels[panel];
	if(p->kind != PANEL_LEAF || p->tab_count == 0) return -1;
	return p->tabs[Min(p->active_tab, p->tab_count - 1)];
}

internal void layout_collapse(Layout *layout, s32 leaf)
{
	Panel *p = &layout->panels[leaf];
	if(p->kind != PANEL_LEAF || p->tab_count > 0 || p->parent < 0) return;
	s32    parent  = p->parent;
	Panel *pp      = &layout->panels[parent];
	s32    sibling = (pp->children[0] == leaf) ? pp->children[1] : pp->children[0];
	s32    grand   = pp->parent;
	Panel  moved   = layout->panels[sibling];
	moved.parent   = grand;
	*pp            = moved;
	if(pp->kind == PANEL_SPLIT) {
		layout->panels[pp->children[0]].parent = parent;
		layout->panels[pp->children[1]].parent = parent;
	}
	layout->panels[sibling].kind = PANEL_FREE;
	layout->panels[leaf].kind    = PANEL_FREE;
	if(layout->focused == leaf || layout->focused == sibling || layout->panels[layout->focused].kind != PANEL_LEAF) {
		layout->focused = layout_first_leaf(layout, parent);
	}
}

internal void layout_remove_tab(Layout *layout, s32 panel, u32 tab)
{
	Panel *p = &layout->panels[panel];
	for(u32 index = tab; index + 1 < p->tab_count; ++index) p->tabs[index] = p->tabs[index + 1];
	--p->tab_count;
	if(p->active_tab >= p->tab_count && p->active_tab > 0) --p->active_tab;
}

internal void layout_close_view(Layout *layout, s32 panel, u32 tab)
{
	Panel *p = &layout->panels[panel];
	if(tab >= p->tab_count) return;
	layout->views[p->tabs[tab]].kind = VIEW_NONE;
	layout_remove_tab(layout, panel, tab);
	layout_collapse(layout, panel);
}

typedef enum DropZone { DROP_NONE, DROP_CENTER, DROP_LEFT, DROP_RIGHT, DROP_TOP, DROP_BOTTOM } DropZone;

internal void layout_move_view(Layout *layout, s32 from_panel, s32 view, s32 to_panel, DropZone zone)
{
	Panel *source = &layout->panels[from_panel];
	u32    tab    = 0;
	for(; tab < source->tab_count && source->tabs[tab] != view; ++tab) {}
	if(tab == source->tab_count) return;
	if(from_panel == to_panel && (zone == DROP_CENTER || source->tab_count == 1)) return;

	if(zone == DROP_CENTER) {
		Panel *target = &layout->panels[to_panel];
		if(target->tab_count >= UI_MAX_TABS) return;
		layout_remove_tab(layout, from_panel, tab);
		target->tabs[target->tab_count] = (u8)view;
		target->active_tab              = target->tab_count++;
		layout->focused                 = to_panel;
		layout_collapse(layout, from_panel);
		return;
	}

	s32 keep  = layout_alloc_panel(layout);
	s32 fresh = (keep >= 0) ? layout_alloc_panel(layout) : -1;
	if(keep < 0 || fresh < 0) {
		if(keep >= 0) layout->panels[keep].kind = PANEL_FREE;
		return;
	}
	layout_remove_tab(layout, from_panel, tab);

	Panel *target               = &layout->panels[to_panel];
	layout->panels[keep]        = *target;
	layout->panels[keep].parent = to_panel;

	Panel *fresh_panel     = &layout->panels[fresh];
	fresh_panel->kind      = PANEL_LEAF;
	fresh_panel->parent    = to_panel;
	fresh_panel->tabs[0]   = (u8)view;
	fresh_panel->tab_count = 1;

	b32 fresh_first     = (zone == DROP_LEFT || zone == DROP_TOP);
	target->kind        = PANEL_SPLIT;
	target->axis        = (zone == DROP_LEFT || zone == DROP_RIGHT) ? 0 : 1;
	target->ratio       = 0.5f;
	target->children[0] = fresh_first ? fresh : keep;
	target->children[1] = fresh_first ? keep : fresh;
	target->tab_count   = 0;

	s32 source_now  = (from_panel == to_panel) ? keep : from_panel;
	layout->focused = fresh;
	layout_collapse(layout, source_now);
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind != PANEL_LEAF) continue;
		for(u32 t = 0; t < p->tab_count; ++t) {
			if(p->tabs[t] == view) { layout->focused = index; p->active_tab = t; }
		}
	}
}

internal void layout_compute(Layout *layout, s32 panel, Rect rect)
{
	Panel *p = &layout->panels[panel];
	p->rect  = rect;
	if(p->kind != PANEL_SPLIT) return;
	f32 half = UI_GAP * 0.5f;
	if(p->axis == 0) {
		f32 split = rect.x0 + rect_w(rect) * p->ratio;
		layout_compute(layout, p->children[0], Rect{rect.x0, rect.y0, split - half, rect.y1});
		layout_compute(layout, p->children[1], Rect{split + half, rect.y0, rect.x1, rect.y1});
	} else {
		f32 split = (p->ratio < 0) ? Max(rect.y1 - half + p->ratio * UI_STATUS_H, rect.y0 + half)
		                           : rect.y0 + rect_h(rect) * p->ratio;
		layout_compute(layout, p->children[0], Rect{rect.x0, rect.y0, rect.x1, split - half});
		layout_compute(layout, p->children[1], Rect{rect.x0, split + half, rect.x1, rect.y1});
	}
}

internal s32 layout_find_kind(Layout *layout, ViewKind kind, s32 *out_panel, u32 group = 0)
{
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind != PANEL_LEAF) continue;
		for(u32 t = 0; t < p->tab_count; ++t) {
			if(layout->views[p->tabs[t]].kind == (u32)kind && layout->views[p->tabs[t]].group == group) {
				if(out_panel) *out_panel = index;
				return p->tabs[t];
			}
		}
	}
	return -1;
}

internal void layout_open(Layout *layout, ViewKind kind, u32 group = 0)
{
	s32 panel = -1;
	s32 view  = layout_find_kind(layout, kind, &panel, group);
	if(view >= 0 && kind != VIEW_CANVAS) {
		Panel *p = &layout->panels[panel];
		for(u32 t = 0; t < p->tab_count; ++t) if(p->tabs[t] == view) p->active_tab = t;
		layout->focused = panel;
		return;
	}
	if(view >= 0 && kind == VIEW_CANVAS) {
		Panel *p = &layout->panels[panel];
		for(u32 t = 0; t < p->tab_count; ++t) if(p->tabs[t] == view) p->active_tab = t;
		layout->focused = panel;
		return;
	}
	Panel *p = &layout->panels[layout->focused];
	view     = layout_alloc_view(layout, kind);
	if(view < 0) return;
	layout->views[view].group = group;
	if(p->tab_count >= UI_MAX_TABS) { layout->views[view].kind = VIEW_NONE; return; }
	p->tabs[p->tab_count] = (u8)view;
	p->active_tab         = p->tab_count++;
}

internal void layout_split_with(Layout *layout, ViewKind kind, u32 axis, u32 group = 0)
{
	s32 copy = layout_alloc_view(layout, kind);
	if(copy < 0) return;
	layout->views[copy].group = group;
	Panel *p = &layout->panels[layout->focused];
	if(p->tab_count >= UI_MAX_TABS) { layout->views[copy].kind = VIEW_NONE; return; }
	p->tabs[p->tab_count++] = (u8)copy;
	layout_move_view(layout, layout->focused, copy, layout->focused, axis == 0 ? DROP_RIGHT : DROP_BOTTOM);
}

internal void layout_split_focused(Layout *layout, u32 axis)
{
	s32 view = panel_active_view(layout, layout->focused);
	if(view < 0) return;
	layout_split_with(layout, (ViewKind)layout->views[view].kind, axis, layout->views[view].group);
}

internal b32 panel_is_bar(Layout *layout, s32 panel)
{
	return rect_h(layout->panels[panel].rect) < UI_TAB_H + UI_COLUMN_H + UI_ROW_H;
}

internal void layout_focus_direction(Layout *layout, s32 dx, s32 dy)
{
	Rect current = layout->panels[layout->focused].rect;
	s32  best    = -1;
	f32  best_d  = 1e9f;
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind != PANEL_LEAF || index == layout->focused || panel_is_bar(layout, index)) continue;
		Rect r = p->rect;
		f32  d = -1;
		if(dx > 0 && r.x0 >= current.x1 - 1 && r.y0 < current.y1 && r.y1 > current.y0) d = r.x0 - current.x1;
		if(dx < 0 && r.x1 <= current.x0 + 1 && r.y0 < current.y1 && r.y1 > current.y0) d = current.x0 - r.x1;
		if(dy > 0 && r.y0 >= current.y1 - 1 && r.x0 < current.x1 && r.x1 > current.x0) d = r.y0 - current.y1;
		if(dy < 0 && r.y1 <= current.y0 + 1 && r.x0 < current.x1 && r.x1 > current.x0) d = current.y0 - r.y1;
		if(d >= 0 && d < best_d) { best_d = d; best = index; }
	}
	if(best >= 0) layout->focused = best;
}

internal void layout_focus_next(Layout *layout)
{
	for(s32 step = 1; step <= UI_MAX_PANELS; ++step) {
		s32 index = (layout->focused + step) % UI_MAX_PANELS;
		if(layout->panels[index].kind == PANEL_LEAF && !panel_is_bar(layout, index)) { layout->focused = index; return; }
	}
}

internal void layout_leaves(Layout *layout, s32 panel, s32 *out, u32 *count)
{
	Panel *p = &layout->panels[panel];
	if(p->kind == PANEL_SPLIT) {
		layout_leaves(layout, p->children[0], out, count);
		layout_leaves(layout, p->children[1], out, count);
	} else if(p->kind == PANEL_LEAF && *count < UI_MAX_PANELS) {
		out[(*count)++] = panel;
	}
}

internal void layout_cycle_views(Layout *layout, s32 direction)
{
	s32 leaves[UI_MAX_PANELS];
	u32 leaf_count = 0;
	layout_leaves(layout, layout->root, leaves, &leaf_count);
	s32 panels[UI_MAX_PANELS * UI_MAX_TABS];
	u32 tabs[UI_MAX_PANELS * UI_MAX_TABS];
	u32 count = 0;
	s32 at    = -1;
	for(u32 leaf = 0; leaf < leaf_count; ++leaf) {
		s32    panel = leaves[leaf];
		Panel *p     = &layout->panels[panel];
		if(panel_is_bar(layout, panel)) continue;
		for(u32 t = 0; t < p->tab_count; ++t) {
			if(panel == layout->focused && t == p->active_tab) at = (s32)count;
			panels[count] = panel;
			tabs[count]   = t;
			++count;
		}
	}
	if(count == 0) return;
	s32 next = (at < 0) ? 0 : (at + direction + (s32)count) % (s32)count;
	layout->focused                         = panels[next];
	layout->panels[panels[next]].active_tab = tabs[next];
}

internal b32 layout_view_visible(Layout *layout, ViewKind kind)
{
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		s32 view = panel_active_view(layout, index);
		if(view >= 0 && layout->views[view].kind == (u32)kind) return true;
	}
	return false;
}

internal View *find_canvas_view(App *app)
{
	s32 focused_v = panel_active_view(&app->layout, app->layout.focused);
	if(focused_v >= 0 && app->layout.views[focused_v].kind == VIEW_CANVAS) return &app->layout.views[focused_v];
	for(s32 i = 0; i < UI_MAX_PANELS; ++i) {
		s32 v = panel_active_view(&app->layout, i);
		if(v >= 0 && app->layout.views[v].kind == VIEW_CANVAS) return &app->layout.views[v];
	}
	return NULL;
}

//- view registry & profiler groups

typedef enum ProfileMetric {
	PM_SECTION_FRAME, PM_FPS, PM_FRAME_CPU, PM_FRAME_SPLIT, PM_UI_SPLIT, PM_RENDER_SPLIT, PM_IDLE, PM_DRAW,
	PM_SECTION_MEMORY, PM_RSS, PM_RSS_KIND, PM_VIRTUAL, PM_STACK_MAIN,
	PM_SECTION_HEAP, PM_HEAP_LIVE, PM_HEAP_ALLOCS, PM_HEAP_FREES, PM_HEAP_BLOCKS, PM_HEAP_TOTAL, PM_HEAP_GLIBC,
	PM_SECTION_ARENAS, PM_ARENA,
	PM_SECTION_THREADS, PM_THREAD,
	PM_SECTION_PROCESS, PM_CPU, PM_FAULTS, PM_SWITCHES,
	PM_SECTION_GPU, PM_GPU_MEMORY, PM_GPU_SWAPCHAIN,
	PM_SECTION_FONTS, PM_FONT_GLYPHS, PM_FONT_RUNS, PM_FONT_ATLAS, PM_FONT_WORK, PM_FONT_TIME,
	PM_SECTION_DIAGRAM, PM_DIA_NODES, PM_DIA_EDGES, PM_DIA_MEMBERS, PM_DIA_LAYOUT, PM_DIA_UNDO,
	PM_COUNT,
} ProfileMetric;

global_variable const char *profile_labels[PM_COUNT] = {
	"frame", "frame rate", "frame cpu", "frame split", "ui split", "render split", "between frames", "draw",
	"memory", "resident", "resident by kind", "virtual", "main thread stack",
	"heap (malloc, whole process)", "live", "allocations", "frees", "blocks alive", "handed out", "glibc arenas",
	"arenas", "",
	"threads and stacks", "",
	"process", "cpu", "page faults", "context switches",
	"gpu", "allocated by us", "swapchain",
	"fonts", "glyph cache", "shaped text cache", "atlas", "work since start", "time since start",
	"diagram", "nodes", "edges", "sections / members", "last auto-layout", "undo history",
};

global_variable const char *profile_group_names[] = {"frame", "memory", "heap", "arenas", "threads", "process", "gpu", "fonts", "diagram"};

internal b32 profile_is_section(u32 m)
{
	return m == PM_SECTION_FRAME || m == PM_SECTION_MEMORY || m == PM_SECTION_HEAP || m == PM_SECTION_ARENAS ||
	       m == PM_SECTION_THREADS || m == PM_SECTION_PROCESS || m == PM_SECTION_GPU || m == PM_SECTION_FONTS ||
	       m == PM_SECTION_DIAGRAM;
}

typedef struct ViewType ViewType;
struct ViewType {
	u32         kind;
	u32         group;
	const char *name;
};

//- the manual (help.txt, embedded in app.cpp)
// NOTE: line offsets built once, the help view and :help <topic> index into them

#define HELP_MAX_LINES 2048
global_variable u32 help_line_offsets[HELP_MAX_LINES + 1];
global_variable u32 help_line_count;

internal String8 help_text(void)
{
	return EmbeddedString8(design_help_text);
}

internal void help_index(void)
{
	if(help_line_count) return;
	String8 text = help_text();
	help_line_offsets[0] = 0;
	u32 lines = 0;
	for(u64 i = 0; i < text.size && lines < HELP_MAX_LINES; ++i) {
		if(text.data[i] == '\n') help_line_offsets[++lines] = (u32)(i + 1);
	}
	// NOTE: a trailing newline doesn't start another line
	if(lines < HELP_MAX_LINES && help_line_offsets[lines] < text.size) help_line_offsets[++lines] = (u32)text.size + 1;
	help_line_count = lines;
}

internal String8 help_line(u32 line)
{
	help_index();
	if(line >= help_line_count) return str8_zero();
	String8 text  = help_text();
	u32     start = help_line_offsets[line];
	u32     end   = help_line_offsets[line + 1] - 1; // drop the newline
	if(end > text.size) end = (u32)text.size;
	if(end > start && text.data[end - 1] == '\r') --end;
	return ToString8Size(text.data + start, end > start ? end - start : 0);
}

internal b32 help_line_is_heading(u32 line)
{
	String8 text = help_line(line);
	if(text.size == 0) return false;
	b32 dashes = true, upper = false, lower = false;
	for(u64 i = 0; i < text.size; ++i) {
		u8 c = text.data[i];
		if(c != '-' && c != '=') dashes = false;
		if(c >= 'A' && c <= 'Z') upper = true;
		if(c >= 'a' && c <= 'z') lower = true;
	}
	return dashes || (upper && !lower && text.data[0] != ' ');
}

// NOTE: numbered section headings look like "10. EDGES: KINDS, CREATING, ROUTING"
internal String8 help_heading_title(u32 line)
{
	String8 text = help_line(line);
	if(text.size == 0 || text.data[0] < '0' || text.data[0] > '9' || !help_line_is_heading(line)) return str8_zero();
	u64 at = 0;
	while(at < text.size && text.data[at] >= '0' && text.data[at] <= '9') ++at;
	if(at >= text.size || text.data[at] != '.') return str8_zero();
	++at;
	while(at < text.size && text.data[at] == ' ') ++at;
	return ToString8Size(text.data + at, text.size - at);
}

// NOTE: best match first: a section whose title starts with the topic, then a section title
// containing it, then any line of the body. common words map onto the section they mean.
internal s32 help_find_topic(const char *topic)
{
	local_persist const char *aliases[][2] = {
		{"keys", "keyboard"},       {"key", "keyboard"},        {"shortcuts", "keyboard"},  {"bindings", "keyboard"},
		{"dsl", "the .dit.txt"},    {"format", "the .dit.txt"}, {"syntax", "the .dit.txt"}, {"text", "the .dit.txt"},
		{"open", "opening"},        {"files", "opening"},       {"drop", "opening"},        {"drag", "opening"},
		{"dnd", "opening"},         {"mac", "platform"},        {"macos", "platform"},      {"windows", "platform"},
		{"linux", "platform"},      {"x11", "platform"},        {"wayland", "platform"},    {"vulkan", "troubleshooting"},
		{"problems", "troubleshooting"}, {"scan", "scanning"},  {"scanner", "scanning"},    {"theme", "settings"},
		{"themes", "settings"},     {"colors", "settings"},     {"fonts", "settings"},      {"save", "saving"},
		{"export", "saving"},       {"svg", "saving"},          {"cli", "command line"},    {"options", "command line"},
		{"panels", "panels"},       {"tabs", "panels"},         {"views", "the workspace"}, {"workspace", "the workspace"},
		{"members", "nodes"},       {"sections", "nodes"},      {"node", "nodes"},          {"edge", "edges"},
		{"focus", "layers"},        {"tags", "layers"},         {"mouse", "canvas: mouse"}, {"canvas", "canvas: keyboard"},
		{"inspector", "tables"},    {"outline", "tables"},      {"start", "getting started"}, {"modes", "modes"},
		{"command", "all commands"}, {"commands", "all commands"}, {"align", "layout"},     {"routing", "edges"},
	};
	for(u32 index = 0; index < ArrayCount(aliases); ++index) {
		if(!strcasecmp(topic, aliases[index][0])) { topic = aliases[index][1]; break; }
	}
	help_index();
	u32 size = (u32)strlen(topic);
	if(!size) return -1;

	// NOTE: the body starts at the first numbered heading, the intro / contents never match
	u32 body = 0;
	while(body < help_line_count && help_heading_title(body).size == 0) ++body;

	for(u32 line = body; line < help_line_count; ++line) {
		String8 title = help_heading_title(line);
		if(title.size >= size && strncasecmp((char *)title.data, topic, size) == 0) return (s32)line;
	}
	for(u32 line = body; line < help_line_count; ++line) {
		String8 title = help_heading_title(line);
		if(title.size && str8_contains_nocase(title, topic, size)) return (s32)line;
	}
	for(u32 line = body; line < help_line_count; ++line) {
		if(str8_contains_nocase(help_line(line), topic, size)) return (s32)line;
	}
	return -1;
}

internal void app_open_help(App *app, const char *topic)
{
	layout_open(&app->layout, VIEW_HELP);
	s32 panel = -1;
	s32 index = layout_find_kind(&app->layout, VIEW_HELP, &panel);
	if(index < 0) return;
	View *view = &app->layout.views[index];
	if(topic && topic[0]) {
		s32 line = help_find_topic(topic);
		if(line < 0) {
			app_message(app, "help: nothing about \"%s\"", topic);
			return;
		}
		view->cursor        = line;
		view->scroll.target = (f32)line * UI_ROW_H;
		app_message(app, "help: %s", topic);
	} else {
		app_message(app, "help: j/k scroll, :help <topic> jumps, Ctrl+w c closes the tab");
	}
}

#define UI_MAX_VIEW_TYPES 48

typedef struct BaseView BaseView;
struct BaseView {
	u32         kind;
	const char *name;
	const char *title;
};

global_variable const BaseView ui_base_views[] = {
	{VIEW_CANVAS,    "canvas",    "Canvas"},
	{VIEW_OUTLINE,   "outline",   "Outline"},
	{VIEW_INSPECTOR, "inspector", "Inspector"},
	{VIEW_EDGES,     "edges",     "Edges"},
	{VIEW_LAYERS,    "layers",    "Layers"},
	{VIEW_PALETTE,   "palette",   "Palette"},
	{VIEW_SOURCE,    "source",    "Source"},
	{VIEW_VIEWS,     "views",     "Views"},
	{VIEW_STATUS,    "status",    "Status"},
	{VIEW_HELP,      "help",      "Help"},
	{VIEW_DOCS,      "docs",      "Docs"},
};

internal u32 view_types(ViewType *out)
{
	u32 count = 0;
	for(u32 i = 0; i < ArrayCount(ui_base_views); ++i) out[count++] = ViewType{ui_base_views[i].kind, 0, ui_base_views[i].name};
	u32 group = 0;
	for(u32 i = 0; i < settings_desc_count() && count < UI_MAX_VIEW_TYPES; ++i) {
		if(settings_desc(i)->kind == SETTING_KIND_SECTION) out[count++] = ViewType{VIEW_SETTINGS, group++, settings_desc(i)->name};
	}
	for(u32 i = 0; i < ArrayCount(profile_group_names) && count < UI_MAX_VIEW_TYPES; ++i) out[count++] = ViewType{VIEW_PROFILER, i, profile_group_names[i]};
	return count;
}

internal const char *view_type_name(u32 kind, u32 group)
{
	ViewType types[UI_MAX_VIEW_TYPES];
	u32      count = view_types(types);
	for(u32 i = 0; i < count; ++i) if(types[i].kind == kind && types[i].group == group) return types[i].name;
	return "?";
}

internal String8 view_title(Arena *arena, View *view)
{
	for(u32 i = 0; i < ArrayCount(ui_base_views); ++i) {
		if(ui_base_views[i].kind == view->kind) return str8((char *)ui_base_views[i].title);
	}
	String8 name = ui_format(arena, "%s", view_type_name(view->kind, view->group));
	if(name.size && name.data[0] >= 'a' && name.data[0] <= 'z') name.data[0] -= 32;
	return name;
}

internal b32 view_resolve(const char *name, ViewType *out)
{
	ViewType types[UI_MAX_VIEW_TYPES];
	u32      count = view_types(types);
	u32      size  = (u32)strlen(name), hits = 0;
	if(size == 0) return false;
	for(u32 i = 0; i < count; ++i) {
		if(!strcasecmp(types[i].name, name)) { *out = types[i]; return true; }
		if(!strncasecmp(types[i].name, name, size)) { *out = types[i]; ++hits; }
	}
	return hits == 1;
}

//- docs, links, clipboard and png export, then the canvas renderer
//- cross view hover: whatever is under the mouse in one view lights up in the others

internal void hover_set(App *app, u32 kind, s32 index, s32 node)
{
	app->hover_next = HoverRef{kind, index, node};
}

internal b32 hover_links_node(App *app, s32 node)
{
	return app->hover.kind != HOVER_NONE && app->hover.kind != HOVER_EDGE && app->hover.node == node;
}

internal b32 hover_links_edge(App *app, s32 edge)
{
	return app->hover.kind == HOVER_EDGE && app->hover.index == edge;
}

#include "app_features.cpp"
#include "app_canvas.cpp"
#include "app_link_picker.cpp"
#include "app_repo.cpp"

//- watch-style table rows & columns

typedef enum RowKind {
	ROW_NODE,
	ROW_SECTION,
	ROW_MEMBER,
	ROW_EDGE,
	ROW_LAYER,
	ROW_PALETTE_KIND,
	ROW_PALETTE_TPL,
	ROW_PALETTE_SHAPE,
	ROW_SOURCE_LINE,
	ROW_HELP_LINE,
	ROW_INSP_FIELD,
	ROW_SETTING,
	ROW_PROFILER,
	ROW_VIEW_TYPE,
	ROW_STATUS,
	ROW_HEADER,
	ROW_DOC_FIELD,  // docs view: a = DocField
	ROW_DOC_LINE,   // docs view: a = offset into the doc text, b = length
} RowKind;

typedef enum DocField {
	DOC_FIELD_TITLE,
	DOC_FIELD_LINK,
	DOC_FIELD_URL,
	DOC_FIELD_REPO,
	DOC_FIELD_HEADING,
	DOC_FIELD_EMPTY,
} DocField;

typedef struct Row Row;
struct Row {
	u32 a;
	u32 b;
	u8  kind;
	u8  depth;
	u8  expandable;
	u8  expanded;
};

#define UI_MAX_ROWS 4096

typedef enum InspField {
	INSP_TITLE,
	INSP_ROUTING,
	INSP_FOCUS,
	// node fields
	INSP_N_NAME,
	INSP_N_KIND,
	INSP_N_STEREO,
	INSP_N_BORDER,
	INSP_N_COLOR,
	INSP_N_TAG,
	INSP_N_NOTE,
	INSP_N_POS,
	INSP_N_COLLAPSED,
	INSP_N_PINNED,
	INSP_N_ADD_SECTION,
	// edge fields
	INSP_E_SRC,
	INSP_E_DST,
	INSP_E_KIND,
	INSP_E_ROUTING,
	INSP_E_SRC_PORT,
	INSP_E_DST_PORT,
	INSP_E_LABEL,
	INSP_E_SRC_MULT,
	INSP_E_DST_MULT,
	INSP_E_TAG,
	INSP_E_COLOR,
	// docs & links (appended so the old values keep their numbers)
	INSP_N_LINK,
	INSP_N_REPO,
	INSP_N_DOC,
	INSP_E_DOC,
	INSP_E_BENDS,
	INSP_DOC,
	INSP_REPO,
	INSP_REF,
	INSP_ROOT,
	// drawing style
	INSP_N_SHAPE,
	INSP_N_FILL,
	INSP_N_TEXT_COLOR,
	INSP_N_FONT,
	INSP_N_ALIGN,
	INSP_N_STROKE,
	INSP_N_RADIUS,
	INSP_E_SRC_HEAD,
	INSP_E_DST_HEAD,
	INSP_E_LINE,
	INSP_E_WIDTH,
	INSP_MULTI,      // "3 nodes selected": style changes go to all of them
} InspField;

typedef enum StatusItem {
	STATUS_MODE,
	STATUS_FILE,
	STATUS_MESSAGE,
	STATUS_HINT,     // the keys that matter now: shown next to a message, never hidden by it
	STATUS_SELECTION,
	STATUS_STATS,
	STATUS_PERF,
	STATUS_KEYS,
	STATUS_COUNT,
} StatusItem;

typedef struct Column Column;
struct Column {
	const char *title;
	f32         width;
	b32         mono;
};

internal u32 view_columns(ViewKind kind, Column *out)
{
	switch(kind) {
		case VIEW_OUTLINE:
			out[0] = {"Structure", 0.56f, false};
			out[1] = {"Kind",      0.22f, true};
			out[2] = {"Tag",       0.22f, true};
			return 3;
		case VIEW_INSPECTOR:
			out[0] = {"Field",     0.38f, false};
			out[1] = {"Value",     0.44f, true};
			out[2] = {"Info",      0.18f, true};
			return 3;
		case VIEW_EDGES:
			out[0] = {"Source",    0.26f, false};
			out[1] = {"Rel",       0.12f, true};
			out[2] = {"Target",    0.26f, false};
			out[3] = {"Label",     0.22f, false};
			out[4] = {"Route",     0.14f, true};
			return 5;
		case VIEW_LAYERS:
			out[0] = {"Layer / Tag", 0.44f, true};
			out[1] = {"Nodes",       0.18f, true};
			out[2] = {"Edges",       0.18f, true};
			out[3] = {"State",       0.20f, true};
			return 4;
		case VIEW_PALETTE:
			out[0] = {"Item",        0.46f, false};
			out[1] = {"Action",      0.54f, true};
			return 2;
		case VIEW_SOURCE:
			out[0] = {"#",           0.11f, true};
			out[1] = {"DSL",         0.89f, true};
			return 2;
		case VIEW_DOCS:
			out[0] = {"Documentation   (enter: edit   gx: open online   gf: open the file)", 1.0f, false};
			return 1;
		case VIEW_HELP:
			out[0] = {"#",           0.08f, true};
			out[1] = {"Help  (F1, :help <topic>)", 0.92f, true};
			return 2;
		case VIEW_VIEWS:
			out[0] = {"View",        0.45f, false};
			out[1] = {"Group",       0.55f, true};
			return 2;
		case VIEW_SETTINGS:
		case VIEW_PROFILER:
			out[0] = {"Field",       0.34f, false};
			out[1] = {"Value",       0.30f, true};
			out[2] = {"Note",        0.36f, false};
			return 3;
		case VIEW_STATUS:
			out[0] = {"Item",        0.28f, false};
			out[1] = {"Value",       0.72f, true};
			return 2;
		default: return 0;
	}
}

internal b32 view_expanded(View *view, u32 id)
{
	return id < VIEW_EXPANDED_WORDS * 64 && (view->expanded[id >> 6] & (1ull << (id & 63))) != 0;
}

internal void view_set_expanded(View *view, u32 id, b32 on)
{
	if(id >= VIEW_EXPANDED_WORDS * 64) return;
	if(on) view->expanded[id >> 6] |= (1ull << (id & 63));
	else   view->expanded[id >> 6] &= ~(1ull << (id & 63));
}

internal void outline_push_node(App *app, View *view, s32 idx, u8 depth, Row *out, u32 *count, u32 max)
{
	if(*count >= max) return;
	Diagram     *dia = app->diagram;
	DiagramNode *n   = &dia->nodes[idx];
	b32 has_children = (n->section_count > 0);
	if(!has_children && n->kind == NODE_MODULE) {
		for(u32 j = 0; j < dia->node_count; ++j) if(dia->nodes[j].alive && dia->nodes[j].parent == idx) { has_children = true; break; }
	}
	b32 exp = has_children && (n->kind == NODE_MODULE ? !view_expanded(view, (u32)idx) : view_expanded(view, (u32)idx));
	out[(*count)++] = Row{(u32)idx, 0, ROW_NODE, depth, (u8)has_children, (u8)exp};
	if(!exp) return;

	// children inside container
	if(n->kind == NODE_MODULE) {
		for(u32 j = 0; j < dia->node_count && *count < max; ++j) {
			if(dia->nodes[j].alive && dia->nodes[j].parent == idx && dia->nodes[j].kind != NODE_POINT) {
				outline_push_node(app, view, (s32)j, (u8)(depth + 1), out, count, max);
			}
		}
	}
	// sections & members
	for(s32 s = n->first_section; s >= 0 && *count < max; s = dia->sections[s].next) {
		out[(*count)++] = Row{(u32)s, (u32)idx, ROW_SECTION, (u8)(depth + 1), 0, 0};
		for(s32 m = dia->sections[s].first_member; m >= 0 && *count < max; m = dia->members[m].next) {
			out[(*count)++] = Row{(u32)m, (u32)idx, ROW_MEMBER, (u8)(depth + 2), 0, 0};
		}
	}
}

internal u32 view_rows(App *app, View *view, Row *out, u32 max)
{
	Diagram *dia   = app->diagram;
	u32      count = 0;
	switch(view->kind) {
		case VIEW_OUTLINE: {
			for(u32 i = 0; i < dia->node_count && count < max; ++i) {
				if(dia->nodes[i].alive && dia->nodes[i].parent < 0 && dia->nodes[i].kind != NODE_POINT) {
					outline_push_node(app, view, (s32)i, 0, out, &count, max);
				}
			}
		} break;

		case VIEW_INSPECTOR: {
			if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive && node_kind_is_drawing(dia->nodes[app->active_node].kind)) {
				// NOTE: shapes, points and sketches: only what they draw with
				DiagramNode *n = &dia->nodes[app->active_node];
				u32 at = (u32)app->active_node;
				#define INSP_ROW(field) out[count++] = Row{(field), at, ROW_INSP_FIELD, 0, 0, 0}
				if(diagram_selected_node_count(dia) > 1 && n->selected) out[count++] = Row{INSP_MULTI, diagram_selected_node_count(dia), ROW_INSP_FIELD, 0, 0, 0};
				if(n->kind == NODE_SHAPE) {
					INSP_ROW(INSP_N_NAME); INSP_ROW(INSP_N_NOTE); INSP_ROW(INSP_N_KIND); INSP_ROW(INSP_N_SHAPE);
					INSP_ROW(INSP_N_FILL); INSP_ROW(INSP_N_COLOR); INSP_ROW(INSP_N_TEXT_COLOR); INSP_ROW(INSP_N_FONT);
					INSP_ROW(INSP_N_ALIGN); INSP_ROW(INSP_N_BORDER); INSP_ROW(INSP_N_STROKE); INSP_ROW(INSP_N_RADIUS);
					INSP_ROW(INSP_N_TAG); INSP_ROW(INSP_N_DOC); INSP_ROW(INSP_N_LINK); INSP_ROW(INSP_N_POS); INSP_ROW(INSP_N_PINNED);
				} else if(n->kind == NODE_SKETCH) {
					INSP_ROW(INSP_N_KIND); INSP_ROW(INSP_N_COLOR); INSP_ROW(INSP_N_STROKE); INSP_ROW(INSP_N_TAG); INSP_ROW(INSP_N_POS); INSP_ROW(INSP_N_PINNED);
				} else {
					INSP_ROW(INSP_N_KIND); INSP_ROW(INSP_N_POS);
				}
				#undef INSP_ROW
			} else if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive) {
				DiagramNode *n = &dia->nodes[app->active_node];
				if(diagram_selected_node_count(dia) > 1 && n->selected) out[count++] = Row{INSP_MULTI, diagram_selected_node_count(dia), ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_NAME,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_KIND,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_STEREO,    (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_BORDER,    (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_COLOR,     (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_FILL,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_STROKE,    (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_RADIUS,    (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_TAG,       (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_NOTE,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_DOC,       (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_LINK,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_REPO,      (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_POS,       (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_COLLAPSED, (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_N_PINNED,    (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
				for(s32 s = n->first_section; s >= 0 && count < max; s = dia->sections[s].next) {
					out[count++] = Row{(u32)s, (u32)app->active_node, ROW_SECTION, 0, 1, (u8)!dia->sections[s].collapsed};
					if(!dia->sections[s].collapsed) {
						for(s32 m = dia->sections[s].first_member; m >= 0 && count < max; m = dia->members[m].next) {
							out[count++] = Row{(u32)m, (u32)s, ROW_MEMBER, 1, 0, 0};
						}
					}
				}
				if(count < max) out[count++] = Row{INSP_N_ADD_SECTION, (u32)app->active_node, ROW_INSP_FIELD, 0, 0, 0};
			} else if(app->active_edge >= 0 && app->active_edge < (s32)dia->edge_count && dia->edges[app->active_edge].alive) {
				if(diagram_selected_edge_count(dia) > 1 && dia->edges[app->active_edge].selected) out[count++] = Row{INSP_MULTI, diagram_selected_edge_count(dia) | 0x80000000u, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_SRC,      (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_DST,      (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_KIND,     (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_SRC_HEAD, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_DST_HEAD, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_LINE,     (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_WIDTH,    (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_ROUTING,  (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_SRC_PORT, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_DST_PORT, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_LABEL,    (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_SRC_MULT, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_DST_MULT, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_TAG,      (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_COLOR,    (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_E_DOC,      (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
				if(!diagram_edge_is_message(dia, app->active_edge)) out[count++] = Row{INSP_E_BENDS, (u32)app->active_edge, ROW_INSP_FIELD, 0, 0, 0};
			} else {
				out[count++] = Row{INSP_TITLE,   0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_ROUTING, 0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_FOCUS,   0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_DOC,     0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_REPO,    0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_REF,     0, ROW_INSP_FIELD, 0, 0, 0};
				out[count++] = Row{INSP_ROOT,    0, ROW_INSP_FIELD, 0, 0, 0};
			}
		} break;

		case VIEW_EDGES: {
			for(u32 i = 0; i < dia->edge_count && count < max; ++i) {
				if(dia->edges[i].alive) out[count++] = Row{i, 0, ROW_EDGE, 0, 0, 0};
			}
		} break;

		case VIEW_LAYERS: {
			for(u32 i = 0; i < dia->tag_count && count < max; ++i) {
				out[count++] = Row{i, 0, ROW_LAYER, 0, 0, 0};
			}
		} break;

		case VIEW_PALETTE: {
			out[count++] = Row{0, 0, ROW_HEADER, 0, 0, 0};
			for(u32 i = 0; i < NODE_KIND_COUNT && count < max; ++i) if(!node_kind_is_drawing(i)) out[count++] = Row{i, 0, ROW_PALETTE_KIND, 0, 0, 0};
			out[count++] = Row{2, 0, ROW_HEADER, 0, 0, 0};
			for(u32 i = 0; i < SHAPE_COUNT && count < max; ++i) out[count++] = Row{i, 0, ROW_PALETTE_SHAPE, 0, 0, 0};
			out[count++] = Row{1, 0, ROW_HEADER, 0, 0, 0};
			for(u32 i = 0; i < diagram_template_count() && count < max; ++i) out[count++] = Row{i, 0, ROW_PALETTE_TPL, 0, 0, 0};
		} break;

		case VIEW_SOURCE: {
			// count lines in DSL (cached per frame on scratch during draw)
			ScratchArena sc = ScratchGet();
			String8 dsl = diagram_to_dsl(sc.arena, dia);
			u32 lines = 1;
			for(u64 i = 0; i < dsl.size; ++i) if(dsl.data[i] == '\n') ++lines;
			for(u32 l = 0; l < lines && count < max; ++l) out[count++] = Row{l, 0, ROW_SOURCE_LINE, 0, 0, 0};
			scratch_end(&sc);
		} break;

		case VIEW_DOCS: {
			u32 kind; s32 index;
			docs_target(app, &kind, &index);
			out[count++] = Row{DOC_FIELD_TITLE, 0, ROW_DOC_FIELD, 0, 0, 0};
			if(kind == DOC_TARGET_NODE) {
				out[count++] = Row{DOC_FIELD_LINK, 0, ROW_DOC_FIELD, 0, 0, 0};
				if(dia->nodes[index].link[0]) out[count++] = Row{DOC_FIELD_URL, 0, ROW_DOC_FIELD, 0, 0, 0};
			}
			if(kind == DOC_TARGET_DIAGRAM) out[count++] = Row{DOC_FIELD_REPO, 0, ROW_DOC_FIELD, 0, 0, 0};
			out[count++] = Row{DOC_FIELD_HEADING, 0, ROW_DOC_FIELD, 0, 0, 0};
			String8 doc = doc_target_text(app, kind, index);
			if(!doc.size) {
				out[count++] = Row{DOC_FIELD_EMPTY, 0, ROW_DOC_FIELD, 0, 0, 0};
			} else {
				// NOTE: wrapped to the panel: the table column is the whole width, mono-ish estimate
				f32 width = view_panel_width(app, view) - 24.0f;
				u32 cols  = (u32)Max(width / Max(UI_FONT * 0.56f, 4.0f), 16.0f);
				ScratchArena sc = ScratchGet();
				DocLines lines;
				doc_wrap(sc.arena, (const char *)doc.data, (u32)doc.size, cols, &lines);
				for(u32 l = 0; l < lines.count && count < max; ++l) out[count++] = Row{lines.start[l], lines.length[l], ROW_DOC_LINE, 0, 0, 0};
				scratch_end(&sc);
			}
		} break;

		case VIEW_HELP: {
			help_index();
			for(u32 l = 0; l < help_line_count && count < max; ++l) out[count++] = Row{l, 0, ROW_HELP_LINE, 0, 0, 0};
		} break;

		case VIEW_VIEWS: {
			ViewType types[UI_MAX_VIEW_TYPES];
			u32 n = view_types(types);
			for(u32 i = 0; i < n && count < max; ++i) out[count++] = Row{types[i].kind, types[i].group, ROW_VIEW_TYPE, 0, 0, 0};
		} break;

		case VIEW_SETTINGS: {
			u32 cur_group = UINT32_MAX;
			for(u32 i = 0; i < settings_desc_count() && count < max; ++i) {
				if(settings_desc(i)->kind == SETTING_KIND_SECTION) {
					cur_group = (cur_group == UINT32_MAX) ? 0 : cur_group + 1;
					continue;
				}
				if(cur_group == view->group) out[count++] = Row{i, 0, ROW_SETTING, 0, 0, 0};
			}
		} break;

		case VIEW_PROFILER: {
			u32 cur_group = UINT32_MAX;
			Profiler *p = app->profiler;
			for(u32 m = 0; m < PM_COUNT && count < max; ++m) {
				if(profile_is_section(m)) {
					cur_group = (cur_group == UINT32_MAX) ? 0 : cur_group + 1;
					continue;
				}
				if(cur_group != view->group) continue;
				if(m == PM_ARENA && p) {
					for(u32 a = 0; a < p->arena_count && count < max; ++a) out[count++] = Row{m, a, ROW_PROFILER, 0, 0, 0};
				} else if(m == PM_THREAD && p) {
					for(u32 t = 0; t < p->thread_count && count < max; ++t) out[count++] = Row{m, t, ROW_PROFILER, 0, 0, 0};
				} else {
					out[count++] = Row{m, 0, ROW_PROFILER, 0, 0, 0};
				}
			}
		} break;

		case VIEW_STATUS: {
			for(u32 i = 0; i < STATUS_COUNT && count < max; ++i) out[count++] = Row{i, 0, ROW_STATUS, 0, 0, 0};
		} break;
	}
	return count;
}

typedef struct Cells Cells;
struct Cells {
	String8 text[UI_MAX_COLUMNS];
	b32     bright;
	b32     dim;
	b32     right;
	b32     has_swatch;
	u32     swatch;
	b32     hint; // "key: what" pairs, the status bar draws the keys brighter
};

internal String8 app_file_label(App *app, Arena *arena);

internal View *focused_view(App *app);

// NOTE: the status line's idle text: the keys that matter right now, for the focused view and what
// is selected. "key: what" pairs two spaces apart, the bar draws the keys brighter
internal const char *status_hint(App *app)
{
	Diagram *dia = app->diagram;
	if(app->overlay == UI_OVERLAY_EDIT)    return "enter: accept  esc: cancel  ctrl+w: delete word  ctrl+u: clear";
	if(app->overlay == UI_OVERLAY_COMMAND) return "tab: complete  up / down: pick  right: take the grey text  enter: run  esc: cancel";
	if(app->overlay == UI_OVERLAY_SEARCH)  return "up / down: pick  enter: jump  esc: cancel";
	if(app->overlay == UI_OVERLAY_DOC)     return "esc: save and close";
	if(app->card_focused)                  return "j / k: move  enter: edit  h / l: change  a: add member  dd: delete  esc / tab: back to the canvas";

	if(app->canvas_tool == TOOL_LINE) return "drag: draw a line  onto a node: connects  elsewhere: a loose end  e: arrow kind  esc: back to select";
	if(app->canvas_tool == TOOL_PEN)  return "drag: draw  ctrl+z: undo a stroke  esc: back to select";
	if(app->canvas_tool == TOOL_PLACE) return "click: put it there  esc: cancel";

	View *view = focused_view(app);
	u32   kind = view ? view->kind : VIEW_CANVAS;
	switch(kind) {
		case VIEW_OUTLINE:   return "j / k: move  l / h: expand / collapse  enter: select and show  dd: delete  /: search  :close: close tab";
		case VIEW_INSPECTOR: return "j / k: move  enter: edit  h / l: change a choice  a: add member  A: add section  dd: delete";
		case VIEW_EDGES:     return "j / k: move  enter: select  h / l: relationship  dd: delete  :columns: show hidden columns";
		case VIEW_LAYERS:    return "j / k: move  enter: hide / show the tag  F: focus mode  :close: close tab";
		case VIEW_PALETTE:   return "j / k: move  enter: add this kind / load this template  :tpl <name>";
		case VIEW_SOURCE:    return "j / k: scroll  hover a line: finds it in the other views  :save x.dit.txt  :export x.svg";
		case VIEW_DOCS:      return "enter: edit  gx: open online  gf: open the file  :link <path:line>";
		case VIEW_HELP:      return "j / k: scroll  :help <topic>: jump  :close: close tab";
		case VIEW_VIEWS:     return "j / k: move  enter: open  :vs / :sp <view>: open in a split";
		case VIEW_SETTINGS:  return "j / k: move  h / l: change  enter: edit  :set <name>=<value>";
		case VIEW_PROFILER:  return "j / k: move  :close: close tab";
	}

	u32 selected = diagram_selected_node_count(dia);
	if(selected > 1)  return "drag / arrows: move  ctrl+d: duplicate  del: delete  yy: copy  :align left|cx|top|dh";
	if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive)
		return "i: rename  enter: inspector  arrows: move  drag a port: connect  right click: open source  ctrl+d: duplicate  del: delete";
	if(app->active_edge >= 0 && app->active_edge < (s32)dia->edge_count && dia->edges[app->active_edge].alive)
		return "i: label  e: edge kind  :ends <start> <end>  :line dashed  drag an end: reconnect  drag a dot: bend  del: delete";
	if(dia->live_nodes == 0) return "a: add node  s: shape  t: text  w: line  b: pen  :open: a file  :tpl: a template  F1: manual";
	return "a: node  s: shape  t: text  w: line  b: pen  right drag: connect  right click: open source  /: search  :: commands";
}

// NOTE: a node's name, or what it is when it has none (points, sketches)
internal String8 node_label(Diagram *dia, s32 node, Arena *arena)
{
	if(node < 0 || node >= (s32)dia->node_count) return str8_zero();
	DiagramNode *n = &dia->nodes[node];
	return n->name[0] ? str8(n->name) : ui_format(arena, "(%s)", node_kind_name(n->kind));
}

internal void view_cells(App *app, View *view, Row *row, Cells *out, Arena *arena, String8 *dsl_cache = NULL)
{
	MemSetZero(out, sizeof(*out));
	Diagram *dia = app->diagram;

	switch(row->kind) {
		case ROW_HEADER: {
			out->text[0] = str8(row->a == 0 ? "NODE ARCHETYPES" : (row->a == 2 ? "SHAPES  (s adds the last one, t a text, w lines, b pen)" : "TEMPLATES"));
			out->dim     = true;
		} break;

		case ROW_NODE: {
			DiagramNode *n = &dia->nodes[row->a];
			out->text[0] = n->name[0] ? str8(n->name) : ui_format(arena, "(%s)", node_kind_name(n->kind));
			out->text[1] = str8((char *)node_kind_name(n->kind));
			out->text[2] = str8(n->tag);
			out->bright  = ((s32)row->a == app->active_node || n->selected);
			out->dim     = diagram_node_hidden(dia, (s32)row->a);
		} break;

		case ROW_SECTION: {
			NodeSection *s = &dia->sections[row->a];
			out->text[0] = ui_format(arena, "[%s]", s->title);
			out->text[1] = ui_format(arena, "%u items", s->member_count);
			out->text[2] = str8(view->kind == VIEW_INSPECTOR ? "a:add  dd:del" : "");
			out->dim     = true;
		} break;

		case ROW_MEMBER: {
			NodeMember *m = &dia->members[row->a];
			out->text[0] = m->visibility ? ui_format(arena, "%c %s", m->visibility, m->name) : str8(m->name);
			out->text[1] = str8(m->type);
			out->text[2] = str8(m->badge);
		} break;

		case ROW_EDGE: {
			DiagramEdge *e = &dia->edges[row->a];
			out->text[0] = node_label(dia, e->src, arena);
			out->text[1] = str8((char *)edge_kind_symbol(e->kind));
			out->text[2] = node_label(dia, e->dst, arena);
			out->text[3] = str8(e->label);
			out->text[4] = str8((char *)edge_routing_name(e->routing == ROUTE_AUTO ? dia->default_routing : e->routing));
			out->bright  = ((s32)row->a == app->active_edge || e->selected);
		} break;

		case ROW_LAYER: {
			TagState *t = &dia->tags[row->a];
			out->text[0] = str8(t->name);
			out->text[1] = ui_format(arena, "%u", t->node_count);
			out->text[2] = ui_format(arena, "%u", t->edge_count);
			out->text[3] = str8(t->hidden ? "hidden" : (t->dimmed ? "dimmed" : "visible"));
			out->dim     = t->hidden || t->dimmed;
			out->bright  = !t->hidden && !t->dimmed;
		} break;

		case ROW_PALETTE_KIND: {
			out->text[0] = str8((char *)node_kind_name(row->a));
			out->text[1] = ui_format(arena, "enter: insert [%s]", node_kind_badge(row->a));
		} break;

		case ROW_PALETTE_SHAPE: {
			out->text[0] = str8((char *)node_shape_name(row->a));
			out->text[1] = str8(row->a == app->shape_tool ? "enter: insert  (s adds this one)" : "enter: insert");
		} break;

		case ROW_PALETTE_TPL: {
			const DiagramTemplate *t = diagram_template_info(row->a);
			out->text[0] = str8((char *)t->name);
			out->text[1] = str8((char *)t->description);
		} break;

		case ROW_DOC_FIELD: {
			u32 kind; s32 index;
			docs_target(app, &kind, &index);
			switch(row->a) {
				case DOC_FIELD_TITLE:   out->text[0] = doc_target_name(app, arena, kind, index); out->bright = true; break;
				case DOC_FIELD_LINK:    out->text[0] = dia->nodes[index].link[0] ? ui_format(arena, "link  %s", dia->nodes[index].link) : str8((char *)"link  -   (enter: set one, e.g. src/file.c:42)"); out->dim = !dia->nodes[index].link[0]; break;
				case DOC_FIELD_URL: {
					char url[1024];
					if(diagram_node_link_url(dia, index, url, sizeof(url))) out->text[0] = ui_format(arena, "  ->  %s", url);
					else {
						char path[1024]; u32 line = 0;
						diagram_node_link_local(dia, index, path, sizeof(path), &line);
						out->text[0] = ui_format(arena, "  ->  %s%s", path, file_exists(path) ? "" : "   (missing)");
					}
					out->dim = true;
				} break;
				case DOC_FIELD_REPO:    out->text[0] = dia->repo[0] ? ui_format(arena, "repo  %s  @ %s", dia->repo, dia->repo_ref[0] ? dia->repo_ref : "HEAD") : str8((char *)"repo  -   (:repo detect, or :repo <url> [ref])"); out->dim = !dia->repo[0]; break;
				case DOC_FIELD_HEADING: out->text[0] = str8((char *)"---- documentation ----"); out->dim = true; break;
				case DOC_FIELD_EMPTY:   out->text[0] = str8((char *)"(nothing written yet: enter opens the editor)"); out->dim = true; break;
			}
		} break;

		case ROW_DOC_LINE: {
			u32 kind; s32 index;
			docs_target(app, &kind, &index);
			String8 doc = doc_target_text(app, kind, index);
			if((u64)row->a + row->b <= doc.size) out->text[0] = ToString8Size(doc.data + row->a, row->b);
		} break;

		case ROW_HELP_LINE: {
			out->text[0] = ui_format(arena, "%4u", row->a + 1);
			out->text[1] = help_line(row->a);
			// NOTE: headings (all caps lines and their ---- underlines) stand out
			out->bright  = help_line_is_heading(row->a);
		} break;

		case ROW_SOURCE_LINE: {
			out->text[0] = ui_format(arena, "%4u", row->a + 1);
			if(dsl_cache && dsl_cache->size > 0) {
				u32 cur = 0;
				u64 start = 0;
				for(u64 i = 0; i <= dsl_cache->size; ++i) {
					if(i == dsl_cache->size || dsl_cache->data[i] == '\n') {
						if(cur == row->a) {
							out->text[1] = ToString8Size(dsl_cache->data + start, i - start);
							break;
						}
						++cur;
						start = i + 1;
					}
				}
			}
		} break;

		case ROW_INSP_FIELD: {
			switch(row->a) {
				case INSP_TITLE:   out->text[0] = str8("diagram title"); out->text[1] = str8(dia->title); out->text[2] = str8("enter: edit"); break;
				case INSP_ROUTING: out->text[0] = str8("default routing"); out->text[1] = str8((char *)edge_routing_name(dia->default_routing)); out->text[2] = str8("h/l"); break;
				case INSP_FOCUS:   out->text[0] = str8("focus mode"); out->text[1] = str8(dia->focus_mode ? "on" : "off"); out->text[2] = str8("F toggles"); break;

				case INSP_N_NAME:      out->text[0] = str8(dia->nodes[row->b].kind == NODE_SHAPE ? "text" : "name"); out->text[1] = str8(dia->nodes[row->b].name); out->text[2] = str8("enter"); break;
				case INSP_MULTI:
					out->text[0] = str8("selection");
					out->text[1] = ui_format(arena, "%u %s", row->b & 0x7FFFFFFFu, (row->b & 0x80000000u) ? "edges" : "nodes");
					out->text[2] = str8("style changes go to all");
					out->bright  = true;
					break;
				case INSP_N_SHAPE:     out->text[0] = str8("shape");      out->text[1] = str8((char *)node_shape_name(dia->nodes[row->b].shape)); out->text[2] = str8("h/l"); break;
				case INSP_N_ALIGN:     out->text[0] = str8("text align"); out->text[1] = str8((char *)text_align_name(dia->nodes[row->b].text_align)); out->text[2] = str8("h/l"); break;
				case INSP_N_FONT: {
					f32 v = dia->nodes[row->b].font_size;
					out->text[0] = str8("text size");
					out->text[1] = v > 0.0f ? ui_format(arena, "%g", v) : str8("default");
					out->text[2] = str8("enter / h l");
				} break;
				case INSP_N_STROKE: {
					f32 v = dia->nodes[row->b].border_width;
					out->text[0] = str8(dia->nodes[row->b].kind == NODE_SKETCH ? "line width" : "border width");
					out->text[1] = v > 0.0f ? ui_format(arena, "%g", v) : str8("default");
					out->text[2] = str8("enter / h l");
				} break;
				case INSP_N_RADIUS: {
					f32 v = dia->nodes[row->b].radius;
					out->text[0] = str8("corner radius");
					out->text[1] = v > 0.0f ? ui_format(arena, "%g", v) : str8("default");
					out->text[2] = str8("enter / h l");
				} break;
				case INSP_N_FILL: case INSP_N_TEXT_COLOR: {
					u32 c = row->a == INSP_N_FILL ? dia->nodes[row->b].fill : dia->nodes[row->b].text_color;
					out->text[0] = str8(row->a == INSP_N_FILL ? "fill" : "text color");
					out->text[1] = c ? ui_format(arena, "#%08X", c) : str8("theme default");
					out->text[2] = str8("enter / h l");
					if(c) { out->has_swatch = true; out->swatch = c; }
				} break;
				case INSP_E_SRC_HEAD: case INSP_E_DST_HEAD: {
					DiagramEdge *e = &dia->edges[row->b];
					u32 h = row->a == INSP_E_SRC_HEAD ? e->src_head : e->dst_head;
					EdgeStyle es = edge_style(e);
					out->text[0] = str8(row->a == INSP_E_SRC_HEAD ? "start" : "end");
					out->text[1] = h ? str8((char *)edge_head_name(h)) : ui_format(arena, "%s (kind)", edge_head_name(row->a == INSP_E_SRC_HEAD ? es.src_head : es.dst_head));
					out->text[2] = str8("h/l");
				} break;
				case INSP_E_LINE: {
					DiagramEdge *e = &dia->edges[row->b];
					out->text[0] = str8("line");
					out->text[1] = e->line_style ? str8((char *)line_style_name(e->line_style)) : ui_format(arena, "%s (kind)", line_style_name(edge_style(e).line));
					out->text[2] = str8("h/l");
				} break;
				case INSP_E_WIDTH: {
					f32 v = dia->edges[row->b].width;
					out->text[0] = str8("width");
					out->text[1] = v > 0.0f ? ui_format(arena, "%g", v) : str8("default");
					out->text[2] = str8("enter / h l");
				} break;
				case INSP_N_KIND:      out->text[0] = str8("kind");       out->text[1] = str8((char *)node_kind_name(dia->nodes[row->b].kind)); out->text[2] = str8("h/l"); break;
				case INSP_N_STEREO:    out->text[0] = str8("stereotype"); out->text[1] = str8(dia->nodes[row->b].stereotype[0] ? dia->nodes[row->b].stereotype : "-"); out->text[2] = str8("enter"); break;
				case INSP_N_BORDER:    out->text[0] = str8("border");     out->text[1] = str8((char *)border_style_name(dia->nodes[row->b].border_style)); out->text[2] = str8("h/l"); break;
				case INSP_N_COLOR: {
					u32 c = dia->nodes[row->b].color;
					out->text[0] = str8(dia->nodes[row->b].kind == NODE_SHAPE ? "border color" : (dia->nodes[row->b].kind == NODE_SKETCH ? "line color" : "accent color"));
					out->text[1] = c ? ui_format(arena, "#%08X", c) : str8("theme default");
					out->text[2] = str8("enter / h l");
					if(c) { out->has_swatch = true; out->swatch = c; }
				} break;
				case INSP_N_TAG:       out->text[0] = str8("tag / layer"); out->text[1] = str8(dia->nodes[row->b].tag[0] ? dia->nodes[row->b].tag : "-"); out->text[2] = str8("enter"); break;
				case INSP_N_NOTE:      out->text[0] = str8(dia->nodes[row->b].kind == NODE_SHAPE ? "second line" : "note");        out->text[1] = str8(dia->nodes[row->b].note[0] ? dia->nodes[row->b].note : "-"); out->text[2] = str8("enter"); break;
				case INSP_N_POS:       out->text[0] = str8("geometry");    out->text[1] = ui_format(arena, "%.0f, %.0f  (%.0fx%.0f)", dia->nodes[row->b].x, dia->nodes[row->b].y, dia->nodes[row->b].w, dia->nodes[row->b].h); break;
				case INSP_N_COLLAPSED: out->text[0] = str8("collapsed");   out->text[1] = str8(dia->nodes[row->b].collapsed ? "yes" : "no"); out->text[2] = str8("h/l"); break;
				case INSP_N_PINNED:    out->text[0] = str8("pinned");      out->text[1] = str8(dia->nodes[row->b].pinned ? "yes" : "no"); out->text[2] = str8("h/l"); break;
				case INSP_N_LINK: {
					DiagramNode *n = &dia->nodes[row->b];
					out->text[0] = str8("source link");
					out->text[1] = str8(n->link[0] ? n->link : "-");
					out->text[2] = str8(n->link[0] ? "enter  gx gf" : "enter");
				} break;
				case INSP_N_REPO: {
					DiagramNode *n     = &dia->nodes[row->b];
					s32          owner = diagram_node_repo_owner(dia, (s32)row->b);
					out->text[0] = str8("repo");
					if(n->repo[0]) {
						char dir[1024];
						diagram_clone_dir(n->repo, dir, sizeof(dir));
						char git[1100];
						snprintf(git, sizeof(git), "%s/.git", dir);
						out->text[1] = ui_format(arena, "%s%s%s%s", n->repo, n->repo_ref[0] ? " @ " : "", n->repo_ref, file_exists(git) || file_exists(dir) ? "" : "  (not cloned)");
						out->text[2] = str8("enter  :clone");
					} else if(owner >= 0) {
						out->text[1] = ui_format(arena, "from %s", dia->nodes[owner].name);
						out->dim     = true;
						out->text[2] = str8("enter");
					} else {
						out->text[1] = str8(dia->repo[0] ? "the diagram's" : "-");
						out->dim     = true;
						out->text[2] = str8("enter");
					}
				} break;
				case INSP_N_DOC: {
					String8 doc = diagram_doc(dia, dia->nodes[row->b].doc_off, dia->nodes[row->b].doc_len);
					u64 first = 0;
					while(first < doc.size && doc.data[first] != '\n') ++first;
					out->text[0] = str8("documentation");
					out->text[1] = doc.size ? ToString8Size(doc.data, first) : str8("-");
					out->text[2] = doc.size ? ui_format(arena, "%llu chars", (unsigned long long)doc.size) : str8("enter");
				} break;
				case INSP_N_ADD_SECTION: out->text[0] = str8("+ add section"); out->text[1] = str8(""); out->text[2] = str8("enter / A"); out->bright = true; break;

				case INSP_E_SRC:      out->text[0] = str8("source");        out->text[1] = node_label(dia, dia->edges[row->b].src, arena); break;
				case INSP_E_DST:      out->text[0] = str8("target");        out->text[1] = node_label(dia, dia->edges[row->b].dst, arena); break;
				case INSP_E_KIND:     out->text[0] = str8("relationship");  out->text[1] = ui_format(arena, "%s  (%s)", edge_kind_name(dia->edges[row->b].kind), edge_kind_symbol(dia->edges[row->b].kind)); out->text[2] = str8("h/l"); break;
				case INSP_E_ROUTING:  out->text[0] = str8("routing");       out->text[1] = str8((char *)edge_routing_name(dia->edges[row->b].routing)); out->text[2] = str8("h/l"); break;
				case INSP_E_SRC_PORT: out->text[0] = str8("source port");   out->text[1] = str8((char *)port_side_name(dia->edges[row->b].src_port)); out->text[2] = str8("h/l"); break;
				case INSP_E_DST_PORT: out->text[0] = str8("target port");   out->text[1] = str8((char *)port_side_name(dia->edges[row->b].dst_port)); out->text[2] = str8("h/l"); break;
				case INSP_E_LABEL:    out->text[0] = str8("label");         out->text[1] = str8(dia->edges[row->b].label[0] ? dia->edges[row->b].label : "-"); out->text[2] = str8("enter"); break;
				case INSP_E_SRC_MULT: out->text[0] = str8("src mult");      out->text[1] = str8(dia->edges[row->b].src_mult[0] ? dia->edges[row->b].src_mult : "-"); out->text[2] = str8("enter"); break;
				case INSP_E_DST_MULT: out->text[0] = str8("dst mult");      out->text[1] = str8(dia->edges[row->b].dst_mult[0] ? dia->edges[row->b].dst_mult : "-"); out->text[2] = str8("enter"); break;
				case INSP_E_TAG:      out->text[0] = str8("tag / layer");   out->text[1] = str8(dia->edges[row->b].tag[0] ? dia->edges[row->b].tag : "-"); out->text[2] = str8("enter"); break;
				case INSP_E_DOC: {
					String8 doc = diagram_doc(dia, dia->edges[row->b].doc_off, dia->edges[row->b].doc_len);
					u64 first = 0;
					while(first < doc.size && doc.data[first] != '\n') ++first;
					out->text[0] = str8("documentation");
					out->text[1] = doc.size ? ToString8Size(doc.data, first) : str8("-");
					out->text[2] = str8("enter");
				} break;
				case INSP_E_BENDS:
					out->text[0] = str8("bends");
					out->text[1] = dia->edges[row->b].waypoint_count ? ui_format(arena, "%u", dia->edges[row->b].waypoint_count) : str8("none  (drag the dots on the edge)");
					out->text[2] = str8(dia->edges[row->b].waypoint_count ? "enter: clear" : "");
					break;
				case INSP_DOC: {
					out->text[0] = str8("documentation");
					out->text[1] = dia->doc_len ? ui_format(arena, "%u chars", dia->doc_len) : str8("-");
					out->text[2] = str8("enter");
				} break;
				case INSP_REPO: out->text[0] = str8("repo url");  out->text[1] = str8(dia->repo[0] ? dia->repo : "-"); out->text[2] = str8("enter / :repo detect"); break;
				case INSP_REF:  out->text[0] = str8("repo ref");  out->text[1] = str8(dia->repo_ref[0] ? dia->repo_ref : "HEAD"); out->text[2] = str8("enter"); break;
				case INSP_ROOT: {
					char root[1024];
					diagram_link_root(dia, root, sizeof(root));
					out->text[0] = str8("links root");
					out->text[1] = dia->repo_root[0] ? str8(dia->repo_root) : ui_format(arena, "auto: %s", root);
					out->text[2] = str8("enter");
				} break;
				case INSP_E_COLOR: {
					u32 c = dia->edges[row->b].color;
					out->text[0] = str8("color");
					out->text[1] = c ? ui_format(arena, "#%08X", c) : str8("theme default");
					out->text[2] = str8("enter");
					if(c) { out->has_swatch = true; out->swatch = c; }
				} break;
			}
		} break;

		case ROW_SETTING: {
			SettingDesc *desc = settings_desc(row->a);
			out->text[0]      = str8((char *)desc->name);
			out->text[2]      = desc->note ? str8((char *)desc->note) : str8("");
			if(desc->kind == SETTING_KIND_INFO) {
				if(desc->action == SETTING_INFO_FRAME)   out->text[1] = ui_format(arena, "%.2f ms  (%.0f fps, %u quads)", app->frame_ms, app->fps, app->draw.count);
				if(desc->action == SETTING_INFO_DIAGRAM) out->text[1] = ui_format(arena, "%u nodes, %u edges, %u members", dia->live_nodes, dia->live_edges, dia->member_count);
				if(desc->action == SETTING_INFO_DATA_DIR) out->text[1] = app->data_dir;
				if(desc->action == SETTING_INFO_RELOADS)  out->text[1] = ui_format(arena, "%u", app->ui_generation);
			} else if(desc->kind == SETTING_KIND_ACTION) {
				out->text[1] = str8("run");
				out->bright  = true;
			} else {
				out->text[1] = settings_format(arena, &app->settings, desc);
				if(desc->kind == SETTING_KIND_COLOR) {
					out->has_swatch = true;
					out->swatch     = *SettingField(&app->settings, desc, u32);
				}
			}
		} break;

		case ROW_PROFILER: {
			Profiler *p = app->profiler;
			out->text[0] = str8((char *)profile_labels[row->a]);
			if(!p) break;
			char a[32], b[32], c[32];
			switch(row->a) {
				case PM_FPS:          out->text[1] = ui_format(arena, "%.1f fps", app->fps); out->text[2] = ui_format(arena, "%u frames", p->frames_total); break;
				case PM_FRAME_CPU:    out->text[1] = ui_format(arena, "%.2f ms", p->average); out->text[2] = ui_format(arena, "p50 %.2f  p99 %.2f  max %.2f", p->p50, p->p99, p->worst); break;
				case PM_FRAME_SPLIT:  out->text[1] = ui_format(arena, "ui %.2f / vk %.2f ms", p->ui_ms, p->render_ms); out->text[2] = ui_format(arena, "p99 %.2f / %.2f", p->ui_p99, p->render_p99); break;
				case PM_UI_SPLIT:     out->text[1] = ui_format(arena, "%.0f / %.0f / %.0f us", p->ui_phase_us[0], p->ui_phase_us[1], p->ui_phase_us[3]); out->text[2] = str8("keys / panels+canvas / overlay"); break;
				case PM_RENDER_SPLIT: out->text[1] = ui_format(arena, "%.2f / %.2f / %.2f ms", app->renderer.wait_ms, app->renderer.record_ms, app->renderer.submit_ms); out->text[2] = str8("fence / record / submit"); break;
				case PM_IDLE:         out->text[1] = ui_format(arena, "%.1f ms", p->idle_ms); out->text[2] = str8("asleep in poll()"); break;
				case PM_DRAW:         out->text[1] = ui_format(arena, "%u quads  %u batches", app->draw.count, app->renderer.batches); out->text[2] = ui_format(arena, "peak %u / %u", app->draw.peak, (u32)DRAW_MAX_INSTANCES); break;
				case PM_RSS:          format_bytes(a, sizeof(a), (f64)p->rss); format_bytes(b, sizeof(b), (f64)p->rss_peak); out->text[1] = str8(a); out->text[2] = ui_format(arena, "peak %s", b); break;
				case PM_RSS_KIND:     format_bytes(a, sizeof(a), (f64)p->rss_anon); format_bytes(b, sizeof(b), (f64)p->rss_file); format_bytes(c, sizeof(c), (f64)p->rss_shmem); out->text[1] = ui_format(arena, "anon %s", a); out->text[2] = ui_format(arena, "file %s  shm %s", b, c); break;
				case PM_VIRTUAL:      format_bytes(a, sizeof(a), (f64)p->vm_size); format_bytes(b, sizeof(b), (f64)p->vm_lib); out->text[1] = str8(a); out->text[2] = ui_format(arena, "libs %s", b); break;
				case PM_STACK_MAIN:   format_bytes(a, sizeof(a), (f64)p->vm_stack); out->text[1] = str8(a); break;
				case PM_HEAP_LIVE:    format_bytes(a, sizeof(a), (f64)Max(AtomicLoadRelaxed(&p->heap_live), (s64)0)); format_bytes(b, sizeof(b), (f64)AtomicLoadRelaxed(&p->heap_peak)); out->text[1] = str8(a); out->text[2] = ui_format(arena, "peak %s", b); break;
				case PM_HEAP_ALLOCS:  out->text[1] = ui_format(arena, "%llu", (unsigned long long)AtomicLoadRelaxed(&p->malloc_count)); out->text[2] = ui_format(arena, "%.0f /s", p->mallocs_per_s); break;
				case PM_HEAP_FREES:   out->text[1] = ui_format(arena, "%llu", (unsigned long long)AtomicLoadRelaxed(&p->free_count)); out->text[2] = ui_format(arena, "%.0f /s", p->frees_per_s); break;
				case PM_HEAP_BLOCKS:  out->text[1] = ui_format(arena, "%lld", (long long)((s64)AtomicLoadRelaxed(&p->malloc_count) - (s64)AtomicLoadRelaxed(&p->free_count))); break;
				case PM_HEAP_TOTAL:   format_bytes(a, sizeof(a), (f64)AtomicLoadRelaxed(&p->heap_total)); out->text[1] = str8(a); break;
				case PM_HEAP_GLIBC:   format_bytes(a, sizeof(a), (f64)p->heap_in_use); format_bytes(b, sizeof(b), (f64)p->heap_free); out->text[1] = ui_format(arena, "used %s", a); out->text[2] = ui_format(arena, "free %s", b); break;
				case PM_ARENA: {
					ProfileArena *ar = &p->arenas[row->b];
					out->text[0] = str8(ar->name);
					format_bytes(a, sizeof(a), (f64)arena_position(ar->arena));
					format_bytes(b, sizeof(b), (f64)ar->arena->capacity);
					format_bytes(c, sizeof(c), (f64)ar->arena->peak_position);
					out->text[1] = ui_format(arena, "%s / %s", a, b);
					out->text[2] = ui_format(arena, "peak %s  %.0f/s", c, ar->allocs_per_s);
				} break;
				case PM_THREAD: {
					ProfileThread *th = &p->threads[row->b];
					out->text[0] = str8(th->name);
					out->text[1] = ui_format(arena, "%.1f%% cpu", th->cpu * 100.0f);
					format_bytes(a, sizeof(a), (f64)th->stack_touched);
					out->text[2] = ui_format(arena, "stack %s  %.0f csw/s", a, th->csw_per_s);
				} break;
				case PM_CPU:           out->text[1] = ui_format(arena, "%.1f%%", p->cpu_process * 100.0f); break;
				case PM_FAULTS:        out->text[1] = ui_format(arena, "%llu min / %llu maj", (unsigned long long)p->minflt, (unsigned long long)p->majflt); out->text[2] = ui_format(arena, "%.0f /s", p->minflt_per_s); break;
				case PM_SWITCHES:      out->text[1] = ui_format(arena, "%llu vol / %llu inv", (unsigned long long)p->vcsw, (unsigned long long)p->ivcsw); out->text[2] = ui_format(arena, "%.0f /s", p->csw_per_s); break;
				case PM_GPU_MEMORY:    format_bytes(a, sizeof(a), (f64)app->renderer.gpu_bytes); out->text[1] = str8(a); break;
				case PM_GPU_SWAPCHAIN: out->text[1] = ui_format(arena, "%ux%u (%u imgs)", app->renderer.extent.width, app->renderer.extent.height, app->renderer.image_count); out->text[2] = str8(app->renderer.present_mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "fifo"); break;
				case PM_FONT_GLYPHS:   out->text[1] = ui_format(arena, "%u / %u", app->fonts.glyph_count, (u32)FONT_GLYPH_SLOTS); out->text[2] = ui_format(arena, "%u faces", app->fonts.face_count); break;
				case PM_FONT_RUNS:     out->text[1] = ui_format(arena, "%u / %u", app->fonts.run_count, (u32)FONT_RUN_SLOTS); break;
				case PM_FONT_ATLAS:    out->text[1] = ui_format(arena, "%u%% full", (app->fonts.shelf_y * 100) / FONT_ATLAS_SIZE); out->text[2] = ui_format(arena, "%ux%u R8", (u32)FONT_ATLAS_SIZE, (u32)FONT_ATLAS_SIZE); break;
				case PM_FONT_WORK: {
					FontStats *fs = &app->fonts.stats;
					out->text[1] = ui_format(arena, "%llu faces  %llu glyphs  %llu runs", (unsigned long long)fs->faces_created, (unsigned long long)fs->glyphs_rasterized, (unsigned long long)fs->runs_shaped);
					out->text[2] = ui_format(arena, "%llu wipes  %llu atlas resets", (unsigned long long)fs->face_drops, (unsigned long long)fs->atlas_resets);
				} break;
				case PM_FONT_TIME: {
					FontStats *fs = &app->fonts.stats;
					out->text[1] = ui_format(arena, "%.1f ms", (f64)(fs->ns_faces + fs->ns_raster + fs->ns_shape) / 1e6);
					out->text[2] = ui_format(arena, "faces %.1f  raster %.1f  shape %.1f", (f64)fs->ns_faces / 1e6, (f64)fs->ns_raster / 1e6, (f64)fs->ns_shape / 1e6);
				} break;
				case PM_DIA_NODES:     out->text[1] = ui_format(arena, "%u live (%u visible)", dia->live_nodes, dia->visible_nodes); out->text[2] = ui_format(arena, "cap %u", dia->node_cap); break;
				case PM_DIA_EDGES:     out->text[1] = ui_format(arena, "%u live (%u visible)", dia->live_edges, dia->visible_edges); out->text[2] = ui_format(arena, "cap %u", dia->edge_cap); break;
				case PM_DIA_MEMBERS:   out->text[1] = ui_format(arena, "%u sec / %u mem", dia->section_count, dia->member_count); break;
				case PM_DIA_LAYOUT:    out->text[1] = ui_format(arena, "%.2f ms", dia->layout_ms); break;
				case PM_DIA_UNDO:      out->text[1] = ui_format(arena, "%u undo / %u redo", dia->undo_count, dia->redo_count); break;
			}
		} break;

		case ROW_VIEW_TYPE: {
			out->text[0] = str8((char *)view_type_name(row->a, row->b));
			out->text[1] = str8(row->a == VIEW_SETTINGS ? "settings" : (row->a == VIEW_PROFILER ? "profiler" : "workspace"));
		} break;

		case ROW_STATUS: {
			const char *mode = "NORMAL";
			if(app->overlay == UI_OVERLAY_SEARCH) mode = "SEARCH";
			else if(app->overlay == UI_OVERLAY_COMMAND) mode = "CMD";
			else if(app->overlay == UI_OVERLAY_EDIT) mode = "EDIT";
			else if(app->overlay == UI_OVERLAY_DOC) mode = "DOC";
			else if(app->png.state != PNG_IDLE) mode = "EXPORT";
			else if(app->canvas_tool == TOOL_LINE) mode = "LINE";
			else if(app->canvas_tool == TOOL_PEN) mode = "PEN";
			else if(app->canvas_tool == TOOL_PLACE) mode = "PLACE";
			else if(app->connect_live) mode = "CONNECT";
			else if(dia->focus_mode) mode = "FOCUS";

			b32 show_msg = app->message[0] && (time_now_ns() - app->message_ns < (u64)(ui_theme.message_seconds * 1e9));
			switch(row->a) {
				case STATUS_MODE:
					out->text[0] = str8("mode");
					out->text[1] = str8((char *)mode);
					out->bright  = true;
					break;
				case STATUS_FILE:
					out->text[0] = str8("file");
					out->text[1] = app_file_label(app, arena);
					break;
				case STATUS_MESSAGE:
					out->text[0] = str8("message");
					out->text[1] = show_msg ? str8(app->message) : str8_zero();
					break;
				case STATUS_HINT:
					out->text[0] = str8("keys");
					out->text[1] = str8((char *)status_hint(app));
					out->dim     = true;
					out->hint    = true;
					break;
				case STATUS_SELECTION:
					out->text[0] = str8("selection");
					if(app->active_node >= 0 && dia->nodes[app->active_node].alive) {
						u32 sc = diagram_selected_node_count(dia);
						out->text[1] = sc > 1 ? ui_format(arena, "%s (+%u)", dia->nodes[app->active_node].name, sc - 1)
						                      : ui_format(arena, "%s [%s]", dia->nodes[app->active_node].name, node_kind_name(dia->nodes[app->active_node].kind));
					} else if(app->active_edge >= 0 && dia->edges[app->active_edge].alive) {
						DiagramEdge *e = &dia->edges[app->active_edge];
						out->text[1] = ui_format(arena, "%s %s %s", dia->nodes[e->src].name, edge_kind_symbol(e->kind), dia->nodes[e->dst].name);
					}
					out->right = true;
					break;
				case STATUS_STATS:
					out->text[0] = str8("diagram");
					out->text[1] = ui_format(arena, "edge:%s  %un %ue", edge_kind_symbol(app->canvas_connect_kind), dia->live_nodes, dia->live_edges);
					out->right   = true;
					out->dim     = true;
					break;
				case STATUS_PERF:
					out->text[0] = str8("perf");
					out->text[1] = ui_format(arena, "%.2fms  %uq", app->frame_ms, app->draw.count);
					out->right   = true;
					out->dim     = true;
					break;
				case STATUS_KEYS:
					out->text[0] = str8("keys");
					if(app->count || app->pending) {
						if(app->count && app->pending) out->text[1] = ui_format(arena, "%u%c", app->count, (char)app->pending);
						else if(app->count) out->text[1] = ui_format(arena, "%u", app->count);
						else out->text[1] = ui_format(arena, "%c", (char)app->pending);
					}
					out->right = true;
					break;
			}
		} break;
	}
}

//- table actions (activate, adjust, inline edit)

internal void start_edit(App *app, EditTargetKind kind, s32 index, const char *initial)
{
	app->edit_kind      = kind;
	app->edit_index     = index;
	app->edit_new_node  = -1;
	app->edit_inline    = app->card_focused;
	app->overlay        = UI_OVERLAY_EDIT;
	app->overlay_opened = true;
	snprintf(app->input, sizeof(app->input), "%s", initial ? initial : "");
	app->input_size     = (u32)strlen(app->input);
	// NOTE: a shape's text can be longer than its name and hold line breaks: edit the whole of it
	Diagram *dia = app->diagram;
	if(kind == EDIT_NODE_NAME && index >= 0 && index < (s32)dia->node_count && dia->nodes[index].kind == NODE_SHAPE) {
		String8 full = node_text(dia, &dia->nodes[index]);
		app->input_size = (u32)Min(full.size, (u64)sizeof(app->input) - 1);
		MemCpy(app->input, full.data, app->input_size);
		app->input[app->input_size] = 0;
	}
	app->input_cursor   = app->input_size;
	// NOTE: a source link gets the file picker, which needs the modal box (the card's row is one line)
	app->link_picker.active = false;
	if(kind == EDIT_NODE_LINK) {
		app->edit_inline = false;
		link_picker_open(app);
	}
}

// NOTE: esc on the name of something just added (a, s, t, double click) takes the add back: one
// undo step, and it never shows up in redo
internal void edit_cancel(App *app)
{
	Diagram *dia = app->diagram;
	s32 fresh = app->edit_new_node;
	app->edit_new_node = -1;
	if(fresh < 0 || app->edit_kind != EDIT_NODE_NAME || app->edit_index != fresh) return;
	if(fresh >= (s32)dia->node_count || !dia->nodes[fresh].alive) return;
	if(diagram_undo(dia)) dia->redo_count = 0;
	else diagram_delete_node(dia, fresh);
	app_fix_selection(app);
	if(app->active_node == fresh) app->active_node = -1;
	app->overlay = UI_OVERLAY_NONE;
	app_message(app, "cancelled");
}

internal void edit_accept_one(App *app)
{
	Diagram *dia = app->diagram;
	char text[sizeof(app->input) + 1];
	MemCpy(text, app->input, app->input_size);
	text[app->input_size] = 0;

	switch(app->edit_kind) {
		case EDIT_NODE_REPO:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				DiagramNode *n = &dia->nodes[app->edit_index];
				char url[256] = {}, ref[64] = {};
				const char *rest = dsl_read_quoted(dsl_skip_ws(text), url, sizeof(url));
				dsl_read_quoted(rest, ref, sizeof(ref));
				diagram_push_undo(dia);
				snprintf(n->repo, sizeof(n->repo), "%s", url);
				snprintf(n->repo_ref, sizeof(n->repo_ref), "%s", ref);
				dia->dirty = true;
				++dia->version;
				if(url[0]) app_message(app, "repo: %s  (:clone fetches it, then links what it finds)", url);
			}
			break;
		case EDIT_NODE_LINK:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				char link[DIAGRAM_LINK_SIZE];
				link_picker_resolve(app, text, link, sizeof(link));
				diagram_push_undo(dia);
				snprintf(dia->nodes[app->edit_index].link, sizeof(dia->nodes[app->edit_index].link), "%s", link);
				dia->dirty = true;
				++dia->version;
			}
			break;
		case EDIT_DIAGRAM_REPO:
			snprintf(dia->repo, sizeof(dia->repo), "%s", dsl_skip_ws(text));
			dia->dirty = true;
			break;
		case EDIT_DIAGRAM_REF:
			snprintf(dia->repo_ref, sizeof(dia->repo_ref), "%s", dsl_skip_ws(text));
			dia->dirty = true;
			break;
		case EDIT_DIAGRAM_ROOT:
			snprintf(dia->repo_root, sizeof(dia->repo_root), "%s", dsl_skip_ws(text));
			dia->dirty = true;
			break;
		case EDIT_SETTING:
			if(!settings_parse(&app->settings, settings_desc((u32)app->edit_index), text)) app_message(app, "invalid value: %s", text);
			app_apply_settings(app);
			break;
		case EDIT_DIAGRAM_TITLE:
			snprintf(dia->title, sizeof(dia->title), "%s", text);
			dia->dirty = true;
			break;
		case EDIT_NODE_NAME:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive && !text[0] && dia->nodes[app->edit_index].kind == NODE_SHAPE &&
			   dia->nodes[app->edit_index].shape == SHAPE_TEXT && app->edit_new_node == app->edit_index) {
				edit_cancel(app); // an empty new text label is no label
				break;
			}
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				if(dia->nodes[app->edit_index].kind == NODE_SHAPE) diagram_set_node_text(dia, app->edit_index, text, strlen(text));
				else snprintf(dia->nodes[app->edit_index].name, sizeof(dia->nodes[app->edit_index].name), "%s", text);
				diagram_measure_node(dia, app->edit_index);
				diagram_fit_containers(dia);
				++dia->version;
			}
			break;
		case EDIT_NODE_STEREO:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->nodes[app->edit_index].stereotype, sizeof(dia->nodes[app->edit_index].stereotype), "%s", text);
				diagram_measure_node(dia, app->edit_index);
				++dia->version;
			}
			break;
		case EDIT_NODE_TAG:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->nodes[app->edit_index].tag, sizeof(dia->nodes[app->edit_index].tag), "%s", text);
				diagram_rebuild_tags(dia);
				++dia->version;
			}
			break;
		case EDIT_NODE_NOTE:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->nodes[app->edit_index].note, sizeof(dia->nodes[app->edit_index].note), "%s", text);
				diagram_measure_node(dia, app->edit_index);
				++dia->version;
			}
			break;
		case EDIT_NODE_COLOR:
		case EDIT_EDGE_COLOR: {
			u32 val = 0;
			if(text[0] && strcmp(text, "default") != 0 && strcmp(text, "0") != 0) {
				const char *at = (text[0] == '#') ? text + 1 : text;
				val = (u32)strtoul(at, NULL, 16);
				if(strlen(at) == 6) val = (val << 8) | 0xFF;
			}
			diagram_push_undo(dia);
			if(app->edit_kind == EDIT_NODE_COLOR && app->edit_index >= 0) dia->nodes[app->edit_index].color = val;
			if(app->edit_kind == EDIT_EDGE_COLOR && app->edit_index >= 0) dia->edges[app->edit_index].color = val;
			++dia->version;
		} break;
		case EDIT_NODE_FILL:
		case EDIT_NODE_TEXT_COLOR: {
			u32 val = 0;
			if(text[0] && strcmp(text, "default") != 0 && strcmp(text, "0") != 0) {
				const char *at = (text[0] == '#') ? text + 1 : text;
				val = (u32)strtoul(at, NULL, 16);
				if(strlen(at) == 6) val = (val << 8) | 0xFF;
			}
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				if(app->edit_kind == EDIT_NODE_FILL) dia->nodes[app->edit_index].fill = val;
				else dia->nodes[app->edit_index].text_color = val;
				++dia->version;
			}
		} break;
		case EDIT_NODE_FONT:
		case EDIT_NODE_STROKE:
		case EDIT_NODE_RADIUS:
			if(app->edit_index >= 0 && dia->nodes[app->edit_index].alive) {
				diagram_push_undo(dia);
				DiagramNode *n = &dia->nodes[app->edit_index];
				f32 v = (f32)atof(text); // empty / 0 = back to the default
				if(app->edit_kind == EDIT_NODE_FONT)   n->font_size    = Clamp(v, 0.0f, 120.0f);
				if(app->edit_kind == EDIT_NODE_STROKE) n->border_width = Clamp(v, 0.0f, 24.0f);
				if(app->edit_kind == EDIT_NODE_RADIUS) n->radius       = Clamp(v, 0.0f, 200.0f);
				diagram_measure_node(dia, app->edit_index);
				++dia->version;
			}
			break;
		case EDIT_EDGE_WIDTH:
			if(app->edit_index >= 0 && dia->edges[app->edit_index].alive) {
				diagram_push_undo(dia);
				dia->edges[app->edit_index].width = Clamp((f32)atof(text), 0.0f, 24.0f);
				++dia->version;
			}
			break;
		case EDIT_EDGE_LABEL:
			if(app->edit_index >= 0 && dia->edges[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->edges[app->edit_index].label, sizeof(dia->edges[app->edit_index].label), "%s", text);
				++dia->version;
			}
			break;
		case EDIT_EDGE_SRC_MULT:
			if(app->edit_index >= 0 && dia->edges[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->edges[app->edit_index].src_mult, sizeof(dia->edges[app->edit_index].src_mult), "%s", text);
				++dia->version;
			}
			break;
		case EDIT_EDGE_DST_MULT:
			if(app->edit_index >= 0 && dia->edges[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->edges[app->edit_index].dst_mult, sizeof(dia->edges[app->edit_index].dst_mult), "%s", text);
				++dia->version;
			}
			break;
		case EDIT_EDGE_TAG:
			if(app->edit_index >= 0 && dia->edges[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->edges[app->edit_index].tag, sizeof(dia->edges[app->edit_index].tag), "%s", text);
				diagram_rebuild_tags(dia);
				++dia->version;
			}
			break;
		case EDIT_SECTION_TITLE:
			if(app->edit_index >= 0 && dia->sections[app->edit_index].alive) {
				diagram_push_undo(dia);
				snprintf(dia->sections[app->edit_index].title, sizeof(dia->sections[app->edit_index].title), "%s", text);
				diagram_measure_node(dia, dia->sections[app->edit_index].node);
				++dia->version;
			}
			break;
		case EDIT_MEMBER_LINE:
			if(app->edit_index >= 0 && dia->members[app->edit_index].alive) {
				diagram_push_undo(dia);
				NodeMember *m = &dia->members[app->edit_index];
				const char *p = dsl_skip_ws(text);
				m->visibility = 0;
				if((*p == '+' || *p == '-' || *p == '#' || *p == '~' || *p == '@' || *p == '*') && (p[1] == ' ' || p[1] == '\t')) {
					m->visibility = *p;
					p = dsl_skip_ws(p + 1);
				}
				char work[sizeof(app->input) + 1];
				snprintf(work, sizeof(work), "%s", p);
				m->badge[0] = 0;
				m->type[0]  = 0;
				char *lb = strrchr(work, '['), *rb = lb ? strchr(lb, ']') : NULL;
				if(lb && rb) { *lb = 0; *rb = 0; snprintf(m->badge, sizeof(m->badge), "%s", lb + 1); }
				char *colon = strchr(work, ':');
				if(colon) {
					*colon = 0;
					snprintf(m->type, sizeof(m->type), "%s", dsl_skip_ws(colon + 1));
					u32 tl = (u32)strlen(m->type);
					while(tl > 0 && m->type[tl - 1] == ' ') m->type[--tl] = 0;
				}
				snprintf(m->name, sizeof(m->name), "%s", work);
				u32 nl = (u32)strlen(m->name);
				while(nl > 0 && m->name[nl - 1] == ' ') m->name[--nl] = 0;
				diagram_measure_node(dia, dia->sections[m->section].node);
				diagram_fit_containers(dia);
				++dia->version;
			}
			break;
	}
}

internal void view_adjust_one(App *app, View *view, Row *row, s32 dir)
{
	Diagram *dia = app->diagram;
	if(row->kind == ROW_SETTING) {
		settings_adjust(&app->settings, settings_desc(row->a), dir);
		app_apply_settings(app);
		return;
	}
	if(row->kind == ROW_INSP_FIELD) {
		switch(row->a) {
			case INSP_ROUTING:
				dia->default_routing = (dia->default_routing - 1 + 3 + (u32)dir) % 3 + 1;
				app->settings.default_routing = dia->default_routing;
				break;
			case INSP_FOCUS: dia->focus_mode = !dia->focus_mode; break;
			case INSP_N_KIND: {
				diagram_push_undo(dia);
				DiagramNode *n = &dia->nodes[row->b];
				// NOTE: points and sketches come from drawing them, never from cycling the kind
				do n->kind = (n->kind + NODE_KIND_COUNT + (u32)dir) % NODE_KIND_COUNT;
				while(n->kind == NODE_POINT || n->kind == NODE_SKETCH);
				diagram_measure_node(dia, (s32)row->b);
			} break;
			case INSP_N_BORDER: {
				diagram_push_undo(dia);
				DiagramNode *n = &dia->nodes[row->b];
				n->border_style = (n->border_style + BORDER_STYLE_COUNT + (u32)dir) % BORDER_STYLE_COUNT;
			} break;
			case INSP_N_COLLAPSED: diagram_push_undo(dia); dia->nodes[row->b].collapsed = !dia->nodes[row->b].collapsed; diagram_measure_node(dia, (s32)row->b); break;
			case INSP_N_PINNED:    dia->nodes[row->b].pinned = !dia->nodes[row->b].pinned; break;
			case INSP_N_SHAPE:     diagram_push_undo(dia); dia->nodes[row->b].shape = (dia->nodes[row->b].shape + SHAPE_COUNT + (u32)dir) % SHAPE_COUNT; diagram_measure_node(dia, (s32)row->b); break;
			case INSP_N_ALIGN:     diagram_push_undo(dia); dia->nodes[row->b].text_align = (dia->nodes[row->b].text_align + TEXT_ALIGN_COUNT + (u32)dir) % TEXT_ALIGN_COUNT; break;
			case INSP_N_FONT: {
				diagram_push_undo(dia);
				DiagramNode *n = &dia->nodes[row->b];
				n->font_size = Clamp((n->font_size > 0.0f ? n->font_size : 13.0f) + (f32)dir, 6.0f, 120.0f);
				diagram_measure_node(dia, (s32)row->b);
			} break;
			case INSP_N_STROKE: {
				diagram_push_undo(dia);
				DiagramNode *n = &dia->nodes[row->b];
				n->border_width = Clamp((n->border_width > 0.0f ? n->border_width : (n->kind == NODE_SKETCH ? 2.0f : 1.4f)) + 0.5f * (f32)dir, 0.5f, 24.0f);
			} break;
			case INSP_N_RADIUS:   diagram_push_undo(dia); dia->nodes[row->b].radius = Clamp(dia->nodes[row->b].radius + 2.0f * (f32)dir, 0.0f, 200.0f); break;
			case INSP_N_FILL: case INSP_N_TEXT_COLOR: case INSP_N_COLOR: {
				// NOTE: h / l step through a small palette, enter types any #rrggbb
				local_persist const u32 palette[] = {0, 0x2A4D6EFF, 0x2E5E3EFF, 0x6B4A1EFF, 0x6E2A3AFF, 0x4B3A6EFF, 0x3A3A3AFF, 0xE8E8E8FF, 0xF2C14EFF, 0x4EA8F2FF, 0xE06C75FF, 0x98C379FF};
				DiagramNode *n = &dia->nodes[row->b];
				u32 *v = row->a == INSP_N_FILL ? &n->fill : (row->a == INSP_N_TEXT_COLOR ? &n->text_color : &n->color);
				s32 at = 0;
				for(u32 i = 0; i < ArrayCount(palette); ++i) if(palette[i] == *v) at = (s32)i;
				diagram_push_undo(dia);
				*v = palette[(at + dir + (s32)ArrayCount(palette)) % (s32)ArrayCount(palette)];
			} break;
			case INSP_E_SRC_HEAD:  diagram_push_undo(dia); dia->edges[row->b].src_head = (dia->edges[row->b].src_head + EDGE_HEAD_COUNT + (u32)dir) % EDGE_HEAD_COUNT; break;
			case INSP_E_DST_HEAD:  diagram_push_undo(dia); dia->edges[row->b].dst_head = (dia->edges[row->b].dst_head + EDGE_HEAD_COUNT + (u32)dir) % EDGE_HEAD_COUNT; break;
			case INSP_E_LINE:      diagram_push_undo(dia); dia->edges[row->b].line_style = (dia->edges[row->b].line_style + LINE_STYLE_COUNT + (u32)dir) % LINE_STYLE_COUNT; break;
			case INSP_E_WIDTH: {
				diagram_push_undo(dia);
				DiagramEdge *e = &dia->edges[row->b];
				e->width = Clamp((e->width > 0.0f ? e->width : edge_style(e).width) + 0.5f * (f32)dir, 0.5f, 24.0f);
			} break;
			case INSP_E_KIND:      diagram_push_undo(dia); dia->edges[row->b].kind = (dia->edges[row->b].kind + EDGE_KIND_COUNT + (u32)dir) % EDGE_KIND_COUNT; break;
			case INSP_E_ROUTING:   diagram_push_undo(dia); dia->edges[row->b].routing = (dia->edges[row->b].routing + ROUTE_COUNT + (u32)dir) % ROUTE_COUNT; break;
			case INSP_E_SRC_PORT:  diagram_push_undo(dia); dia->edges[row->b].src_port = (dia->edges[row->b].src_port + PORT_COUNT + (u32)dir) % PORT_COUNT; break;
			case INSP_E_DST_PORT:  diagram_push_undo(dia); dia->edges[row->b].dst_port = (dia->edges[row->b].dst_port + PORT_COUNT + (u32)dir) % PORT_COUNT; break;
		}
		++dia->version;
		return;
	}
	if(row->kind == ROW_EDGE) {
		diagram_push_undo(dia);
		dia->edges[row->a].kind = (dia->edges[row->a].kind + EDGE_KIND_COUNT + (u32)dir) % EDGE_KIND_COUNT;
		++dia->version;
	}
}


// NOTE: with several nodes (edges) selected, a style change made on the active one is copied to the
// rest of the selection. names, notes, links and docs stay per node
internal b32 insp_copy_node_field(Diagram *dia, u32 field, s32 from, s32 to)
{
	DiagramNode *a = &dia->nodes[from], *b = &dia->nodes[to];
	if(node_kind_is_drawing(b->kind) != node_kind_is_drawing(a->kind) && field != INSP_N_TAG && field != INSP_N_COLOR) return false;
	switch(field) {
		case INSP_N_KIND:       if(b->kind == NODE_POINT || b->kind == NODE_SKETCH) return false; b->kind = a->kind; break;
		case INSP_N_SHAPE:      if(b->kind != NODE_SHAPE) return false; b->shape = a->shape; break;
		case INSP_N_BORDER:     b->border_style = a->border_style; break;
		case INSP_N_COLOR:      b->color = a->color; break;
		case INSP_N_FILL:       b->fill = a->fill; break;
		case INSP_N_TEXT_COLOR: b->text_color = a->text_color; break;
		case INSP_N_FONT:       b->font_size = a->font_size; break;
		case INSP_N_ALIGN:      b->text_align = a->text_align; break;
		case INSP_N_STROKE:     b->border_width = a->border_width; break;
		case INSP_N_RADIUS:     b->radius = a->radius; break;
		case INSP_N_TAG:        MemCpy(b->tag, a->tag, sizeof(b->tag)); break;
		case INSP_N_COLLAPSED:  b->collapsed = a->collapsed; break;
		case INSP_N_PINNED:     b->pinned = a->pinned; break;
		default: return false;
	}
	diagram_measure_node(dia, to);
	return true;
}

internal b32 insp_copy_edge_field(Diagram *dia, u32 field, s32 from, s32 to)
{
	DiagramEdge *a = &dia->edges[from], *b = &dia->edges[to];
	switch(field) {
		case INSP_E_KIND:     b->kind = a->kind; break;
		case INSP_E_ROUTING:  b->routing = a->routing; break;
		case INSP_E_SRC_PORT: b->src_port = a->src_port; break;
		case INSP_E_DST_PORT: b->dst_port = a->dst_port; break;
		case INSP_E_SRC_HEAD: b->src_head = a->src_head; break;
		case INSP_E_DST_HEAD: b->dst_head = a->dst_head; break;
		case INSP_E_LINE:     b->line_style = a->line_style; break;
		case INSP_E_WIDTH:    b->width = a->width; break;
		case INSP_E_COLOR:    b->color = a->color; break;
		case INSP_E_TAG:      MemCpy(b->tag, a->tag, sizeof(b->tag)); break;
		default: return false;
	}
	return true;
}

// NOTE: the active node / edge's field, copied to the other selected ones. returns how many got it
internal u32 insp_spread(App *app, u32 field)
{
	Diagram *dia = app->diagram;
	u32 copied = 0;
	if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].selected) {
		for(u32 i = 0; i < dia->node_count; ++i) {
			if((s32)i == app->active_node || !dia->nodes[i].alive || !dia->nodes[i].selected) continue;
			copied += insp_copy_node_field(dia, field, app->active_node, (s32)i);
		}
	} else if(app->active_edge >= 0 && app->active_edge < (s32)dia->edge_count && dia->edges[app->active_edge].selected) {
		for(u32 i = 0; i < dia->edge_count; ++i) {
			if((s32)i == app->active_edge || !dia->edges[i].alive || !dia->edges[i].selected) continue;
			copied += insp_copy_edge_field(dia, field, app->active_edge, (s32)i);
		}
	}
	if(copied) { diagram_fit_containers(dia); ++dia->version; }
	return copied;
}

internal void view_adjust(App *app, View *view, Row *row, s32 dir)
{
	app->activating_card = (view == &app->card_view);
	view_adjust_one(app, view, row, dir);
	if(row->kind == ROW_INSP_FIELD) insp_spread(app, row->a);
}

internal u32 edit_field_of(u32 edit_kind)
{
	switch(edit_kind) {
		case EDIT_NODE_COLOR: return INSP_N_COLOR;   case EDIT_NODE_FILL: return INSP_N_FILL;
		case EDIT_NODE_TEXT_COLOR: return INSP_N_TEXT_COLOR; case EDIT_NODE_FONT: return INSP_N_FONT;
		case EDIT_NODE_STROKE: return INSP_N_STROKE; case EDIT_NODE_RADIUS: return INSP_N_RADIUS;
		case EDIT_NODE_TAG: return INSP_N_TAG;       case EDIT_EDGE_COLOR: return INSP_E_COLOR;
		case EDIT_EDGE_WIDTH: return INSP_E_WIDTH;   case EDIT_EDGE_TAG: return INSP_E_TAG;
	}
	return 0;
}

internal void edit_accept(App *app)
{
	edit_accept_one(app);
	u32 field = edit_field_of(app->edit_kind);
	if(field) { insp_spread(app, field); diagram_rebuild_tags(app->diagram); }
}


//- popup menus: right click, pick lists, color swatches

internal const char *n_doc_label(u32 doc_len);
internal void delete_selected(App *app);
internal void app_select_all(App *app);
internal void app_duplicate_selection(App *app);
internal void command_prefill(App *app, const char *text);
internal void command_run(App *app);

internal void menu_begin(App *app, f32 x, f32 y)
{
	MemSetZero(&app->menu, sizeof(app->menu));
	app->menu.x = x;
	app->menu.y = y;
	app->menu.target = -1;
}

internal MenuItem *menu_add(App *app, const char *label, const char *key, u32 action, s32 value, const char *text = NULL)
{
	Menu *m = &app->menu;
	if(m->count >= MENU_MAX_ITEMS) return &m->items[MENU_MAX_ITEMS - 1];
	MenuItem *it = &m->items[m->count++];
	MemSetZero(it, sizeof(*it));
	snprintf(it->label, sizeof(it->label), "%s", label);
	snprintf(it->key, sizeof(it->key), "%s", key ? key : "");
	if(text) snprintf(it->text, sizeof(it->text), "%s", text);
	it->action = action;
	it->value  = value;
	return it;
}

internal void menu_separator(App *app) { if(app->menu.count && app->menu.items[app->menu.count - 1].label[0]) menu_add(app, "", "", MENU_NONE, 0); }

internal void menu_show(App *app)
{
	Menu *m = &app->menu;
	m->cursor = -1;
	for(u32 i = 0; i < m->count; ++i) if(m->items[i].checked) m->cursor = (s32)i;
	if(m->cursor < 0) for(u32 i = 0; i < m->count; ++i) if(m->items[i].action != MENU_NONE) { m->cursor = (s32)i; break; }
	app->overlay        = UI_OVERLAY_MENU;
	app->overlay_opened = true;
	m->from_card        = app->activating_card;
}

// NOTE: the right click menu on the canvas: what you can do with the thing under the mouse
internal void menu_open_canvas(App *app, f32 x, f32 y, f32 wx, f32 wy, s32 node, s32 edge)
{
	Diagram *dia = app->diagram;
	menu_begin(app, x, y);
	app->menu.wx = wx;
	app->menu.wy = wy;
	u32 selected = diagram_selected_node_count(dia);
	if(node >= 0) {
		DiagramNode *n = &dia->nodes[node];
		if(n->link[0]) menu_add(app, "Open source in editor", "gf", MENU_FN, FN_OPEN_SOURCE);
		if(n->kind != NODE_POINT && n->kind != NODE_SKETCH) menu_add(app, n->kind == NODE_SHAPE ? "Edit text" : "Rename", "i", MENU_FN, FN_RENAME);
		if(selected > 1) {
			menu_add(app, "Align...", ":align", MENU_PREFILL, 0, "align ");
		}
		if(n->kind != NODE_POINT) {
			menu_add(app, "Kind...", ":kind", MENU_PREFILL, 0, "kind ");
			menu_add(app, "Shape...", ":shape", MENU_PREFILL, 0, "shape ");
			menu_add(app, "Fill color...", ":fill", MENU_PREFILL, 0, "fill ");
		}
		menu_separator(app);
		if(!node_kind_is_drawing(n->kind)) {
			menu_add(app, n->doc_len ? "Edit documentation" : "Add documentation", ":doc", MENU_FN, FN_DOC);
			menu_add(app, n->link[0] ? "Change source link" : "Set source link...", ":link", MENU_FN, FN_SET_LINK);
			if(diagram_node_repo_owner(dia, node) >= 0) {
				menu_add(app, n->repo[0] ? "Clone / update repo" : "Clone / update the repo it's in", ":clone", MENU_FN, FN_CLONE);
				menu_add(app, "Find source links again", ":relink", MENU_FN, FN_RELINK);
			}
			if(!n->repo[0]) menu_add(app, "Set repo...", "", MENU_FN, FN_SET_REPO);
		}
		menu_separator(app);
		menu_add(app, "Duplicate", "Ctrl+d", MENU_FN, FN_DUPLICATE);
		menu_add(app, "Copy", "Ctrl+c", MENU_FN, FN_COPY);
		menu_add(app, selected > 1 ? "Delete selection" : "Delete", "Del", MENU_FN, FN_DELETE);
	} else if(edge >= 0) {
		menu_add(app, "Edit label", "i", MENU_FN, FN_EDIT_LABEL);
		menu_add(app, "Line ends...", ":ends", MENU_PREFILL, 0, "ends ");
		menu_add(app, "Solid", "", MENU_COMMAND, 0, "line solid");
		menu_add(app, "Dashed", "", MENU_COMMAND, 0, "line dashed");
		menu_add(app, "Dotted", "", MENU_COMMAND, 0, "line dotted");
		menu_add(app, "Reverse direction", "", MENU_FN, FN_REVERSE);
		if(dia->edges[edge].label_moved) menu_add(app, "Put the label back", "", MENU_FN, FN_LABEL_RESET);
		if(dia->edges[edge].waypoint_count) menu_add(app, "Remove bends", ":straighten", MENU_FN, FN_STRAIGHTEN);
		menu_add(app, n_doc_label(dia->edges[edge].doc_len), ":doc", MENU_FN, FN_DOC);
		menu_separator(app);
		menu_add(app, "Delete", "Del", MENU_FN, FN_DELETE);
	} else {
		menu_add(app, "Add node here", "a", MENU_FN, FN_ADD_NODE);
		menu_add(app, "Add shape here", "s", MENU_FN, FN_ADD_SHAPE);
		menu_add(app, "Add text here", "t", MENU_FN, FN_ADD_TEXT);
		menu_add(app, "Add entity here", "", MENU_FN, FN_ADD_ENTITY);
		menu_separator(app);
		menu_add(app, "Draw lines", "w", MENU_FN, FN_TOOL_LINE);
		menu_add(app, "Draw freehand", "b", MENU_FN, FN_TOOL_PEN);
		menu_separator(app);
		if(app->clip_size) menu_add(app, "Paste here", "p", MENU_FN, FN_PASTE);
		menu_add(app, "Select all", "Ctrl+a", MENU_FN, FN_SELECT_ALL);
		menu_add(app, "Fit the diagram", "f", MENU_FN, FN_FIT);
	}
	menu_show(app);
}

// NOTE: the values a choice field takes. out_values maps a row to the stored value
internal u32 insp_choices(u32 field, const char **names, s32 *values, u32 cap)
{
	u32 n = 0;
	#define CHOICE(name, value) if(n < cap) { names[n] = (name); values[n] = (s32)(value); ++n; }
	switch(field) {
		case INSP_N_KIND:     for(u32 i = 0; i < NODE_KIND_COUNT; ++i) if(i != NODE_POINT && i != NODE_SKETCH) CHOICE(node_kind_name(i), i); break;
		case INSP_N_SHAPE:    for(u32 i = 0; i < SHAPE_COUNT; ++i) CHOICE(node_shape_name(i), i); break;
		case INSP_N_BORDER:   for(u32 i = 0; i < BORDER_STYLE_COUNT; ++i) CHOICE(border_style_name(i), i); break;
		case INSP_N_ALIGN:    for(u32 i = 0; i < TEXT_ALIGN_COUNT; ++i) CHOICE(text_align_name(i), i); break;
		case INSP_E_KIND:     for(u32 i = 0; i < EDGE_KIND_COUNT; ++i) CHOICE(edge_kind_name(i), i); break;
		case INSP_E_ROUTING:  for(u32 i = 0; i < ROUTE_COUNT; ++i) CHOICE(edge_routing_name(i), i); break;
		case INSP_ROUTING:    for(u32 i = 1; i < ROUTE_COUNT; ++i) CHOICE(edge_routing_name(i), i); break;
		case INSP_E_SRC_PORT: case INSP_E_DST_PORT: for(u32 i = 0; i < PORT_COUNT; ++i) CHOICE(port_side_name(i), i); break;
		case INSP_E_SRC_HEAD: case INSP_E_DST_HEAD: for(u32 i = 0; i < EDGE_HEAD_COUNT; ++i) CHOICE(edge_head_name(i), i); break;
		case INSP_E_LINE:     for(u32 i = 0; i < LINE_STYLE_COUNT; ++i) CHOICE(line_style_name(i), i); break;
	}
	#undef CHOICE
	return n;
}

internal s32 insp_choice_current(Diagram *dia, u32 field, s32 t)
{
	switch(field) {
		case INSP_N_KIND:     return (s32)dia->nodes[t].kind;
		case INSP_N_SHAPE:    return (s32)dia->nodes[t].shape;
		case INSP_N_BORDER:   return (s32)dia->nodes[t].border_style;
		case INSP_N_ALIGN:    return (s32)dia->nodes[t].text_align;
		case INSP_E_KIND:     return (s32)dia->edges[t].kind;
		case INSP_E_ROUTING:  return (s32)dia->edges[t].routing;
		case INSP_ROUTING:    return (s32)dia->default_routing;
		case INSP_E_SRC_PORT: return (s32)dia->edges[t].src_port;
		case INSP_E_DST_PORT: return (s32)dia->edges[t].dst_port;
		case INSP_E_SRC_HEAD: return (s32)dia->edges[t].src_head;
		case INSP_E_DST_HEAD: return (s32)dia->edges[t].dst_head;
		case INSP_E_LINE:     return (s32)dia->edges[t].line_style;
	}
	return -1;
}

internal b32 insp_field_is_choice(u32 field)
{
	const char *names[1]; s32 values[1];
	return insp_choices(field, names, values, 1) > 0;
}

internal u32 insp_spread(App *app, u32 field);

internal void insp_set_choice(App *app, u32 field, s32 t, s32 value)
{
	Diagram *dia = app->diagram;
	diagram_push_undo(dia);
	switch(field) {
		case INSP_N_KIND:     dia->nodes[t].kind = (u32)value; diagram_measure_node(dia, t); break;
		case INSP_N_SHAPE:    dia->nodes[t].shape = (u32)value; diagram_measure_node(dia, t); break;
		case INSP_N_BORDER:   dia->nodes[t].border_style = (u32)value; break;
		case INSP_N_ALIGN:    dia->nodes[t].text_align = (u32)value; break;
		case INSP_E_KIND:     dia->edges[t].kind = (u32)value; break;
		case INSP_E_ROUTING:  dia->edges[t].routing = (u32)value; break;
		case INSP_ROUTING:    dia->default_routing = (u32)value; app->settings.default_routing = (u32)value; break;
		case INSP_E_SRC_PORT: dia->edges[t].src_port = (u32)value; break;
		case INSP_E_DST_PORT: dia->edges[t].dst_port = (u32)value; break;
		case INSP_E_SRC_HEAD: dia->edges[t].src_head = (u32)value; break;
		case INSP_E_DST_HEAD: dia->edges[t].dst_head = (u32)value; break;
		case INSP_E_LINE:     dia->edges[t].line_style = (u32)value; break;
	}
	insp_spread(app, field);
	diagram_fit_containers(dia);
	dia->dirty = true;
	++dia->version;
}

internal void menu_open_choice(App *app, u32 field, s32 target)
{
	const char *names[48]; s32 values[48];
	u32 n = insp_choices(field, names, values, ArrayCount(names));
	if(!n) return;
	menu_begin(app, app->anchor_x, app->anchor_y);
	app->menu.field  = field;
	app->menu.target = target;
	s32 now = insp_choice_current(app->diagram, field, target);
	for(u32 i = 0; i < n; ++i) {
		MenuItem *it = menu_add(app, names[i], "", MENU_CHOICE, values[i]);
		it->checked = (values[i] == now);
	}
	menu_show(app);
}

global_variable const u32 ui_swatches[] = {
	0x2A4D6EFF, 0x2E5E3EFF, 0x6B4A1EFF, 0x6E2A3AFF, 0x4B3A6EFF, 0x3A3A3AFF,
	0x4EA8F2FF, 0x98C379FF, 0xF2C14EFF, 0xE06C75FF, 0xC678DDFF, 0xE8E8E8FF,
};
global_variable const char *ui_swatch_names[] = {
	"blue", "green", "brown", "wine", "violet", "graphite",
	"sky", "lime", "amber", "coral", "orchid", "paper",
};

internal void menu_open_color(App *app, u32 field, s32 target, u32 now)
{
	menu_begin(app, app->anchor_x, app->anchor_y);
	app->menu.field  = field;
	app->menu.target = target;
	MenuItem *it = menu_add(app, "theme default", "", MENU_COLOR, 0);
	it->checked = (now == 0);
	for(u32 i = 0; i < ArrayCount(ui_swatches); ++i) {
		it = menu_add(app, ui_swatch_names[i], "", MENU_COLOR, 0);
		it->color   = ui_swatches[i];
		it->checked = (now == ui_swatches[i]);
	}
	menu_add(app, "custom #rrggbb...", "", MENU_CUSTOM_COLOR, 0);
	menu_show(app);
}

internal u32 *insp_color_slot(Diagram *dia, u32 field, s32 t)
{
	switch(field) {
		case INSP_N_COLOR:      return &dia->nodes[t].color;
		case INSP_N_FILL:       return &dia->nodes[t].fill;
		case INSP_N_TEXT_COLOR: return &dia->nodes[t].text_color;
		case INSP_E_COLOR:      return &dia->edges[t].color;
	}
	return NULL;
}

internal void menu_run(App *app, MenuItem *it)
{
	Diagram *dia = app->diagram;
	Menu    *m   = &app->menu;
	app->overlay = UI_OVERLAY_NONE;
	s32 node = (app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive) ? app->active_node : -1;
	s32 edge = (app->active_edge >= 0 && app->active_edge < (s32)dia->edge_count && dia->edges[app->active_edge].alive) ? app->active_edge : -1;
	switch(it->action) {
		case MENU_PREFILL: command_prefill(app, it->text); break;
		case MENU_COMMAND: {
			snprintf(app->input, sizeof(app->input), "%s", it->text);
			app->input_size = app->input_cursor = (u32)strlen(app->input);
			command_run(app);
		} break;
		case MENU_CHOICE: if(m->target >= 0 || m->field == INSP_ROUTING) insp_set_choice(app, m->field, m->target, it->value); break;
		case MENU_COLOR: {
			u32 *slot = (m->target >= 0) ? insp_color_slot(dia, m->field, m->target) : NULL;
			if(slot) { diagram_push_undo(dia); *slot = it->color; insp_spread(app, m->field); dia->dirty = true; ++dia->version; }
		} break;
		case MENU_CUSTOM_COLOR: {
			u32 *slot = (m->target >= 0) ? insp_color_slot(dia, m->field, m->target) : NULL;
			char hex[16] = {};
			if(slot && *slot) snprintf(hex, sizeof(hex), "#%08X", *slot);
			u32 kind = m->field == INSP_N_FILL ? EDIT_NODE_FILL : (m->field == INSP_N_TEXT_COLOR ? EDIT_NODE_TEXT_COLOR : (m->field == INSP_E_COLOR ? EDIT_EDGE_COLOR : EDIT_NODE_COLOR));
			if(slot) start_edit(app, (EditTargetKind)kind, m->target, hex);
		} break;
		case MENU_FN: switch(it->value) {
			case FN_RENAME:      if(node >= 0) start_edit(app, EDIT_NODE_NAME, node, dia->nodes[node].name); break;
			case FN_EDIT_LABEL:  if(edge >= 0) start_edit(app, EDIT_EDGE_LABEL, edge, dia->edges[edge].label); break;
			case FN_DELETE:      delete_selected(app); break;
			case FN_DUPLICATE:   app_duplicate_selection(app); break;
			case FN_COPY:        { u32 c = app_copy_selection(app, true); app_message(app, "copied %u node(s)", c); } break;
			case FN_PASTE:       app_paste(app, true, m->wx, m->wy); break;
			case FN_OPEN_SOURCE: if(node >= 0) app_open_link(app, node, false); break;
			case FN_SET_LINK:    if(node >= 0) start_edit(app, EDIT_NODE_LINK, node, dia->nodes[node].link); break;
			case FN_CLONE:       if(node >= 0) { app->active_node = node; repo_clone(app, NULL); } break;
			case FN_RELINK:      if(node >= 0) { app->active_node = node; repo_relink(app); } break;
			case FN_SET_REPO:    if(node >= 0) start_edit(app, EDIT_NODE_REPO, node, dia->nodes[node].repo); break;
			case FN_DOC:         if(node >= 0) doc_edit_open(app, DOC_TARGET_NODE, node); else if(edge >= 0) doc_edit_open(app, DOC_TARGET_EDGE, edge); break;
			case FN_ADD_NODE:    canvas_add_node_at(app, m->wx, m->wy); break;
			case FN_ADD_SHAPE:   canvas_add_shape_at(app, m->wx, m->wy, app->shape_tool, ""); break;
			case FN_ADD_TEXT:    canvas_add_shape_at(app, m->wx, m->wy, SHAPE_TEXT, ""); break;
			case FN_ADD_ENTITY:  { u32 keep = app->add_kind; app->add_kind = NODE_ENTITY; canvas_add_node_at(app, m->wx, m->wy); (void)keep; } break;
			case FN_SELECT_ALL:  app_select_all(app); break;
			case FN_FIT:         { View *cv = find_canvas_view(app); if(cv) canvas_fit_view(app, cv, false); } break;
			case FN_TOOL_LINE:   app->canvas_tool = TOOL_LINE; app_message(app, "line tool: drag to draw, esc: done"); break;
			case FN_TOOL_PEN:    app->canvas_tool = TOOL_PEN; app_message(app, "pen: drag to draw, esc: done"); break;
			case FN_LABEL_RESET: if(edge >= 0) { diagram_push_undo(dia); dia->edges[edge].label_moved = false; dia->edges[edge].label_dx = dia->edges[edge].label_dy = 0.0f; ++dia->version; } break;
			case FN_PLACE_SHAPE: app->canvas_tool = TOOL_PLACE; app->place_kind = NODE_SHAPE; app->place_text = false; app->shape_tool = (u32)it->value;
			                     app_message(app, "click where the %s goes  (esc: cancel)", node_shape_name((u32)it->value)); break;
			case FN_STRAIGHTEN:  if(edge >= 0) { diagram_push_undo(dia); dia->edges[edge].waypoint_count = 0; ++dia->version; } break;
			case FN_REVERSE:
				if(edge >= 0) {
					diagram_push_undo(dia);
					DiagramEdge *e = &dia->edges[edge];
					s32 t = e->src; e->src = e->dst; e->dst = t;
					u32 p = e->src_port; e->src_port = e->dst_port; e->dst_port = p;
					s32 mb = e->src_member; e->src_member = e->dst_member; e->dst_member = mb;
					u32 h = e->src_head; e->src_head = e->dst_head; e->dst_head = h;
					char mult[16]; MemCpy(mult, e->src_mult, 16); MemCpy(e->src_mult, e->dst_mult, 16); MemCpy(e->dst_mult, mult, 16);
					for(u32 w = 0; w < e->waypoint_count / 2; ++w) { Vec2f v = e->waypoints[w]; e->waypoints[w] = e->waypoints[e->waypoint_count - 1 - w]; e->waypoints[e->waypoint_count - 1 - w] = v; }
					dia->dirty = true; ++dia->version;
				}
				break;
		} break;
	}
}

internal void menu_keys(App *app, PlatformInput *input)
{
	Menu *m = &app->menu;
	for(u32 index = 0; index < input->key_count; ++index) {
		u32 sym = input->keys[index].keysym;
		if(sym == XKB_KEY_Escape || sym == XKB_KEY_q) { app->overlay = UI_OVERLAY_NONE; return; }
		s32 step = 0;
		if(sym == XKB_KEY_Down || sym == XKB_KEY_j || sym == XKB_KEY_Tab) step = 1;
		if(sym == XKB_KEY_Up || sym == XKB_KEY_k || sym == XKB_KEY_ISO_Left_Tab) step = -1;
		if(step && m->count) {
			for(u32 tries = 0; tries < m->count; ++tries) {
				m->cursor = (m->cursor + step + (s32)m->count) % (s32)m->count;
				if(m->items[m->cursor].action != MENU_NONE) break;
			}
		}
		if((sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_space || sym == XKB_KEY_l) && m->cursor >= 0 && m->cursor < (s32)m->count) {
			menu_run(app, &m->items[m->cursor]);
			return;
		}
	}
}

internal void menu_draw(App *app, PlatformInput *input, Rect window)
{
	DrawList   *d     = &app->draw;
	FontSystem *fonts = &app->fonts;
	Menu       *m     = &app->menu;
	f32 row = UI_ROW_H, sep = 9.0f, w = 160.0f;
	for(u32 i = 0; i < m->count; ++i) {
		f32 lw = font_measure(fonts, FONT_REGULAR, UI_FONT, str8(m->items[i].label)) + (m->items[i].key[0] ? font_measure(fonts, FONT_MONO, UI_FONT_SMALL, str8(m->items[i].key)) + 30.0f : 0.0f);
		w = Max(w, lw + 52.0f);
	}
	f32 h = 8.0f;
	for(u32 i = 0; i < m->count; ++i) h += m->items[i].label[0] ? row : sep;
	f32  x = Clamp(m->x, window.x0 + 4.0f, window.x1 - w - 4.0f);
	f32  y = (m->y + h > window.y1 - 4.0f) ? Max(m->y - h, window.y0 + 4.0f) : m->y;
	Rect box = {x, y, x + w, y + h};
	m->rect  = box;
	draw_shadow(d, box, 0x00000099u, 4, 14);
	draw_rect(d, box, COLOR_TAB_ACTIVE, 4);
	draw_border(d, box, COLOR_FOCUS_EDGE, 4, 1);
	f32 cy = y + 4.0f;
	b32 clicked_inside = false;
	for(u32 i = 0; i < m->count; ++i) {
		MenuItem *it = &m->items[i];
		if(!it->label[0]) {
			draw_rect(d, Rect{x + 8, cy + sep * 0.5f, x + w - 8, cy + sep * 0.5f + 1}, COLOR_PANEL_EDGE, 0);
			cy += sep;
			continue;
		}
		Rect r   = {x + 4, cy, x + w - 4, cy + row};
		b32  hov = ui_hovered(input, r) && it->action != MENU_NONE;
		if(hov) m->cursor = (s32)i;
		if((s32)i == m->cursor) draw_rect(d, r, COLOR_SELECTED, 3);
		f32 b  = ui_baseline(app, FONT_REGULAR, UI_FONT, cy, row);
		f32 tx = r.x0 + 26.0f;
		if(it->checked) draw_circle(d, r.x0 + 13.0f, cy + row * 0.5f, 3.0f, COLOR_ACCENT);
		if(it->color) {
			Rect sw = {r.x0 + 8.0f, cy + 5.0f, r.x0 + 20.0f, cy + row - 5.0f};
			draw_rect(d, sw, it->color, 2);
			draw_border(d, sw, COLOR_PANEL_EDGE, 2, 1);
			if(it->checked) draw_border(d, rect_shrink(sw, -2.0f), COLOR_ACCENT, 3, 1.5f);
		}
		draw_text(d, fonts, FONT_REGULAR, UI_FONT, tx, b, str8(it->label), it->action == MENU_NONE ? COLOR_TEXT_FAINT : COLOR_TEXT);
		if(it->key[0]) {
			f32 kw = font_measure(fonts, FONT_MONO, UI_FONT_SMALL, str8(it->key));
			draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, r.x1 - kw - 8.0f, ui_baseline(app, FONT_MONO, UI_FONT_SMALL, cy, row), str8(it->key), COLOR_TEXT_FAINT);
		}
		if(hov && ButtonPressed(input->mouse[0]) && !app->overlay_opened) { clicked_inside = true; menu_run(app, it); return; }
		cy += row;
	}
	// a click (either button) outside closes it
	if(!clicked_inside && !app->overlay_opened && (ButtonPressed(input->mouse[0]) || ButtonPressed(input->mouse[1])) && !ui_hovered(input, box)) app->overlay = UI_OVERLAY_NONE;
}

internal const char *n_doc_label(u32 doc_len) { return doc_len ? "Edit documentation" : "Add documentation"; }

internal void view_activate(App *app, View *view, Row *row)
{
	app->activating_card = (view == &app->card_view);
	Diagram *dia = app->diagram;
	switch(row->kind) {
		case ROW_NODE: {
			diagram_clear_selection(dia);
			dia->nodes[row->a].selected = true;
			app->active_node            = (s32)row->a;
			app->active_edge            = -1;
			app->pan_to_active          = true;
		} break;
		case ROW_EDGE: {
			diagram_clear_selection(dia);
			dia->edges[row->a].selected = true;
			app->active_edge            = (s32)row->a;
			app->active_node            = -1;
		} break;
		case ROW_LAYER: {
			dia->tags[row->a].hidden = !dia->tags[row->a].hidden;
		} break;
		case ROW_PALETTE_SHAPE: {
			View *cv = find_canvas_view(app);
			canvas_add_shape_at(app, cv ? cv->cam_x : 200.0f, cv ? cv->cam_y : 200.0f, row->a, "");
		} break;
		case ROW_PALETTE_KIND: {
			View *cv = find_canvas_view(app);
			f32 wx = cv ? cv->cam_x : 200.0f;
			f32 wy = cv ? cv->cam_y : 200.0f;
			diagram_push_undo(dia);
			s32 idx = diagram_add_node(dia, (NodeKind)row->a, node_kind_name(row->a), wx - 110.0f, wy - 40.0f);
			app->add_kind = row->a;
			if(idx >= 0) {
				if(row->a == NODE_ENTITY) {
					s32 s = diagram_add_section(dia, idx, "attributes");
					diagram_add_member(dia, s, 0, "id", "int", "PK");
				} else if(row->a == NODE_STRUCT || row->a == NODE_CLASS) {
					s32 s = diagram_add_section(dia, idx, "fields");
					diagram_add_member(dia, s, '+', "id", "u64", "");
				} else if(row->a == NODE_INTERFACE) {
					s32 s = diagram_add_section(dia, idx, "methods");
					diagram_add_member(dia, s, '+', "execute()", "void", "pure");
				} else if(row->a == NODE_ENUM) {
					s32 s = diagram_add_section(dia, idx, "variants");
					diagram_add_member(dia, s, 0, "None", "", "");
				}
				diagram_clear_selection(dia);
				dia->nodes[idx].selected = true;
				app->active_node         = idx;
				app->active_edge         = -1;
				app_message(app, "added %s", node_kind_name(row->a));
			}
		} break;
		case ROW_PALETTE_TPL: {
			const DiagramTemplate *t = diagram_template_info(row->a);
			diagram_push_undo(dia);
			diagram_load_template(dia, t->name);
			app->active_node = -1;
			app->active_edge = -1;
			for(u32 i = 0; i < UI_MAX_VIEWS; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
			app_message(app, "loaded template: %s (%u nodes, %u edges)", t->name, dia->live_nodes, dia->live_edges);
		} break;
		case ROW_VIEW_TYPE:
			layout_open(&app->layout, (ViewKind)row->a, row->b);
			break;
		case ROW_DOC_FIELD:
		case ROW_DOC_LINE: {
			u32 kind; s32 index;
			docs_target(app, &kind, &index);
			if(row->kind == ROW_DOC_FIELD && row->a == DOC_FIELD_LINK) start_edit(app, EDIT_NODE_LINK, index, dia->nodes[index].link);
			else if(row->kind == ROW_DOC_FIELD && row->a == DOC_FIELD_URL) app_open_link(app, index, true);
			else if(row->kind == ROW_DOC_FIELD && row->a == DOC_FIELD_REPO) start_edit(app, EDIT_DIAGRAM_REPO, 0, dia->repo);
			else doc_edit_open(app, (DocTargetKind)kind, index);
		} break;
		case ROW_SECTION:
			if(view->kind == VIEW_INSPECTOR) {
				start_edit(app, EDIT_SECTION_TITLE, (s32)row->a, dia->sections[row->a].title);
			}
			break;
		case ROW_MEMBER: {
			NodeMember *m = &dia->members[row->a];
			char buf[160];
			snprintf(buf, sizeof(buf), "%s%s%s%s%s%s%s",
			         m->visibility ? (char[3]){m->visibility, ' ', 0} : "",
			         m->name,
			         m->type[0] ? " : " : "", m->type,
			         m->badge[0] ? " [" : "", m->badge, m->badge[0] ? "]" : "");
			start_edit(app, EDIT_MEMBER_LINE, (s32)row->a, buf);
		} break;
		case ROW_INSP_FIELD: {
			switch(row->a) {
				case INSP_TITLE:       start_edit(app, EDIT_DIAGRAM_TITLE, 0, dia->title); break;
				case INSP_N_NAME:      start_edit(app, EDIT_NODE_NAME, (s32)row->b, dia->nodes[row->b].name); break;
				case INSP_N_STEREO:    start_edit(app, EDIT_NODE_STEREO, (s32)row->b, dia->nodes[row->b].stereotype); break;
				case INSP_N_TAG:       start_edit(app, EDIT_NODE_TAG, (s32)row->b, dia->nodes[row->b].tag); break;
				case INSP_N_NOTE:      start_edit(app, EDIT_NODE_NOTE, (s32)row->b, dia->nodes[row->b].note); break;
				case INSP_N_COLOR: menu_open_color(app, INSP_N_COLOR, (s32)row->b, dia->nodes[row->b].color); break;
				case INSP_N_ADD_SECTION: {
					diagram_push_undo(dia);
					s32 s = diagram_add_section(dia, (s32)row->b, "fields");
					if(s >= 0) start_edit(app, EDIT_SECTION_TITLE, s, "fields");
				} break;
				case INSP_E_LABEL:     start_edit(app, EDIT_EDGE_LABEL, (s32)row->b, dia->edges[row->b].label); break;
				case INSP_N_FILL: case INSP_N_TEXT_COLOR:
					menu_open_color(app, row->a, (s32)row->b, row->a == INSP_N_FILL ? dia->nodes[row->b].fill : dia->nodes[row->b].text_color);
					break;
				case INSP_N_FONT: case INSP_N_STROKE: case INSP_N_RADIUS: {
					DiagramNode *n = &dia->nodes[row->b];
					f32  v = row->a == INSP_N_FONT ? n->font_size : (row->a == INSP_N_STROKE ? n->border_width : n->radius);
					char num[32] = {};
					if(v > 0.0f) snprintf(num, sizeof(num), "%g", v);
					start_edit(app, row->a == INSP_N_FONT ? EDIT_NODE_FONT : (row->a == INSP_N_STROKE ? EDIT_NODE_STROKE : EDIT_NODE_RADIUS), (s32)row->b, num);
				} break;
				case INSP_E_WIDTH: {
					char num[32] = {};
					if(dia->edges[row->b].width > 0.0f) snprintf(num, sizeof(num), "%g", dia->edges[row->b].width);
					start_edit(app, EDIT_EDGE_WIDTH, (s32)row->b, num);
				} break;
				case INSP_N_LINK:      start_edit(app, EDIT_NODE_LINK, (s32)row->b, dia->nodes[row->b].link); break;
				case INSP_N_REPO: {
					char cur[256];
					DiagramNode *rn = &dia->nodes[row->b];
					snprintf(cur, sizeof(cur), "%s%s%s", rn->repo, rn->repo_ref[0] ? " " : "", rn->repo_ref);
					start_edit(app, EDIT_NODE_REPO, (s32)row->b, cur);
				} break;
				case INSP_N_DOC:       doc_edit_open(app, DOC_TARGET_NODE, (s32)row->b); break;
				case INSP_E_DOC:       doc_edit_open(app, DOC_TARGET_EDGE, (s32)row->b); break;
				case INSP_DOC:         doc_edit_open(app, DOC_TARGET_DIAGRAM, -1); break;
				case INSP_REPO:        start_edit(app, EDIT_DIAGRAM_REPO, 0, dia->repo); break;
				case INSP_REF:         start_edit(app, EDIT_DIAGRAM_REF, 0, dia->repo_ref); break;
				case INSP_ROOT:        start_edit(app, EDIT_DIAGRAM_ROOT, 0, dia->repo_root); break;
				case INSP_E_BENDS:
					if(dia->edges[row->b].waypoint_count) {
						diagram_push_undo(dia);
						dia->edges[row->b].waypoint_count = 0;
						++dia->version;
						app_message(app, "bends cleared");
					}
					break;
				case INSP_E_SRC_MULT:  start_edit(app, EDIT_EDGE_SRC_MULT, (s32)row->b, dia->edges[row->b].src_mult); break;
				case INSP_E_DST_MULT:  start_edit(app, EDIT_EDGE_DST_MULT, (s32)row->b, dia->edges[row->b].dst_mult); break;
				case INSP_E_TAG:       start_edit(app, EDIT_EDGE_TAG, (s32)row->b, dia->edges[row->b].tag); break;
				case INSP_E_COLOR: menu_open_color(app, INSP_E_COLOR, (s32)row->b, dia->edges[row->b].color); break;
				default:
					// NOTE: a choice field opens its pick list, a toggle flips
					if(insp_field_is_choice(row->a)) menu_open_choice(app, row->a, row->a == INSP_ROUTING ? 0 : (s32)row->b);
					else view_adjust(app, view, row, 1);
					break;
			}
		} break;
		case ROW_SETTING: {
			SettingDesc *desc = settings_desc(row->a);
			if(desc->kind == SETTING_KIND_ACTION) {
				if(desc->action == SETTING_ACTION_RESET_LAYOUT) ui_layout_default(&app->layout);
				if(desc->action == SETTING_ACTION_RESET_SETTINGS) { settings_default(&app->settings); app_apply_settings(app); }
				if(desc->action == SETTING_ACTION_RESET_COLORS) settings_apply_scheme(&app->settings, app->settings.scheme < UI_SCHEME_CUSTOM ? app->settings.scheme : UI_SCHEME_MONO_DARK);
			} else if(desc->kind == SETTING_KIND_BOOL || desc->kind == SETTING_KIND_ENUM || desc->kind == SETTING_KIND_CHOICE || desc->kind == SETTING_KIND_FONT) {
				settings_adjust(&app->settings, desc, 1);
				app_apply_settings(app);
			} else if(desc->kind == SETTING_KIND_F32 || desc->kind == SETTING_KIND_U32 || desc->kind == SETTING_KIND_COLOR) {
				ScratchArena sc = ScratchGet();
				String8 val = settings_format(sc.arena, &app->settings, desc);
				char buf[64];
				snprintf(buf, sizeof(buf), Str8Fmt, Str8Arg(val));
				scratch_end(&sc);
				start_edit(app, EDIT_SETTING, (s32)row->a, buf);
			}
		} break;
	}
}

//- floating inspector
// NOTE: a small card next to the selection on the canvas, so editing a node doesn't send your eyes
// (and the keyboard focus) to the other side of the window. it is the Inspector itself: same rows,
// cells, activate and adjust, minus the fields that only make sense in the full panel. edits run
// inline in the row. zero allocations: rows live on the scratch arena for the frame.

#define CARD_WIDTH    296.0f
#define CARD_MAX_ROWS 12
#define CARD_GAP      14.0f

internal View *focused_view(App *app);

internal b32 card_keeps_field(u32 field)
{
	switch(field) {
		case INSP_N_BORDER: case INSP_N_POS: case INSP_N_COLLAPSED: case INSP_N_PINNED:
		case INSP_E_SRC: case INSP_E_DST: case INSP_E_SRC_PORT: case INSP_E_DST_PORT:
		case INSP_N_TEXT_COLOR: case INSP_N_ALIGN: case INSP_N_STROKE: case INSP_N_RADIUS: case INSP_E_WIDTH:
			return false;
	}
	return true;
}

internal b32 card_field_is_choice(u32 field)
{
	return field == INSP_N_KIND || field == INSP_E_KIND || field == INSP_E_ROUTING || field == INSP_N_SHAPE ||
	       field == INSP_N_ALIGN || field == INSP_E_SRC_HEAD || field == INSP_E_DST_HEAD || field == INSP_E_LINE;
}

internal u32 card_rows(App *app, Row *out, u32 max)
{
	u32 count = view_rows(app, &app->card_view, out, max);
	u32 kept  = 0;
	for(u32 index = 0; index < count; ++index) {
		if(out[index].kind == ROW_INSP_FIELD && !card_keeps_field(out[index].a)) continue;
		out[kept++] = out[index];
	}
	return kept;
}

internal u32 card_target_of(App *app)
{
	Diagram *dia = app->diagram;
	if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive) return (u32)app->active_node + 1;
	if(app->active_edge >= 0 && app->active_edge < (s32)dia->edge_count && dia->edges[app->active_edge].alive) return ((u32)app->active_edge + 1) | CARD_EDGE_BIT;
	return 0;
}

// NOTE: which row the running inline edit belongs to
internal b32 card_row_is_edit(App *app, Row *row)
{
	s32 index = app->edit_index;
	u32 field = 0;
	switch(app->edit_kind) {
		case EDIT_MEMBER_LINE:   return row->kind == ROW_MEMBER  && (s32)row->a == index;
		case EDIT_SECTION_TITLE: return row->kind == ROW_SECTION && (s32)row->a == index;
		case EDIT_NODE_NAME:     field = INSP_N_NAME;     break;
		case EDIT_NODE_STEREO:   field = INSP_N_STEREO;   break;
		case EDIT_NODE_TAG:      field = INSP_N_TAG;      break;
		case EDIT_NODE_NOTE:     field = INSP_N_NOTE;     break;
		case EDIT_NODE_COLOR:    field = INSP_N_COLOR;    break;
		case EDIT_EDGE_LABEL:    field = INSP_E_LABEL;    break;
		case EDIT_EDGE_SRC_MULT: field = INSP_E_SRC_MULT; break;
		case EDIT_EDGE_DST_MULT: field = INSP_E_DST_MULT; break;
		case EDIT_EDGE_TAG:      field = INSP_E_TAG;      break;
		case EDIT_EDGE_COLOR:    field = INSP_E_COLOR;    break;
		case EDIT_NODE_FILL:     field = INSP_N_FILL;     break;
		case EDIT_NODE_FONT:     field = INSP_N_FONT;     break;
		default: return false;
	}
	return row->kind == ROW_INSP_FIELD && row->a == field && (s32)row->b == index;
}

// NOTE: where the card goes on this canvas, or false when it doesn't show. draw_canvas calls it twice:
// before its mouse handling, so clicks on the card never reach the diagram underneath, and again after
// it, so the card follows this frame's selection, drag and snap. the app only redraws on input, a
// stale decision would stick until the next mouse move. pure apart from the target reset.
internal b32 card_place(App *app, PlatformInput *input, s32 view_index, View *view, Rect rect)
{
	Diagram *dia = app->diagram;

	// one card, on the focused canvas, else the first one
	View *home = focused_view(app);
	if(!home || home->kind != VIEW_CANVAS) home = find_canvas_view(app);
	if(home != view) return false;

	u32 target = card_target_of(app);
	if(target != app->card_target) {
		app->card_target       = target;
		app->card_dismissed    = 0;
		app->card_focused      = false;
		app->card_view.kind    = VIEW_INSPECTOR;
		app->card_view.cursor  = 0;
		app->card_view.scroll  = ScrollList{};
		app->card_moved        = false;
	}

	// NOTE: pressing a node already starts a node drag; get out of the way only once it really moves.
	// panning keeps the card, it follows the anchor
	b32 moved    = fabsf(input->mouse_x - app->canvas_press_x) > 3.0f || fabsf(input->mouse_y - app->canvas_press_y) > 3.0f;
	b32 dragging = app->canvas_drag != CANVAS_DRAG_NONE && app->canvas_drag != CANVAS_DRAG_PAN &&
	               app->canvas_drag_view == view_index && moved;
	// NOTE: one window at a time: a right click selects and opens its menu, a double click selects
	// and opens the rename box, a doc marker selects and opens the doc editor. the card waits until
	// that closes, it only stays up for its own inline edit
	b32 other    = app->overlay != UI_OVERLAY_NONE && !(app->overlay == UI_OVERLAY_EDIT && app->edit_inline) && !(app->overlay == UI_OVERLAY_MENU && app->menu.from_card);
	b32 show     = ui_theme.floating_inspector && target && app->card_dismissed != target && !dragging && !other &&
	               rect_w(rect) >= 360.0f && rect_h(rect) >= 200.0f;

	//- anchor: the node's screen box, or the edge's label point
	Rect anchor = {};
	if(show && !(target & CARD_EDGE_BIT)) {
		s32 node = (s32)target - 1;
		DiagramNode *n = &dia->nodes[node];
		Vec2f a = canvas_w2s(view, rect, n->x, n->y);
		Vec2f b = canvas_w2s(view, rect, n->x + n->w, n->y + n->h);
		anchor  = Rect{a.x, a.y, b.x, b.y};
		if(diagram_node_hidden(dia, node) || diagram_selected_node_count(dia) > 1) show = false;
	} else if(show) {
		s32 edge = (s32)(target & ~CARD_EDGE_BIT) - 1;
		EdgePath path;
		if(diagram_edge_hidden(dia, edge) || !diagram_edge_route(dia, edge, &path)) show = false;
		else {
			Vec2f p = canvas_w2s(view, rect, path.label_pos.x, path.label_pos.y);
			anchor  = Rect{p.x - 4.0f, p.y - 4.0f, p.x + 4.0f, p.y + 4.0f};
		}
	}
	if(show && (anchor.x1 < rect.x0 || anchor.x0 > rect.x1 || anchor.y1 < rect.y0 || anchor.y0 > rect.y1)) show = false;
	if(!show) {
		app->card_focused = false;
		return false;
	}

	ScratchArena scratch = ScratchGet();
	Row *rows  = PushArray(scratch.arena, Row, UI_MAX_ROWS);
	u32  count = card_rows(app, rows, UI_MAX_ROWS);
	scratch_end(&scratch);

	f32 head = UI_ROW_H + 6.0f;
	f32 foot = UI_FONT_SMALL + 12.0f;
	f32 w    = Min(CARD_WIDTH, rect_w(rect) - 16.0f);
	f32 h    = Min(head + (f32)Min(count, (u32)CARD_MAX_ROWS) * UI_ROW_H + foot, rect_h(rect) - 44.0f);

	// NOTE: right, left, below or above the anchor: wherever it covers the least of the other nodes
	// (ties: right). dragged by its header it stays where it was put, relative to the anchor
	f32 x = 0.0f, y = 0.0f;
	if(app->card_moved) {
		x = anchor.x1 + app->card_off_x;
		y = anchor.y0 + app->card_off_y;
	} else {
		Vec2f cands[4] = {
			{anchor.x1 + CARD_GAP, anchor.y0}, {anchor.x0 - CARD_GAP - w, anchor.y0},
			{anchor.x0, anchor.y1 + CARD_GAP}, {anchor.x0, anchor.y0 - CARD_GAP - h},
		};
		f32 best = 1e30f;
		for(u32 c = 0; c < 4; ++c) {
			f32  cx = Clamp(cands[c].x, rect.x0 + 8.0f, rect.x1 - 8.0f - w);
			f32  cy = Clamp(cands[c].y, rect.y0 + 36.0f, rect.y1 - 8.0f - h);
			Rect cr = {cx, cy, cx + w, cy + h};
			// covering the anchor itself is the worst, then every other node it hides
			Rect on = rect_intersect(cr, anchor);
			f32  cost = rect_w(on) * rect_h(on) * 8.0f + (f32)c * 50.0f;
			if(ui_theme.show_toolbar && rect_h(rect) >= 300.0f) { Rect tb = rect_intersect(cr, toolbar_rect(rect)); cost += rect_w(tb) * rect_h(tb) * 8.0f; }
			for(u32 i = 0; i < dia->node_count; ++i) {
				DiagramNode *n = &dia->nodes[i];
				if(!n->alive || n->kind == NODE_MODULE || n->kind == NODE_POINT || (s32)i == (s32)target - 1 || diagram_node_hidden(dia, (s32)i)) continue;
				Vec2f a = canvas_w2s(view, rect, n->x, n->y), b = canvas_w2s(view, rect, n->x + n->w, n->y + n->h);
				Rect hit = rect_intersect(cr, Rect{a.x, a.y, b.x, b.y});
				cost += rect_w(hit) * rect_h(hit);
			}
			if(cost < best) { best = cost; x = cx; y = cy; }
		}
	}
	x = Clamp(x, rect.x0 + 8.0f, rect.x1 - 8.0f - w);
	y = Clamp(y, rect.y0 + 36.0f, rect.y1 - 8.0f - h);
	app->card_anchor_x = anchor.x1;
	app->card_anchor_y = anchor.y0;

	app->card_rect = Rect{x, y, x + w, y + h};
	return true;
}

internal f32 input_draw(App *app, FontKind font, f32 size, Rect field, f32 x, f32 base, u32 color);

internal void card_draw_input(App *app, Rect field)
{
	DrawList *d = &app->draw;
	draw_rect(d, field, COLOR_BG, 0);
	draw_border(d, field, COLOR_ACCENT, 0, 1);
	f32 caret = input_draw(app, FONT_MONO, UI_FONT, rect_shrink(field, 1), field.x0 + 6.0f, ui_baseline(app, FONT_MONO, UI_FONT, field.y0, rect_h(field)), COLOR_TEXT);
	draw_clip_push(d, rect_shrink(field, 1));
	draw_rect(d, Rect{caret, field.y0 + 4.0f, caret + 1.5f, field.y1 - 4.0f}, COLOR_ACCENT, 0);
	draw_clip_pop(d);
	app->edit_drawn = true;
}

internal HoverRef row_hover_ref(App *app, Row *row, DslMarks *marks, u64 *line_start);
internal b32      hover_links_row(App *app, Row *row, HoverRef r, b32 whole);

internal void card_draw(App *app, PlatformInput *input, s32 panel, Rect canvas, b32 owns_mouse)
{
	DrawList    *d       = &app->draw;
	FontSystem  *fonts   = &app->fonts;
	Diagram     *dia     = app->diagram;
	View        *cv      = &app->card_view;
	Rect         box     = app->card_rect;
	b32          editing = (app->overlay == UI_OVERLAY_EDIT && app->edit_inline);
	// NOTE: clicks only count when the card was under the mouse before the canvas handled it, else a
	// click that just selected a node could land on that node's freshly placed card too
	b32          live    = (app->overlay == UI_OVERLAY_NONE) && owns_mouse;
	ScratchArena scratch = ScratchGet();

	Row *rows  = PushArray(scratch.arena, Row, UI_MAX_ROWS);
	u32  count = card_rows(app, rows, UI_MAX_ROWS);
	cv->row_count = count;
	cv->cursor    = count ? Clamp(cv->cursor, 0, (s32)count - 1) : 0;

	f32  row_h = UI_ROW_H;
	f32  pad   = 10.0f;
	Rect head  = {box.x0, box.y0, box.x1, box.y0 + row_h + 6.0f};
	Rect foot  = {box.x0, box.y1 - (UI_FONT_SMALL + 12.0f), box.x1, box.y1};
	Rect body  = {box.x0, head.y1, box.x1, foot.y0};
	f32  lx    = body.x0 + pad;                     // label column
	f32  vx    = body.x0 + rect_w(body) * 0.38f;    // value column
	f32  rx    = body.x1 - pad;                     // right edge of the content
	b32  over  = owns_mouse && ui_hovered(input, box);

	draw_shadow(d, box, 0x00000099u, 0, 18);
	draw_rect(d, box, COLOR_PANEL, 0);

	//- header: what this is, and a close button
	{
		draw_rect(d, head, COLOR_HEADER, 0);
		String8 title = {};
		if(app->card_target & CARD_EDGE_BIT) {
			DiagramEdge *e = &dia->edges[(app->card_target & ~CARD_EDGE_BIT) - 1];
			title = ui_format(scratch.arena, "%s  %s  %s", dia->nodes[e->src].name, edge_kind_symbol(e->kind), dia->nodes[e->dst].name);
		} else {
			DiagramNode *n = &dia->nodes[app->card_target - 1];
			title = (n->parent >= 0) ? ui_format(scratch.arena, "%s  in %s", node_kind_badge(n->kind), dia->nodes[n->parent].name)
			                         : str8((char *)node_kind_badge(n->kind));
		}
		Rect close = {head.x1 - rect_h(head), head.y0, head.x1, head.y1};
		b32  hot   = live && ui_hovered(input, close);
		// NOTE: drag the header to move the card out of the way
		Rect grip = {head.x0, head.y0, close.x0, head.y1};
		if(live && ui_hovered(input, grip)) {
			app->canvas_cursor = PLATFORM_CURSOR_MOVE;
			if(ButtonPressed(input->mouse[0])) { app->card_dragging = true; app->card_grab_x = input->mouse_x - box.x0; app->card_grab_y = input->mouse_y - box.y0; }
		}
		if(app->card_dragging) {
			if(input->mouse[0].ended_down) {
				app->card_moved = true;
				app->card_off_x = input->mouse_x - app->card_grab_x - app->card_anchor_x;
				app->card_off_y = input->mouse_y - app->card_grab_y - app->card_anchor_y;
				app->canvas_cursor = PLATFORM_CURSOR_GRABBING;
				app->animating = true;
			} else {
				app->card_dragging = false;
			}
		}
		if(hot) {
			draw_rect(d, close, COLOR_HOVER, 0);
			app->canvas_cursor = PLATFORM_CURSOR_POINTER;
			if(ButtonPressed(input->mouse[0])) {
				app->card_dismissed = app->card_target;
				app->card_focused   = false;
			}
		}
		f32 base = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, head.y0, rect_h(head));
		draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, lx, base, close.x0 - lx - 4.0f, title, COLOR_TEXT_DIM);
		f32 cx = (close.x0 + close.x1) * 0.5f, cy = (close.y0 + close.y1) * 0.5f;
		draw_line(d, cx - 4.0f, cy - 4.0f, cx + 4.0f, cy + 4.0f, 1.2f, hot ? COLOR_TEXT : COLOR_TEXT_DIM);
		draw_line(d, cx - 4.0f, cy + 4.0f, cx + 4.0f, cy - 4.0f, 1.2f, hot ? COLOR_TEXT : COLOR_TEXT_DIM);
		draw_rect(d, Rect{head.x0, head.y1 - 1, head.x1, head.y1}, COLOR_PANEL_EDGE, 0);
	}

	//- rows
	f32 view_h = Max(rect_h(body), 1.0f);
	cv->visible_rows = (u32)Max(floorf(view_h / row_h), 1.0f);
	if(over && !app->scroll_capture && input->scroll_y != 0.0f) cv->scroll.target += input->scroll_y * row_h * (f32)ui_theme.scroll_lines;

	// follow the row being edited (a member just added with 'a' sits at the end of its section)
	if(editing) {
		for(u32 index = 0; index < count; ++index) {
			if(!card_row_is_edit(app, &rows[index])) continue;
			if((s32)index != cv->cursor) {
				cv->cursor = (s32)index;
				f32 y = (f32)index * row_h;
				if(y < cv->scroll.target) cv->scroll.target = y;
				if(y + row_h > cv->scroll.target + view_h) cv->scroll.target = y + row_h - view_h;
				cv->scroll.offset = cv->scroll.target; // jump, the field has to be on screen this frame
			}
			break;
		}
	}
	scroll_update(&cv->scroll, (f32)count * row_h, view_h, app->dt, &app->animating);

	u32  first      = (u32)Max(floorf(cv->scroll.offset / row_h), 0.0f);
	u32  last       = Min(count, first + cv->visible_rows + 2);
	Rect edit_field = {};
	Cells cells;

	draw_clip_push(d, body);
	for(u32 index = first; index < last; ++index) {
		Row *row  = &rows[index];
		f32  y    = body.y0 + (f32)index * row_h - cv->scroll.offset;
		Rect r    = {body.x0, y, body.x1, y + row_h};
		b32  hov  = live && over && ui_hovered(input, rect_intersect(r, body));
		b32  sel  = app->card_focused && (s32)index == cv->cursor;
		b32  edit = editing && card_row_is_edit(app, row);
		f32  base = ui_baseline(app, FONT_REGULAR, UI_FONT, y, row_h);
		f32  mono = ui_baseline(app, FONT_MONO, UI_FONT, y, row_h);
		Rect hit  = {};  // the row's small button: + on a section, x on a member
		s32  dir  = 0;   // choice fields: which arrow the mouse is on

		view_cells(app, cv, row, &cells, scratch.arena);
		HoverRef ref    = row_hover_ref(app, row, NULL, NULL);
		b32      linked = hover_links_row(app, row, ref, false);
		if(hov && ref.kind != HOVER_NONE) hover_set(app, ref.kind, ref.index, ref.node);
		if(sel) { app->anchor_x = vx; app->anchor_y = r.y1; }
		if(hov && ButtonPressed(input->mouse[0])) { app->anchor_x = vx; app->anchor_y = r.y1; }
		if(sel)                draw_rect(d, r, COLOR_SELECTED, 0);
		else if(hov || linked) draw_rect(d, r, COLOR_HOVER, 0);
		if(linked) draw_rect(d, Rect{r.x0, r.y0, r.x0 + 2.0f, r.y1}, COLOR_ACCENT, 0);

		switch(row->kind) {
			case ROW_INSP_FIELD: {
				b32 action = (row->a == INSP_N_ADD_SECTION);
				draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT, lx, base, (action ? rx : vx - 8.0f) - lx, cells.text[0], action ? COLOR_TEXT_FAINT : COLOR_TEXT_DIM);
				if(action) break;
				if(edit) {
					edit_field = Rect{vx - 6.0f, y + 2.0f, rx + 4.0f, y + row_h - 2.0f};
				} else if(card_field_is_choice(row->a)) {
					// < value >: the arrows step back and forth, the value steps forward
					u32 arrow = (hov || sel) ? COLOR_TEXT : COLOR_TEXT_FAINT;
					draw_text(d, fonts, FONT_MONO, UI_FONT, vx, mono, str8("<"), arrow);
					draw_text(d, fonts, FONT_MONO, UI_FONT, rx - 8.0f, mono, str8(">"), arrow);
					draw_text_fit(d, fonts, FONT_MONO, UI_FONT, vx + 16.0f, mono, rx - vx - 28.0f, cells.text[1], COLOR_TEXT);
					if(hov) dir = (input->mouse_x >= vx - 4.0f && input->mouse_x < vx + 14.0f) ? -1 : ((input->mouse_x >= rx - 14.0f) ? 1 : 0);
				} else {
					f32 x = vx;
					if(cells.has_swatch) {
						f32  side = Min(row_h - 10.0f, 12.0f);
						Rect sw   = {x, y + (row_h - side) * 0.5f, x + side, y + (row_h + side) * 0.5f};
						draw_rect(d, sw, cells.swatch, 0);
						draw_border(d, sw, COLOR_PANEL_EDGE, 0, 1);
						x += side + 7.0f;
					}
					b32 empty = cells.text[1].size == 0;
					draw_text_fit(d, fonts, FONT_MONO, UI_FONT, x, mono, rx - x, empty ? str8("-") : cells.text[1], empty ? COLOR_TEXT_FAINT : COLOR_TEXT);
				}
			} break;

			case ROW_SECTION: {
				NodeSection *s = &dia->sections[row->a];
				draw_text(d, fonts, FONT_MONO, UI_FONT, lx, mono, str8(s->collapsed ? "+" : "-"), COLOR_TEXT_DIM);
				if(edit) {
					edit_field = Rect{lx + 14.0f, y + 2.0f, rx + 4.0f, y + row_h - 2.0f};
					break;
				}
				draw_text_fit(d, fonts, FONT_SEMIBOLD, UI_FONT_SMALL, lx + 16.0f, ui_baseline(app, FONT_SEMIBOLD, UI_FONT_SMALL, y, row_h), vx - lx - 20.0f, str8(s->title), COLOR_TEXT_DIM);
				if(hov || sel) {
					hit = Rect{rx - row_h + 6.0f, y, rx + 6.0f, y + row_h};
					b32 on = hov && ui_hovered(input, hit);
					if(on) draw_rect(d, hit, COLOR_HOVER, 0);
					f32 cx = (hit.x0 + hit.x1) * 0.5f, cy = y + row_h * 0.5f;
					draw_line(d, cx - 4.0f, cy, cx + 4.0f, cy, 1.2f, on ? COLOR_ACCENT : COLOR_TEXT_DIM);
					draw_line(d, cx, cy - 4.0f, cx, cy + 4.0f, 1.2f, on ? COLOR_ACCENT : COLOR_TEXT_DIM);
					draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, vx, mono, hit.x0 - vx - 4.0f, str8("a: add"), COLOR_TEXT_FAINT);
				} else {
					draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, vx, mono, rx - vx, cells.text[1], COLOR_TEXT_FAINT);
				}
			} break;

			case ROW_MEMBER: {
				f32 nx = lx + 16.0f;
				if(edit) {
					edit_field = Rect{nx - 6.0f, y + 2.0f, rx + 4.0f, y + row_h - 2.0f};
					break;
				}
				f32 right = rx;
				if(hov || sel) {
					hit = Rect{rx - row_h + 6.0f, y, rx + 6.0f, y + row_h};
					b32 on = hov && ui_hovered(input, hit);
					if(on) draw_rect(d, hit, COLOR_HOVER, 0);
					f32 cx = (hit.x0 + hit.x1) * 0.5f, cy = y + row_h * 0.5f;
					draw_line(d, cx - 3.5f, cy - 3.5f, cx + 3.5f, cy + 3.5f, 1.2f, on ? COLOR_TEXT : COLOR_TEXT_FAINT);
					draw_line(d, cx - 3.5f, cy + 3.5f, cx + 3.5f, cy - 3.5f, 1.2f, on ? COLOR_TEXT : COLOR_TEXT_FAINT);
					right = hit.x0 - 4.0f;
				} else if(cells.text[2].size) {
					f32 bw = Min(font_measure(fonts, FONT_MONO, UI_FONT_SMALL, cells.text[2]) + 8.0f, (rx - vx) * 0.5f);
					Rect pill = {rx - bw, y + 5.0f, rx, y + row_h - 5.0f};
					draw_rect(d, pill, COLOR_TAB, 0);
					draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, pill.x0 + 4.0f, ui_baseline(app, FONT_MONO, UI_FONT_SMALL, y, row_h), bw - 8.0f, cells.text[2], COLOR_TEXT_DIM);
					right = pill.x0 - 6.0f;
				}
				// NOTE: members flow like on the node (name, then its type), they don't use the columns
				f32 name_w = font_measure(fonts, FONT_MONO, UI_FONT, cells.text[0]);
				f32 type_w = font_measure(fonts, FONT_MONO, UI_FONT, cells.text[1]);
				f32 room   = right - nx;
				f32 fit_n  = (name_w + 10.0f + type_w <= room) ? name_w : Max(room * 0.62f, room - 10.0f - type_w);
				f32 tx     = nx + draw_text_fit(d, fonts, FONT_MONO, UI_FONT, nx, mono, fit_n, cells.text[0], COLOR_TEXT) + 10.0f;
				if(tx < right) draw_text_fit(d, fonts, FONT_MONO, UI_FONT, tx, mono, right - tx, cells.text[1], COLOR_TEXT_DIM);
			} break;
		}

		if(hov) app->canvas_cursor = PLATFORM_CURSOR_POINTER;

		//- mouse: one click does the obvious thing, no double clicks needed
		if(hov && ButtonPressed(input->mouse[0])) {
			app->layout.focused = panel;
			app->card_focused   = true;
			cv->cursor          = (s32)index;
			b32 on_hit = hit.x1 > hit.x0 && ui_hovered(input, hit);
			if(row->kind == ROW_SECTION) {
				NodeSection *s = &dia->sections[row->a];
				if(on_hit) {
					diagram_push_undo(dia);
					s32 m = diagram_add_member(dia, (s32)row->a, '+', "new_field", "u32", "");
					if(m >= 0) start_edit(app, EDIT_MEMBER_LINE, m, "+ new_field : u32");
				} else if(input->mouse_x < lx + 14.0f) {
					s->collapsed = !s->collapsed;
					diagram_measure_node(dia, s->node);
					++dia->version;
				} else {
					view_activate(app, cv, row);
				}
			} else if(row->kind == ROW_MEMBER && on_hit) {
				diagram_push_undo(dia);
				diagram_delete_member(dia, (s32)row->a);
				app_message(app, "deleted member  (u to undo)");
			} else if(dir) {
				view_adjust(app, cv, row, dir);
			} else {
				view_activate(app, cv, row);
			}
		}
	}

	//- the inline edit field, drawn last so it sits on top of its row
	if(edit_field.x1 > edit_field.x0) {
		card_draw_input(app, edit_field);
		// a click anywhere else keeps the text, like leaving a field in any property editor
		if(ButtonPressed(input->mouse[0]) && !ui_hovered(input, edit_field)) {
			app->overlay = UI_OVERLAY_NONE;
			edit_accept(app);
		}
	}
	draw_clip_pop(d);

	f32 content = (f32)count * row_h;
	if(content > view_h + 0.5f) {
		f32 thumb_h = Max(view_h * view_h / content, 16.0f);
		f32 thumb_y = body.y0 + (view_h - thumb_h) * (cv->scroll.offset / (content - view_h));
		draw_rect(d, Rect{body.x1 - 4, thumb_y, body.x1 - 1, thumb_y + thumb_h}, COLOR_TRACK, 0);
	}

	//- footer: the keys that work right now
	{
		const char *hint = "enter: edit here   I: hide";
		if(editing)                hint = "enter: save   esc: cancel";
		else if(app->card_focused) hint = "j/k  h/l: change  enter: edit  a: add  esc";
		draw_rect(d, Rect{foot.x0, foot.y0, foot.x1, foot.y0 + 1}, COLOR_PANEL_EDGE, 0);
		draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, lx, ui_baseline(app, FONT_MONO, UI_FONT_SMALL, foot.y0, rect_h(foot)), rx - lx, str8((char *)hint), COLOR_TEXT_FAINT);
	}

	draw_border(d, box, app->card_focused ? COLOR_FOCUS_EDGE : COLOR_PANEL_EDGE, 0, 1);
	scratch_end(&scratch);
}

//- watch-style table rendering (reorderable / resizable / hideable columns, identical to mp3_player)

typedef struct TableColumns TableColumns;
struct TableColumns {
	u32 logical[UI_MAX_COLUMNS];
	f32 x[UI_MAX_COLUMNS];
	f32 w[UI_MAX_COLUMNS];
	u32 count;
};

internal void table_columns_compute(View *view, Column *columns, u32 total, Rect rect, TableColumns *out)
{
	if(view->column_count != total) {
		view->column_count  = total;
		view->column_hidden = 0;
		for(u32 c = 0; c < total; ++c) {
			view->column_order[c]  = (u8)c;
			view->column_weight[c] = columns[c].width;
		}
	}
	f32 sum = 0;
	out->count = 0;
	for(u32 pos = 0; pos < total; ++pos) {
		u32 c = view->column_order[pos];
		if(c >= total || (view->column_hidden & (1u << c))) continue;
		out->logical[out->count++] = c;
		sum += Max(view->column_weight[c], 0.04f);
	}
	if(out->count == 0 && total > 0) {
		out->logical[0] = 0;
		out->count      = 1;
		sum             = Max(view->column_weight[0], 0.04f);
	}
	f32 x = rect.x0, width = rect_w(rect);
	for(u32 i = 0; i < out->count; ++i) {
		f32 w    = width * Max(view->column_weight[out->logical[i]], 0.04f) / sum;
		out->x[i] = x;
		out->w[i] = w;
		x += w;
	}
}

// NOTE: what a table row stands for. source lines look their owner up in the dsl's marks
internal HoverRef row_hover_ref(App *app, Row *row, DslMarks *marks, u64 *line_start)
{
	Diagram *dia = app->diagram;
	HoverRef r   = {HOVER_NONE, -1, -1};
	switch(row->kind) {
		case ROW_NODE: r = HoverRef{HOVER_NODE, (s32)row->a, (s32)row->a}; break;
		case ROW_EDGE: r = HoverRef{HOVER_EDGE, (s32)row->a, -1}; break;
		case ROW_SECTION:
			if(row->a < dia->section_count) r = HoverRef{HOVER_SECTION, (s32)row->a, dia->sections[row->a].node};
			break;
		case ROW_MEMBER:
			if(row->a < dia->member_count) {
				s32 s = dia->members[row->a].section;
				r = HoverRef{HOVER_MEMBER, (s32)row->a, (s >= 0 && s < (s32)dia->section_count) ? dia->sections[s].node : -1};
			}
			break;
		case ROW_SOURCE_LINE: {
			if(!marks || !line_start) break;
			DslMark m = dsl_mark_at(marks, line_start[row->a]);
			switch(m.kind) {
				case DSL_OWNER_NODE:    r = HoverRef{HOVER_NODE,    m.index, m.node}; break;
				case DSL_OWNER_SECTION: r = HoverRef{HOVER_SECTION, m.index, m.node}; break;
				case DSL_OWNER_MEMBER:  r = HoverRef{HOVER_MEMBER,  m.index, m.node}; break;
				case DSL_OWNER_EDGE:    r = HoverRef{HOVER_EDGE,    m.index, -1};     break;
			}
		} break;
	}
	return r;
}

// NOTE: does this row show what is hovered somewhere. whole: the row is part of a block (source
// lines), so a hovered node lights its whole block and a section its members. a folded row stands
// in for the hidden rows under it
internal b32 hover_links_row(App *app, Row *row, HoverRef r, b32 whole)
{
	HoverRef h   = app->hover;
	Diagram *dia = app->diagram;
	if(h.kind == HOVER_NONE || r.kind == HOVER_NONE) return false;
	if(h.kind == HOVER_EDGE) return r.kind == HOVER_EDGE && r.index == h.index;
	if(r.kind == HOVER_EDGE) return false;
	if(r.kind == h.kind && r.index == h.index) return true;
	b32 folded = row->expandable && !row->expanded;
	if(r.kind == HOVER_NODE) return r.index == h.node && folded;
	if(r.kind == HOVER_SECTION && h.kind == HOVER_MEMBER) {
		b32 inside = h.index >= 0 && h.index < (s32)dia->member_count && dia->members[h.index].section == r.index;
		return inside && (folded || (r.index < (s32)dia->section_count && dia->sections[r.index].collapsed));
	}
	if(!whole) return false;
	if(h.kind == HOVER_NODE) return r.node == h.index;
	if(h.kind == HOVER_SECTION && r.kind == HOVER_MEMBER) {
		return r.index < (s32)dia->member_count && dia->members[r.index].section == h.index;
	}
	return false;
}

internal void app_absolute_path(const char *in, char *out, u64 cap);

internal void draw_table(App *app, PlatformInput *input, s32 panel, View *view, Rect rect, b32 focused)
{
	DrawList    *d       = &app->draw;
	FontSystem  *fonts   = &app->fonts;
	ScratchArena scratch = ScratchGet();
	b32          modal   = (app->overlay != UI_OVERLAY_NONE);
	s32          vi      = (s32)(view - app->layout.views);

	Column columns[UI_MAX_COLUMNS];
	u32    col_total = view_columns((ViewKind)view->kind, columns);
	TableColumns layout;
	table_columns_compute(view, columns, col_total, rect, &layout);

	f32 header_h = UI_COLUMN_H;
	Rect header  = {rect.x0, rect.y0, rect.x1, rect.y0 + header_h};
	Rect body    = {rect.x0, header.y1, rect.x1, rect.y1};

	//- column headers (drag to reorder, drag edge to resize, middle click to hide)
	if(header_h > 0 && layout.count > 0) {
		draw_rect(d, header, COLOR_HEADER, 0);
		f32 hb = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, header.y0, header_h);
		for(u32 i = 0; i < layout.count; ++i) {
			u32  c    = layout.logical[i];
			Rect cell = {layout.x[i], header.y0, layout.x[i] + layout.w[i], header.y1};
			if(i > 0) {
				draw_rect(d, Rect{cell.x0, header.y0 + 3, cell.x0 + 1, header.y1 - 3}, COLOR_PANEL_EDGE, 0);
				Rect edge = {cell.x0 - 4, header.y0, cell.x0 + 4, header.y1};
				if(!modal && ui_hovered(input, edge)) {
					app->table_cursor = PLATFORM_CURSOR_RESIZE_X;
					if(ButtonPressed(input->mouse[0])) { app->column_resize_view = vi; app->column_resize_index = i - 1; }
				}
			}
			draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, cell.x0 + 8, hb, layout.w[i] - 12, str8((char *)columns[c].title), COLOR_TEXT_DIM);
			if(!modal && ui_hovered(input, cell) && app->column_resize_view < 0) {
				if(ButtonPressed(input->mouse[2]) && layout.count > 1) view->column_hidden |= (1u << c);
			}
		}
		draw_rect(d, Rect{header.x0, header.y1 - 1, header.x1, header.y1}, COLOR_PANEL_EDGE, 0);
	}
	if(app->column_resize_view == vi) {
		if(input->mouse[0].ended_down && app->column_resize_index + 1 < layout.count) {
			u32 a = layout.logical[app->column_resize_index];
			u32 b = layout.logical[app->column_resize_index + 1];
			f32 pair_w = layout.w[app->column_resize_index] + layout.w[app->column_resize_index + 1];
			f32 sum_w  = view->column_weight[a] + view->column_weight[b];
			f32 t      = Clamp((input->mouse_x - layout.x[app->column_resize_index]) / Max(pair_w, 1.0f), 0.12f, 0.88f);
			view->column_weight[a] = sum_w * t;
			view->column_weight[b] = sum_w * (1.0f - t);
			app->table_cursor = PLATFORM_CURSOR_RESIZE_X;
		} else {
			app->column_resize_view = -1;
		}
	}

	Row *rows  = PushArray(scratch.arena, Row, UI_MAX_ROWS);
	u32  count = view_rows(app, view, rows, UI_MAX_ROWS);
	view->row_count = count;
	if(count > 0) view->cursor = Clamp(view->cursor, 0, (s32)count - 1);
	else          view->cursor = 0;

	f32 row_h  = UI_ROW_H;
	f32 view_h = Max(rect_h(body), 1.0f);
	view->visible_rows = (u32)Max(floorf(view_h / row_h), 1.0f);

	if(!modal && ui_hovered(input, body) && input->scroll_y != 0.0f) {
		view->scroll.target += input->scroll_y * row_h * (f32)ui_theme.scroll_lines;
	}
	scroll_update(&view->scroll, (f32)count * row_h, view_h, app->dt, &app->animating);

	u32 first = (u32)Max(floorf(view->scroll.offset / row_h), 0.0f);
	u32 last  = Min(count, first + view->visible_rows + 2);
	view->first_visible = first;

	String8  dsl_cache  = {};
	DslMarks marks      = {};
	u64     *line_start = NULL;
	if(view->kind == VIEW_SOURCE) {
		dsl_cache  = diagram_to_dsl_marked(scratch.arena, app->diagram, &marks);
		line_start = PushArray(scratch.arena, u64, count + 1);
		u32 l = 0;
		line_start[l++] = 0;
		for(u64 i = 0; i < dsl_cache.size && l < count + 1; ++i) if(dsl_cache.data[i] == '\n') line_start[l++] = i + 1;
		for(; l < count + 1; ++l) line_start[l] = dsl_cache.size;

		// NOTE: something hovered elsewhere for a moment and its text is off screen: bring it into view
		if(app->hover.kind != HOVER_NONE && !app->hover_from_source && !app->hover_scrolled && time_now_ns() - app->hover_since_ns > 300000000ull) {
			for(u32 line = 0; line < count; ++line) {
				HoverRef r = row_hover_ref(app, &rows[line], &marks, line_start);
				if(!hover_links_row(app, &rows[line], r, true)) continue;
				if(line < first || line + 1 >= first + view->visible_rows) view->scroll.target = Max((f32)line - (f32)view->visible_rows / 3.0f, 0.0f) * row_h;
				break;
			}
			app->hover_scrolled = true;
		}
		if(app->hover.kind != HOVER_NONE && !app->hover_from_source && !app->hover_scrolled) app->ticking = true; // wake up when the moment is over
	}

	draw_clip_push(d, body);
	Cells cells;
	for(u32 index = first; index < last; ++index) {
		Row *row = &rows[index];
		f32  y   = body.y0 + (f32)index * row_h - view->scroll.offset;
		Rect r   = {body.x0, y, body.x1, y + row_h};
		b32  sel = ((s32)index == view->cursor);
		b32  hov = !modal && ui_hovered(input, rect_intersect(r, body));

		view_cells(app, view, row, &cells, scratch.arena, &dsl_cache);

		HoverRef ref    = row_hover_ref(app, row, &marks, line_start);
		b32      linked = hover_links_row(app, row, ref, view->kind == VIEW_SOURCE);
		if(hov && ref.kind != HOVER_NONE) { hover_set(app, ref.kind, ref.index, ref.node); if(view->kind == VIEW_SOURCE) app->hover_next_from_source = true; }

		if(sel && focused) { app->anchor_x = r.x0 + rect_w(r) * 0.4f; app->anchor_y = r.y1; }
		if(hov && ButtonPressed(input->mouse[0])) { app->anchor_x = input->mouse_x; app->anchor_y = r.y1; }
		if(sel) draw_rect(d, r, focused ? COLOR_SELECTED : color_alpha(COLOR_SELECTED, 0.55f), 0);
		else if(hov || linked) draw_rect(d, r, COLOR_HOVER, 0);
		else if(ui_theme.zebra && (index & 1)) draw_rect(d, r, COLOR_ZEBRA, 0);
		if(linked) draw_rect(d, Rect{r.x0, r.y0, r.x0 + 2.0f, r.y1}, COLOR_ACCENT, 0);

		u32 color = cells.bright ? COLOR_ACCENT : (cells.dim ? COLOR_TEXT_FAINT : COLOR_TEXT);
		for(u32 pos = 0; pos < layout.count; ++pos) {
			u32 c      = layout.logical[pos];
			f32 cx     = layout.x[pos];
			f32 w      = layout.w[pos];
			f32 indent = 0.0f;
			if(c == 0) {
				indent = (f32)row->depth * ui_theme.tree_indent;
				if(row->expandable) {
					draw_text(d, fonts, FONT_MONO, UI_FONT, cx + 8 + indent, ui_baseline(app, FONT_MONO, UI_FONT, y, row_h), str8(row->expanded ? "-" : "+"), COLOR_TEXT_DIM);
					indent += 13.0f;
				}
			}
			FontKind font = columns[c].mono ? FONT_MONO : ((cells.bright && c == 0) ? FONT_SEMIBOLD : FONT_REGULAR);
			if(c == 1 && cells.has_swatch) {
				f32  side = Min(row_h - 8, 14.0f);
				Rect sw   = {cx + 8, y + (row_h - side) * 0.5f, cx + 8 + side, y + (row_h + side) * 0.5f};
				draw_rect(d, sw, cells.swatch, 0);
				draw_border(d, sw, COLOR_PANEL_EDGE, 0, 1);
				indent = side + 8;
			}
			u32 tint = (c > 0 && !cells.bright) ? (cells.dim ? COLOR_TEXT_FAINT : COLOR_TEXT_DIM) : color;
			draw_text_fit(d, fonts, font, UI_FONT, cx + 8 + indent, ui_baseline(app, font, UI_FONT, y, row_h), w - 14 - indent, cells.text[c], tint);
		}

		// NOTE: right click opens in the editor: a source line in the diagram file, a node in its source link
		if(hov && ButtonPressed(input->mouse[1])) {
			app->layout.focused = panel;
			view->cursor        = (s32)index;
			if(row->kind == ROW_SOURCE_LINE) {
				Diagram *dia = app->diagram;
				if(!dia->file_path[0] || !path_has_extension(dia->file_path, ".dit.txt")) {
					app_message(app, "the diagram is not a text file yet: :save name.dit.txt, then right click opens it at the line");
				} else {
					char abs[1024];
					app_absolute_path(dia->file_path, abs, sizeof(abs));
					app_open_file_at(app, abs, row->a + 1);
					if(dia->dirty) app_message(app, "opened at line %u, but there are unsaved edits: the file's lines may differ (:w)", row->a + 1);
				}
			} else if(ref.node >= 0 && ref.node < (s32)app->diagram->node_count && app->diagram->nodes[ref.node].alive) {
				app_open_link(app, ref.node, false);
			}
		}

		if(hov && ButtonPressed(input->mouse[0])) {
			app->layout.focused = panel;
			view->cursor        = (s32)index;
			u64 now             = time_now_ns();
			b32 twice           = (now - app->last_click_ns < (u64)ui_theme.double_click_ms * 1000000ull) &&
			                      fabsf(input->mouse_x - app->last_click_x) < 4 && fabsf(input->mouse_y - app->last_click_y) < 4;
			b32 on_box = row->expandable && input->mouse_x < body.x0 + 8 + row->depth * ui_theme.tree_indent + 14.0f;
			if(on_box && row->kind == ROW_NODE) {
				view_set_expanded(view, row->a, !view_expanded(view, row->a));
				now = 0;
			} else if(on_box && row->kind == ROW_SECTION) {
				app->diagram->sections[row->a].collapsed = !app->diagram->sections[row->a].collapsed;
				diagram_measure_node(app->diagram, app->diagram->sections[row->a].node);
				now = 0;
			} else if(twice) {
				view_activate(app, view, row);
				now = 0;
			} else if(row->kind == ROW_NODE) {
				diagram_clear_selection(app->diagram);
				app->diagram->nodes[row->a].selected = true;
				app->active_node = (s32)row->a;
				app->active_edge = -1;
			} else if(row->kind == ROW_EDGE) {
				diagram_clear_selection(app->diagram);
				app->diagram->edges[row->a].selected = true;
				app->active_edge = (s32)row->a;
				app->active_node = -1;
			}
			app->last_click_ns = now;
			app->last_click_x  = input->mouse_x;
			app->last_click_y  = input->mouse_y;
		}
	}
	draw_clip_pop(d);

	if(count == 0) {
		const char *empty = "empty";
		if(view->kind == VIEW_LAYERS) empty = "no tags yet (set a node's tag in Inspector)";
		if(view->kind == VIEW_EDGES)  empty = "no edges (drag from a node port or right-drag a node)";
		draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT, body.x0 + 10, body.y0 + 18, rect_w(body) - 20, str8((char *)empty), COLOR_TEXT_FAINT);
	}

	f32 content = (f32)count * row_h;
	if(content > view_h && ui_theme.show_scrollbars) {
		f32 thumb_h = Max(view_h * view_h / content, 20.0f);
		f32 thumb_y = body.y0 + (view_h - thumb_h) * (view->scroll.offset / (content - view_h));
		draw_rect(d, Rect{body.x1 - 4, thumb_y, body.x1 - 1, thumb_y + thumb_h}, COLOR_TRACK, 0);
	}
	scratch_end(&scratch);
}

//- panels & bar (exact RAD docking UX)

internal DropZone drop_zone(Rect rect, f32 x, f32 y)
{
	f32 u = (x - rect.x0) / Max(rect_w(rect), 1.0f);
	f32 v = (y - rect.y0) / Max(rect_h(rect), 1.0f);
	if(u < 0.25f) return DROP_LEFT;
	if(u > 0.75f) return DROP_RIGHT;
	if(v < 0.25f) return DROP_TOP;
	if(v > 0.75f) return DROP_BOTTOM;
	return DROP_CENTER;
}

internal Rect drop_preview(Rect rect, DropZone zone)
{
	switch(zone) {
		case DROP_LEFT:   return Rect{rect.x0, rect.y0, rect.x0 + rect_w(rect) * 0.5f, rect.y1};
		case DROP_RIGHT:  return Rect{rect.x0 + rect_w(rect) * 0.5f, rect.y0, rect.x1, rect.y1};
		case DROP_TOP:    return Rect{rect.x0, rect.y0, rect.x1, rect.y0 + rect_h(rect) * 0.5f};
		case DROP_BOTTOM: return Rect{rect.x0, rect.y0 + rect_h(rect) * 0.5f, rect.x1, rect.y1};
		default:          return rect;
	}
}

internal b32 draw_bar(App *app, PlatformInput *input, s32 panel, s32 view_index, Rect rect, b32 modal)
{
	DrawList    *d       = &app->draw;
	FontSystem  *fonts   = &app->fonts;
	View        *view    = &app->layout.views[view_index];
	f32          size    = UI_FONT_SMALL;
	ScratchArena scratch = ScratchGet();
	draw_rect(d, rect, COLOR_BG, 0);

	if(!modal && ui_hovered(input, rect) && app->drag_view < 0) {
		if(ButtonPressed(input->mouse[0])) {
			app->drag_view   = view_index;
			app->drag_panel  = panel;
			app->drag_x      = input->mouse_x;
			app->drag_y      = input->mouse_y;
			app->drag_active = false;
		}
		if(ButtonPressed(input->mouse[2])) {
			Panel *p = &app->layout.panels[panel];
			scratch_end(&scratch);
			layout_close_view(&app->layout, panel, p->active_tab);
			return true;
		}
	}

	Row   *rows  = PushArray(scratch.arena, Row, 64);
	u32    count = view_rows(app, view, rows, 64);
	u32    shown = (view->kind == VIEW_STATUS || view->kind == VIEW_INSPECTOR || view->kind == VIEW_PROFILER || view->kind == VIEW_SETTINGS) ? 1 : 0;
	Cells *all   = PushArray(scratch.arena, Cells, count + 1);
	f32    base  = ui_baseline(app, FONT_MONO, size, rect.y0, Min(rect_h(rect), UI_STATUS_H));
	f32    right = rect.x1 - 10;
	draw_clip_push(d, rect);
	for(u32 pass = 0; pass < 2; ++pass) {
		f32 left = rect.x0;
		for(u32 index = 0; index < count; ++index) {
			Cells *cells = &all[index];
			if(pass == 0) view_cells(app, view, &rows[index], cells, scratch.arena);
			String8 text = cells->text[shown];
			if(text.size == 0 || (b32)cells->right != (pass == 0)) continue;
			u32 color = cells->dim ? COLOR_TEXT_DIM : COLOR_TEXT;
			if(cells->right) {
				right -= font_measure(fonts, FONT_MONO, size, text);
				draw_text(d, fonts, FONT_MONO, size, right, base, text, color);
				right -= 18;
			} else if(cells->bright) {
				f32 w = font_measure(fonts, FONT_MONO, size, text) + 16;
				draw_rect(d, Rect{left, rect.y0, left + w, rect.y1}, COLOR_TAB_ACTIVE, 0);
				draw_text(d, fonts, FONT_MONO, size, left + 8, base, text, COLOR_ACCENT);
				left += w + 10;
			} else if(cells->hint && right - left > 24) {
				// NOTE: whole pairs only, the ones that do not fit are left off
				u64 at = 0;
				while(at < text.size) {
					u64 end = at;
					while(end < text.size && !(text.data[end] == ' ' && end + 1 < text.size && text.data[end + 1] == ' ')) ++end;
					String8 pair = ToString8Size(text.data + at, end - at);
					u64     colon = 0;
					while(colon + 1 < pair.size && !(pair.data[colon] == ':' && pair.data[colon + 1] == ' ')) ++colon;
					if(colon + 1 >= pair.size) colon = pair.size;
					String8 key  = ToString8Size(pair.data, colon);
					String8 what = colon < pair.size ? ToString8Size(pair.data + colon + 2, pair.size - colon - 2) : str8_zero();
					f32 kw = font_measure(fonts, FONT_MONO, size, key);
					f32 ww = what.size ? font_measure(fonts, FONT_REGULAR, size, what) + 6 : 0;
					if(left + kw + ww > right - 8) break;
					draw_text(d, fonts, FONT_MONO, size, left, base, key, COLOR_TEXT);
					if(what.size) draw_text(d, fonts, FONT_REGULAR, size, left + kw + 6, base, what, COLOR_TEXT_DIM);
					left += kw + ww + 16;
					at = end;
					while(at < text.size && text.data[at] == ' ') ++at;
				}
			} else if(right - left > 24) {
				left += draw_text_fit(d, fonts, FONT_REGULAR, size, left, base, right - left - 8, text, COLOR_TEXT_DIM) + 18;
			}
		}
	}
	draw_clip_pop(d);
	scratch_end(&scratch);
	return false;
}

internal void draw_panels(App *app, PlatformInput *input)
{
	DrawList   *d        = &app->draw;
	FontSystem *fonts    = &app->fonts;
	Layout     *layout   = &app->layout;
	u32         cursor   = PLATFORM_CURSOR_DEFAULT;
	b32         modal    = (app->overlay != UI_OVERLAY_NONE);
	f32         tab_font = UI_FONT_SMALL + 0.5f;

	//- split resize handles
	for(s32 index = 0; index < UI_MAX_PANELS && !modal; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind != PANEL_SPLIT) continue;
		Rect a      = layout->panels[p->children[0]].rect;
		Rect handle = (p->axis == 0) ? Rect{a.x1 - 1, p->rect.y0, a.x1 + UI_GAP + 1, p->rect.y1}
		                             : Rect{p->rect.x0, a.y1 - 1, p->rect.x1, a.y1 + UI_GAP + 1};
		b32 over = ui_hovered(input, handle) && app->drag_view < 0;
		if(over && ButtonPressed(input->mouse[0])) app->resize_panel = index;
		if(over || app->resize_panel == index) cursor = (p->axis == 0) ? PLATFORM_CURSOR_RESIZE_X : PLATFORM_CURSOR_RESIZE_Y;
	}
	if(app->resize_panel >= 0) {
		Panel *p = &layout->panels[app->resize_panel];
		if(p->kind == PANEL_SPLIT) {
			f32 t    = (p->axis == 0) ? (input->mouse_x - p->rect.x0) / rect_w(p->rect) : (input->mouse_y - p->rect.y0) / rect_h(p->rect);
			p->ratio = Clamp(t, 0.08f, 0.92f);
			f32 lines = (p->rect.y1 - input->mouse_y) / UI_STATUS_H;
			if(p->axis == 1 && lines < 3.5f) p->ratio = -Max(roundf(lines), 1.0f);
		}
		if(!input->mouse[0].ended_down) app->resize_panel = -1;
	}

	//- leaves
	for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
		Panel *p = &layout->panels[index];
		if(p->kind != PANEL_LEAF) continue;
		b32  focused = (layout->focused == index) && !modal;
		Rect rect    = p->rect;

		if(panel_is_bar(layout, index)) {
			s32 view = panel_active_view(layout, index);
			if(view >= 0 && draw_bar(app, input, index, view, rect, modal)) return;
			continue;
		}
		draw_rect(d, rect, COLOR_PANEL, 0);

		//- tab bar
		Rect bar = {rect.x0, rect.y0, rect.x1, rect.y0 + UI_TAB_H};
		draw_rect(d, bar, COLOR_BG, 0);
		ScratchArena tab_scratch = ScratchGet();
		String8 *titles = PushArray(tab_scratch.arena, String8, UI_MAX_TABS);
		f32     *widths = PushArray(tab_scratch.arena, f32, UI_MAX_TABS);
		f32      total  = 0;
		for(u32 t = 0; t < p->tab_count; ++t) {
			titles[t] = view_title(tab_scratch.arena, &layout->views[p->tabs[t]]);
			widths[t] = font_measure(fonts, FONT_REGULAR, tab_font, titles[t]) + 24 + 16; // + the close x
			total += widths[t] + 1;
		}
		f32 fit = (total > rect_w(bar) && total > 0) ? rect_w(bar) / total : 1.0f;
		draw_clip_push(d, bar);
		f32 tx = bar.x0;
		for(u32 t = 0; t < p->tab_count; ++t) {
			String8 title  = titles[t];
			f32     w      = Max(widths[t] * fit, 28.0f);
			Rect    tab    = {tx, bar.y0, tx + w, bar.y1};
			b32     active = (t == p->active_tab);
			b32     over   = ui_hovered(input, rect_intersect(tab, bar)) && !modal;
			draw_rect(d, tab, active ? COLOR_TAB_ACTIVE : (over ? COLOR_TAB : COLOR_BG), 0);
			if(active && focused) draw_rect(d, Rect{tab.x0, tab.y0, tab.x1, tab.y0 + 2}, COLOR_ACCENT, 0);
			// NOTE: the close x shows on the active tab and the one under the mouse
			b32  with_x = (active || over) && w >= 52.0f;
			Rect xr     = {tab.x1 - 18, tab.y0 + 3, tab.x1 - 4, tab.y1 - 3};
			b32  x_hot  = with_x && over && ui_hovered(input, xr);
			draw_text_fit(d, fonts, FONT_REGULAR, tab_font, tab.x0 + 12 * Min(fit, 1.0f), ui_baseline(app, FONT_REGULAR, tab_font, tab.y0, UI_TAB_H), w - 16 - (with_x ? 14 : 0), title,
			              active ? (focused ? COLOR_ACCENT : COLOR_TEXT) : COLOR_TEXT_DIM);
			if(with_x) {
				if(x_hot) draw_rect(d, xr, COLOR_HOVER, 2);
				f32 cx = (xr.x0 + xr.x1) * 0.5f, cy = (xr.y0 + xr.y1) * 0.5f;
				u32 xc = x_hot ? COLOR_TEXT : COLOR_TEXT_FAINT;
				draw_line(d, cx - 3.0f, cy - 3.0f, cx + 3.0f, cy + 3.0f, 1.2f, xc);
				draw_line(d, cx - 3.0f, cy + 3.0f, cx + 3.0f, cy - 3.0f, 1.2f, xc);
			}
			if(x_hot && ButtonPressed(input->mouse[0])) {
				draw_clip_pop(d);
				scratch_end(&tab_scratch);
				layout_close_view(layout, index, t);
				return;
			}

			if(over && ButtonPressed(input->mouse[0])) {
				p->active_tab    = t;
				layout->focused  = index;
				app->drag_view   = p->tabs[t];
				app->drag_panel  = index;
				app->drag_x      = input->mouse_x;
				app->drag_y      = input->mouse_y;
				app->drag_active = false;
			}
			if(over && ButtonPressed(input->mouse[2])) {
				draw_clip_pop(d);
				scratch_end(&tab_scratch);
				layout_close_view(layout, index, t);
				return;
			}
			tx += w + 1;
		}
		draw_clip_pop(d);
		scratch_end(&tab_scratch);

		Rect empty = {tx, bar.y0, bar.x1, bar.y1};
		if(!modal && !PlatformWindowIsLayer(app->window) && ui_clicked(input, empty) && app->drag_view < 0) {
			u64 now = time_now_ns();
			if(now - app->last_click_ns < (u64)ui_theme.double_click_ms * 1000000ull) {
				PlatformWindowToggleMaximized(app->window);
				app->last_click_ns = 0;
			} else {
				app->last_click_ns = now;
				PlatformWindowBeginMove(app->window);
			}
		}

		//- content: Canvas OR Watch Table
		Rect content = {rect.x0, bar.y1, rect.x1, rect.y1};
		s32  view    = panel_active_view(layout, index);
		if(view >= 0) {
			draw_clip_push(d, content);
			if(layout->views[view].kind == VIEW_CANVAS) {
				draw_canvas(app, input, index, &layout->views[view], content, focused);
			} else {
				draw_table(app, input, index, &layout->views[view], content, focused);
			}
			draw_clip_pop(d);
		} else {
			draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, content.x0 + 10, content.y0 + 20, str8(":view canvas | outline | inspector | edges | layers | palette | source"), COLOR_TEXT_FAINT);
		}
		draw_border(d, rect, focused ? COLOR_FOCUS_EDGE : COLOR_PANEL_EDGE, 0, 1);
	}

	//- tab drag & drop
	if(app->drag_view >= 0) {
		f32 moved = fabsf(input->mouse_x - app->drag_x) + fabsf(input->mouse_y - app->drag_y);
		if(moved > 6) app->drag_active = true;
		if(app->drag_active) {
			cursor = PLATFORM_CURSOR_GRABBING;
			for(s32 index = 0; index < UI_MAX_PANELS; ++index) {
				Panel *p = &layout->panels[index];
				if(p->kind != PANEL_LEAF || !ui_hovered(input, p->rect)) continue;
				DropZone zone    = drop_zone(p->rect, input->mouse_x, input->mouse_y);
				Rect     preview = drop_preview(p->rect, zone);
				draw_rect(d, preview, COLOR_DROP, 0);
				draw_border(d, preview, COLOR_FOCUS_EDGE, 0, 1);
				if(!input->mouse[0].ended_down) {
					layout_move_view(layout, app->drag_panel, app->drag_view, index, zone);
					break;
				}
			}
			if(app->drag_view >= 0 && layout->views[app->drag_view].kind != VIEW_NONE) {
				ScratchArena gs = ScratchGet();
				String8 title = view_title(gs.arena, &layout->views[app->drag_view]);
				f32     w     = font_measure(fonts, FONT_REGULAR, tab_font, title) + 24;
				Rect    ghost = {input->mouse_x + 10, input->mouse_y + 10, input->mouse_x + 10 + w, input->mouse_y + 10 + UI_TAB_H};
				draw_rect(d, ghost, COLOR_TAB_ACTIVE, 0);
				draw_border(d, ghost, COLOR_FOCUS_EDGE, 0, 1);
				draw_text(d, fonts, FONT_REGULAR, tab_font, ghost.x0 + 12, ui_baseline(app, FONT_REGULAR, tab_font, ghost.y0, UI_TAB_H), title, COLOR_TEXT);
				scratch_end(&gs);
			}
		}
		if(!input->mouse[0].ended_down) app->drag_view = -1;
	}

	if(cursor == PLATFORM_CURSOR_DEFAULT) cursor = (app->canvas_cursor != PLATFORM_CURSOR_DEFAULT) ? app->canvas_cursor : app->table_cursor;
	if(app->cursor_shape != cursor) {
		app->cursor_shape = cursor;
		if(app->window) PlatformWindowSetCursor(app->window, (PlatformCursor)cursor);
	}
}

//- search & command bar (with live completion)

internal void search_update(App *app)
{
	Diagram *dia = app->diagram;
	app->result_count   = 0;
	app->result_cursor  = 0;
	app->complete_first = 0;
	if(app->input_size == 0) return;

	for(u32 i = 0; i < dia->node_count && app->result_count < UI_MAX_RESULTS; ++i) {
		DiagramNode *n = &dia->nodes[i];
		if(!n->alive) continue;
		if(str8_contains_nocase(str8(n->name), app->input, app->input_size) ||
		   str8_contains_nocase(str8(n->tag), app->input, app->input_size) ||
		   str8_contains_nocase(str8(n->stereotype), app->input, app->input_size) ||
		   str8_contains_nocase(str8(n->link), app->input, app->input_size) ||
		   str8_contains_nocase(str8(n->note), app->input, app->input_size) ||
		   str8_contains_nocase(diagram_doc(dia, n->doc_off, n->doc_len), app->input, app->input_size)) {
			app->results[app->result_count++] = SearchResult{0, (s32)i, -1};
		}
	}
	for(u32 i = 0; i < dia->member_count && app->result_count < UI_MAX_RESULTS; ++i) {
		NodeMember *m = &dia->members[i];
		if(!m->alive) continue;
		if(str8_contains_nocase(str8(m->name), app->input, app->input_size) ||
		   str8_contains_nocase(str8(m->type), app->input, app->input_size)) {
			app->results[app->result_count++] = SearchResult{2, (s32)i, dia->sections[m->section].node};
		}
	}
	for(u32 i = 0; i < dia->edge_count && app->result_count < UI_MAX_RESULTS; ++i) {
		DiagramEdge *e = &dia->edges[i];
		if(!e->alive) continue;
		if((e->label[0] && str8_contains_nocase(str8(e->label), app->input, app->input_size)) ||
		   (e->doc_len && str8_contains_nocase(diagram_doc(dia, e->doc_off, e->doc_len), app->input, app->input_size))) {
			app->results[app->result_count++] = SearchResult{1, (s32)i, -1};
		}
	}
}

internal void search_accept(App *app, SearchResult r)
{
	Diagram *dia = app->diagram;
	diagram_clear_selection(dia);
	if(r.kind == 0 || r.kind == 2) {
		s32 ni = (r.kind == 0) ? r.index : r.parent_node;
		if(ni >= 0 && dia->nodes[ni].alive) {
			dia->nodes[ni].selected = true;
			app->active_node        = ni;
			app->active_edge        = -1;
			app->pan_to_active      = true;
		}
	} else if(r.kind == 1 && r.index >= 0 && dia->edges[r.index].alive) {
		dia->edges[r.index].selected = true;
		app->active_edge             = r.index;
		app->active_node             = -1;
	}
}

typedef struct CommandDesc CommandDesc;
struct CommandDesc {
	const char *name;
	const char *args;
	const char *help;
	u32         takes_arg; // 0 none (or a free optional one), 1 required, 2 optional with choices
};

global_variable const CommandDesc ui_commands[] = {
	{"view",    "<view>",                 "open or focus a view",                         1},
	{"vs",      "<view>",                 "split right with a view",                      1},
	{"sp",      "<view>",                 "split below with a view",                      1},
	{"set",     "<name>=<value>",         "change any setting",                           1},
	{"add",     "<kind> <name>",          "add a node (struct/class/iface/module/...)",   1},
	{"connect", "<src_key> <dst_key>",    "connect two nodes by key",                     1},
	{"layout",  "[layered|lr|force|grid]","auto-layout the diagram",                      2},
	{"route",   "<ortho|straight|bezier>","set default edge routing",                     1},
	{"align",   "<left|right|top|bot|cx|cy|dh|dv>", "align or distribute selected nodes", 1},
	{"tpl",     "<arch|ecs|microservices|compiler|uml|sequence|stress>", "load showcase template", 1},
	{"scan",    "<file_or_dir>",          "scan C/C++ headers into a live diagram",       1},
	{"save",    "<path.dit|.dit.txt>",    "save diagram (binary or readable DSL)",        1},
	{"w",       "[file]",                 "save (Ctrl+S)",                                0},
	{"wq",      "[file]",                 "save and quit (also :x)",                      0},
	{"q!",      "",                       "quit, dropping unsaved edits (a copy is kept for :recover)", 0},
	{"recover", "",                       "bring back the unsaved edits of the last session", 0},
	{"messages","",                       "the message history",                          0},
	{"open",    "[file]",                 "open .dit / .dit.txt / .mmd / .puml (or scan a folder); no file: the open dialog (Ctrl+o)", 0},
	{"e",       "[file]",                 "reload the open file (refuses with unsaved edits), or open one", 2},
	{"e!",      "",                       "revert: reload the open file, dropping edits (u undoes)", 0},
	{"revert",  "",                       "same as :e!",                                  0},
	{"import",  "<file>",                 "merge a .dit.txt / .mmd / .puml into this diagram", 1},
	{"export",  "<file> [opt]",           ".svg .png [scale] .mmd [class|flowchart|sequence] .md .puml .dit.txt", 1},
	{"doc",     "",                       "edit the documentation of the selection (or the diagram)", 0},
	{"link",    "<path:line|url>",        "set the selected node's source link (empty clears)", 0},
	{"browse",  "",                       "open the selected node's link online (gx)",    0},
	{"src",     "",                       "open the selected node's file in the editor (gf)", 0},
	{"repo",    "<url [ref]|detect|clear>", "where links open online (github / gitlab / ...)", 2},
	{"clone",   "[url [ref]]",            "fetch the selected node's repo, then link what it finds", 0},
	{"relink",  "",                       "look for source links again in the selected node's repo", 0},
	{"root",    "<path>",                 "local checkout the links are relative to",     1},
	{"copy",    "",                       "copy the selection (yy, Ctrl+C)",              0},
	{"paste",   "",                       "paste at the view centre (p, Ctrl+V)",         0},
	{"straighten", "",                    "remove the bends of the selected edges",       0},
	{"seq",     "",                       "re-space the sequence diagram (lifelines and messages)", 0},
	{"focus",   "",                       "toggle focus mode (dim outside neighborhood)", 0},
	{"fit",     "",                       "fit diagram in canvas",                        0},
	{"clear",   "",                       "clear the diagram",                            0},
	{"columns", "",                       "restore hidden columns of focused table",      0},
	{"reset",   "",                       "reset panel layout to default",                0},
	{"close",   "",                       "close the focused tab (Ctrl+w c, middle click, the x on a tab)", 0},
	{"only",    "",                       "close every other tab in the focused panel",   0},
	{"zoom",    "<0.6-3>",                "set ui zoom",                                  1},
	{"kind",    "<struct|class|entity|...>", "change the kind of the selected nodes",    1},
	{"shape",   "<rect|rounded|ellipse|circle|diamond|hexagon|parallelogram|cylinder|text>", "turn the selection into a shape, or pick what s adds", 1},
	{"text",    "[words]",                "a text label at the mouse (t)",                0},
	{"ends",    "<start> [end]",          "edge heads: arrow filled triangle diamond circle, crow's foot one / zero-one / many / one-many / zero-many", 1},
	{"line",    "<solid|dashed|dotted|default>", "line style of the selected edges",      1},
	{"width",   "<n>",                    "line width of the selected edges (else the border width)", 1},
	{"fill",    "<#rrggbb|default>",      "fill color of the selected nodes",             1},
	{"textcolor","<#rrggbb|default>",     "text color of the selected nodes",             1},
	{"font",    "<size|0>",               "text size of the selected shapes (0 = default)", 1},
	{"tool",    "<select|line|pen>",      "what a left drag on the canvas does (w: line, b: pen)", 1},
	{"help",    "[topic]",                "open the manual (F1), jump to a topic",        2},
	{"q",       "",                       "quit (refuses with unsaved edits)",            0},
};

typedef struct Completion Completion;
struct Completion {
	String8 text;
	String8 detail;
	u32     from;   // byte offset in the input the completion replaces from (to the end)
	char    suffix; // typed after it: ' ' when an argument follows, '=' for set, '/' for folders
	b8      closed; // one of a fixed set: enter may complete a partial word to it
	b8      recent; // from the command history
};

#define UI_MAX_COMPLETIONS 96

typedef struct CompletionList CompletionList;
struct CompletionList {
	Completion items[UI_MAX_COMPLETIONS];
	u32        count;
};

internal char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

internal u32 completion_match(const char *candidate, const char *token, u32 token_size)
{
	String8 c = str8((char *)candidate);
	if(token_size == 0) return 2;
	if(c.size >= token_size && strncasecmp(candidate, token, token_size) == 0) return 2;
	return str8_contains_nocase(c, token, token_size) ? 1 : 0;
}

internal const CommandDesc *command_find(const char *name, u32 size)
{
	for(u32 i = 0; i < ArrayCount(ui_commands); ++i) {
		if(strlen(ui_commands[i].name) == size && !strncmp(ui_commands[i].name, name, size)) return &ui_commands[i];
	}
	return NULL;
}

// NOTE: prefix matches first, then the ones that only contain the token, each in table order
internal void completions_add(CompletionList *out, const char *const *names, const char *const *details, u32 count, const char *token, u32 token_size, u32 from, char suffix)
{
	for(u32 tier = 2; tier >= 1; --tier) {
		for(u32 i = 0; i < count && out->count < UI_MAX_COMPLETIONS; ++i) {
			if(completion_match(names[i], token, token_size) != tier) continue;
			out->items[out->count++] = Completion{str8((char *)names[i]), str8((char *)(details ? details[i] : "")), from, suffix, 1, 0};
		}
	}
}

// NOTE: files and folders under what is typed so far. folders end in '/' and keep completing
internal void completions_add_paths(Arena *arena, CompletionList *out, const char *arg, u32 alen, u32 from)
{
	char dir[512], part[256];
	u32  slash = alen;
	while(slash > 0 && arg[slash - 1] != '/' && arg[slash - 1] != '\\') --slash;
	if(slash == 0) { dir[0] = '.'; dir[1] = 0; }
	else { u32 n = Min(slash, (u32)sizeof(dir) - 1); MemCpy(dir, arg, n); dir[n] = 0; }
	u32 plen = Min(alen - slash, (u32)sizeof(part) - 1);
	MemCpy(part, arg + slash, plen);
	part[plen] = 0;

	u32 first = out->count;
	u32 seen  = 0;
#if PLATFORM_WINDOWS
	WCHAR pattern[MAX_PATH * 2];
	int   length = win32_utf8_to_wide(dir, -1, pattern, ArrayCount(pattern) - 3);
	if(length > 0 && pattern[length - 1] == 0) --length;
	pattern[length++] = L'\\';
	pattern[length++] = L'*';
	pattern[length]   = 0;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW(pattern, &data);
	if(find == INVALID_HANDLE_VALUE) return;
	do {
		char name[MAX_PATH * 4];
		win32_wide_to_utf8(data.cFileName, -1, name, sizeof(name));
		b32 is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
	DIR *handle = opendir(dir);
	if(!handle) return;
	struct dirent *ent;
	while((ent = readdir(handle)) != NULL) {
		const char *name = ent->d_name;
		b32 is_dir = (ent->d_type == DT_DIR);
		if(ent->d_type == DT_LNK || ent->d_type == DT_UNKNOWN) {
			char full[1024];
			snprintf(full, sizeof(full), "%s/%s", dir, name);
			struct stat st;
			is_dir = stat(full, &st) == 0 && S_ISDIR(st.st_mode);
		}
#endif
		if(++seen > 4096 || out->count >= UI_MAX_COMPLETIONS) break;
		if(!strcmp(name, ".") || !strcmp(name, "..")) continue;
		if(name[0] == '.' && part[0] != '.') continue; // dot files only when asked for
		if(plen && strncasecmp(name, part, plen) != 0) continue;
		String8 text = ui_format(arena, "%.*s%s", (int)slash, arg, name);
		out->items[out->count++] = Completion{text, str8((char *)(is_dir ? "folder" : "file")), from, (char)(is_dir ? '/' : 0), 0, 0};
#if PLATFORM_WINDOWS
	} while(FindNextFileW(find, &data));
	FindClose(find);
#else
	}
	closedir(handle);
#endif
	// folders first, then by name
	for(u32 i = first + 1; i < out->count; ++i) {
		Completion c = out->items[i];
		u32 j = i;
		while(j > first) {
			Completion *p = &out->items[j - 1];
			b32 p_dir = p->suffix == '/', c_dir = c.suffix == '/';
			b32 after = (p_dir == c_dir) ? strcasecmp((char *)p->text.data, (char *)c.text.data) > 0 : (!p_dir && c_dir);
			if(!after) break;
			out->items[j] = *p;
			--j;
		}
		out->items[j] = c;
	}
}

// NOTE: :link completes from the same list. typed after it keeps its :line
internal void link_picker_complete(App *app, Arena *arena, CompletionList *out, const char *arg, u32 alen, u32 from)
{
	LinkPicker *lp = &app->link_picker;
	if(app->active_node < 0) return;
	for(u32 i = 0; i + 2 < alen; ++i) if(arg[i] == ':' && arg[i + 1] == '/' && arg[i + 2] == '/') return; // a url
	link_picker_load(app, app->active_node);
	link_picker_match(lp, arg, alen);
	u32 split = link_query_split(arg, alen);
	for(u32 i = 0; i < lp->match_count && out->count < UI_MAX_COMPLETIONS; ++i) {
		const char *path = lp->pool + lp->files[lp->matches[i]];
		String8     text = ui_format(arena, "%s%.*s", path, (int)(alen - split), arg + split);
		out->items[out->count++] = Completion{text, str8((char *)"file"), from, 0, 0, 0};
	}
}

internal u32 command_completions_for(App *app, Arena *arena, const char *in, u32 len, CompletionList *out)
{
	out->count = 0;
	u32 sp = 0;
	while(sp < len && in[sp] != ' ') ++sp;

	if(sp == len) {
		// NOTE: an empty bar offers what was run lately, then every command
		if(len == 0) {
			for(u32 i = 0; i < app->cmd_history_count && out->count < UI_MAX_COMPLETIONS; ++i) {
				out->items[out->count++] = Completion{str8(app->cmd_history[i]), str8("recent"), 0, 0, 1, 1};
			}
		}
		for(u32 tier = 2; tier >= 1; --tier) {
			for(u32 i = 0; i < ArrayCount(ui_commands) && out->count < UI_MAX_COMPLETIONS; ++i) {
				if(completion_match(ui_commands[i].name, in, len) == tier) {
					const CommandDesc *c = &ui_commands[i];
					out->items[out->count++] = Completion{str8((char *)c->name), ui_format(arena, "%s%s%s", c->args, c->args[0] ? "   " : "", c->help), 0, (char)(c->takes_arg ? ' ' : 0), 1, 0};
				}
			}
		}
		return out->count;
	}

	u32 arg_from = sp + 1;
	while(arg_from < len && in[arg_from] == ' ') ++arg_from;
	const char *arg  = in + arg_from;
	u32         alen = len - arg_from;
	#define CMD_IS(name) (sp == sizeof(name) - 1 && !strncmp(in, name, sp))

	if(CMD_IS("view") || CMD_IS("vs") || CMD_IS("sp")) {
		ViewType types[UI_MAX_VIEW_TYPES];
		u32 n = view_types(types);
		const char *names[UI_MAX_VIEW_TYPES], *details[UI_MAX_VIEW_TYPES];
		for(u32 i = 0; i < n; ++i) {
			names[i]   = types[i].name;
			details[i] = types[i].kind == VIEW_SETTINGS ? "settings" : (types[i].kind == VIEW_PROFILER ? "profiler" : "view");
		}
		completions_add(out, names, details, n, arg, alen, arg_from, 0);
	} else if(CMD_IS("set")) {
		u32 eq = arg_from;
		while(eq < len && in[eq] != '=') ++eq;
		if(eq == len) {
			for(u32 tier = 2; tier >= 1; --tier) {
				for(u32 i = 0; i < settings_desc_count() && out->count < UI_MAX_COMPLETIONS; ++i) {
					SettingDesc *desc = settings_desc(i);
					if(desc->kind == SETTING_KIND_SECTION || desc->kind == SETTING_KIND_ACTION || desc->kind == SETTING_KIND_INFO) continue;
					if(completion_match(desc->name, arg, alen) == tier) {
						String8 now_value = settings_format(arena, &app->settings, desc);
						out->items[out->count++] = Completion{str8((char *)desc->name), ui_format(arena, "= %.*s", (int)now_value.size, now_value.data), arg_from, '=', 1, 0};
					}
				}
			}
		} else {
			// NOTE: after the '=': the values a choice setting takes, the current one marked
			SettingDesc *desc = NULL;
			for(u32 i = 0; i < settings_desc_count(); ++i) {
				SettingDesc *d = settings_desc(i);
				if(strlen(d->name) == eq - arg_from && !strncmp(d->name, arg, eq - arg_from)) { desc = d; break; }
			}
			u32 vfrom = eq + 1;
			if(desc && desc->kind == SETTING_KIND_BOOL) {
				const char *names[] = {"on", "off"};
				completions_add(out, names, NULL, 2, in + vfrom, len - vfrom, vfrom, 0);
			} else if(desc && desc->names && desc->count) {
				completions_add(out, desc->names, NULL, desc->count, in + vfrom, len - vfrom, vfrom, 0);
			}
			if(desc) {
				String8 now = settings_format(arena, &app->settings, desc);
				for(u32 i = 0; i < out->count; ++i) if(str8_is_match(out->items[i].text, now)) out->items[i].detail = str8("current");
			}
		}
	} else if(CMD_IS("tpl")) {
		const char *names[64], *details[64];
		u32 n = Min(diagram_template_count(), 64u);
		for(u32 i = 0; i < n; ++i) { names[i] = diagram_template_info(i)->name; details[i] = diagram_template_info(i)->description; }
		completions_add(out, names, details, n, arg, alen, arg_from, 0);
	} else if(CMD_IS("layout")) {
		const char *modes[] = {"layered", "lr", "force", "grid", "sequence"};
		const char *desc[]  = {"hierarchical top-down (Sugiyama)", "hierarchical left-to-right", "spring force-directed", "compact grid", "lifelines in a row, messages re-spaced"};
		completions_add(out, modes, desc, ArrayCount(modes), arg, alen, arg_from, 0);
	} else if(CMD_IS("route")) {
		const char *modes[] = {"orthogonal", "straight", "bezier"};
		const char *desc[]  = {"right angles around nodes", "direct lines", "smooth curves"};
		completions_add(out, modes, desc, ArrayCount(modes), arg, alen, arg_from, 0);
	} else if(CMD_IS("align")) {
		const char *modes[] = {"left", "right", "top", "bot", "cx", "cy", "dh", "dv", "text-left", "text-center", "text-right", "text-auto"};
		const char *desc[]  = {"left edges", "right edges", "top edges", "bottom edges", "centres on one vertical line", "centres on one horizontal line", "distribute horizontally", "distribute vertically",
		                       "text to the left", "text centred", "text to the right", "text: centred in shapes, left in boxes"};
		completions_add(out, modes, desc, ArrayCount(modes), arg, alen, arg_from, 0);
	} else if(CMD_IS("kind")) {
		const char *names[NODE_KIND_COUNT]; u32 n = 0;
		for(u32 i = 0; i < NODE_KIND_COUNT; ++i) if(i != NODE_POINT && i != NODE_SKETCH) names[n++] = diagram_node_kind_names[i];
		completions_add(out, names, NULL, n, arg, alen, arg_from, 0);
	} else if(CMD_IS("shape")) {
		completions_add(out, diagram_node_shape_names, NULL, SHAPE_COUNT, arg, alen, arg_from, 0);
	} else if(CMD_IS("line")) {
		completions_add(out, diagram_line_style_names, NULL, LINE_STYLE_COUNT, arg, alen, arg_from, 0);
	} else if(CMD_IS("tool")) {
		const char *modes[] = {"select", "line", "pen"};
		const char *desc[]  = {"click, drag and resize", "drag a line: onto nodes it connects, elsewhere a loose end", "freehand strokes"};
		completions_add(out, modes, desc, ArrayCount(modes), arg, alen, arg_from, 0);
	} else if(CMD_IS("ends")) {
		// NOTE: two heads: completes the word being typed
		u32 word = len;
		while(word > arg_from && in[word - 1] != ' ') --word;
		b32 first = true;
		for(u32 i = arg_from; i < word; ++i) if(in[i] != ' ') first = false;
		const char *desc[EDGE_HEAD_COUNT] = {"what the kind says", "nothing", "open arrow", "filled arrow", "hollow triangle (inherits)",
		                                     "filled diamond (composed of)", "hollow diamond (has)", "hollow circle", "filled dot",
		                                     "crow's foot: exactly one", "crow's foot: one and only one", "crow's foot: zero or one",
		                                     "crow's foot: many", "crow's foot: one or many", "crow's foot: zero or many"};
		completions_add(out, diagram_edge_head_names, desc, EDGE_HEAD_COUNT, in + word, len - word, word, (char)(first ? ' ' : 0));
	} else if(CMD_IS("repo")) {
		const char *modes[] = {"detect", "clear"};
		const char *desc[]  = {"read it from the git checkout", "forget the repo"};
		completions_add(out, modes, desc, ArrayCount(modes), arg, alen, arg_from, 0);
	} else if(CMD_IS("add")) {
		u32 word = arg_from;
		while(word < len && in[word] != ' ') ++word;
		if(word == len) completions_add(out, diagram_node_kind_names, NULL, NODE_KIND_COUNT, arg, alen, arg_from, ' ');
	} else if(CMD_IS("connect")) {
		// NOTE: two node keys: completes the word being typed
		u32 word = len;
		while(word > arg_from && in[word - 1] != ' ') --word;
		u32 words = 0;
		for(u32 i = arg_from; i < word; ++i) if(in[i] == ' ' && (i == arg_from || in[i - 1] != ' ')) ++words;
		Diagram *dia = app->diagram;
		if(words < 2) {
			for(u32 tier = 2; tier >= 1; --tier) {
				for(u32 i = 0; i < dia->node_count && out->count < UI_MAX_COMPLETIONS; ++i) {
					DiagramNode *n = &dia->nodes[i];
					if(!n->alive || completion_match(n->key, in + word, len - word) != tier) continue;
					out->items[out->count++] = Completion{str8(n->key), ui_format(arena, "%s  %s", node_kind_name(n->kind), n->name), word, (char)(words == 0 ? ' ' : 0), 1, 0};
				}
			}
		}
	} else if(CMD_IS("help")) {
		help_index();
		u32 n = 0;
		const char *names[64];
		for(u32 line = 0; line < help_line_count && n < 64; ++line) {
			String8 title = help_heading_title(line);
			if(title.size) names[n++] = (const char *)ui_format(arena, "%.*s", (int)title.size, title.data).data;
		}
		for(u32 i = 0; i < n; ++i) for(char *c = (char *)names[i]; *c; ++c) *c = ascii_lower(*c);
		completions_add(out, names, NULL, n, arg, alen, arg_from, 0);
	} else if(CMD_IS("link")) {
		link_picker_complete(app, arena, out, arg, alen, arg_from);
	} else if(CMD_IS("open") || CMD_IS("import") || CMD_IS("scan") || CMD_IS("e") || CMD_IS("save") || CMD_IS("w") ||
	          CMD_IS("wq") || CMD_IS("export") || CMD_IS("root")) {
		b32 has_space = false;
		for(u32 i = arg_from; i < len; ++i) if(in[i] == ' ') has_space = true;
		if(!has_space) completions_add_paths(arena, out, arg, alen, arg_from);
	}
	#undef CMD_IS
	return out->count;
}

// NOTE: while tab cycles, the list is the one for the text before the first tab
internal u32 command_completions(App *app, Arena *arena, CompletionList *out)
{
	if(app->complete_cycling) return command_completions_for(app, arena, app->complete_base, app->complete_base_size, out);
	return command_completions_for(app, arena, app->input, app->input_size, out);
}

internal void command_input_changed(App *app)
{
	app->result_cursor    = 0;
	app->complete_first   = 0;
	app->complete_picked  = false;
	app->complete_cycling = false;
}

internal void command_fill(App *app, Completion *item)
{
	// cycling: the text before the replaced word comes from the base
	if(app->complete_cycling) MemCpy(app->input, app->complete_base, Min(item->from, app->complete_base_size));
	u32 pos  = Min(item->from, (u32)sizeof(app->input) - 1);
	u32 take = Min((u32)item->text.size, (u32)sizeof(app->input) - 1 - pos);
	MemCpy(app->input + pos, item->text.data, take);
	pos += take;
	if(item->suffix && pos + 1 < sizeof(app->input)) app->input[pos++] = item->suffix;
	app->input_size   = pos; // completions replace to the end of the line
	app->input_cursor = pos;
}

internal void command_accept_completion(App *app, Completion *item)
{
	command_fill(app, item);
	command_input_changed(app);
}

// NOTE: tab: one match completes; several complete as far as they agree; after that each tab
// fills in the next one (shift+tab the previous), esc goes back to what was typed
internal void command_tab(App *app, s32 dir)
{
	ScratchArena    sc   = ScratchGet();
	CompletionList *list = PushStruct(sc.arena, CompletionList);
	u32             cnt  = command_completions(app, sc.arena, list);
	if(cnt == 0) { scratch_end(&sc); return; }
	if(app->complete_cycling) {
		app->result_cursor   = (app->result_cursor + dir + (s32)cnt) % (s32)cnt;
		command_fill(app, &list->items[app->result_cursor]);
	} else if(app->complete_picked || cnt == 1) {
		command_accept_completion(app, &list->items[Clamp(app->result_cursor, 0, (s32)cnt - 1)]);
	} else {
		Completion *first = &list->items[0];
		const char *token = app->input + first->from;
		u32         tlen  = app->input_size - Min(first->from, app->input_size);
		u32         agree = (u32)first->text.size;
		for(u32 i = 1; i < cnt && agree; ++i) {
			u32 k = 0;
			while(k < agree && k < list->items[i].text.size && ascii_lower((char)list->items[i].text.data[k]) == ascii_lower((char)first->text.data[k])) ++k;
			agree = (list->items[i].from == first->from) ? k : 0;
		}
		if(agree > tlen && first->text.size >= tlen && !strncasecmp((char *)first->text.data, token, tlen)) {
			MemCpy(app->input + first->from, first->text.data, agree);
			app->input_size   = first->from + agree;
			app->input_cursor = app->input_size;
			command_input_changed(app);
		} else {
			MemCpy(app->complete_base, app->input, app->input_size);
			app->complete_base_size = app->input_size;
			app->complete_cycling   = true;
			app->complete_picked    = true;
			app->result_cursor      = (dir > 0) ? 0 : (s32)cnt - 1;
			command_fill(app, &list->items[app->result_cursor]);
		}
	}
	scratch_end(&sc);
}

internal void app_session_file(App *app, const char *name, char *out, u64 cap);

// NOTE: the command history survives a restart: one command per line, newest first
internal void command_history_save(App *app)
{
	char path[1100], text[UI_CMD_HISTORY * 130];
	u32  size = 0;
	app_session_file(app, "command_history", path, sizeof(path));
	for(u32 i = 0; i < app->cmd_history_count; ++i) size += (u32)snprintf(text + size, sizeof(text) - size, "%s\n", app->cmd_history[i]);
	FileWrite(ToString8Size((u8 *)text, size), str8(path));
}

internal void command_history_load(App *app)
{
	char path[1100];
	app_session_file(app, "command_history", path, sizeof(path));
	ScratchArena sc   = ScratchGet();
	String8      text = FileLoad(sc.arena, str8(path));
	app->cmd_history_count = 0;
	u64 at = 0;
	while(at < text.size && app->cmd_history_count < UI_CMD_HISTORY) {
		u64 end = at;
		while(end < text.size && text.data[end] != '\n') ++end;
		u64 n = Min(end - at, (u64)sizeof(app->cmd_history[0]) - 1);
		if(n) {
			MemCpy(app->cmd_history[app->cmd_history_count], text.data + at, n);
			app->cmd_history[app->cmd_history_count++][n] = 0;
		}
		at = end + 1;
	}
	scratch_end(&sc);
}

internal void command_history_push(App *app)
{
	if(app->input_size == 0) return;
	char line[128];
	u32  n = Min(app->input_size, (u32)sizeof(line) - 1);
	MemCpy(line, app->input, n);
	line[n] = 0;
	while(n > 0 && line[n - 1] == ' ') line[--n] = 0;
	if(!n) return;
	u32 at = 0;
	while(at < app->cmd_history_count && strcmp(app->cmd_history[at], line) != 0) ++at;
	if(at == app->cmd_history_count) at = Min(app->cmd_history_count, (u32)UI_CMD_HISTORY - 1);
	if(app->cmd_history_count < UI_CMD_HISTORY && at == app->cmd_history_count) ++app->cmd_history_count;
	for(u32 i = at; i > 0; --i) MemCpy(app->cmd_history[i], app->cmd_history[i - 1], sizeof(app->cmd_history[0]));
	MemCpy(app->cmd_history[0], line, n + 1);
	command_history_save(app);
}

internal void command_run(App *app);

// NOTE: enter. a highlight that was moved on purpose wins; a partial word that only one fixed choice
// can mean is finished first; a command missing its argument keeps the bar open; else run the text
internal void command_enter(App *app, s32 pick = -1)
{
	ScratchArena    sc   = ScratchGet();
	CompletionList *list = PushStruct(sc.arena, CompletionList);
	u32             cnt  = command_completions(app, sc.arena, list);
	Completion     *item = NULL;
	if(pick >= 0 && pick < (s32)cnt) {
		item = &list->items[pick];
		if(app->complete_cycling) app->complete_cycling = false;
		command_fill(app, item);
	} else if(app->complete_cycling && cnt) {
		item = &list->items[Clamp(app->result_cursor, 0, (s32)cnt - 1)];
		app->complete_cycling = false;
	} else if(app->complete_picked && cnt) {
		item = &list->items[Clamp(app->result_cursor, 0, (s32)cnt - 1)];
		command_fill(app, item);
	} else if(app->input_size == 0) {
		app->overlay = UI_OVERLAY_NONE;
		scratch_end(&sc);
		return;
	} else if(cnt) {
		Completion *top   = &list->items[Clamp(app->result_cursor, 0, (s32)cnt - 1)];
		const char *token = app->input + Min(top->from, app->input_size);
		u32         tlen  = app->input_size - Min(top->from, app->input_size);
		Completion *exact = NULL;
		for(u32 i = 0; i < cnt; ++i) {
			if(list->items[i].from == top->from && list->items[i].text.size == tlen && !strncasecmp((char *)list->items[i].text.data, token, tlen)) { exact = &list->items[i]; break; }
		}
		if(exact) {
			if(exact->suffix == '=' || exact->suffix == '/') { command_fill(app, exact); item = exact; }
		} else if(top->closed && tlen > 0 && top->text.size >= tlen && !strncasecmp((char *)top->text.data, token, tlen)) {
			command_fill(app, top);
			item = top;
		}
	}
	command_input_changed(app);

	// NOTE: stay open when an argument still has to be typed
	b32 stay = item && item->suffix && !item->recent;
	if(stay && item->suffix == ' ') {
		u32 sp = 0;
		while(sp < app->input_size && app->input[sp] != ' ') ++sp;
		const CommandDesc *c = (item->from == 0) ? command_find(app->input, sp) : NULL;
		stay = (c && c->takes_arg != 0) || item->from > 0; // optional choices: shown, enter again runs
		if(c && c->takes_arg == 2) stay = false;
	}
	if(!stay) {
		u32 sp = 0;
		while(sp < app->input_size && app->input[sp] != ' ') ++sp;
		u32 arg = sp;
		while(arg < app->input_size && app->input[arg] == ' ') ++arg;
		const CommandDesc *c = command_find(app->input, sp);
		if(c && c->takes_arg == 1 && arg >= app->input_size) {
			if(app->input_size == sp && sp + 1 < sizeof(app->input)) app->input[app->input_size++] = ' ';
			app->input_cursor = app->input_size;
			app_message(app, "usage: :%s %s", c->name, c->args);
			stay = true;
		}
	}
	scratch_end(&sc);
	if(stay) return;
	while(app->input_size > 0 && app->input[app->input_size - 1] == ' ') --app->input_size;
	app->input_cursor = Min(app->input_cursor, app->input_size);
	app->overlay = UI_OVERLAY_NONE;
	command_history_push(app);
	command_run(app);
}

//- opening files (the :open command and drag and drop)

internal b32 app_path_is_directory(const char *path)
{
#if PLATFORM_WINDOWS
	WCHAR wide[MAX_PATH * 2];
	win32_utf8_to_wide(path, -1, wide, ArrayCount(wide));
	DWORD attributes = GetFileAttributesW(wide);
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

internal void app_refit_canvases(App *app)
{
	app->active_node = app->active_edge = -1;
	for(u32 i = 0; i < UI_MAX_VIEWS; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
}

// NOTE: a .dit / .dit.txt replaces the diagram (undoable), a directory runs the C/C++ scanner
internal b32 app_open_file(App *app, const char *path)
{
	Diagram *dia = app->diagram;
	diagram_push_undo(dia);
	if(app_path_is_directory(path)) {
		u32 found = diagram_scan_cpp(dia, path);
		app_refit_canvases(app);
		app_message(app, "scanned %s -> %u nodes, %u edges", path, found, dia->live_edges);
		return true;
	}
	if(diagram_load_file(dia, path)) {
		app_refit_canvases(app);
		app_message(app, "loaded %s (%u nodes, %u edges)", path, dia->live_nodes, dia->live_edges);
		return true;
	}
	app_message(app, "could not load %s", path);
	return false;
}

//- revert (emacs revert-buffer / vim :e!) and auto revert

// NOTE: mtime + size, 0 when the file is gone. nanoseconds where stat has them
internal u64 app_file_stamp(const char *path)
{
	struct stat st;
	if(!path[0] || stat(path, &st) != 0) return 0;
#if PLATFORM_LINUX
	u64 mtime = (u64)st.st_mtim.tv_sec * 1000000000ull + (u64)st.st_mtim.tv_nsec;
#elif PLATFORM_APPLE
	u64 mtime = (u64)st.st_mtimespec.tv_sec * 1000000000ull + (u64)st.st_mtimespec.tv_nsec;
#else
	u64 mtime = (u64)st.st_mtime * 1000000000ull;
#endif
	return (mtime ^ ((u64)st.st_size << 40)) | 1;
}

internal void app_remember_file(App *app);

internal void app_watch_reset(App *app)
{
	snprintf(app->watch_path, sizeof(app->watch_path), "%s", app->diagram->file_path);
	app->watch_stamp = app_file_stamp(app->watch_path);
}

// NOTE: reload the open file in place: undoable (u brings the edits back), cameras stay put
internal b32 app_revert(App *app, b32 quiet)
{
	Diagram *dia = app->diagram;
	if(!dia->file_path[0]) { app_message(app, "no file to revert to (:open or :save one first)"); return false; }
	char path[sizeof(dia->file_path)];
	snprintf(path, sizeof(path), "%s", dia->file_path);
	diagram_push_undo(dia);
	if(!diagram_load_file(dia, path)) {
		app_message(app, "could not reload %s", path);
		return false;
	}
	app->active_node = app->active_edge = -1;
	app_watch_reset(app);
	app_message(app, quiet ? "reloaded %s (changed on disk)" : "reverted to %s", path);
	return true;
}

// NOTE: polled twice a second. a clean diagram follows the file, one with unsaved edits only says so
internal void app_watch_file(App *app)
{
	Diagram *dia = app->diagram;
	u64      now = time_now_ns();
	if(now < app->watch_next_ns) return;
	app->watch_next_ns = now + 500ull * 1000000ull;

	if(strcmp(app->watch_path, dia->file_path) != 0) { app_watch_reset(app); app_remember_file(app); return; } // opened / saved as
	if(!dia->file_path[0]) return;
	u64 stamp = app_file_stamp(dia->file_path);
	if(stamp == 0 || stamp == app->watch_stamp) return; // gone (mid save?) or unchanged
	// NOTE: not under an open editor or a drag, try again next poll
	if(app->overlay != UI_OVERLAY_NONE || app->canvas_drag != CANVAS_DRAG_NONE) return;
	if(app->settings.auto_revert && !dia->dirty) {
		app_revert(app, true);
	} else {
		app->watch_stamp = stamp; // say it once per change
		app_message(app, "%s changed on disk%s, :e! reloads it", dia->file_path, dia->dirty ? " (you have unsaved edits)" : "");
	}
}

//- session: saving, safe quit, the last file, a recovery copy of unsaved edits

internal void app_absolute_path(const char *in, char *out, u64 cap)
{
#if PLATFORM_WINDOWS
	if(!_fullpath(out, in, cap)) snprintf(out, cap, "%s", in);
	for(char *at = out; *at; ++at) if(*at == '\\') *at = '/';
#else
	char full[PATH_MAX];
	if(realpath(in, full)) snprintf(out, cap, "%s", full);
	else snprintf(out, cap, "%s", in);
#endif
}

internal void app_session_file(App *app, const char *name, char *out, u64 cap)
{
	snprintf(out, cap, Str8Fmt "/%s", Str8Arg(app->data_dir), name);
}

// NOTE: so a plain `design-it` reopens it next time
internal void app_remember_file(App *app)
{
	Diagram *dia = app->diagram;
	if(!dia->file_path[0]) return;
	char abs[1024], path[1100];
	app_absolute_path(dia->file_path, abs, sizeof(abs));
	app_session_file(app, "last_file", path, sizeof(path));
	FileWrite(str8(abs), str8(path));
}

internal b32 app_save(App *app, const char *arg)
{
	Diagram    *dia  = app->diagram;
	const char *path = (arg && arg[0]) ? arg : (dia->file_path[0] ? dia->file_path : "diagram.dit.txt");
	if(!diagram_save_file(dia, path)) { app_message(app, "failed to save %s", path); return false; }
	app_message(app, "saved %s", path);
	app_watch_reset(app);
	app_remember_file(app);
	return true;
}

internal void app_quit(App *app, b32 force)
{
	if(!force && app->diagram->dirty) {
		app_message(app, "unsaved edits: :w saves, :wq saves and quits, :q! quits anyway");
		return;
	}
	app->quit = true;
}

// NOTE: written when the app ends with unsaved edits (window closed, :q!), offered by :recover on
// the next start. recovery.path holds the file it belonged to (empty: never saved)
internal void app_write_recovery(App *app)
{
	Diagram     *dia     = app->diagram;
	ScratchArena scratch = ScratchGet();
	char         path[1100], owner[1100], abs[1024] = {};
	app_session_file(app, "recovery.dit.txt", path, sizeof(path));
	app_session_file(app, "recovery.path", owner, sizeof(owner));
	if(dia->file_path[0]) app_absolute_path(dia->file_path, abs, sizeof(abs));
	FileWrite(diagram_to_dsl(scratch.arena, dia), str8(path));
	FileWrite(str8(abs), str8(owner));
	scratch_end(&scratch);
}

internal void app_drop_recovery(App *app)
{
	ScratchArena scratch = ScratchGet();
	char         path[1100], owner[1100];
	app_session_file(app, "recovery.dit.txt", path, sizeof(path));
	app_session_file(app, "recovery.path", owner, sizeof(owner));
	FileDelete(scratch.arena, str8(path));
	FileDelete(scratch.arena, str8(owner));
	scratch_end(&scratch);
}

internal b32 app_has_recovery(App *app)
{
	char path[1100];
	app_session_file(app, "recovery.dit.txt", path, sizeof(path));
	return app_file_stamp(path) != 0;
}

internal void app_recover(App *app)
{
	Diagram     *dia     = app->diagram;
	ScratchArena scratch = ScratchGet();
	char         path[1100], owner_path[1100];
	app_session_file(app, "recovery.dit.txt", path, sizeof(path));
	app_session_file(app, "recovery.path", owner_path, sizeof(owner_path));
	if(!app_has_recovery(app)) { app_message(app, "nothing to recover"); scratch_end(&scratch); return; }
	String8 owner = FileLoad(scratch.arena, str8(owner_path));
	diagram_push_undo(dia);
	if(!diagram_load_file(dia, path)) { app_message(app, "could not read the recovery copy (%s)", path); scratch_end(&scratch); return; }
	// NOTE: back under its own name, still unsaved
	snprintf(dia->file_path, sizeof(dia->file_path), "%.*s", (int)Min(owner.size, (u64)sizeof(dia->file_path) - 1), owner.size ? (char *)owner.data : "");
	dia->dirty = true;
	app_drop_recovery(app);
	app_refit_canvases(app);
	app_message(app, "recovered unsaved edits%s%s, :w saves them", dia->file_path[0] ? " of " : "", dia->file_path);
	scratch_end(&scratch);
}

// NOTE: "name.dit.txt [+]" for the status line and the window title
internal String8 app_file_label(App *app, Arena *arena)
{
	Diagram    *dia  = app->diagram;
	const char *name = dia->file_path;
	for(const char *at = dia->file_path; *at; ++at) if(*at == '/' || *at == '\\') name = at + 1;
	return ui_format(arena, "%s%s", name[0] ? name : "[no file]", dia->dirty ? " [+]" : "");
}

internal void app_update_title(App *app)
{
	if(!app->window) return;
	ScratchArena scratch = ScratchGet();
	String8      label   = app_file_label(app, scratch.arena);
	char         title[256];
	snprintf(title, sizeof(title), "%.*s - design-it", (int)label.size, (char *)label.data);
	if(strcmp(title, app->title_last) != 0) {
		snprintf(app->title_last, sizeof(app->title_last), "%s", title);
		if(app->window) PlatformWindowSetTitle(app->window, title);
	}
	scratch_end(&scratch);
}

internal void app_handle_drops(App *app, PlatformInput *input)
{
	if(input->drop_count == 0) return;
	Log("drop: %u path(s), first: %s", input->drop_count, input->drop_paths[0]);
	// NOTE: one diagram per window for now, the first file wins
	app_open_file(app, input->drop_paths[0]);
	if(input->drop_count > 1) {
		app_message(app, "opened %s (%u files dropped, one diagram at a time)", input->drop_paths[0], input->drop_count);
	}
}

internal u32 command_parse_color(const char *t, b32 *ok)
{
	*ok = true;
	if(!t[0] || !strcmp(t, "default") || !strcmp(t, "none") || !strcmp(t, "0")) return 0;
	const char *at = (t[0] == '#') ? t + 1 : t;
	u32 n = (u32)strlen(at);
	if(n != 6 && n != 8) { *ok = false; return 0; }
	for(u32 i = 0; i < n; ++i) { char c = at[i]; if(!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) { *ok = false; return 0; } }
	u32 v = (u32)strtoul(at, NULL, 16);
	return n == 6 ? (v << 8) | 0xFF : v;
}

// NOTE: the drawing commands. they act on every selected node / edge (the active one counts)
internal void command_style(App *app, const char *cmd, const char *arg)
{
	Diagram *dia = app->diagram;
	char a1[48] = {}, a2[48] = {};
	const char *rest = dsl_read_quoted(arg, a1, sizeof(a1));
	dsl_read_quoted(rest, a2, sizeof(a2));
	u32 nodes = 0, edges = 0;
	for(u32 i = 0; i < dia->node_count; ++i) if(dia->nodes[i].alive && (dia->nodes[i].selected || (s32)i == app->active_node)) ++nodes;
	for(u32 i = 0; i < dia->edge_count; ++i) if(dia->edges[i].alive && (dia->edges[i].selected || (s32)i == app->active_edge)) ++edges;
	#define EACH_NODE for(u32 i = 0; i < dia->node_count; ++i) if(dia->nodes[i].alive && (dia->nodes[i].selected || (s32)i == app->active_node))
	#define EACH_EDGE for(u32 i = 0; i < dia->edge_count; ++i) if(dia->edges[i].alive && (dia->edges[i].selected || (s32)i == app->active_edge))

	if(!strcmp(cmd, "tool")) {
		if(!strcmp(a1, "line"))      app->canvas_tool = TOOL_LINE;
		else if(!strcmp(a1, "pen"))  app->canvas_tool = TOOL_PEN;
		else                         app->canvas_tool = TOOL_SELECT;
		app_message(app, "%s tool", app->canvas_tool == TOOL_LINE ? "line" : (app->canvas_tool == TOOL_PEN ? "pen" : "select"));
	} else if(!strcmp(cmd, "text")) {
		View *cv = find_canvas_view(app);
		b32 mouse = app->canvas_last_wx != 0.0f || app->canvas_last_wy != 0.0f;
		s32 ni = canvas_add_shape_at(app, mouse ? app->canvas_last_wx : (cv ? cv->cam_x : 0.0f), mouse ? app->canvas_last_wy : (cv ? cv->cam_y : 0.0f), SHAPE_TEXT, dsl_skip_ws(arg));
		if(ni >= 0 && arg[0]) app->overlay = UI_OVERLAY_NONE;
	} else if(!strcmp(cmd, "shape")) {
		s32 sh = node_shape_parse(a1);
		if(sh < 0) { app_message(app, "shapes: rect rounded ellipse circle diamond hexagon parallelogram cylinder text"); return; }
		app->shape_tool = sh == SHAPE_TEXT ? app->shape_tool : (u32)sh;
		if(!nodes) { app_message(app, "s now adds a %s", node_shape_name((u32)sh)); return; }
		diagram_push_undo(dia);
		EACH_NODE {
			DiagramNode *n = &dia->nodes[i];
			if(n->kind == NODE_POINT || n->kind == NODE_SKETCH || n->kind == NODE_MODULE) continue;
			// NOTE: a box becomes a shape: its name stays, the sections stay in the file (kind h/l brings them back)
			n->kind  = NODE_SHAPE;
			n->shape = (u32)sh;
			n->manual_size = false;
			diagram_measure_node(dia, (s32)i);
		}
		++dia->version;
		app_message(app, "shape: %s", node_shape_name((u32)sh));
	} else if(!strcmp(cmd, "ends")) {
		if(!edges) { app_message(app, "select an edge first"); return; }
		s32 h1 = a1[0] ? edge_head_parse(a1) : -1, h2 = a2[0] ? edge_head_parse(a2) : -1;
		if(h1 < 0 || (a2[0] && h2 < 0)) { app_message(app, "heads: none arrow filled triangle diamond odiamond circle dot one only-one zero-one many one-many zero-many (or 1 0..1 1..* 0..* || o{ |{)"); return; }
		diagram_push_undo(dia);
		EACH_EDGE {
			dia->edges[i].src_head = (u32)h1;
			if(h2 >= 0) dia->edges[i].dst_head = (u32)h2;
		}
		++dia->version;
		app_message(app, "ends: %s  %s", edge_head_name((u32)h1), h2 >= 0 ? edge_head_name((u32)h2) : "");
	} else if(!strcmp(cmd, "line")) {
		s32 ls = -1;
		for(u32 k = 0; k < LINE_STYLE_COUNT; ++k) if(!strcasecmp(a1, line_style_name(k))) ls = (s32)k;
		if(ls < 0 || !edges) { app_message(app, edges ? "line: solid dashed dotted default" : "select an edge first"); return; }
		diagram_push_undo(dia);
		EACH_EDGE dia->edges[i].line_style = (u32)ls;
		++dia->version;
	} else if(!strcmp(cmd, "width")) {
		f32 w = Clamp((f32)atof(a1), 0.0f, 24.0f);
		if(!edges && !nodes) { app_message(app, "select something first"); return; }
		diagram_push_undo(dia);
		EACH_EDGE dia->edges[i].width = w;
		if(!edges) EACH_NODE dia->nodes[i].border_width = w;
		++dia->version;
	} else if(!strcmp(cmd, "fill") || !strcmp(cmd, "textcolor")) {
		b32 ok;
		u32 c = command_parse_color(a1, &ok);
		if(!ok || !nodes) { app_message(app, nodes ? "a color: #rrggbb, #rrggbbaa or default" : "select a node first"); return; }
		diagram_push_undo(dia);
		EACH_NODE { if(cmd[0] == 'f') dia->nodes[i].fill = c; else dia->nodes[i].text_color = c; }
		++dia->version;
	} else if(!strcmp(cmd, "font")) {
		if(!nodes) { app_message(app, "select a node first"); return; }
		diagram_push_undo(dia);
		EACH_NODE { dia->nodes[i].font_size = Clamp((f32)atof(a1), 0.0f, 120.0f); diagram_measure_node(dia, (s32)i); }
		++dia->version;
	} else if(!strcmp(cmd, "align")) {
		// NOTE: :align left / right / top ... lines nodes up (the layout command), :align text-left etc. the text
		s32 ta = -1;
		if(!strncmp(a1, "text-", 5)) for(u32 k = 0; k < TEXT_ALIGN_COUNT; ++k) if(!strcasecmp(a1 + 5, text_align_name(k))) ta = (s32)k;
		if(ta < 0) { app_message(app, "text alignment: text-left text-center text-right text-auto"); return; }
		diagram_push_undo(dia);
		EACH_NODE dia->nodes[i].text_align = (u32)ta;
		++dia->version;
	}
	dia->dirty = true;
	#undef EACH_NODE
	#undef EACH_EDGE
}

internal void command_run(App *app)
{
	Diagram *dia = app->diagram;
	char text[sizeof(app->input) + 1];
	MemCpy(text, app->input, app->input_size);
	text[app->input_size] = 0;
	char *arg = strchr(text, ' ');
	if(arg) { *arg++ = 0; while(*arg == ' ') ++arg; }

	if(!strcmp(text, "q") || !strcmp(text, "qa")) {
		app_quit(app, false);
	} else if(!strcmp(text, "q!") || !strcmp(text, "qa!")) {
		app_quit(app, true);
	} else if(!strcmp(text, "wq") || !strcmp(text, "x")) {
		if(app_save(app, arg)) app_quit(app, true);
	} else if(!strcmp(text, "w")) {
		app_save(app, arg);
	} else if(!strcmp(text, "recover")) {
		app_recover(app);
	} else if(!strcmp(text, "messages") || !strcmp(text, "mes")) {
		app->overlay = UI_OVERLAY_MESSAGES;
	} else if((!strcmp(text, "view") || !strcmp(text, "vs") || !strcmp(text, "sp")) && arg && arg[0]) {
		ViewType type;
		if(view_resolve(arg, &type)) {
			if(!strcmp(text, "vs")) layout_split_with(&app->layout, (ViewKind)type.kind, 0, type.group);
			else if(!strcmp(text, "sp")) layout_split_with(&app->layout, (ViewKind)type.kind, 1, type.group);
			else layout_open(&app->layout, (ViewKind)type.kind, type.group);
		} else {
			app_message(app, "unknown view: %s", arg);
		}
	} else if(!strcmp(text, "set") && arg) {
		if(settings_set(&app->settings, arg)) { app_apply_settings(app); app_message(app, "set %s", arg); }
		else app_message(app, "unknown setting or value: %s", arg);
	} else if(!strcmp(text, "zoom") && arg) {
		app->settings.zoom = (f32)atof(arg);
		app_apply_settings(app);
	} else if(!strcmp(text, "layout")) {
		diagram_push_undo(dia);
		if(!arg || !strcasecmp(arg, "layered") || !strcasecmp(arg, "td")) diagram_layout_layered(dia, false);
		else if(!strcasecmp(arg, "lr")) diagram_layout_layered(dia, true);
		else if(!strcasecmp(arg, "force")) diagram_layout_force(dia, 60);
		else if(!strcasecmp(arg, "grid")) diagram_layout_grid(dia);
		else if(!strncasecmp(arg, "seq", 3)) diagram_layout_lifelines_beside(dia);
		for(u32 i = 0; i < UI_MAX_VIEWS; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
		app_message(app, "layout complete in %.2f ms", dia->layout_ms);
	} else if(!strcmp(text, "route") && arg) {
		if(!strncasecmp(arg, "ortho", 5))      dia->default_routing = ROUTE_ORTHOGONAL;
		else if(!strncasecmp(arg, "str", 3))   dia->default_routing = ROUTE_STRAIGHT;
		else if(!strncasecmp(arg, "bez", 3))   dia->default_routing = ROUTE_BEZIER;
		app->settings.default_routing = dia->default_routing;
		app_message(app, "routing: %s", edge_routing_name(dia->default_routing));
	} else if(!strcmp(text, "align") && arg && strncmp(arg, "text-", 5) != 0) {
		diagram_push_undo(dia);
		if(!strcasecmp(arg, "left")) diagram_align_selected(dia, ALIGN_LEFT);
		else if(!strcasecmp(arg, "right")) diagram_align_selected(dia, ALIGN_RIGHT);
		else if(!strcasecmp(arg, "top")) diagram_align_selected(dia, ALIGN_TOP);
		else if(!strcasecmp(arg, "bot") || !strcasecmp(arg, "bottom")) diagram_align_selected(dia, ALIGN_BOTTOM);
		else if(!strcasecmp(arg, "cx")) diagram_align_selected(dia, ALIGN_CENTER_X);
		else if(!strcasecmp(arg, "cy")) diagram_align_selected(dia, ALIGN_CENTER_Y);
		else if(!strcasecmp(arg, "dh")) diagram_align_selected(dia, DISTRIBUTE_H);
		else if(!strcasecmp(arg, "dv")) diagram_align_selected(dia, DISTRIBUTE_V);
	} else if(!strcmp(text, "add") && arg) {
		char kind_s[32] = {};
		const char *rest = dsl_read_quoted(arg, kind_s, sizeof(kind_s));
		rest = dsl_skip_ws(rest);
		s32 k  = dsl_match_node_kind(kind_s);
		s32 sh = (k < 0) ? node_shape_parse(kind_s) : -1;
		View *cv = find_canvas_view(app);
		if(sh >= 0 || k == NODE_SHAPE) {
			canvas_add_shape_at(app, cv ? cv->cam_x : 100.0f, cv ? cv->cam_y : 100.0f, sh >= 0 ? (u32)sh : app->shape_tool, rest);
			if(rest[0]) app->overlay = UI_OVERLAY_NONE; // the text was given: nothing to type
			return;
		}
		if(k < 0) { k = NODE_STRUCT; rest = arg; }
		app->add_kind = (u32)k;
		diagram_push_undo(dia);
		s32 ni = diagram_add_node(dia, (NodeKind)k, rest[0] ? rest : node_kind_name((u32)k), cv ? cv->cam_x - 100.0f : 100.0f, cv ? cv->cam_y - 40.0f : 100.0f);
		if(ni >= 0) {
			diagram_clear_selection(dia);
			dia->nodes[ni].selected = true;
			app->active_node        = ni;
			app->active_edge        = -1;
			app_message(app, "added %s \"%s\"", node_kind_name((u32)k), dia->nodes[ni].name);
		}
	} else if(!strcmp(text, "connect") && arg) {
		char k1[48] = {}, k2[48] = {}, k3[24] = {};
		const char *p = dsl_read_quoted(arg, k1, sizeof(k1));
		p = dsl_read_quoted(p, k2, sizeof(k2));
		dsl_read_quoted(p, k3, sizeof(k3));
		s32 a = diagram_find_node_by_key(dia, k1), b = diagram_find_node_by_key(dia, k2);
		if(a >= 0 && b >= 0) {
			s32 ek = k3[0] ? dsl_match_edge_sym(k3) : (s32)app->canvas_connect_kind;
			if(ek < 0) ek = EDGE_ASSOCIATION;
			diagram_push_undo(dia);
			s32 ei = diagram_add_edge(dia, a, b, (EdgeKind)ek, "");
			if(!k3[0]) edge_new_defaults(dia, ei);
			app_message(app, "connected %s %s %s", k1, edge_kind_symbol((u32)ek), k2);
		} else {
			app_message(app, "node key not found (check Source view for keys)");
		}
	} else if(!strcmp(text, "tpl") && arg) {
		diagram_push_undo(dia);
		if(diagram_load_template(dia, arg)) {
			app->active_node = app->active_edge = -1;
			for(u32 i = 0; i < UI_MAX_VIEWS; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
			app_message(app, "loaded template: %s (%u nodes, %u edges)", arg, dia->live_nodes, dia->live_edges);
		} else {
			app_message(app, "unknown template: %s", arg);
		}
	} else if(!strcmp(text, "scan") && arg) {
		diagram_push_undo(dia);
		u32 found = diagram_scan_cpp(dia, arg);
		app->active_node = app->active_edge = -1;
		for(u32 i = 0; i < UI_MAX_VIEWS; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
		app_message(app, "scanned %s -> %u nodes, %u edges", arg, found, dia->live_edges);
	} else if(!strcmp(text, "save")) {
		app_save(app, arg);
	} else if(!strcmp(text, "help")) {
		app_open_help(app, arg);
	} else if(!strcmp(text, "e!") || !strcmp(text, "revert")) {
		app_revert(app, false);
	} else if(!strcmp(text, "e")) {
		if(arg && arg[0]) app_open_file(app, arg);
		else if(dia->dirty) app_message(app, "unsaved edits, :e! throws them away (u undoes that)");
		else app_revert(app, false);
	} else if(!strcmp(text, "open") && arg) {
		app_open_file(app, arg);
	} else if(!strcmp(text, "export") && arg) {
		// :export <file> [option]: png takes a scale, mermaid a style
		char path[512], option[32] = {};
		const char *rest = dsl_read_quoted(arg, path, sizeof(path));
		dsl_read_quoted(rest, option, sizeof(option));
		if(path_has_extension(path, ".png")) {
			png_export_begin(app, path, option[0] ? (f32)atof(option) : 2.0f);
		} else {
			char message[256];
			diagram_export_by_extension(dia, path, option, app->settings.colors, message, sizeof(message));
			app_message(app, "%s", message);
		}
	} else if(!strcmp(text, "import") && arg) {
		ScratchArena sc = ScratchGet();
		String8 file = FileLoad(sc.arena, str8(arg));
		if(!file.size) app_message(app, "could not read %s", arg);
		else {
			// NOTE: through the clipboard path: same format detection, layout and placement
			free(app->clip);
			app->clip      = (char *)malloc(file.size + 1);
			app->clip_size = app->clip ? file.size : 0;
			if(app->clip) { MemCpy(app->clip, file.data, file.size); app->clip[file.size] = 0; }
			u64 keep = app->clip_system_hash;
			app->clip_system_hash = 0;
			PlatformWindow *window = app->window;
			app->window = NULL; // read the register, not the system clipboard
			View *cv = find_canvas_view(app);
			app_paste(app, true, cv ? cv->cam_x : 0.0f, cv ? cv->cam_y : 0.0f);
			app->window = window;
			app->clip_system_hash = keep;
		}
		scratch_end(&sc);
	} else if(!strcmp(text, "doc")) {
		if(app->active_node >= 0 && dia->nodes[app->active_node].alive) doc_edit_open(app, DOC_TARGET_NODE, app->active_node);
		else if(app->active_edge >= 0 && dia->edges[app->active_edge].alive) doc_edit_open(app, DOC_TARGET_EDGE, app->active_edge);
		else doc_edit_open(app, DOC_TARGET_DIAGRAM, -1);
	} else if(!strcmp(text, "link")) {
		if(app->active_node < 0 || !dia->nodes[app->active_node].alive) app_message(app, "select a node first");
		else {
			diagram_push_undo(dia);
			snprintf(dia->nodes[app->active_node].link, sizeof(dia->nodes[app->active_node].link), "%s", arg ? arg : "");
			dia->dirty = true;
			++dia->version;
			app_message(app, arg && arg[0] ? "link: %s" : "link cleared", arg ? arg : "");
		}
	} else if(!strcmp(text, "clone")) {
		repo_clone(app, arg);
	} else if(!strcmp(text, "relink")) {
		repo_relink(app);
	} else if(!strcmp(text, "open") && (!arg || !arg[0])) {
		app_open_file_dialog(app);
	} else if(!strcmp(text, "browse")) {
		app_open_link(app, app->active_node, true);
	} else if(!strcmp(text, "src")) {
		app_open_link(app, app->active_node, false);
	} else if(!strcmp(text, "repo")) {
		if(!arg || !arg[0]) {
			char root[1024];
			diagram_link_root(dia, root, sizeof(root));
			app_message(app, "repo: %s @ %s, links from %s", dia->repo[0] ? dia->repo : "(none)", dia->repo_ref[0] ? dia->repo_ref : "HEAD", root);
		} else if(!strcmp(arg, "clear")) {
			dia->repo[0] = dia->repo_ref[0] = 0;
			dia->dirty = true;
			app_message(app, "repo cleared");
		} else if(!strcmp(arg, "detect")) {
			char base[1024], top[1024];
			diagram_link_root(dia, base, sizeof(base));
			dia->repo[0] = dia->repo_ref[0] = 0;
			if(diagram_detect_repo(dia, base, top, sizeof(top))) app_message(app, "repo: %s @ %s (from %s/.git)", dia->repo[0] ? dia->repo : "(no remote)", dia->repo_ref[0] ? dia->repo_ref : "HEAD", top);
			else app_message(app, "no git checkout around %s", base);
			dia->dirty = true;
		} else {
			char url[256] = {}, ref[64] = {};
			const char *rest = dsl_read_quoted(arg, url, sizeof(url));
			dsl_read_quoted(rest, ref, sizeof(ref));
			snprintf(dia->repo, sizeof(dia->repo), "%s", url);
			if(ref[0]) snprintf(dia->repo_ref, sizeof(dia->repo_ref), "%s", ref);
			dia->dirty = true;
			app_message(app, "repo: %s @ %s", dia->repo, dia->repo_ref[0] ? dia->repo_ref : "HEAD");
		}
	} else if(!strcmp(text, "root")) {
		snprintf(dia->repo_root, sizeof(dia->repo_root), "%s", arg ? arg : "");
		dia->dirty = true;
		char root[1024];
		diagram_link_root(dia, root, sizeof(root));
		app_message(app, "links resolve from %s", root);
	} else if(!strcmp(text, "copy")) {
		u32 n = app_copy_selection(app, true);
		app_message(app, n ? "copied %u node(s)" : "nothing selected", n);
	} else if(!strcmp(text, "paste")) {
		View *cv = find_canvas_view(app);
		app_paste(app, true, cv ? cv->cam_x : 0.0f, cv ? cv->cam_y : 0.0f);
	} else if(!strcmp(text, "straighten")) {
		diagram_push_undo(dia);
		u32 n = 0;
		for(u32 i = 0; i < dia->edge_count; ++i) {
			DiagramEdge *e = &dia->edges[i];
			if(!e->alive || !e->waypoint_count) continue;
			if(e->selected || (s32)i == app->active_edge || dia->nodes[e->src].selected || dia->nodes[e->dst].selected) { e->waypoint_count = 0; ++n; }
		}
		++dia->version;
		app_message(app, "straightened %u edge(s)", n);
	} else if(!strcmp(text, "seq")) {
		diagram_push_undo(dia);
		f32 x0 = 1e9f, y0 = 1e9f;
		for(u32 i = 0; i < dia->node_count; ++i) {
			if(dia->nodes[i].alive && node_kind_is_lifeline(dia->nodes[i].kind)) { x0 = Min(x0, dia->nodes[i].x); y0 = Min(y0, dia->nodes[i].y); }
		}
		if(x0 > 1e8f) app_message(app, "no lifelines (add one: :add lifeline Client)");
		else { diagram_layout_sequence(dia, x0, y0); app_message(app, "sequence re-spaced"); }
	} else if(!strcmp(text, "focus")) {
		dia->focus_mode = !dia->focus_mode;
		app_message(app, "focus mode: %s", dia->focus_mode ? "on" : "off");
	} else if(!strcmp(text, "fit")) {
		View *cv = find_canvas_view(app);
		if(cv) canvas_fit_view(app, cv, false);
	} else if(!strcmp(text, "clear")) {
		diagram_push_undo(dia);
		diagram_clear(dia);
		app->active_node = app->active_edge = -1;
		app_message(app, "cleared diagram");
	} else if(!strcmp(text, "columns")) {
		s32 v = panel_active_view(&app->layout, app->layout.focused);
		if(v >= 0) app->layout.views[v].column_count = 0;
	} else if(!strcmp(text, "reset")) {
		ui_layout_default(&app->layout);
	} else if(!strcmp(text, "kind") && arg) {
		s32 k = dsl_match_node_kind(arg);
		s32 sh = (k < 0) ? node_shape_parse(arg) : -1;
		if(sh >= 0) { command_style(app, "shape", arg); return; }
		if(k < 0 || k == NODE_POINT || k == NODE_SKETCH) { app_message(app, "kinds: struct class interface enum module system storage state note lifeline actor entity shape"); return; }
		diagram_push_undo(dia);
		u32 changed = 0;
		for(u32 i = 0; i < dia->node_count; ++i) {
			DiagramNode *n = &dia->nodes[i];
			if(!n->alive || !(n->selected || (s32)i == app->active_node) || n->kind == NODE_POINT || n->kind == NODE_SKETCH) continue;
			n->kind = (u32)k;
			if(k != NODE_SHAPE) n->manual_size = false;
			diagram_measure_node(dia, (s32)i);
			++changed;
		}
		diagram_fit_containers(dia);
		++dia->version;
		app_message(app, changed ? "kind: %s" : "select a node first", node_kind_name((u32)k));
	} else if(!strcmp(text, "shape") || !strcmp(text, "text") || !strcmp(text, "tool") || !strcmp(text, "ends") || !strcmp(text, "line") ||
	          !strcmp(text, "width") || !strcmp(text, "fill") || !strcmp(text, "textcolor") || !strcmp(text, "font") || !strcmp(text, "align")) {
		command_style(app, text, arg ? arg : "");
	} else if(!strcmp(text, "close") || !strcmp(text, "clo")) {
		Layout *layout = &app->layout;
		Panel  *p      = &layout->panels[layout->focused];
		if(p->kind == PANEL_LEAF && p->tab_count && !panel_is_bar(layout, layout->focused)) {
			ScratchArena sc    = ScratchGet();
			String8      title = view_title(sc.arena, &layout->views[p->tabs[p->active_tab]]);
			app_message(app, "closed %.*s  (:view <name> opens it again, :reset brings the default layout back)", (int)title.size, title.data);
			scratch_end(&sc);
			layout_close_view(layout, layout->focused, p->active_tab);
		} else {
			app_message(app, "no tab to close here");
		}
	} else if(!strcmp(text, "only") || !strcmp(text, "on")) {
		Layout *layout = &app->layout;
		Panel  *p      = &layout->panels[layout->focused];
		if(p->kind == PANEL_LEAF && p->tab_count > 1) {
			u8  keep   = p->tabs[p->active_tab];
			u32 closed = 0;
			for(u32 t = p->tab_count; t-- > 0;) {
				if(p->tabs[t] == keep) continue;
				layout->views[p->tabs[t]].kind = VIEW_NONE;
				layout_remove_tab(layout, layout->focused, t);
				++closed;
			}
			p->active_tab = 0;
			app_message(app, "closed %u other tab(s)", closed);
		}
	} else if(text[0]) {
		app_message(app, "not a command: %s", text);
	}
}

// NOTE: :messages, oldest at the top, newest at the bottom, as many as fit
internal void messages_draw(App *app, PlatformInput *input, Rect window)
{
	DrawList   *d     = &app->draw;
	FontSystem *fonts = &app->fonts;
	u32 total = Min(app->message_log_total, (u32)UI_MESSAGE_LOG);
	u32 fit   = (u32)Max((rect_h(window) * 0.7f - 40.0f) / UI_ROW_H, 1.0f);
	u32 shown = Min(total, fit);
	f32 w     = Min(760.0f, rect_w(window) - 40);
	f32 h     = 36 + (f32)Max(shown, 1u) * UI_ROW_H + 8;
	Rect box  = {window.x0 + (rect_w(window) - w) * 0.5f, window.y0 + rect_h(window) * 0.12f, 0, 0};
	box.x1 = box.x0 + w;
	box.y1 = box.y0 + h;
	draw_rect(d, window, 0x00000066u, 0);
	draw_shadow(d, box, 0x000000AAu, 0, 18);
	draw_rect(d, box, COLOR_TAB_ACTIVE, 0);
	draw_border(d, box, COLOR_FOCUS_EDGE, 0, 1);
	f32 base = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, box.y0, 32);
	draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, box.x0 + 14, base, str8("messages  (esc or tap outside closes)"), COLOR_TEXT_DIM);
	f32 y = box.y0 + 32;
	if(!total) draw_text(d, fonts, FONT_REGULAR, UI_FONT, box.x0 + 14, ui_baseline(app, FONT_REGULAR, UI_FONT, y, UI_ROW_H), str8("no messages yet"), COLOR_TEXT_DIM);
	for(u32 i = 0; i < shown; ++i) {
		u32 index = app->message_log_total - shown + i;
		f32 b     = ui_baseline(app, FONT_REGULAR, UI_FONT, y, UI_ROW_H);
		draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT, box.x0 + 14, b, w - 28, str8(app->message_log[index % UI_MESSAGE_LOG]), i + 1 == shown ? COLOR_TEXT : COLOR_TEXT_DIM);
		y += UI_ROW_H;
	}
	if(!app->overlay_opened && ButtonPressed(input->mouse[0]) && !ui_hovered(input, box)) app->overlay = UI_OVERLAY_NONE;
}

internal void draw_overlay(App *app, PlatformInput *input, Rect window)
{
	if(app->overlay == UI_OVERLAY_NONE) return;
	if(app->overlay == UI_OVERLAY_DOC) { doc_edit_draw(app, input, window); return; }
	if(app->overlay == UI_OVERLAY_EDIT && app->edit_inline && app->edit_drawn) return;
	if(app->overlay == UI_OVERLAY_MESSAGES) { messages_draw(app, input, window); return; }
	if(app->overlay == UI_OVERLAY_MENU) { menu_draw(app, input, window); return; }
	if(app->overlay == UI_OVERLAY_LINKS) { links_draw(app, input, window); return; }
	DrawList    *d       = &app->draw;
	FontSystem  *fonts   = &app->fonts;
	Diagram     *dia     = app->diagram;
	ScratchArena scratch = ScratchGet();

	CompletionList *completions = NULL;
	u32             shown       = (app->overlay == UI_OVERLAY_SEARCH) ? Min(app->result_count, 12u) : 0;
	u32             ccount      = 0;
	const CommandDesc *usage    = NULL; // the typed command, for its usage line
	if(app->overlay == UI_OVERLAY_COMMAND) {
		completions        = PushStruct(scratch.arena, CompletionList);
		ccount             = command_completions(app, scratch.arena, completions);
		app->result_cursor = (ccount == 0) ? 0 : Clamp(app->result_cursor, 0, (s32)ccount - 1);
		shown              = Min(ccount, 10u);
		u32 sp = 0;
		while(sp < app->input_size && app->input[sp] != ' ') ++sp;
		if(sp < app->input_size) usage = command_find(app->input, sp);
	}
	b32 footer = (app->overlay == UI_OVERLAY_COMMAND);
	b32 picker = link_picker_visible(app);
	u32 picks  = picker ? Min(app->link_picker.match_count, (u32)LINK_PICKER_SHOWN) : 0;
	if(picker) { shown = picks; footer = true; }

	f32  w   = Min(680.0f, rect_w(window) - 40);
	f32  h   = 40 + (f32)shown * UI_ROW_H + (shown ? 6 : 0) + (footer ? UI_ROW_H + 4 : 0) + ((footer && usage) ? UI_ROW_H : 0);
	Rect box = {window.x0 + (rect_w(window) - w) * 0.5f, window.y0 + rect_h(window) * 0.16f, 0, 0};
	box.x1   = box.x0 + w;
	box.y1   = box.y0 + h;

	draw_rect(d, window, 0x00000066u, 0);
	draw_shadow(d, box, 0x000000AAu, 0, 18);
	draw_rect(d, box, COLOR_TAB_ACTIVE, 0);
	draw_border(d, box, COLOR_FOCUS_EDGE, 0, 1);

	String8 label = str8("/");
	if(app->overlay == UI_OVERLAY_COMMAND) label = str8(":");
	else if(picker) label = str8("link = ");
	else if(app->overlay == UI_OVERLAY_EDIT) label = str8("edit = ");

	f32 size = UI_FONT + 1;
	f32 base = ui_baseline(app, FONT_MONO, size, box.y0, 40);
	f32 lw   = draw_text(d, fonts, FONT_MONO, size, box.x0 + 14, base, label, COLOR_TEXT_DIM);
	{
		// NOTE: clipped to the box, scrolled so the caret stays in view. a block caret at the end,
		// a thin one inside the text
		Rect field = {box.x0 + 14 + lw, box.y0, box.x1 - 14, box.y0 + 40};
		f32  caret = input_draw(app, FONT_MONO, size, field, field.x0, base, COLOR_TEXT);
		f32  cw    = (app->input_cursor >= app->input_size) ? 8.0f : 1.5f;
		draw_clip_push(d, field);
		// NOTE: ghost text after the caret: the rest of the highlighted completion (tab or right
		// arrow takes it), or what the command expects next
		if(completions && app->input_cursor >= app->input_size && !app->complete_cycling && (app->input_size > 0 || app->complete_picked)) {
			String8 ghost = {};
			if(ccount) {
				Completion *c    = &completions->items[app->result_cursor];
				u32         tlen = app->input_size - Min(c->from, app->input_size);
				if(c->text.size > tlen && !strncasecmp((char *)c->text.data, app->input + c->from, tlen)) ghost = ToString8Size(c->text.data + tlen, c->text.size - tlen);
			} else if(usage && app->input_size > 0 && app->input[app->input_size - 1] == ' ') {
				u32 sp = 0;
				while(sp < app->input_size && app->input[sp] != ' ') ++sp;
				b32 only = true;
				for(u32 i = sp; i < app->input_size; ++i) if(app->input[i] != ' ') only = false;
				if(only) ghost = str8((char *)usage->args);
			}
			if(ghost.size) draw_text(d, fonts, FONT_MONO, size, caret + 1, base, ghost, COLOR_TEXT_FAINT);
		}
		draw_rect(d, Rect{caret + 1, box.y0 + 11, caret + 1 + cw, box.y0 + 29}, 0xFFFFFF99u, 0);
		draw_clip_pop(d);
	}

	f32 y = box.y0 + 40;
	if(picker) {
		LinkPicker *lp   = &app->link_picker;
		Rect        list = {box.x0 + 4, y, box.x1 - 4, y + (f32)picks * UI_ROW_H};
		if(picks && link_picker_draw(app, input, list, picks)) {
			app->overlay = UI_OVERLAY_NONE;
			edit_accept(app);
			scratch_end(&scratch);
			return;
		}
		y += (f32)picks * UI_ROW_H + (picks ? 6 : 0);
		// footer: where the files come from, and the keys
		Rect foot = {box.x0 + 1, y + 2, box.x1 - 1, box.y1 - 1};
		draw_rect(d, foot, COLOR_PANEL, 0);
		draw_rect(d, Rect{foot.x0, foot.y0, foot.x1, foot.y0 + 1}, COLOR_PANEL_EDGE, 0);
		f32 fb = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, foot.y0, rect_h(foot));
		String8 where = lp->file_count == 0 ? ui_format(scratch.arena, "no files in %s", lp->root)
		              : ui_format(scratch.arena, "%u%s / %u%s  in %s", lp->match_count, lp->match_count == LINK_PICKER_MAX_PICKS ? "+" : "", lp->file_count, lp->truncated ? "+" : "", lp->root);
		const char *keys = lp->match_count ? "tab  fill    enter  link    :42  line" : "enter  link    esc  cancel";
		String8 ks = str8((char *)keys);
		f32     kw = font_measure(fonts, FONT_MONO, UI_FONT_SMALL, ks);
		f32     kx = Max(foot.x1 - 13 - kw, foot.x0 + rect_w(foot) * 0.5f);
		draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, foot.x0 + 13, fb, kx - foot.x0 - 33, where, COLOR_TEXT_FAINT);
		draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, kx, fb, foot.x1 - 13 - kx, ks, COLOR_TEXT_DIM);
		shown = 0;
	}
	if(completions) {
		// NOTE: the list scrolls (wheel, or the highlight leaving it), the highlight stays in view
		Rect list = {box.x0 + 4, y, box.x1 - 4, y + (f32)shown * UI_ROW_H};
		s32  max_first = (s32)ccount - (s32)shown;
		local_persist s32 seen_cursor = -1;
		if(ui_hovered(input, list) && input->scroll_y != 0.0f) {
			app->complete_first += (input->scroll_y > 0) ? 2 : -2;
		} else if(seen_cursor != app->result_cursor) {
			if(app->result_cursor < app->complete_first) app->complete_first = app->result_cursor;
			if(app->result_cursor >= app->complete_first + (s32)shown) app->complete_first = app->result_cursor - (s32)shown + 1;
		}
		seen_cursor = app->result_cursor;
		// NOTE: an empty bar has no highlight until one is picked, enter just closes it
		b32 lit = app->input_size > 0 || app->complete_picked || app->complete_cycling;
		app->complete_first = Clamp(app->complete_first, 0, Max(max_first, 0));

		for(u32 row = 0; row < shown; ++row) {
			u32         index = (u32)app->complete_first + row;
			Completion *item  = &completions->items[index];
			Rect        rect  = {box.x0 + 4, y, box.x1 - 10, y + UI_ROW_H};
			b32         cur   = lit && (s32)index == app->result_cursor;
			b32         hov   = ui_hovered(input, rect);
			if(cur) draw_rect(d, rect, COLOR_SELECTED, 0);
			else if(hov) draw_rect(d, rect, COLOR_HOVER, 0);
			if(cur) draw_rect(d, Rect{rect.x0, rect.y0, rect.x0 + 2, rect.y1}, COLOR_ACCENT, 0);
			f32 b = ui_baseline(app, FONT_MONO, UI_FONT, y, UI_ROW_H);
			f32 x = rect.x0 + 10;

			// the part that matched what is typed, in the accent color
			const char *token = app->complete_cycling ? app->complete_base + Min(item->from, app->complete_base_size) : app->input + Min(item->from, app->input_size);
			u32         tlen  = app->complete_cycling ? app->complete_base_size - Min(item->from, app->complete_base_size) : app->input_size - Min(item->from, app->input_size);
			u64         at    = item->text.size;
			if(tlen && tlen <= item->text.size) {
				for(u64 k = 0; k + tlen <= item->text.size; ++k) if(!strncasecmp((char *)item->text.data + k, token, tlen)) { at = k; break; }
			}
			if(at < item->text.size) {
				x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, ToString8Size(item->text.data, at), COLOR_TEXT);
				x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, ToString8Size(item->text.data + at, tlen), COLOR_ACCENT);
				x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, ToString8Size(item->text.data + at + tlen, item->text.size - at - tlen), COLOR_TEXT);
			} else {
				x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, item->text, COLOR_TEXT);
			}
			if(item->suffix == '/') x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, str8("/"), COLOR_TEXT_DIM);
			f32 dx = Max(x - rect.x0 + 20, rect_w(rect) * 0.26f);
			draw_text_fit(d, fonts, item->recent ? FONT_MONO : FONT_REGULAR, UI_FONT_SMALL, rect.x0 + dx, b, rect_w(rect) - dx - 10, item->detail, item->recent ? COLOR_TEXT_FAINT : COLOR_TEXT_DIM);
			y += UI_ROW_H;
			if(hov && ButtonPressed(input->mouse[0])) { command_enter(app, (s32)index); break; }
		}
		if(ccount > shown && shown) {
			f32 track = (f32)shown * UI_ROW_H;
			f32 th    = Max(track * (f32)shown / (f32)ccount, 14.0f);
			f32 ty    = list.y0 + (track - th) * ((f32)app->complete_first / (f32)Max(max_first, 1));
			draw_rect(d, Rect{box.x1 - 7, ty, box.x1 - 4, ty + th}, COLOR_TRACK, 0);
		}
		if(shown) y += 6;

		if(usage) {
			f32 b = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, y, UI_ROW_H);
			f32 x = box.x0 + 14;
			x += draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, x, b, ui_format(scratch.arena, ":%s %s", usage->name, usage->args), COLOR_TEXT);
			draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT_SMALL, x + 14, b, box.x1 - x - 28, str8((char *)usage->help), COLOR_TEXT_DIM);
			y += UI_ROW_H;
		}

		// footer: where in the list, and the keys that do something right now
		Rect foot = {box.x0 + 1, y + 2, box.x1 - 1, box.y1 - 1};
		draw_rect(d, foot, COLOR_PANEL, 0);
		draw_rect(d, Rect{foot.x0, foot.y0, foot.x1, foot.y0 + 1}, COLOR_PANEL_EDGE, 0);
		f32 fb = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, foot.y0, rect_h(foot));
		String8 where = !ccount ? str8("no matches") : (lit ? ui_format(scratch.arena, "%d / %u", app->result_cursor + 1, ccount) : ui_format(scratch.arena, "%u", ccount));
		f32 ww = draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, foot.x0 + 13, fb, where, COLOR_TEXT_FAINT);
		const char *keys = app->complete_cycling ? "tab / shift+tab  next / prev    enter  take it    esc  undo"
		                 : (ccount ? "tab  complete    up / down  pick    enter  run    esc  close"
		                           : "enter  run    esc  close");
		String8 ks  = str8((char *)keys);
		f32     kw  = font_measure(fonts, FONT_MONO, UI_FONT_SMALL, ks);
		f32     kx  = Max(foot.x1 - 13 - kw, foot.x0 + 13 + ww + 20);
		draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, kx, fb, foot.x1 - 13 - kx, ks, COLOR_TEXT_DIM);
		shown = 0;
	}
	if(shown) {
		// NOTE: the results scroll (wheel, or the highlight leaving the window), the highlight stays in view
		Rect list      = {box.x0 + 4, y, box.x1 - 4, y + (f32)shown * UI_ROW_H};
		s32  max_first = (s32)app->result_count - (s32)shown;
		local_persist s32 seen_search_cursor = -1;
		if(ui_hovered(input, list) && input->scroll_y != 0.0f) {
			app->complete_first += (input->scroll_y > 0) ? 2 : -2;
		} else if(seen_search_cursor != app->result_cursor) {
			if(app->result_cursor < app->complete_first) app->complete_first = app->result_cursor;
			if(app->result_cursor >= app->complete_first + (s32)shown) app->complete_first = app->result_cursor - (s32)shown + 1;
		}
		seen_search_cursor  = app->result_cursor;
		app->complete_first = Clamp(app->complete_first, 0, Max(max_first, 0));
		if(max_first > 0) {
			f32 track = (f32)shown * UI_ROW_H;
			f32 th    = Max(track * (f32)shown / (f32)app->result_count, 14.0f);
			f32 ty    = list.y0 + (track - th) * ((f32)app->complete_first / (f32)max_first);
			draw_rect(d, Rect{box.x1 - 7, ty, box.x1 - 4, ty + th}, COLOR_TRACK, 0);
		}
	}
	for(u32 row = 0; row < shown; ++row) {
		u32           index = (u32)app->complete_first + row;
		SearchResult *r     = &app->results[index];
		Rect          rect  = {box.x0 + 4, y, box.x1 - 10, y + UI_ROW_H};
		b32           cur   = (s32)index == app->result_cursor;
		if(cur) draw_rect(d, rect, COLOR_SELECTED, 0);
		else if(ui_hovered(input, rect)) draw_rect(d, rect, COLOR_HOVER, 0);
		if(cur) draw_rect(d, Rect{rect.x0, rect.y0, rect.x0 + 2, rect.y1}, COLOR_ACCENT, 0);
		if(ui_clicked(input, rect)) { search_accept(app, *r); app->overlay = UI_OVERLAY_NONE; }
		String8 kind = str8("node"), name = str8("");
		if(r->kind == 0) {
			kind = str8((char *)node_kind_name(dia->nodes[r->index].kind));
			name = str8(dia->nodes[r->index].name);
		} else if(r->kind == 1) {
			kind = str8("edge");
			name = ui_format(scratch.arena, "%s %s %s : %s", dia->nodes[dia->edges[r->index].src].name, edge_kind_symbol(dia->edges[r->index].kind), dia->nodes[dia->edges[r->index].dst].name, dia->edges[r->index].label);
		} else {
			kind = str8("member");
			name = ui_format(scratch.arena, "%s.%s : %s", dia->nodes[r->parent_node].name, dia->members[r->index].name, dia->members[r->index].type);
		}
		f32 b = ui_baseline(app, FONT_REGULAR, UI_FONT, y, UI_ROW_H);
		draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, rect.x0 + 10, b, kind, COLOR_TEXT_FAINT);
		draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT, rect.x0 + 86, b, rect_w(rect) - 96, name, COLOR_TEXT);
		y += UI_ROW_H;
	}
	// Clicking or tapping outside the modal overlay box dismisses it (essential on touch / iPadOS)
	if(!app->overlay_opened && ButtonPressed(input->mouse[0]) && !ui_hovered(input, box)) {
		if(app->overlay == UI_OVERLAY_EDIT) edit_accept(app);
		app->overlay = UI_OVERLAY_NONE;
	}
	scratch_end(&scratch);
}

//- keyboard (vim motions everywhere + canvas hotkeys)

internal View *focused_view(App *app)
{
	s32 view = panel_active_view(&app->layout, app->layout.focused);
	return view >= 0 ? &app->layout.views[view] : NULL;
}

//- one line text fields (command bar, search, inline edits): readline style editing

internal void input_clamp(App *app)
{
	app->input_size   = Min(app->input_size, (u32)sizeof(app->input) - 1);
	app->input_cursor = Min(app->input_cursor, app->input_size);
}

internal u32 input_prev_char(App *app, u32 at)
{
	while(at > 0 && ((u8)app->input[--at] & 0xC0) == 0x80) {}
	return at;
}

internal u32 input_next_char(App *app, u32 at)
{
	if(at < app->input_size) ++at;
	while(at < app->input_size && ((u8)app->input[at] & 0xC0) == 0x80) ++at;
	return at;
}

internal u32 input_prev_word(App *app, u32 at)
{
	while(at > 0 && app->input[at - 1] == ' ') --at;
	while(at > 0 && app->input[at - 1] != ' ') --at;
	return at;
}

internal u32 input_next_word(App *app, u32 at)
{
	while(at < app->input_size && app->input[at] == ' ') ++at;
	while(at < app->input_size && app->input[at] != ' ') ++at;
	return at;
}

// NOTE: removes [from, to) and leaves the cursor at from
internal void input_erase(App *app, u32 from, u32 to)
{
	if(to <= from) return;
	MemMove(app->input + from, app->input + to, app->input_size - to);
	app->input_size  -= to - from;
	app->input_cursor = from;
}

internal void input_insert(App *app, const char *text, u32 size)
{
	input_clamp(app);
	u32 take = Min(size, (u32)sizeof(app->input) - 1 - app->input_size);
	// NOTE: never split a utf-8 sequence when the field is full
	while(take > 0 && take < size && ((u8)text[take] & 0xC0) == 0x80) --take;
	MemMove(app->input + app->input_cursor + take, app->input + app->input_cursor, app->input_size - app->input_cursor);
	MemCpy(app->input + app->input_cursor, text, take);
	app->input_size   += take;
	app->input_cursor += take;
}

// NOTE: arrows / home / end move, ctrl+arrows by words, backspace / delete, ctrl+w / alt+backspace
// delete a word back, ctrl+u to the start, ctrl+a / ctrl+e like home / end. (ctrl+j / ctrl+k
// stay the list's up / down)
internal b32 input_edit_key(App *app, u32 sym, u32 mods)
{
	input_clamp(app);
	b32 ctrl = (mods & PLATFORM_MOD_CTRL) != 0, alt = (mods & PLATFORM_MOD_ALT) != 0;
	u32 at   = app->input_cursor;
	switch(sym) {
		case XKB_KEY_Left:      app->input_cursor = (ctrl || alt) ? input_prev_word(app, at) : input_prev_char(app, at); return true;
		case XKB_KEY_Right:     app->input_cursor = (ctrl || alt) ? input_next_word(app, at) : input_next_char(app, at); return true;
		case XKB_KEY_Home:      app->input_cursor = 0; return true;
		case XKB_KEY_End:       app->input_cursor = app->input_size; return true;
		case XKB_KEY_BackSpace: input_erase(app, (ctrl || alt) ? input_prev_word(app, at) : input_prev_char(app, at), at); return true;
		case XKB_KEY_Delete:    input_erase(app, at, (ctrl || alt) ? input_next_word(app, at) : input_next_char(app, at)); return true;
	}
	if(ctrl) {
		switch(sym) {
			case XKB_KEY_a: app->input_cursor = 0; return true;
			case XKB_KEY_e: app->input_cursor = app->input_size; return true;
			case XKB_KEY_b: app->input_cursor = input_prev_char(app, at); return true;
			case XKB_KEY_f: app->input_cursor = input_next_char(app, at); return true;
			case XKB_KEY_w: input_erase(app, input_prev_word(app, at), at); return true;
			case XKB_KEY_u: input_erase(app, 0, at); return true;
		}
	}
	return false;
}

// NOTE: draws a field's text clipped to it, scrolled so the caret stays in view. returns the caret x
internal f32 input_draw(App *app, FontKind font, f32 size, Rect field, f32 x, f32 base, u32 color)
{
	DrawList   *d     = &app->draw;
	FontSystem *fonts = &app->fonts;
	input_clamp(app);
	// NOTE: a line break shows as a return arrow (the field is one line)
	ScratchArena sc = ScratchGet();
	u8 *shown = PushArray(sc.arena, u8, app->input_size * 3 + 1);
	u32 shown_size = 0, caret_at = 0;
	for(u32 i = 0; i <= app->input_size; ++i) {
		if(i == app->input_cursor) caret_at = shown_size;
		if(i == app->input_size) break;
		if(app->input[i] == '\n') { shown[shown_size++] = 0xE2; shown[shown_size++] = 0x86; shown[shown_size++] = 0xB5; }
		else shown[shown_size++] = (u8)app->input[i];
	}
	String8 text  = ToString8Size(shown, shown_size);
	f32     caret = font_measure(fonts, font, size, ToString8Size(shown, caret_at));
	f32     room  = field.x1 - x - 10.0f;
	f32     shift = Max(caret - room, 0.0f);
	draw_clip_push(d, field);
	draw_text(d, fonts, font, size, x - shift, base, text, color);
	draw_clip_pop(d);
	scratch_end(&sc);
	return x - shift + caret;
}

internal void ui_keyboard_overlay(App *app, PlatformInput *input)
{
	if(app->overlay == UI_OVERLAY_DOC) { doc_edit_keys(app, input); return; }
	if(app->overlay == UI_OVERLAY_MENU) { menu_keys(app, input); return; }
	if(app->overlay == UI_OVERLAY_LINKS) { links_keys(app, input); return; }
	if(app->overlay == UI_OVERLAY_MESSAGES) {
		for(u32 index = 0; index < input->key_count; ++index) {
			u32 sym = input->keys[index].keysym;
			if(sym == XKB_KEY_Escape || sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter || sym == XKB_KEY_q) app->overlay = UI_OVERLAY_NONE;
		}
		return;
	}
	for(u32 index = 0; index < input->key_count; ++index) {
		PlatformKeyEvent *event = &input->keys[index];
		u32 sym  = event->keysym;
		b32 ctrl = (event->mods & PLATFORM_MOD_CTRL) != 0;

		if(sym == XKB_KEY_Escape || (ctrl && (sym == XKB_KEY_bracketleft || sym == XKB_KEY_c))) {
			// NOTE: esc while tab cycles puts back what was typed, the next one closes
			if(app->overlay == UI_OVERLAY_COMMAND && app->complete_cycling) {
				MemCpy(app->input, app->complete_base, app->complete_base_size);
				app->input_size   = app->complete_base_size;
				app->input_cursor = app->input_size;
				command_input_changed(app);
				continue;
			}
			if(app->overlay == UI_OVERLAY_EDIT) edit_cancel(app);
			app->overlay = UI_OVERLAY_NONE;
			return;
		}
		// NOTE: shift+enter: a line break in a shape's text
		if((sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) && (event->mods & PLATFORM_MOD_SHIFT) && app->overlay == UI_OVERLAY_EDIT &&
		   app->edit_kind == EDIT_NODE_NAME && app->edit_index >= 0 && app->diagram->nodes[app->edit_index].kind == NODE_SHAPE) {
			input_insert(app, "\n", 1);
			continue;
		}
		if(sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
			if(app->overlay == UI_OVERLAY_COMMAND) {
				command_enter(app);
				if(app->overlay == UI_OVERLAY_COMMAND) continue;
				return;
			}
			UIOverlay ov = app->overlay;
			app->overlay = UI_OVERLAY_NONE;
			if(ov == UI_OVERLAY_SEARCH && app->result_count > 0) search_accept(app, app->results[app->result_cursor]);
			else if(ov == UI_OVERLAY_EDIT) edit_accept(app);
			return;
		}
		if(sym == XKB_KEY_BackSpace && app->input_size == 0 && app->overlay != UI_OVERLAY_EDIT) { app->overlay = UI_OVERLAY_NONE; return; }
		if(ctrl && sym == XKB_KEY_v && app->window) {
			// NOTE: one line fields: newlines become spaces
			ScratchArena sc = ScratchGet();
			String8 paste = PlatformClipboardGet(app->window, sc.arena);
			char   *clean = PushArray(sc.arena, char, paste.size + 1);
			u32     n     = 0;
			for(u64 i = 0; i < paste.size; ++i) {
				char c = (char)paste.data[i];
				if(c == '\r') continue;
				clean[n++] = (c == '\n' || c == '\t') ? ' ' : c;
			}
			input_insert(app, clean, n);
			scratch_end(&sc);
			if(app->overlay == UI_OVERLAY_SEARCH) search_update(app);
			if(app->overlay == UI_OVERLAY_COMMAND) command_input_changed(app);
			if(link_picker_visible(app)) link_picker_update(app, true);
			continue;
		}
		if(app->overlay == UI_OVERLAY_COMMAND) {
			b32 shift = (event->mods & PLATFORM_MOD_SHIFT) != 0;
			if(sym == XKB_KEY_Tab && !shift) { command_tab(app, 1); continue; }
			if(sym == XKB_KEY_ISO_Left_Tab || (sym == XKB_KEY_Tab && shift)) { command_tab(app, -1); continue; }
			if(sym == XKB_KEY_Right && !ctrl && !app->complete_cycling && app->input_cursor >= app->input_size) {
				// NOTE: right arrow at the end takes the ghost text, like a shell
				ScratchArena    sc   = ScratchGet();
				CompletionList *list = PushStruct(sc.arena, CompletionList);
				u32             cnt  = command_completions(app, sc.arena, list);
				b32             took = false;
				if(cnt) {
					Completion *c    = &list->items[Clamp(app->result_cursor, 0, (s32)cnt - 1)];
					u32         tlen = app->input_size - Min(c->from, app->input_size);
					if(c->text.size > tlen && !strncasecmp((char *)c->text.data, app->input + c->from, tlen)) { command_accept_completion(app, c); took = true; }
				}
				scratch_end(&sc);
				if(took) continue;
			}
			s32 step = 0;
			if(sym == XKB_KEY_Down || (ctrl && (sym == XKB_KEY_n || sym == XKB_KEY_j))) step = 1;
			if(sym == XKB_KEY_Up   || (ctrl && (sym == XKB_KEY_p || sym == XKB_KEY_k))) step = -1;
			if(sym == XKB_KEY_Page_Down) step = 8;
			if(sym == XKB_KEY_Page_Up)   step = -8;
			if(step) {
				ScratchArena    sc   = ScratchGet();
				CompletionList *list = PushStruct(sc.arena, CompletionList);
				u32             cnt  = command_completions(app, sc.arena, list);
				if(cnt) {
					s32 next = app->result_cursor + step;
					if(!app->complete_picked && app->input_size == 0) next = (step > 0) ? 0 : (s32)cnt - 1; // first pick on an empty bar
					if(step == 1 || step == -1) next = (next + (s32)cnt) % (s32)cnt; // arrows wrap, pages stop
					app->result_cursor   = Clamp(next, 0, (s32)cnt - 1);
					app->complete_picked = true;
					if(app->complete_cycling) command_fill(app, &list->items[app->result_cursor]);
				}
				scratch_end(&sc);
				continue;
			}
		}
		if(link_picker_key(app, sym, event->mods)) continue;
		if(input_edit_key(app, sym, event->mods)) {
			if(app->overlay == UI_OVERLAY_COMMAND) command_input_changed(app);
			if(app->overlay == UI_OVERLAY_SEARCH) search_update(app);
			if(link_picker_visible(app)) link_picker_update(app, true);
			continue;
		}
		s32 move = 0;
		if(sym == XKB_KEY_Down || sym == XKB_KEY_Tab || (ctrl && (sym == XKB_KEY_n || sym == XKB_KEY_j))) move = 1;
		if(sym == XKB_KEY_Up || sym == XKB_KEY_ISO_Left_Tab || (ctrl && (sym == XKB_KEY_p || sym == XKB_KEY_k))) move = -1;
		if(sym == XKB_KEY_Page_Down) move = 8;
		if(sym == XKB_KEY_Page_Up)   move = -8;
		if(move && app->result_count) {
			s32 count = (s32)app->result_count, next = app->result_cursor + move;
			app->result_cursor = (move == 1 || move == -1) ? (next + count) % count : Clamp(next, 0, count - 1); // arrows wrap, pages stop
		}
	}

	if(!app->overlay_opened && input->text_size > 0 && !(input->mods & PLATFORM_MOD_CTRL)) {
		input_insert(app, (const char *)input->text, input->text_size);
		if(app->overlay == UI_OVERLAY_COMMAND) command_input_changed(app);
		if(app->overlay == UI_OVERLAY_SEARCH) search_update(app);
		if(link_picker_visible(app)) link_picker_update(app, true);
	}
}

// NOTE: the command bar opened with a command typed, its completions (files for open / save) showing
internal void command_prefill(App *app, const char *text)
{
	app->overlay        = UI_OVERLAY_COMMAND;
	app->overlay_opened = true;
	snprintf(app->input, sizeof(app->input), "%s", text);
	app->input_size     = (u32)strlen(app->input);
	app->input_cursor   = app->input_size;
	command_input_changed(app);
}

// NOTE: ctrl+n. with unsaved edits the first press warns, a second within 4 s goes ahead (u undoes)
internal void app_new_diagram(App *app)
{
	Diagram *dia = app->diagram;
	u64 now = time_now_ns();
	if(dia->dirty && dia->live_nodes > 0 && now - app->new_armed_ns > 4000000000ull) {
		app->new_armed_ns = now;
		app_message(app, "unsaved edits: Ctrl+N again to start a new diagram anyway (u brings this one back)");
		return;
	}
	app->new_armed_ns = 0;
	diagram_push_undo(dia);
	diagram_clear(dia);
	snprintf(dia->title, sizeof(dia->title), "Untitled");
	dia->file_path[0] = 0;
	app->active_node = app->active_edge = -1;
	app_watch_reset(app);
	app_refit_canvases(app);
	app_message(app, "new diagram  (:save name.dit.txt to keep it)");
}

// NOTE: undo / redo swap the whole diagram: what was active may not exist in the restored one
internal void app_fix_selection(App *app)
{
	Diagram *dia = app->diagram;
	if(app->active_node >= (s32)dia->node_count || (app->active_node >= 0 && !dia->nodes[app->active_node].alive)) app->active_node = -1;
	if(app->active_edge >= (s32)dia->edge_count || (app->active_edge >= 0 && !dia->edges[app->active_edge].alive)) app->active_edge = -1;
	if(app->active_node < -1) app->active_node = -1;
	if(app->active_edge < -1) app->active_edge = -1;
}

internal void app_undo(App *app)
{
	if(diagram_undo(app->diagram)) app_message(app, "undid: %s  (ctrl+r redoes)", app->diagram->undo_what);
	else app_message(app, "nothing to undo");
	app_fix_selection(app);
}

internal void app_redo(App *app)
{
	if(diagram_redo(app->diagram)) app_message(app, "redid: %s", app->diagram->undo_what);
	else app_message(app, "nothing to redo");
	app_fix_selection(app);
}

internal void app_select_all(App *app)
{
	Diagram *dia = app->diagram;
	u32      n   = 0;
	for(u32 i = 0; i < dia->node_count; ++i) {
		DiagramNode *node = &dia->nodes[i];
		node->selected = node->alive && !diagram_node_hidden(dia, (s32)i);
		if(node->selected) { ++n; if(app->active_node < 0) app->active_node = (s32)i; }
	}
	for(u32 i = 0; i < dia->edge_count; ++i) dia->edges[i].selected = false;
	app->active_edge = -1;
	app_message(app, "selected %u node(s)", n);
}

// NOTE: through the clipboard text, so edges between the copied nodes come along. one grid step
// down and right, the copies end up selected
internal void app_duplicate_selection(App *app)
{
	Diagram     *dia     = app->diagram;
	ScratchArena scratch = ScratchGet();
	u32          count   = 0;
	String8      text    = diagram_selection_to_dsl(scratch.arena, dia, app->active_node, &count);
	f32          step    = (f32)Max(ui_theme.grid_size, 8u);
	if(!count) app_message(app, "nothing selected to duplicate");
	else if(app_insert_dsl(app, text, false, step, step)) app_message(app, "duplicated %u node(s)", count);
	scratch_end(&scratch);
}

// NOTE: a burst of nudges (arrow key held or tapped) is one undo step. false when nothing is selected
internal b32 app_nudge_selection(App *app, f32 dx, f32 dy)
{
	Diagram *dia = app->diagram;
	if(app->active_node >= 0 && app->active_node < (s32)dia->node_count && dia->nodes[app->active_node].alive && diagram_selected_node_count(dia) == 0) {
		dia->nodes[app->active_node].selected = true;
	}
	if(diagram_selected_node_count(dia) == 0) return false;
	u64 now = time_now_ns();
	if(now - app->nudge_ns > 1000000000ull) diagram_push_undo(dia);
	app->nudge_ns = now;
	canvas_move_selection(app, dx, dy);
	diagram_fit_containers(dia);
	diagram_fit_lifelines(dia);
	++dia->version;
	return true;
}

internal void delete_selected(App *app)
{
	Diagram *dia = app->diagram;
	u32 del_n = 0, del_e = 0;
	diagram_push_undo(dia);
	for(u32 i = 0; i < dia->edge_count; ++i) {
		if(dia->edges[i].alive && (dia->edges[i].selected || (s32)i == app->active_edge)) {
			diagram_delete_edge(dia, (s32)i);
			++del_e;
		}
	}
	for(u32 i = 0; i < dia->node_count; ++i) {
		if(dia->nodes[i].alive && (dia->nodes[i].selected || (s32)i == app->active_node)) {
			diagram_delete_node(dia, (s32)i);
			++del_n;
		}
	}
	app->active_node = -1;
	app->active_edge = -1;
	diagram_rebuild_tags(dia);
	if(del_n || del_e) app_message(app, "deleted %u node(s), %u edge(s)  (u to undo)", del_n, del_e);
}

// NOTE: the floating inspector takes the keys while it has focus and is on the focused canvas
internal View *keyboard_view(App *app)
{
	View *view = focused_view(app);
	if(app->card_focused) {
		if(app->card_visible && view && view->kind == VIEW_CANVAS) return &app->card_view;
		app->card_focused = false;
	}
	return view;
}

internal u32 keyboard_rows(App *app, View *view, Row *rows)
{
	if(!view || view->kind == VIEW_CANVAS) return 0;
	return (view == &app->card_view) ? card_rows(app, rows, UI_MAX_ROWS) : view_rows(app, view, rows, UI_MAX_ROWS);
}

internal void ui_keyboard(App *app, PlatformInput *input)
{
	if(app->overlay != UI_OVERLAY_NONE) {
		ui_keyboard_overlay(app, input);
		app->overlay_opened = false;
		return;
	}
	if(input->key_count == 0) return;

	Diagram     *dia     = app->diagram;
	View        *view    = keyboard_view(app);
	ScratchArena scratch = ScratchGet();
	Row         *rows    = PushArray(scratch.arena, Row, UI_MAX_ROWS);
	u32          count   = keyboard_rows(app, view, rows);

	for(u32 index = 0; index < input->key_count && app->overlay == UI_OVERLAY_NONE; ++index) {
		PlatformKeyEvent *event   = &input->keys[index];
		u32               sym     = event->keysym;
		b32               ctrl    = (event->mods & PLATFORM_MOD_CTRL) != 0;
		b32               shift   = (event->mods & PLATFORM_MOD_SHIFT) != 0;
		u32               pending = app->pending;
		u32               n       = app->count ? app->count : 1;
		s32               cursor  = view ? view->cursor : 0;
		s32               page    = view ? Max((s32)view->visible_rows, 1) : 10;
		Row              *row     = (view && count) ? &rows[Clamp(cursor, 0, (s32)count - 1)] : NULL;

		if(sym == XKB_KEY_Shift_L || sym == XKB_KEY_Shift_R || sym == XKB_KEY_Control_L || sym == XKB_KEY_Control_R ||
		   sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R || sym == XKB_KEY_Super_L || sym == XKB_KEY_Super_R) continue;
		app->pending = 0;

		//- two-key commands
		if(pending) {
			Layout *layout = &app->layout;
			if(pending == 'g') {
				if(sym == XKB_KEY_g && view && view->kind != VIEW_CANVAS) view->cursor = 0;
				if(sym == XKB_KEY_x) app_open_link(app, app->active_node, true);
				if(sym == XKB_KEY_f) app_open_link(app, app->active_node, false);
				if(sym == XKB_KEY_t || sym == XKB_KEY_T) {
					Panel *p = &layout->panels[layout->focused];
					if(p->tab_count) p->active_tab = (p->active_tab + (sym == XKB_KEY_t ? 1 : p->tab_count - 1)) % p->tab_count;
				}
			} else if(pending == 'd' && sym == XKB_KEY_d) {
				if(view && view->kind == VIEW_INSPECTOR && row && row->kind == ROW_MEMBER) {
					diagram_push_undo(dia);
					diagram_delete_member(dia, (s32)row->a);
					app_message(app, "deleted member");
				} else if(view && view->kind == VIEW_INSPECTOR && row && row->kind == ROW_SECTION) {
					diagram_push_undo(dia);
					diagram_delete_section(dia, (s32)row->a);
					app_message(app, "deleted section");
				} else {
					app_copy_selection(app, false); // like vim: dd yanks, p puts it back
					delete_selected(app);
				}
			} else if(pending == 'y' && sym == XKB_KEY_y) {
				u32 copied = app_copy_selection(app, true);
				if(copied) app_message(app, "copied %u node(s)  (p pastes at the mouse, P in place)", copied);
				else app_message(app, "nothing selected to copy");
			} else if(pending == 'w') {
				switch(sym) {
					case XKB_KEY_h: case XKB_KEY_Left:  layout_focus_direction(layout, -1, 0); break;
					case XKB_KEY_l: case XKB_KEY_Right: layout_focus_direction(layout, 1, 0); break;
					case XKB_KEY_k: case XKB_KEY_Up:    layout_focus_direction(layout, 0, -1); break;
					case XKB_KEY_j: case XKB_KEY_Down:  layout_focus_direction(layout, 0, 1); break;
					case XKB_KEY_w: case XKB_KEY_W:     layout_focus_next(layout); break;
					case XKB_KEY_v: layout_split_focused(layout, 0); break;
					case XKB_KEY_s: layout_split_focused(layout, 1); break;
					case XKB_KEY_c: case XKB_KEY_q: {
						Panel *p = &layout->panels[layout->focused];
						if(p->tab_count) layout_close_view(layout, layout->focused, p->active_tab);
					} break;
					case XKB_KEY_equal: {
						for(s32 i = 0; i < UI_MAX_PANELS; ++i) if(layout->panels[i].kind == PANEL_SPLIT && layout->panels[i].ratio > 0) layout->panels[i].ratio = 0.5f;
					} break;
				}
			}
			app->count = 0;
			view  = keyboard_view(app);
			count = keyboard_rows(app, view, rows);
			continue;
		}

		//- the manual, from anywhere
		if(sym == XKB_KEY_F1) {
			app_open_help(app, NULL);
			app->count = 0;
			view  = keyboard_view(app);
			count = keyboard_rows(app, view, rows);
			continue;
		}

		//- numeric prefix
		if(!ctrl && ((sym >= XKB_KEY_1 && sym <= XKB_KEY_9) || (sym == XKB_KEY_0 && app->count))) {
			app->count = Min(app->count * 10 + (sym - XKB_KEY_0), 9999u);
			continue;
		}

		//- global ctrl shortcuts (zoom, panels, undo/redo)
		if(ctrl) {
			switch(sym) {
				case XKB_KEY_equal: case XKB_KEY_plus: app->settings.zoom += 0.1f; app_apply_settings(app); continue;
				case XKB_KEY_minus: app->settings.zoom -= 0.1f; app_apply_settings(app); continue;
				case XKB_KEY_0:     app->settings.zoom = UI_ZOOM_DEFAULT; app_apply_settings(app); continue;
				case XKB_KEY_w:     app->pending = 'w'; continue;
				case XKB_KEY_h: case XKB_KEY_Left:  layout_focus_direction(&app->layout, -1, 0); break;
				case XKB_KEY_l: case XKB_KEY_Right: layout_focus_direction(&app->layout, 1, 0); break;
				case XKB_KEY_k: case XKB_KEY_Up:    layout_focus_direction(&app->layout, 0, -1); break;
				case XKB_KEY_j: case XKB_KEY_Down:  layout_focus_direction(&app->layout, 0, 1); break;
				case XKB_KEY_Tab:                   layout_cycle_views(&app->layout, 1); break;
				case XKB_KEY_ISO_Left_Tab:          layout_cycle_views(&app->layout, -1); break;
				case XKB_KEY_z: app_undo(app); break;
				case XKB_KEY_s: app_save(app, NULL); break;
				case XKB_KEY_S: command_prefill(app, "save "); continue;        // ctrl+shift+s: save as
				case XKB_KEY_o: app_open_file_dialog(app); continue;
				case XKB_KEY_e: command_prefill(app, "export "); continue;
				case XKB_KEY_n: app_new_diagram(app); break;
				case XKB_KEY_a:
					if(view && (view->kind == VIEW_CANVAS || view->kind == VIEW_OUTLINE)) app_select_all(app);
					break;
				case XKB_KEY_c: case XKB_KEY_x: {
					if(view && view->kind != VIEW_CANVAS && view->kind != VIEW_OUTLINE) break;
					u32 copied = app_copy_selection(app, true);
					if(copied && sym == XKB_KEY_x) delete_selected(app);
					app_message(app, copied ? (sym == XKB_KEY_x ? "cut %u node(s)" : "copied %u node(s)") : "nothing selected", copied);
				} break;
				case XKB_KEY_v: {
					View *cv = (view && view->kind == VIEW_CANVAS) ? view : find_canvas_view(app);
					b32 mouse = view && view->kind == VIEW_CANVAS;
					app_paste(app, true, mouse ? app->canvas_last_wx : (cv ? cv->cam_x : 0.0f), mouse ? app->canvas_last_wy : (cv ? cv->cam_y : 0.0f));
				} break;
				case XKB_KEY_r: app_redo(app); break;
				case XKB_KEY_d:
					if(view && view->kind == VIEW_CANVAS) { app_duplicate_selection(app); break; }
					if(view) view->cursor = Clamp(cursor + (s32)n * page / 2, 0, Max((s32)count - 1, 0));
					break;
				case XKB_KEY_u: if(view && view->kind != VIEW_CANVAS) view->cursor = Clamp(cursor - (s32)n * page / 2, 0, Max((s32)count - 1, 0)); break;
			}
			app->count = 0;
			continue;
		}

		//- floating inspector: esc / tab give the keys back to the canvas
		if(view == &app->card_view) {
			b32 handled = true;
			if(sym == XKB_KEY_Escape || sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab) {
				app->card_focused = false;
			} else if(sym == XKB_KEY_I) {
				app->settings.floating_inspector = false;
				app->card_focused = false;
				app_message(app, "floating inspector: off  (I brings it back)");
			} else if((sym == XKB_KEY_Delete || sym == XKB_KEY_BackSpace) && row && row->kind == ROW_MEMBER) {
				diagram_push_undo(dia);
				diagram_delete_member(dia, (s32)row->a);
				app_message(app, "deleted member  (u to undo)");
			} else if((sym == XKB_KEY_Delete || sym == XKB_KEY_BackSpace) && row && row->kind == ROW_SECTION) {
				diagram_push_undo(dia);
				diagram_delete_section(dia, (s32)row->a);
				app_message(app, "deleted section  (u to undo)");
			} else if(sym == XKB_KEY_Delete || sym == XKB_KEY_BackSpace) {
				// NOTE: never delete the whole node from inside its own inspector
			} else if(row && row->kind == ROW_SECTION && (sym == XKB_KEY_h || sym == XKB_KEY_Left || sym == XKB_KEY_l || sym == XKB_KEY_Right)) {
				NodeSection *sec = &dia->sections[row->a];
				sec->collapsed   = (sym == XKB_KEY_h || sym == XKB_KEY_Left);
				diagram_measure_node(dia, sec->node);
				++dia->version;
			} else {
				handled = false;
			}
			if(handled) {
				app->count = 0;
				view  = keyboard_view(app);
				count = keyboard_rows(app, view, rows);
				continue;
			}
		}

		//- global non-ctrl shortcuts
		if(sym == XKB_KEY_colon) {
			app->overlay = UI_OVERLAY_COMMAND; app->overlay_opened = true; app->input_size = 0; app->input_cursor = 0; command_input_changed(app);
			continue;
		}
		if(sym == XKB_KEY_slash || sym == XKB_KEY_question) {
			app->overlay = UI_OVERLAY_SEARCH; app->overlay_opened = true; app->input_size = 0; app->input_cursor = 0; app->result_count = 0; app->result_cursor = 0;
			continue;
		}
		if(sym == XKB_KEY_u) { app_undo(app); app->count = 0; continue; }
		if(sym == XKB_KEY_F) { dia->focus_mode = !dia->focus_mode; app_message(app, "focus mode: %s", dia->focus_mode ? "on" : "off"); app->count = 0; continue; }
		if(sym == XKB_KEY_Escape && app->canvas_tool != TOOL_SELECT) { app->canvas_tool = TOOL_SELECT; app_message(app, "select tool"); app->count = 0; continue; }
		if(sym == XKB_KEY_Escape) { diagram_clear_selection(dia); app->active_node = app->active_edge = -1; app->message[0] = 0; app->count = 0; continue; }
		if(sym == XKB_KEY_Delete || sym == XKB_KEY_BackSpace) { delete_selected(app); app->count = 0; continue; }
		if(sym == XKB_KEY_q) { app_quit(app, false); if(app->quit) { scratch_end(&scratch); return; } app->count = 0; continue; }

		//- Canvas-focused keyboard actions
		if(view && view->kind == VIEW_CANVAS) {
			f32 pan = 80.0f / Max(view->cam_zoom, 0.1f) * (f32)n;
			f32 nud = (f32)Max(ui_theme.grid_size, 8u) * (f32)n;
			switch(sym) {
				// NOTE: arrows move the selection (alt: one unit at a time) and pan without one, hjkl always pan
				case XKB_KEY_Left: case XKB_KEY_Right: case XKB_KEY_Up: case XKB_KEY_Down: {
					f32 step = (event->mods & PLATFORM_MOD_ALT) ? (f32)n : nud;
					f32 dx = (sym == XKB_KEY_Left) ? -1.0f : (sym == XKB_KEY_Right) ? 1.0f : 0.0f;
					f32 dy = (sym == XKB_KEY_Up)   ? -1.0f : (sym == XKB_KEY_Down)  ? 1.0f : 0.0f;
					if(!app_nudge_selection(app, dx * step, dy * step)) { view->cam_target_x += dx * pan; view->cam_target_y += dy * pan; }
				} break;
				// NOTE: held hjkl pan smoothly every frame (canvas_key_motion). a count (5l) still jumps,
				// and so does a platform that only reports key events
				case XKB_KEY_h: if(!input->held_known || app->count) view->cam_target_x -= pan; break;
				case XKB_KEY_l: if(!input->held_known || app->count) view->cam_target_x += pan; break;
				case XKB_KEY_k: if(!input->held_known || app->count) view->cam_target_y -= pan; break;
				case XKB_KEY_j: if(!input->held_known || app->count) view->cam_target_y += pan; break;
				case XKB_KEY_H: app_nudge_selection(app, -nud, 0); break;
				case XKB_KEY_L: {
					if(shift && app->count && app_nudge_selection(app, nud, 0)) {
					} else {
						diagram_push_undo(dia);
						diagram_layout_layered(dia, false);
						canvas_fit_view(app, view, false);
						app_message(app, "layered layout (%.2f ms)", dia->layout_ms);
					}
				} break;
				case XKB_KEY_K: app_nudge_selection(app, 0, -nud); break;
				case XKB_KEY_J: app_nudge_selection(app, 0,  nud); break;
				case XKB_KEY_plus: case XKB_KEY_equal: case XKB_KEY_KP_Add:      view->cam_target_zoom = Clamp(view->cam_target_zoom * 1.2f, 0.08f, 4.0f); break;
				case XKB_KEY_minus: case XKB_KEY_KP_Subtract:                    view->cam_target_zoom = Clamp(view->cam_target_zoom / 1.2f, 0.08f, 4.0f); break;
				case XKB_KEY_0: view->cam_target_zoom = 1.0f; break;
				case XKB_KEY_f: canvas_fit_view(app, view, false); break;
				case XKB_KEY_Z: canvas_fit_view(app, view, true);  break;
				case XKB_KEY_g: app->pending = 'g'; continue;
				case XKB_KEY_G: app->settings.grid_style = (app->settings.grid_style + 1) % GRID_STYLE_COUNT; app_message(app, "grid: %s", ui_grid_names[app->settings.grid_style]); break;
				case XKB_KEY_S: app->settings.snap_to_grid = !app->settings.snap_to_grid; app_message(app, "snap: %s", app->settings.snap_to_grid ? "on" : "off"); break;
				case XKB_KEY_m: app->settings.show_minimap = !app->settings.show_minimap; break;
				case XKB_KEY_r:
					dia->default_routing = (dia->default_routing - 1 + 1) % 3 + 1;
					app->settings.default_routing = dia->default_routing;
					app_message(app, "routing: %s", edge_routing_name(dia->default_routing));
					break;
				case XKB_KEY_e:
					app->canvas_connect_kind = (app->canvas_connect_kind + 1) % EDGE_KIND_COUNT;
					app_message(app, "edge tool: %s (%s) — drag a port or right-drag a node", edge_kind_name(app->canvas_connect_kind), edge_kind_symbol(app->canvas_connect_kind));
					break;
				case XKB_KEY_a: canvas_add_node_at(app, app->canvas_last_wx, app->canvas_last_wy); break;
				case XKB_KEY_s: canvas_add_shape_at(app, app->canvas_last_wx, app->canvas_last_wy, app->shape_tool, ""); break;
				case XKB_KEY_t: canvas_add_shape_at(app, app->canvas_last_wx, app->canvas_last_wy, SHAPE_TEXT, ""); break;
				case XKB_KEY_w:
					app->canvas_tool = (app->canvas_tool == TOOL_LINE) ? TOOL_SELECT : TOOL_LINE;
					app_message(app, app->canvas_tool == TOOL_LINE ? "line tool: drag to draw a line (onto nodes it connects, elsewhere the end stays loose)  e: arrow kind  esc: done" : "select tool");
					break;
				case XKB_KEY_b:
					app->canvas_tool = (app->canvas_tool == TOOL_PEN) ? TOOL_SELECT : TOOL_PEN;
					app_message(app, app->canvas_tool == TOOL_PEN ? "pen: drag to draw  esc: done" : "select tool");
					break;
				case XKB_KEY_c:
					if(app->active_node >= 0 && dia->nodes[app->active_node].alive) {
						diagram_push_undo(dia);
						dia->nodes[app->active_node].collapsed = !dia->nodes[app->active_node].collapsed;
						diagram_measure_node(dia, app->active_node);
					}
					break;
				case XKB_KEY_I:
					app->settings.floating_inspector = !app->settings.floating_inspector;
					app_message(app, "floating inspector: %s", app->settings.floating_inspector ? "on" : "off");
					break;
				case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_i:
					// enter steps into the floating inspector when it is up, i always renames
					if(sym != XKB_KEY_i && app->card_visible) { app->card_focused = true; break; }
					if(app->active_node >= 0 && dia->nodes[app->active_node].alive) start_edit(app, EDIT_NODE_NAME, app->active_node, dia->nodes[app->active_node].name);
					else if(app->active_edge >= 0 && dia->edges[app->active_edge].alive) start_edit(app, EDIT_EDGE_LABEL, app->active_edge, dia->edges[app->active_edge].label);
					break;
				case XKB_KEY_d: app->pending = 'd'; continue;
				case XKB_KEY_y: app->pending = 'y'; continue;
				case XKB_KEY_p: app_paste(app, true, app->canvas_last_wx, app->canvas_last_wy); break;
				case XKB_KEY_P: app_paste(app, false, 0.0f, 0.0f); break;
				case XKB_KEY_x: {
					u32 copied = app_copy_selection(app, false);
					if(copied) { delete_selected(app); app_message(app, "cut %u node(s)  (p pastes)", copied); }
				} break;
				case XKB_KEY_D:
					if(app->active_node >= 0 && dia->nodes[app->active_node].alive) {
						diagram_push_undo(dia);
						s32 cp = diagram_duplicate_node(dia, app->active_node, 36.0f, 36.0f);
						if(cp >= 0) {
							diagram_clear_selection(dia);
							dia->nodes[cp].selected = true;
							app->active_node        = cp;
							app_message(app, "duplicated %s", dia->nodes[cp].name);
						}
					}
					break;
				case XKB_KEY_Tab: {
					if(dia->live_nodes > 0) {
						s32 start = (app->active_node >= 0) ? app->active_node : -1;
						for(u32 step = 1; step <= dia->node_count; ++step) {
							u32 idx = (u32)(start + (s32)step) % dia->node_count;
							if(dia->nodes[idx].alive && !diagram_node_hidden(dia, (s32)idx)) {
								diagram_clear_selection(dia);
								dia->nodes[idx].selected = true;
								app->active_node         = (s32)idx;
								app->active_edge         = -1;
								canvas_pan_to_node(app, view, (s32)idx);
								break;
							}
						}
					}
				} break;
			}
			app->count = 0;
			continue;
		}

		//- Table-focused vim motions
		s32 motion = INT32_MIN;
		switch(sym) {
			case XKB_KEY_j: case XKB_KEY_Down: motion = cursor + (s32)n; break;
			case XKB_KEY_k: case XKB_KEY_Up:   motion = cursor - (s32)n; break;
			case XKB_KEY_G: case XKB_KEY_End:  motion = app->count ? (s32)app->count - 1 : (s32)count - 1; break;
			case XKB_KEY_Home:                 motion = 0; break;
			case XKB_KEY_Page_Down:            motion = cursor + page; break;
			case XKB_KEY_Page_Up:              motion = cursor - page; break;
			case XKB_KEY_g: case XKB_KEY_d: case XKB_KEY_y: app->pending = (u32)('a' + (sym - XKB_KEY_a)); continue;
			case XKB_KEY_l: case XKB_KEY_Right:
				if(row && row->expandable && row->kind == ROW_NODE) view_set_expanded(view, row->a, true);
				else if(view && row) view_adjust(app, view, row, 1);
				break;
			case XKB_KEY_h: case XKB_KEY_Left:
				if(row && row->expandable && row->kind == ROW_NODE) view_set_expanded(view, row->a, false);
				else if(view && row) view_adjust(app, view, row, -1);
				break;
			case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_o: case XKB_KEY_space:
				if(view && row) view_activate(app, view, row);
				break;
			case XKB_KEY_a:
				if(view && view->kind == VIEW_INSPECTOR && app->active_node >= 0 && dia->nodes[app->active_node].alive) {
					diagram_push_undo(dia);
					s32 sec = -1;
					if(row && row->kind == ROW_SECTION) sec = (s32)row->a;
					else if(row && row->kind == ROW_MEMBER) sec = (s32)row->b;
					else sec = dia->nodes[app->active_node].last_section;
					if(sec < 0) sec = diagram_add_section(dia, app->active_node, "fields");
					s32 m = diagram_add_member(dia, sec, '+', "new_field", "u32", "");
					if(m >= 0) start_edit(app, EDIT_MEMBER_LINE, m, "+ new_field : u32");
				}
				break;
			case XKB_KEY_A:
				if(view && view->kind == VIEW_INSPECTOR && app->active_node >= 0 && dia->nodes[app->active_node].alive) {
					diagram_push_undo(dia);
					s32 sec = diagram_add_section(dia, app->active_node, "methods");
					if(sec >= 0) start_edit(app, EDIT_SECTION_TITLE, sec, "methods");
				}
				break;
			case XKB_KEY_Tab: layout_focus_next(&app->layout); break;
		}
		if(motion != INT32_MIN && view && count) {
			view->cursor = Clamp(motion, 0, (s32)count - 1);
			f32 y = (f32)view->cursor * UI_ROW_H;
			f32 vh = (f32)view->visible_rows * UI_ROW_H;
			if(y < view->scroll.target) view->scroll.target = y;
			if(y + UI_ROW_H > view->scroll.target + vh) view->scroll.target = y + UI_ROW_H - vh;
			if(rows[view->cursor].kind == ROW_NODE) {
				diagram_clear_selection(dia);
				dia->nodes[rows[view->cursor].a].selected = true;
				app->active_node = (s32)rows[view->cursor].a;
				app->active_edge = -1;
			} else if(rows[view->cursor].kind == ROW_EDGE) {
				diagram_clear_selection(dia);
				dia->edges[rows[view->cursor].a].selected = true;
				app->active_edge = (s32)rows[view->cursor].a;
				app->active_node = -1;
			}
		}
		app->count = 0;
		view  = keyboard_view(app);
		count = keyboard_rows(app, view, rows);
	}
	scratch_end(&scratch);
}

//- frame

internal String8 app_font_file(App *app, u32 choice)
{
	if(choice >= UI_FONT_CHOICES) return str8_zero();
	if(app->font_files[choice].size == 0 && font_path_readable(font_choice(choice)->path)) {
		app->font_files[choice] = font_load_path(app->arena, font_choice(choice)->path);
	}
	return app->font_files[choice];
}

internal void ui_frame(App *app, PlatformInput *input_raw)
{
	repo_job_poll(app);
	app_fix_selection(app); // whatever removed nodes or edges since the last frame
	app->activating_card = false;
	app->animating     = false;
	app->ticking       = false;
	app->table_cursor  = PLATFORM_CURSOR_DEFAULT;
	app->canvas_cursor = PLATFORM_CURSOR_DEFAULT;
	app->canvas_hover_node = -1;
	app->canvas_hover_edge = -1;
	app->canvas_near_node  = -1;
	app->canvas_hover_view = -1;
	if(app->diagram) ++app->diagram->route_epoch; // edge end slots are rechecked once a frame
	if(app->hover.kind != app->hover_next.kind || app->hover.index != app->hover_next.index) { app->hover_since_ns = time_now_ns(); app->hover_scrolled = false; }
	app->hover             = app->hover_next;
	app->hover_from_source = app->hover_next_from_source;
	app->hover_next        = HoverRef{HOVER_NONE, -1, -1};
	app->hover_next_from_source = false;
	ui_settings        = &app->settings;
	ui_theme           = app->settings;

	font_set_data(&app->fonts, FONT_REGULAR,  app_font_file(app, app->settings.font_ui));
	font_set_data(&app->fonts, FONT_SEMIBOLD, app_font_file(app, app->settings.font_bold));
	font_set_data(&app->fonts, FONT_MONO,     app_font_file(app, app->settings.font_mono));

	f32 zoom = (app->settings.zoom > 0) ? app->settings.zoom : 1.0f;
	if(app->ui_scale > 0.25f && app->ui_scale < 4.0f) zoom *= app->ui_scale;
	font_set_scale(&app->fonts, (f32)app->scale * zoom);
	PlatformInput input = *input_raw;
	input.mouse_x /= zoom;
	input.mouse_y /= zoom;
	for(u32 p = 0; p < input.pen_point_count; ++p) {
		input.pen_points[p].x /= zoom;
		input.pen_points[p].y /= zoom;
	}
	if(input.pen_barrel_tap && app->overlay == UI_OVERLAY_NONE) {
		// Apple Pencil double-tap on barrel cycles: Pen -> Line -> Select
		app->canvas_tool = (app->canvas_tool == TOOL_PEN) ? TOOL_LINE : ((app->canvas_tool == TOOL_LINE) ? TOOL_SELECT : TOOL_PEN);
		const char *tname = (app->canvas_tool == TOOL_PEN) ? "pen" : ((app->canvas_tool == TOOL_LINE) ? "line" : "select");
		app_message(app, "pencil tool: %s", tname);
	}

	if(!layout_valid(&app->layout)) ui_layout_default(&app->layout);

	// NOTE: a png export takes over the window: one diagram tile per frame, no ui
	if(app->png.state == PNG_TILES) {
		png_export_frame(app);
		return;
	}

	app_handle_drops(app, &input);
	app_watch_file(app);
	app_update_title(app);

	u64 t_keys = time_now_ns();
	ui_keyboard(app, &input);
	if(app->quit) return;
	u64 t_keys_end = time_now_ns();

	f32  w      = (f32)app->width / zoom;
	f32  h      = (f32)app->height / zoom;
	Rect window = {0, 0, w, h};

	draw_begin(&app->draw, app->renderer.extent.width, app->renderer.extent.height, (f32)app->scale * zoom);
	app->draw.rounding   = 1.0f;
	app->draw.text_gamma = app->settings.text_gamma;
	if(app->window && PlatformWindowIsLayer(app->window)) draw_rect(&app->draw, window, COLOR_BG, 0);

	Rect panels = {UI_GAP, UI_GAP, w - UI_GAP, h - UI_GAP};
	layout_compute(&app->layout, app->layout.root, panels);

	app->card_visible = false;
	app->edit_drawn   = false;

	u64 t_panels = time_now_ns();
	draw_panels(app, &input);
	u64 t_overlay = time_now_ns();
	draw_overlay(app, &input, window);
	u64 t_end = time_now_ns();

	if(app->profiler) {
		u64 spans[PROFILE_UI_PHASES] = {t_keys_end - t_keys, t_overlay - t_panels, 0, t_end - t_overlay};
		for(u32 phase = 0; phase < PROFILE_UI_PHASES; ++phase) {
			f32 *us = &app->profiler->ui_phase_us[phase];
			*us += ((f32)spans[phase] / 1000.0f - *us) * 0.05f;
		}
	}

	app->pan_to_active = false;
	if(app->window) {
		b32 wants_kbd = (app->overlay == UI_OVERLAY_SEARCH || app->overlay == UI_OVERLAY_COMMAND ||
		                 app->overlay == UI_OVERLAY_EDIT   || app->overlay == UI_OVERLAY_DOC);
		PlatformWindowSetTextInput(app->window, wants_kbd);
	}
	if(app->profiler && app->profiler->sampling) app->ticking = true;
	// NOTE: views drawn before the hovered one saw the old hover: one more frame catches them up
	HoverRef *a = &app->hover, *b = &app->hover_next;
	if(a->kind != b->kind || a->index != b->index || a->node != b->node) app->animating = true;
}
