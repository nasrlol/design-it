//- names & labels

global_variable const char *diagram_node_kind_names[NODE_KIND_COUNT] = {
	"struct", "class", "interface", "enum", "module", "system", "storage", "state", "note", "lifeline", "actor",
	"shape", "point", "sketch", "entity",
};

global_variable const char *diagram_node_kind_badges[NODE_KIND_COUNT] = {
	"STRUCT", "CLASS", "IFACE", "ENUM", "MODULE", "SYSTEM", "STORE", "STATE", "NOTE", "PART", "ACTOR",
	"", "", "", "ENTITY",
};

global_variable const char *diagram_node_shape_names[SHAPE_COUNT] = {
	"rect", "rounded", "ellipse", "circle", "diamond", "hexagon", "parallelogram", "cylinder", "text",
};

global_variable const char *diagram_text_align_names[TEXT_ALIGN_COUNT] = {
	"auto", "left", "center", "right",
};

global_variable const char *diagram_edge_head_names[EDGE_HEAD_COUNT] = {
	"default", "none", "arrow", "filled", "triangle", "diamond", "odiamond", "circle", "dot",
	"one", "only-one", "zero-one", "many", "one-many", "zero-many",
};

global_variable const char *diagram_line_style_names[LINE_STYLE_COUNT] = {
	"default", "solid", "dashed", "dotted",
};

global_variable const char *diagram_border_style_names[BORDER_STYLE_COUNT] = {
	"solid", "dashed", "double",
};

global_variable const char *diagram_edge_kind_names[EDGE_KIND_COUNT] = {
	"association", "dependency", "inheritance", "implements", "composition", "aggregation", "dataflow", "async", "bidirectional", "link", "message", "reply",
};

global_variable const char *diagram_edge_kind_symbols[EDGE_KIND_COUNT] = {
	"->", "..>", "-|>", "..|>", "*->", "o->", "==>", "~>", "<->", "--", "->>", "-->>",
};

global_variable const char *diagram_edge_routing_names[ROUTE_COUNT] = {
	"auto", "orthogonal", "straight", "bezier",
};

global_variable const char *diagram_port_side_names[PORT_COUNT] = {
	"auto", "north", "south", "east", "west",
};

internal const char *node_kind_name(u32 kind) { return kind < NODE_KIND_COUNT ? diagram_node_kind_names[kind] : "?"; }
internal const char *node_kind_badge(u32 kind) { return kind < NODE_KIND_COUNT ? diagram_node_kind_badges[kind] : "?"; }
internal const char *border_style_name(u32 style) { return style < BORDER_STYLE_COUNT ? diagram_border_style_names[style] : "?"; }
internal const char *edge_kind_name(u32 kind) { return kind < EDGE_KIND_COUNT ? diagram_edge_kind_names[kind] : "?"; }
internal const char *edge_kind_symbol(u32 kind) { return kind < EDGE_KIND_COUNT ? diagram_edge_kind_symbols[kind] : "?"; }
internal const char *edge_routing_name(u32 routing) { return routing < ROUTE_COUNT ? diagram_edge_routing_names[routing] : "?"; }
internal const char *port_side_name(u32 port) { return port < PORT_COUNT ? diagram_port_side_names[port] : "?"; }
internal b32 node_kind_is_lifeline(u32 kind) { return kind == NODE_LIFELINE || kind == NODE_ACTOR; }
internal b32 edge_kind_is_message(u32 kind) { return kind == EDGE_MESSAGE || kind == EDGE_REPLY; }
internal String8 node_text(Diagram *d, DiagramNode *n)
{
	if(n->text_len && (u64)n->text_off + n->text_len <= d->text_size) return ToString8Size((u8 *)d->text + n->text_off, n->text_len);
	return str8(n->name);
}

// NOTE: name keeps the first line (outline, search, keys); the heap keeps the rest when there is any
internal void diagram_set_node_text(Diagram *d, s32 node_index, const char *text, u64 size)
{
	DiagramNode *n = &d->nodes[node_index];
	u64 first = 0;
	while(first < size && text[first] != '\n') ++first;
	u64 keep = Min(first, (u64)sizeof(n->name) - 1);
	MemCpy(n->name, text, keep);
	n->name[keep] = 0;
	if(first < size || size >= sizeof(n->name)) {
		ScratchArena sc = ScratchGet();
		char *copy = PushArray(sc.arena, char, size + 1); // the heap may compact under text
		MemCpy(copy, text, size);
		diagram_set_doc(d, &d->nodes[node_index].text_off, &d->nodes[node_index].text_len, copy, size);
		scratch_end(&sc);
	} else {
		n->text_off = n->text_len = 0;
	}
	d->dirty = true;
	++d->version;
}

internal f32 node_section_bar(DiagramNode *n) { return n->kind == NODE_ENTITY ? 0.0f : 20.0f; }
internal b32 node_kind_is_drawing(u32 kind) { return kind == NODE_SHAPE || kind == NODE_POINT || kind == NODE_SKETCH; }
internal const char *node_shape_name(u32 shape) { return shape < SHAPE_COUNT ? diagram_node_shape_names[shape] : "?"; }
internal const char *text_align_name(u32 align) { return align < TEXT_ALIGN_COUNT ? diagram_text_align_names[align] : "?"; }
internal const char *edge_head_name(u32 head) { return head < EDGE_HEAD_COUNT ? diagram_edge_head_names[head] : "?"; }
internal const char *line_style_name(u32 style) { return style < LINE_STYLE_COUNT ? diagram_line_style_names[style] : "?"; }

internal s32 node_shape_parse(const char *name)
{
	for(u32 i = 0; i < SHAPE_COUNT; ++i) if(!strcasecmp(name, diagram_node_shape_names[i])) return (s32)i;
	if(!strcasecmp(name, "box") || !strcasecmp(name, "rectangle")) return SHAPE_RECT;
	if(!strcasecmp(name, "oval")) return SHAPE_ELLIPSE;
	if(!strcasecmp(name, "decision") || !strcasecmp(name, "rhombus")) return SHAPE_DIAMOND;
	if(!strcasecmp(name, "database") || !strcasecmp(name, "db")) return SHAPE_CYLINDER;
	if(!strcasecmp(name, "label")) return SHAPE_TEXT;
	return -1;
}

// NOTE: names, plus the mermaid er spellings ("||", "o{", "|{", "o|" ... read from either side)
internal s32 edge_head_parse(const char *name)
{
	for(u32 i = 0; i < EDGE_HEAD_COUNT; ++i) if(!strcasecmp(name, diagram_edge_head_names[i])) return (s32)i;
	struct { const char *alias; u32 head; } aliases[] = {
		{"||", HEAD_ONLY_ONE}, {"|", HEAD_ONE}, {"1", HEAD_ONLY_ONE},
		{"o|", HEAD_ZERO_ONE}, {"|o", HEAD_ZERO_ONE}, {"0..1", HEAD_ZERO_ONE},
		{"o{", HEAD_ZERO_MANY}, {"}o", HEAD_ZERO_MANY}, {"0..*", HEAD_ZERO_MANY}, {"*", HEAD_ZERO_MANY},
		{"|{", HEAD_ONE_MANY}, {"}|", HEAD_ONE_MANY}, {"1..*", HEAD_ONE_MANY},
		{"{", HEAD_MANY}, {"}", HEAD_MANY}, {"crow", HEAD_MANY},
		{"open", HEAD_ARROW}, {"chevron", HEAD_ARROW}, {"solid", HEAD_FILLED}, {"hollow", HEAD_TRIANGLE},
	};
	for(u32 i = 0; i < ArrayCount(aliases); ++i) if(!strcmp(name, aliases[i].alias)) return (s32)aliases[i].head;
	return -1;
}

internal EdgeStyle edge_style(DiagramEdge *e)
{
	EdgeStyle s = {HEAD_NONE, HEAD_ARROW, LINE_SOLID, 1.35f};
	switch(e->kind) {
		case EDGE_ASSOCIATION: break;
		case EDGE_DEPENDENCY:  s.line = LINE_DASHED; break;
		case EDGE_INHERITANCE: s.dst_head = HEAD_TRIANGLE; break;
		case EDGE_IMPLEMENTS:  s.dst_head = HEAD_TRIANGLE; s.line = LINE_DASHED; break;
		case EDGE_COMPOSITION: s.src_head = HEAD_DIAMOND; break;
		case EDGE_AGGREGATION: s.src_head = HEAD_ODIAMOND; break;
		case EDGE_DATAFLOW:    s.dst_head = HEAD_FILLED; s.width = 2.2f; break;
		case EDGE_ASYNC:       s.dst_head = HEAD_FILLED; s.line = LINE_DASHED; break;
		case EDGE_BIDIR:       s.src_head = HEAD_ARROW; break;
		case EDGE_LINK:        s.dst_head = HEAD_NONE; break;
		case EDGE_MESSAGE:     s.dst_head = HEAD_FILLED; break;
		case EDGE_REPLY:       s.line = LINE_DASHED; break;
	}
	if(e->src_head && e->src_head < EDGE_HEAD_COUNT) s.src_head = e->src_head;
	if(e->dst_head && e->dst_head < EDGE_HEAD_COUNT) s.dst_head = e->dst_head;
	if(e->line_style && e->line_style < LINE_STYLE_COUNT) s.line = e->line_style;
	if(e->width > 0.0f) s.width = e->width;
	return s;
}

// NOTE: an edge is drawn as a sequence message (horizontal at msg_y) when it is a message kind, or
// when it runs between two lifelines (an async ~> between participants is a message too)
internal b32 diagram_edge_is_message(Diagram *d, s32 edge_index)
{
	if(edge_index < 0 || edge_index >= (s32)d->edge_count) return false;
	DiagramEdge *e = &d->edges[edge_index];
	if(e->src < 0 || e->dst < 0) return false;
	b32 both = node_kind_is_lifeline(d->nodes[e->src].kind) && node_kind_is_lifeline(d->nodes[e->dst].kind);
	return both || (edge_kind_is_message(e->kind) && (node_kind_is_lifeline(d->nodes[e->src].kind) || node_kind_is_lifeline(d->nodes[e->dst].kind)));
}

//- helpers

internal void diagram_make_key(Diagram *d, char *out, u32 out_size, const char *name, u32 id)
{
	char base[36];
	u32  n = 0;
	for(const char *at = name; *at && n + 1 < sizeof(base); ++at) {
		char c = *at;
		if(c >= 'A' && c <= 'Z') c += 32;
		if((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) base[n++] = c;
		else if(n > 0 && base[n - 1] != '_') base[n++] = '_';
	}
	while(n > 0 && base[n - 1] == '_') --n;
	base[n] = 0;
	if(n == 0) snprintf(base, sizeof(base), "n");
	if(diagram_find_node_by_key(d, base) < 0) {
		snprintf(out, out_size, "%s", base);
	} else {
		snprintf(out, out_size, "%s_%u", base, id);
	}
}

//- lifecycle

internal void diagram_init(Arena *arena, Diagram *d)
{
	MemSetZero(d, sizeof(*d));
	d->arena           = arena;
	d->node_cap        = DIAGRAM_MAX_NODES;
	d->edge_cap        = DIAGRAM_MAX_EDGES;
	d->section_cap     = DIAGRAM_MAX_SECTIONS;
	d->member_cap      = DIAGRAM_MAX_MEMBERS;
	d->nodes           = PushArrayZero(arena, DiagramNode, d->node_cap);
	d->edges           = PushArrayZero(arena, DiagramEdge, d->edge_cap);
	d->sections        = PushArrayZero(arena, NodeSection, d->section_cap);
	d->members         = PushArrayZero(arena, NodeMember, d->member_cap);
	d->text_cap        = DIAGRAM_TEXT_CAP;
	d->text            = PushArrayZero(arena, char, d->text_cap);
	d->end_slot        = PushArrayZero(arena, f32, d->edge_cap * 2);
	d->par_slot        = PushArrayZero(arena, u32, d->edge_cap);
	d->par_epoch       = 0xFFFFFFFFu;
	d->slot_epoch      = 0xFFFFFFFFu;
	d->next_id         = 1;
	d->default_routing = ROUTE_ORTHOGONAL;
	d->focus_hops      = 1;
	snprintf(d->title, sizeof(d->title), "Untitled Architecture");
	for(u32 i = 0; i < DIAGRAM_UNDO_LEVELS; ++i) {
		d->undo_arenas[i] = ArenaCreate(MiB(4));
	}
}

// NOTE: a diagram without undo history, for scratch work (pasting foreign formats)
internal void diagram_init_scratch(Arena *arena, Diagram *d)
{
	MemSetZero(d, sizeof(*d));
	d->arena           = arena;
	d->node_cap        = DIAGRAM_MAX_NODES;
	d->edge_cap        = DIAGRAM_MAX_EDGES;
	d->section_cap     = DIAGRAM_MAX_SECTIONS;
	d->member_cap      = DIAGRAM_MAX_MEMBERS;
	d->nodes           = PushArrayZero(arena, DiagramNode, d->node_cap);
	d->edges           = PushArrayZero(arena, DiagramEdge, d->edge_cap);
	d->sections        = PushArrayZero(arena, NodeSection, d->section_cap);
	d->members         = PushArrayZero(arena, NodeMember, d->member_cap);
	d->text_cap        = DIAGRAM_TEXT_CAP;
	d->text            = PushArrayZero(arena, char, d->text_cap);
	d->end_slot        = PushArrayZero(arena, f32, d->edge_cap * 2);
	d->par_slot        = PushArrayZero(arena, u32, d->edge_cap);
	d->par_epoch       = 0xFFFFFFFFu;
	d->slot_epoch      = 0xFFFFFFFFu;
	d->next_id         = 1;
	d->default_routing = ROUTE_ORTHOGONAL;
	d->focus_hops      = 1;
}

internal void diagram_clear(Diagram *d)
{
	if(d->node_count) MemSetZero(d->nodes, sizeof(DiagramNode) * d->node_count);
	if(d->edge_count) MemSetZero(d->edges, sizeof(DiagramEdge) * d->edge_count);
	if(d->section_count) MemSetZero(d->sections, sizeof(NodeSection) * d->section_count);
	if(d->member_count) MemSetZero(d->members, sizeof(NodeMember) * d->member_count);
	d->node_count    = 0;
	d->live_nodes    = 0;
	d->edge_count    = 0;
	d->live_edges    = 0;
	d->section_count = 0;
	d->member_count  = 0;
	d->tag_count     = 0;
	d->next_id       = 1;
	d->text_size     = 0;
	d->doc_off       = 0;
	d->doc_len       = 0;
	d->repo[0]       = 0;
	d->repo_ref[0]   = 0;
	d->repo_root[0]  = 0;
	d->dirty         = false;
	d->focus_mode    = false;
	++d->version;
}

//- queries

internal s32 diagram_find_node_by_key(Diagram *d, const char *key)
{
	if(!key || !key[0]) return -1;
	for(u32 i = 0; i < d->node_count; ++i) {
		if(d->nodes[i].alive && strcmp(d->nodes[i].key, key) == 0) return (s32)i;
	}
	return -1;
}

internal s32 diagram_find_node_by_id(Diagram *d, u32 id)
{
	if(!id) return -1;
	for(u32 i = 0; i < d->node_count; ++i) {
		if(d->nodes[i].alive && d->nodes[i].id == id) return (s32)i;
	}
	return -1;
}

internal b32 diagram_is_descendant(Diagram *d, s32 node_index, s32 ancestor)
{
	s32 cur = node_index;
	for(u32 guard = 0; cur >= 0 && cur < (s32)d->node_count && guard < 32; ++guard) {
		if(cur == ancestor) return true;
		cur = d->nodes[cur].parent;
	}
	return false;
}

//- mutations

internal s32 diagram_add_node(Diagram *d, NodeKind kind, const char *name, f32 x, f32 y)
{
	s32 slot = -1;
	for(u32 i = 0; i < d->node_count; ++i) {
		if(!d->nodes[i].alive) { slot = (s32)i; break; }
	}
	if(slot < 0) {
		if(d->node_count >= d->node_cap) return -1;
		slot = (s32)(d->node_count++);
	}
	DiagramNode *n = &d->nodes[slot];
	MemSetZero(n, sizeof(*n));
	n->alive         = true;
	n->id            = d->next_id++;
	n->kind          = (u32)kind;
	n->border_style  = (kind == NODE_MODULE) ? BORDER_DASHED : ((kind == NODE_INTERFACE) ? BORDER_DASHED : BORDER_SOLID);
	n->parent        = -1;
	n->x             = x;
	n->y             = y;
	n->w             = (kind == NODE_MODULE) ? 320.0f : ((kind == NODE_STATE || node_kind_is_lifeline(kind)) ? 160.0f : 220.0f);
	n->h             = (kind == NODE_MODULE) ? 220.0f : (node_kind_is_lifeline(kind) ? 320.0f : 64.0f);
	if(kind == NODE_SHAPE)  { n->w = 140.0f; n->h = 70.0f; }
	if(kind == NODE_POINT)  { n->w = 10.0f;  n->h = 10.0f; }
	if(kind == NODE_SKETCH) { n->w = 100.0f; n->h = 100.0f; n->manual_size = true; }
	n->first_section = -1;
	n->last_section  = -1;
	snprintf(n->name, sizeof(n->name), "%s", (name && name[0]) ? name : (kind == NODE_POINT || kind == NODE_SKETCH) ? "" : node_kind_name(kind));
	diagram_make_key(d, n->key, sizeof(n->key), n->name, n->id);
	++d->live_nodes;
	d->dirty = true;
	++d->version;
	diagram_measure_node(d, slot);
	return slot;
}

internal s32 diagram_add_section(Diagram *d, s32 node_index, const char *title)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return -1;
	s32 slot = -1;
	for(u32 i = 0; i < d->section_count; ++i) {
		if(!d->sections[i].alive) { slot = (s32)i; break; }
	}
	if(slot < 0) {
		if(d->section_count >= d->section_cap) return -1;
		slot = (s32)(d->section_count++);
	}
	NodeSection *s = &d->sections[slot];
	MemSetZero(s, sizeof(*s));
	s->alive        = true;
	s->node         = node_index;
	s->next         = -1;
	s->first_member = -1;
	s->last_member  = -1;
	snprintf(s->title, sizeof(s->title), "%s", (title && title[0]) ? title : "members");

	DiagramNode *n = &d->nodes[node_index];
	if(n->last_section >= 0) d->sections[n->last_section].next = slot;
	else n->first_section = slot;
	n->last_section = slot;
	++n->section_count;
	d->dirty = true;
	++d->version;
	diagram_measure_node(d, node_index);
	return slot;
}

internal void diagram_delete_section(Diagram *d, s32 section_index)
{
	if(section_index < 0 || section_index >= (s32)d->section_count || !d->sections[section_index].alive) return;
	NodeSection *s    = &d->sections[section_index];
	s32          node = s->node;
	for(s32 m = s->first_member; m >= 0;) {
		s32 next = d->members[m].next;
		d->members[m].alive = false;
		m = next;
	}
	if(node >= 0 && node < (s32)d->node_count && d->nodes[node].alive) {
		DiagramNode *n    = &d->nodes[node];
		s32          prev = -1;
		for(s32 cur = n->first_section; cur >= 0; cur = d->sections[cur].next) {
			if(cur == section_index) {
				if(prev >= 0) d->sections[prev].next = s->next;
				else n->first_section = s->next;
				if(n->last_section == section_index) n->last_section = prev;
				if(n->section_count > 0) --n->section_count;
				break;
			}
			prev = cur;
		}
		diagram_measure_node(d, node);
	}
	s->alive = false;
	d->dirty = true;
	++d->version;
}

internal s32 diagram_add_member(Diagram *d, s32 section_index, char vis, const char *name, const char *type, const char *badge)
{
	if(section_index < 0 || section_index >= (s32)d->section_count || !d->sections[section_index].alive) return -1;
	s32 slot = -1;
	for(u32 i = 0; i < d->member_count; ++i) {
		if(!d->members[i].alive) { slot = (s32)i; break; }
	}
	if(slot < 0) {
		if(d->member_count >= d->member_cap) return -1;
		slot = (s32)(d->member_count++);
	}
	NodeMember *m = &d->members[slot];
	MemSetZero(m, sizeof(*m));
	m->alive      = true;
	m->section    = section_index;
	m->next       = -1;
	m->visibility = vis;
	if(name) snprintf(m->name, sizeof(m->name), "%s", name);
	if(type) snprintf(m->type, sizeof(m->type), "%s", type);
	if(badge) snprintf(m->badge, sizeof(m->badge), "%s", badge);

	NodeSection *s = &d->sections[section_index];
	if(s->last_member >= 0) d->members[s->last_member].next = slot;
	else s->first_member = slot;
	s->last_member = slot;
	++s->member_count;
	d->dirty = true;
	++d->version;
	diagram_measure_node(d, s->node);
	return slot;
}

internal void diagram_delete_member(Diagram *d, s32 member_index)
{
	if(member_index < 0 || member_index >= (s32)d->member_count || !d->members[member_index].alive) return;
	NodeMember *m   = &d->members[member_index];
	s32         sec = m->section;
	// unpin any edge attached to this member
	for(u32 e = 0; e < d->edge_count; ++e) {
		if(!d->edges[e].alive) continue;
		if(d->edges[e].src_member == member_index) d->edges[e].src_member = -1;
		if(d->edges[e].dst_member == member_index) d->edges[e].dst_member = -1;
	}
	if(sec >= 0 && sec < (s32)d->section_count && d->sections[sec].alive) {
		NodeSection *s    = &d->sections[sec];
		s32          prev = -1;
		for(s32 cur = s->first_member; cur >= 0; cur = d->members[cur].next) {
			if(cur == member_index) {
				if(prev >= 0) d->members[prev].next = m->next;
				else s->first_member = m->next;
				if(s->last_member == member_index) s->last_member = prev;
				if(s->member_count > 0) --s->member_count;
				break;
			}
			prev = cur;
		}
		diagram_measure_node(d, s->node);
	}
	m->alive = false;
	d->dirty = true;
	++d->version;
}

internal void diagram_delete_edge(Diagram *d, s32 edge_index)
{
	if(edge_index < 0 || edge_index >= (s32)d->edge_count || !d->edges[edge_index].alive) return;
	d->edges[edge_index].alive = false;
	if(d->live_edges > 0) --d->live_edges;
	d->dirty = true;
	++d->version;
	diagram_prune_point(d, d->edges[edge_index].src);
	diagram_prune_point(d, d->edges[edge_index].dst);
}

// NOTE: a point only exists as the loose end of a line: once no line uses it, it goes
internal void diagram_prune_point(Diagram *d, s32 p)
{
	if(p < 0 || p >= (s32)d->node_count || !d->nodes[p].alive || d->nodes[p].kind != NODE_POINT) return;
	for(u32 i = 0; i < d->edge_count; ++i) if(d->edges[i].alive && (d->edges[i].src == p || d->edges[i].dst == p)) return;
	diagram_delete_node(d, p);
}

internal void diagram_delete_node(Diagram *d, s32 node_index)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return;
	DiagramNode *n = &d->nodes[node_index];
	// reparent children to this node's parent
	for(u32 i = 0; i < d->node_count; ++i) {
		if(d->nodes[i].alive && d->nodes[i].parent == node_index) {
			d->nodes[i].parent = n->parent;
		}
	}
	// delete connected edges
	for(u32 e = 0; e < d->edge_count; ++e) {
		if(d->edges[e].alive && (d->edges[e].src == node_index || d->edges[e].dst == node_index)) {
			diagram_delete_edge(d, (s32)e);
		}
	}
	// delete sections and members
	for(s32 s = n->first_section; s >= 0;) {
		s32 next = d->sections[s].next;
		for(s32 m = d->sections[s].first_member; m >= 0;) {
			s32 mnext = d->members[m].next;
			d->members[m].alive = false;
			m = mnext;
		}
		d->sections[s].alive = false;
		s = next;
	}
	n->alive = false;
	if(d->live_nodes > 0) --d->live_nodes;
	d->dirty = true;
	++d->version;
}

internal s32 diagram_duplicate_node(Diagram *d, s32 node_index, f32 dx, f32 dy)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return -1;
	DiagramNode src = d->nodes[node_index];
	s32 copy = diagram_add_node(d, (NodeKind)src.kind, src.name, src.x + dx, src.y + dy);
	if(copy < 0) return -1;
	DiagramNode *dst = &d->nodes[copy];
	dst->border_style = src.border_style;
	dst->parent       = src.parent;
	dst->collapsed    = src.collapsed;
	dst->color        = src.color;
	dst->manual_size  = src.manual_size;
	dst->w            = src.w;
	dst->h            = src.h;
	MemCpy(dst->stereotype, src.stereotype, sizeof(dst->stereotype));
	MemCpy(dst->tag, src.tag, sizeof(dst->tag));
	MemCpy(dst->note, src.note, sizeof(dst->note));
	MemCpy(dst->link, src.link, sizeof(dst->link));
	dst->shape        = src.shape;
	dst->fill         = src.fill;
	dst->text_color   = src.text_color;
	dst->font_size    = src.font_size;
	dst->text_align   = src.text_align;
	dst->border_width = src.border_width;
	dst->radius       = src.radius;
	dst->sketch_off   = src.sketch_off; // the heap is append only, sharing the points is fine
	dst->sketch_len   = src.sketch_len;
	dst->text_off     = src.text_off;
	dst->text_len     = src.text_len;
	dst->doc_off      = 0;
	dst->doc_len      = 0;
	if(src.doc_len) {
		// NOTE: copy out first, setting the doc may compact the heap under the source pointer
		ScratchArena scratch = ScratchGet();
		String8 doc  = diagram_doc(d, src.doc_off, src.doc_len);
		char   *text = PushArray(scratch.arena, char, doc.size + 1);
		MemCpy(text, doc.data, doc.size);
		diagram_set_doc(d, &d->nodes[copy].doc_off, &d->nodes[copy].doc_len, text, doc.size);
		scratch_end(&scratch);
	}

	for(s32 s = src.first_section; s >= 0; s = d->sections[s].next) {
		NodeSection sec = d->sections[s];
		s32 new_s = diagram_add_section(d, copy, sec.title);
		if(new_s < 0) continue;
		d->sections[new_s].collapsed = sec.collapsed;
		for(s32 m = sec.first_member; m >= 0; m = d->members[m].next) {
			NodeMember mem = d->members[m];
			diagram_add_member(d, new_s, mem.visibility, mem.name, mem.type, mem.badge);
		}
	}
	diagram_measure_node(d, copy);
	return copy;
}

internal s32 diagram_add_edge(Diagram *d, s32 src, s32 dst, EdgeKind kind, const char *label)
{
	if(src < 0 || src >= (s32)d->node_count || !d->nodes[src].alive) return -1;
	if(dst < 0 || dst >= (s32)d->node_count || !d->nodes[dst].alive) return -1;
	b32 message = node_kind_is_lifeline(d->nodes[src].kind) && node_kind_is_lifeline(d->nodes[dst].kind);
	f32 msg_y   = message ? diagram_next_message_y(d) : 0.0f;
	s32 slot = -1;
	for(u32 i = 0; i < d->edge_count; ++i) {
		if(!d->edges[i].alive) { slot = (s32)i; break; }
	}
	if(slot < 0) {
		if(d->edge_count >= d->edge_cap) return -1;
		slot = (s32)(d->edge_count++);
	}
	DiagramEdge *e = &d->edges[slot];
	MemSetZero(e, sizeof(*e));
	e->alive      = true;
	e->id         = d->next_id++;
	e->src        = src;
	e->dst        = dst;
	e->kind       = (u32)kind;
	e->routing    = ROUTE_AUTO;
	e->src_port   = PORT_AUTO;
	e->dst_port   = PORT_AUTO;
	e->src_member = -1;
	e->dst_member = -1;
	if(label) snprintf(e->label, sizeof(e->label), "%s", label);
	e->msg_y      = msg_y;
	++d->live_edges;
	d->dirty = true;
	++d->version;
	return slot;
}

internal void diagram_set_parent(Diagram *d, s32 child, s32 parent)
{
	if(child < 0 || child >= (s32)d->node_count || !d->nodes[child].alive) return;
	if(parent == child) return;
	if(parent >= 0 && (parent >= (s32)d->node_count || !d->nodes[parent].alive || diagram_is_descendant(d, parent, child))) return;
	d->nodes[child].parent = parent;
	d->dirty = true;
	++d->version;
}

internal void diagram_move_node(Diagram *d, s32 node_index, f32 dx, f32 dy)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return;
	d->nodes[node_index].x += dx;
	d->nodes[node_index].y += dy;
	if(d->nodes[node_index].kind == NODE_MODULE) {
		for(u32 i = 0; i < d->node_count; ++i) {
			if(d->nodes[i].alive && d->nodes[i].parent == node_index) {
				diagram_move_node(d, (s32)i, dx, dy);
			}
		}
	}
	d->dirty = true;
}

//- documentation text heap
// NOTE: docs are variable length, so they don't live in the fixed size node / edge structs. one
// flat heap per diagram, appended to on every edit (old text becomes garbage), compacted when it
// fills up. undo snapshots copy the used prefix, so restoring a snapshot restores the text too.

internal String8 diagram_doc(Diagram *d, u32 off, u32 len)
{
	if(!len || !d->text || (u64)off + len > d->text_size) return str8_zero();
	return ToString8Size((u8 *)d->text + off, len);
}

internal void diagram_compact_text(Diagram *d)
{
	if(!d->text) return;
	ScratchArena scratch = ScratchGet();
	char *fresh = PushArray(scratch.arena, char, d->text_cap);
	u32   size  = 0;
#define DIAGRAM_MOVE_DOC(off, len) \
	if((len) && (u64)(off) + (len) <= d->text_size && size + (len) <= d->text_cap) { MemCpy(fresh + size, d->text + (off), (len)); (off) = size; size += (len); } else { (off) = 0; (len) = 0; }
	DIAGRAM_MOVE_DOC(d->doc_off, d->doc_len);
	for(u32 i = 0; i < d->node_count; ++i) {
		if(!d->nodes[i].alive) { d->nodes[i].doc_off = d->nodes[i].doc_len = d->nodes[i].sketch_off = d->nodes[i].sketch_len = d->nodes[i].text_off = d->nodes[i].text_len = 0; continue; }
		DIAGRAM_MOVE_DOC(d->nodes[i].doc_off, d->nodes[i].doc_len);
		DIAGRAM_MOVE_DOC(d->nodes[i].sketch_off, d->nodes[i].sketch_len);
		DIAGRAM_MOVE_DOC(d->nodes[i].text_off, d->nodes[i].text_len);
	}
	for(u32 i = 0; i < d->edge_count; ++i) {
		if(!d->edges[i].alive) { d->edges[i].doc_off = d->edges[i].doc_len = 0; continue; }
		DIAGRAM_MOVE_DOC(d->edges[i].doc_off, d->edges[i].doc_len);
	}
#undef DIAGRAM_MOVE_DOC
	MemCpy(d->text, fresh, size);
	d->text_size = size;
	scratch_end(&scratch);
}

// NOTE: trailing whitespace / newlines are trimmed. empty text clears the doc. false = heap full
internal b32 diagram_set_doc(Diagram *d, u32 *off, u32 *len, const char *text, u64 size)
{
	while(size > 0 && (text[size - 1] == '\n' || text[size - 1] == '\r' || text[size - 1] == ' ' || text[size - 1] == '\t')) --size;
	if(!d->text || size == 0) {
		*off = 0;
		*len = 0;
		d->dirty = true;
		++d->version;
		return size == 0;
	}
	if((u64)d->text_size + size > d->text_cap) {
		*len = 0; // the old text is garbage either way
		diagram_compact_text(d);
		if((u64)d->text_size + size > d->text_cap) return false;
	}
	MemCpy(d->text + d->text_size, text, size);
	*off = d->text_size;
	*len = (u32)size;
	d->text_size += (u32)size;
	d->dirty = true;
	++d->version;
	return true;
}

//- sequence diagrams

// NOTE: every lifeline reaches down past the lowest message, all of them to the same line (the
// usual uml look), at least 220 long
internal void diagram_fit_lifelines(Diagram *d)
{
	f32 lowest = -1e9f;
	for(u32 e = 0; e < d->edge_count; ++e) {
		DiagramEdge *ed = &d->edges[e];
		if(!ed->alive || !diagram_edge_is_message(d, (s32)e)) continue;
		lowest = Max(lowest, ed->msg_y + ((ed->src == ed->dst) ? 64.0f : 44.0f));
	}
	for(u32 i = 0; i < d->node_count; ++i) {
		DiagramNode *n = &d->nodes[i];
		if(!n->alive || !node_kind_is_lifeline(n->kind)) continue;
		f32 bottom = Max(n->y + n->header_h + 160.0f, lowest);
		f32 h = Max(bottom - n->y, 220.0f);
		if(!n->manual_size || n->h < h) n->h = h;
		n->min_h = Min(n->min_h, h);
	}
}

// NOTE: where a new message goes: one step below the lowest message (or below the headers)
internal f32 diagram_next_message_y(Diagram *d)
{
	f32 y = -1e9f;
	f32 top = 1e9f;
	for(u32 i = 0; i < d->node_count; ++i) {
		if(d->nodes[i].alive && node_kind_is_lifeline(d->nodes[i].kind)) top = Min(top, d->nodes[i].y + d->nodes[i].header_h);
	}
	for(u32 e = 0; e < d->edge_count; ++e) {
		if(d->edges[e].alive && diagram_edge_is_message(d, (s32)e)) y = Max(y, d->edges[e].msg_y + (d->edges[e].src == d->edges[e].dst ? 20.0f : 0.0f));
	}
	if(y < -1e8f) return (top < 1e8f) ? top + 48.0f : 80.0f;
	return y + 44.0f;
}

//- selection & filtering

internal void diagram_clear_selection(Diagram *d)
{
	for(u32 i = 0; i < d->node_count; ++i) d->nodes[i].selected = false;
	for(u32 i = 0; i < d->edge_count; ++i) d->edges[i].selected = false;
}

internal u32 diagram_selected_node_count(Diagram *d)
{
	u32 count = 0;
	for(u32 i = 0; i < d->node_count; ++i) if(d->nodes[i].alive && d->nodes[i].selected) ++count;
	return count;
}

internal u32 diagram_selected_edge_count(Diagram *d)
{
	u32 count = 0;
	for(u32 i = 0; i < d->edge_count; ++i) if(d->edges[i].alive && d->edges[i].selected) ++count;
	return count;
}

internal s32 diagram_find_or_add_tag(Diagram *d, const char *name)
{
	if(!name || !name[0]) return -1;
	for(u32 i = 0; i < d->tag_count; ++i) {
		if(strcmp(d->tags[i].name, name) == 0) return (s32)i;
	}
	if(d->tag_count >= DIAGRAM_MAX_TAGS) return -1;
	s32 slot = (s32)(d->tag_count++);
	MemSetZero(&d->tags[slot], sizeof(TagState));
	snprintf(d->tags[slot].name, sizeof(d->tags[slot].name), "%s", name);
	return slot;
}

internal void diagram_rebuild_tags(Diagram *d)
{
	// preserve hidden/dimmed flags for existing tags
	for(u32 i = 0; i < d->tag_count; ++i) {
		d->tags[i].node_count = 0;
		d->tags[i].edge_count = 0;
	}
	for(u32 i = 0; i < d->node_count; ++i) {
		if(!d->nodes[i].alive || !d->nodes[i].tag[0]) continue;
		s32 t = diagram_find_or_add_tag(d, d->nodes[i].tag);
		if(t >= 0) ++d->tags[t].node_count;
	}
	for(u32 i = 0; i < d->edge_count; ++i) {
		if(!d->edges[i].alive || !d->edges[i].tag[0]) continue;
		s32 t = diagram_find_or_add_tag(d, d->edges[i].tag);
		if(t >= 0) ++d->tags[t].edge_count;
	}
}

internal b32 diagram_tag_hidden(Diagram *d, const char *tag)
{
	if(!tag || !tag[0]) return false;
	for(u32 i = 0; i < d->tag_count; ++i) {
		if(strcmp(d->tags[i].name, tag) == 0) return d->tags[i].hidden;
	}
	return false;
}

internal b32 diagram_tag_dimmed(Diagram *d, const char *tag)
{
	if(!tag || !tag[0]) return false;
	for(u32 i = 0; i < d->tag_count; ++i) {
		if(strcmp(d->tags[i].name, tag) == 0) return d->tags[i].dimmed;
	}
	return false;
}

internal b32 diagram_node_hidden(Diagram *d, s32 node_index)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return true;
	DiagramNode *n = &d->nodes[node_index];
	if(diagram_tag_hidden(d, n->tag)) return true;
	// hide children of collapsed containers
	s32 p = n->parent;
	for(u32 guard = 0; p >= 0 && p < (s32)d->node_count && guard < 16; ++guard) {
		if(!d->nodes[p].alive) break;
		if(d->nodes[p].collapsed || diagram_tag_hidden(d, d->nodes[p].tag)) return true;
		p = d->nodes[p].parent;
	}
	return false;
}

internal b32 diagram_edge_hidden(Diagram *d, s32 edge_index)
{
	if(edge_index < 0 || edge_index >= (s32)d->edge_count || !d->edges[edge_index].alive) return true;
	DiagramEdge *e = &d->edges[edge_index];
	if(diagram_tag_hidden(d, e->tag)) return true;
	return diagram_node_hidden(d, e->src) || diagram_node_hidden(d, e->dst);
}

internal b32 diagram_node_in_focus(Diagram *d, s32 node_index, s32 focus_node)
{
	if(!d->focus_mode || focus_node < 0 || focus_node >= (s32)d->node_count || !d->nodes[focus_node].alive) return true;
	if(node_index == focus_node) return true;
	// direct container/child relationship
	if(diagram_is_descendant(d, node_index, focus_node) || diagram_is_descendant(d, focus_node, node_index)) return true;
	// 1-hop neighbor check
	for(u32 i = 0; i < d->edge_count; ++i) {
		DiagramEdge *e = &d->edges[i];
		if(!e->alive) continue;
		if((e->src == focus_node && e->dst == node_index) || (e->dst == focus_node && e->src == node_index)) return true;
	}
	if(d->focus_hops <= 1) return false;
	// 2-hop neighbor check
	for(u32 i = 0; i < d->edge_count; ++i) {
		DiagramEdge *e = &d->edges[i];
		if(!e->alive) continue;
		s32 mid = -1;
		if(e->src == focus_node) mid = e->dst;
		else if(e->dst == focus_node) mid = e->src;
		if(mid < 0) continue;
		for(u32 j = 0; j < d->edge_count; ++j) {
			DiagramEdge *e2 = &d->edges[j];
			if(!e2->alive) continue;
			if((e2->src == mid && e2->dst == node_index) || (e2->dst == mid && e2->src == node_index)) return true;
		}
	}
	return false;
}

//- auto-sizing

internal void diagram_measure_node(Diagram *d, s32 node_index)
{
	if(node_index < 0 || node_index >= (s32)d->node_count || !d->nodes[node_index].alive) return;
	DiagramNode *n = &d->nodes[node_index];

	if(n->kind == NODE_POINT) {
		n->header_h = 0.0f;
		n->w = n->h = n->min_w = n->min_h = 10.0f;
		return;
	}
	if(n->kind == NODE_SKETCH) {
		n->header_h = 0.0f;
		n->min_w = n->min_h = 4.0f;
		n->w = Max(n->w, 4.0f);
		n->h = Max(n->h, 4.0f);
		return;
	}
	if(n->kind == NODE_SHAPE) {
		// NOTE: an estimate (no fonts down here): the text wraps at ~240 units, then the box grows
		// so the text fits inside the shape (an ellipse needs ~1.4x its text box, a diamond 2x)
		n->header_h = 0.0f;
		f32 fs    = n->font_size > 0.0f ? n->font_size : 13.0f;
		f32 cw    = fs * 0.70f; // bold text, generous: hinting at small zooms makes text a bit wider
		f32 lh    = fs * 1.35f;
		f32 wrap  = (n->shape == SHAPE_TEXT) ? 320.0f : 220.0f;
		String8 full = node_text(d, n);
		f32 tw = 0.0f, extra_lines = 0.0f;
		for(u64 at = 0, ls = 0; at <= full.size; ++at) {
			if(at < full.size && full.data[at] != '\n') continue;
			tw = Max(tw, (f32)(at - ls) * cw);
			if(at < full.size) extra_lines += 1.0f;
			ls = at + 1;
		}
		f32 nw    = (f32)strlen(n->note) * cw * 0.85f;
		f32 inner_w = Max(Min(Max(tw, nw), wrap), 24.0f);
		f32 lines = Max(ceilf(tw / wrap), 1.0f) + extra_lines + (n->note[0] ? ceilf(nw / wrap) * 0.85f : 0.0f);
		f32 inner_h = lines * lh;
		f32 fx = 1.0f, fy = 1.0f, px = 34.0f, py = 18.0f;
		switch(n->shape) {
			case SHAPE_ELLIPSE: case SHAPE_CIRCLE: fx = fy = 1.42f; break;
			case SHAPE_DIAMOND:       fx = 1.7f; fy = 1.9f; break;
			case SHAPE_HEXAGON:       fx = 1.35f; break;
			case SHAPE_PARALLELOGRAM: fx = 1.35f; break;
			case SHAPE_CYLINDER:      py = 34.0f; break;
			case SHAPE_TEXT:          px = 8.0f; py = 6.0f; break;
		}
		f32 w = (inner_w + px) * fx, h = (inner_h + py) * fy;
		if(n->shape != SHAPE_TEXT) { w = Max(w, 100.0f); h = Max(h, 50.0f); }
		if(n->shape == SHAPE_CIRCLE) w = h = Max(w, h);
		n->min_w = 16.0f;
		n->min_h = 12.0f;
		if(!n->manual_size) { n->w = w; n->h = h; }
		if(n->shape == SHAPE_CIRCLE) n->w = n->h = Max(n->w, n->h);
		return;
	}

	f32 header_h = n->stereotype[0] ? 44.0f : 32.0f;
	if(n->kind == NODE_MODULE) header_h = 30.0f;
	if(n->kind == NODE_STATE)  header_h = n->stereotype[0] ? 42.0f : 34.0f;
	if(n->kind == NODE_ACTOR)  header_h = n->stereotype[0] ? 74.0f : 62.0f; // stick figure + name
	n->header_h = header_h;

	// NOTE: a lifeline is its header box plus the line below it, the height comes from its
	// messages (diagram_fit_lifelines), never from compartments
	if(node_kind_is_lifeline(n->kind)) {
		f32 lw = Max(120.0f, (f32)strlen(n->name) * 8.2f + 32.0f);
		if(n->stereotype[0]) lw = Max(lw, (f32)strlen(n->stereotype) * 7.0f + 28.0f);
		lw       = Min(lw, 320.0f);
		n->min_w = lw;
		n->min_h = header_h + 60.0f;
		if(!n->manual_size) n->w = lw;
		else n->w = Max(n->w, lw);
		n->h = Max(n->h, n->min_h);
		return;
	}

	f32 char_w = 7.4f;
	f32 min_w  = (n->kind == NODE_STATE) ? 148.0f : 196.0f;
	f32 title_w = (f32)strlen(n->name) * 8.2f + (f32)strlen(node_kind_badge(n->kind)) * 7.0f + 46.0f;
	if(n->stereotype[0]) {
		f32 st_w = (f32)strlen(n->stereotype) * 7.0f + 36.0f;
		title_w  = Max(title_w, st_w);
	}
	f32 w = Max(min_w, title_w);
	f32 h = header_h;

	if(!n->collapsed) {
		if(n->note[0]) {
			h += 24.0f;
			w = Max(w, Min((f32)strlen(n->note) * 6.8f + 24.0f, 360.0f));
		}
		for(s32 s = n->first_section; s >= 0; s = d->sections[s].next) {
			NodeSection *sec = &d->sections[s];
			h += node_section_bar(n); // section header bar
			w = Max(w, (f32)strlen(sec->title) * 6.8f + 44.0f);
			if(!sec->collapsed) {
				for(s32 m = sec->first_member; m >= 0; m = d->members[m].next) {
					NodeMember *mem = &d->members[m];
					h += 20.0f;
					f32 mw = 28.0f + (f32)strlen(mem->name) * char_w;
					if(mem->type[0])  mw += 16.0f + (f32)strlen(mem->type) * char_w;
					if(mem->badge[0]) mw += 18.0f + (f32)strlen(mem->badge) * 6.6f;
					w = Max(w, mw);
				}
				h += 4.0f;
			}
		}
		if(n->section_count > 0 || n->note[0]) h += 4.0f;
	}

	w = Clamp(w, min_w, 460.0f);
	n->min_w = w;
	n->min_h = h;
	if(!n->manual_size && n->kind != NODE_MODULE) {
		n->w = w;
		n->h = h;
	} else {
		n->w = Max(n->w, w);
		n->h = Max(n->h, h);
	}
}

internal void diagram_measure_all(Diagram *d)
{
	for(u32 i = 0; i < d->node_count; ++i) {
		if(d->nodes[i].alive) diagram_measure_node(d, (s32)i);
	}
}

internal void diagram_fit_containers(Diagram *d)
{
	// NOTE: two passes handle nested containers cleanly (inner fits first, then outer)
	for(u32 pass = 0; pass < 3; ++pass) {
		for(u32 i = 0; i < d->node_count; ++i) {
			DiagramNode *c = &d->nodes[i];
			if(!c->alive || c->kind != NODE_MODULE || c->collapsed) continue;
			f32 x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
			u32 children = 0;
			for(u32 j = 0; j < d->node_count; ++j) {
				DiagramNode *ch = &d->nodes[j];
				if(!ch->alive || ch->parent != (s32)i) continue;
				x0 = Min(x0, ch->x);
				y0 = Min(y0, ch->y);
				x1 = Max(x1, ch->x + ch->w);
				y1 = Max(y1, ch->y + ch->h);
				++children;
			}
			if(children > 0) {
				f32 pad_x = 24.0f;
				f32 pad_top = c->header_h + 18.0f;
				f32 pad_bot = 22.0f;
				c->x = x0 - pad_x;
				c->y = y0 - pad_top;
				c->w = Max(c->min_w, (x1 - x0) + pad_x * 2.0f);
				c->h = Max(c->min_h, (y1 - y0) + pad_top + pad_bot);
			}
		}
	}
}

//- undo / redo

internal void diagram_capture_snapshot(Diagram *d, u32 slot)
{
	Arena *a = d->undo_arenas[slot];
	arena_clear(a);
	DiagramSnapshot *s = &d->undo_ring[slot];
	s->node_count    = d->node_count;
	s->edge_count    = d->edge_count;
	s->section_count = d->section_count;
	s->member_count  = d->member_count;
	s->next_id       = d->next_id;
	s->text_size     = d->text_size;
	s->doc_off       = d->doc_off;
	s->doc_len       = d->doc_len;
	s->text          = s->text_size ? PushArray(a, char, s->text_size) : NULL;
	if(s->text_size) MemCpy(s->text, d->text, s->text_size);
	s->nodes         = s->node_count ? PushArray(a, DiagramNode, s->node_count) : NULL;
	s->edges         = s->edge_count ? PushArray(a, DiagramEdge, s->edge_count) : NULL;
	s->sections      = s->section_count ? PushArray(a, NodeSection, s->section_count) : NULL;
	s->members       = s->member_count ? PushArray(a, NodeMember, s->member_count) : NULL;
	if(s->node_count)    MemCpy(s->nodes, d->nodes, sizeof(DiagramNode) * s->node_count);
	if(s->edge_count)    MemCpy(s->edges, d->edges, sizeof(DiagramEdge) * s->edge_count);
	if(s->section_count) MemCpy(s->sections, d->sections, sizeof(NodeSection) * s->section_count);
	if(s->member_count)  MemCpy(s->members, d->members, sizeof(NodeMember) * s->member_count);
}

internal void diagram_restore_snapshot(Diagram *d, DiagramSnapshot *s)
{
	if(d->node_count)    MemSetZero(d->nodes, sizeof(DiagramNode) * d->node_count);
	if(d->edge_count)    MemSetZero(d->edges, sizeof(DiagramEdge) * d->edge_count);
	if(d->section_count) MemSetZero(d->sections, sizeof(NodeSection) * d->section_count);
	if(d->member_count)  MemSetZero(d->members, sizeof(NodeMember) * d->member_count);

	d->node_count    = Min(s->node_count, d->node_cap);
	d->edge_count    = Min(s->edge_count, d->edge_cap);
	d->section_count = Min(s->section_count, d->section_cap);
	d->member_count  = Min(s->member_count, d->member_cap);
	d->next_id       = s->next_id;
	d->text_size     = Min(s->text_size, d->text_cap);
	d->doc_off       = s->doc_off;
	d->doc_len       = s->doc_len;
	if(d->text_size && s->text) MemCpy(d->text, s->text, d->text_size);
	if(d->node_count && s->nodes)       MemCpy(d->nodes, s->nodes, sizeof(DiagramNode) * d->node_count);
	if(d->edge_count && s->edges)       MemCpy(d->edges, s->edges, sizeof(DiagramEdge) * d->edge_count);
	if(d->section_count && s->sections) MemCpy(d->sections, s->sections, sizeof(NodeSection) * d->section_count);
	if(d->member_count && s->members)   MemCpy(d->members, s->members, sizeof(NodeMember) * d->member_count);

	d->live_nodes = 0;
	d->live_edges = 0;
	for(u32 i = 0; i < d->node_count; ++i) d->live_nodes += (d->nodes[i].alive != 0);
	for(u32 i = 0; i < d->edge_count; ++i) d->live_edges += (d->edges[i].alive != 0);
	diagram_rebuild_tags(d);
	++d->version;
}

internal void diagram_push_undo(Diagram *d)
{
	diagram_capture_snapshot(d, d->undo_head);
	d->undo_head  = (d->undo_head + 1) % DIAGRAM_UNDO_LEVELS;
	if(d->undo_count < DIAGRAM_UNDO_LEVELS - 1) ++d->undo_count;
	d->redo_count = 0;
}

// NOTE: what an edit did, worked out by comparing the state before (o*) with the state after (n*),
// so undo / redo can say "moved 3 nodes" without every edit naming itself
internal void diagram_describe_change(DiagramNode *on, u32 onc, DiagramEdge *oe, u32 oec, u32 o_members, u32 o_text,
                                      DiagramNode *nn, u32 nnc, DiagramEdge *ne, u32 nec, u32 n_members, u32 n_text,
                                      char *out, u64 cap)
{
	u32 added = 0, deleted = 0, moved = 0, resized = 0, renamed = 0, changed = 0;
	u32 e_added = 0, e_deleted = 0, e_changed = 0;
	const char *one = NULL; // the node's name when exactly one node is involved
	for(u32 i = 0; i < Max(onc, nnc); ++i) {
		b32 was = i < onc && on[i].alive, is = i < nnc && nn[i].alive;
		if(!was && !is) continue;
		if(!was) { ++added; one = nn[i].name; continue; }
		if(!is)  { ++deleted; one = on[i].name; continue; }
		DiagramNode a = on[i], b = nn[i];
		if(strcmp(a.name, b.name) != 0) { ++renamed; one = b.name; continue; }
		b32 pos  = a.x != b.x || a.y != b.y;
		b32 size = a.w != b.w || a.h != b.h;
		a.selected = b.selected = false;
		a.header_h = b.header_h = 0.0f;
		a.x = b.x = a.y = b.y = a.w = b.w = a.h = b.h = a.min_w = b.min_w = a.min_h = b.min_h = 0.0f;
		if(memcmp(&a, &b, sizeof(a)) != 0) { ++changed; one = nn[i].name; }
		else if(size && !pos) { ++resized; one = nn[i].name; }
		else if(pos) { ++moved; one = nn[i].name; }
	}
	for(u32 i = 0; i < Max(oec, nec); ++i) {
		b32 was = i < oec && oe[i].alive, is = i < nec && ne[i].alive;
		if(!was && !is) continue;
		if(!was) { ++e_added; continue; }
		if(!is)  { ++e_deleted; continue; }
		DiagramEdge a = oe[i], b = ne[i];
		a.selected = b.selected = false;
		if(memcmp(&a, &b, sizeof(a)) != 0) ++e_changed;
	}

	u32 nodes = added + deleted + moved + resized + renamed + changed;
	out[0] = 0;
	u64 at = 0;
#define DescribePart(count, verb, noun) \
	if((count) && at < cap) at += (u64)snprintf(out + at, cap - at, "%s%s %u %s%s", at ? ", " : "", verb, (u32)(count), noun, (count) == 1 ? "" : "s")
	if(nodes == 1 && one && !e_added && !e_deleted) {
		const char *verb = added ? "added" : deleted ? "deleted" : renamed ? "renamed to" : changed ? "changed" : resized ? "resized" : "moved";
		at += (u64)snprintf(out, cap, "%s %s", verb, one);
	} else {
		DescribePart(added, "added", "node");
		DescribePart(deleted, "deleted", "node");
		DescribePart(renamed, "renamed", "node");
		DescribePart(moved, "moved", "node");
		DescribePart(resized, "resized", "node");
		DescribePart(changed, "changed", "node");
	}
	DescribePart(e_added, "added", "edge");
	DescribePart(e_deleted, "deleted", "edge");
	if(!nodes) DescribePart(e_changed, "changed", "edge"); // edges follow moved nodes, not worth saying then
#undef DescribePart
	if(!out[0]) snprintf(out, cap, "%s", (o_members != n_members) ? "edited members" : (o_text != n_text) ? "edited docs" : "edit");
}

internal b32 diagram_undo(Diagram *d)
{
	if(d->undo_count == 0) return false;
	{
		DiagramSnapshot *s = &d->undo_ring[(d->undo_head + DIAGRAM_UNDO_LEVELS - 1) % DIAGRAM_UNDO_LEVELS];
		diagram_describe_change(s->nodes, s->node_count, s->edges, s->edge_count, s->member_count, s->text_size,
		                        d->nodes, d->node_count, d->edges, d->edge_count, d->member_count, d->text_size,
		                        d->undo_what, sizeof(d->undo_what));
	}
	// save current state at head for redo
	diagram_capture_snapshot(d, d->undo_head);
	d->undo_head = (d->undo_head + DIAGRAM_UNDO_LEVELS - 1) % DIAGRAM_UNDO_LEVELS;
	--d->undo_count;
	++d->redo_count;
	diagram_restore_snapshot(d, &d->undo_ring[d->undo_head]);
	return true;
}

internal b32 diagram_redo(Diagram *d)
{
	if(d->redo_count == 0) return false;
	{
		DiagramSnapshot *s = &d->undo_ring[(d->undo_head + 1) % DIAGRAM_UNDO_LEVELS];
		diagram_describe_change(d->nodes, d->node_count, d->edges, d->edge_count, d->member_count, d->text_size,
		                        s->nodes, s->node_count, s->edges, s->edge_count, s->member_count, s->text_size,
		                        d->undo_what, sizeof(d->undo_what));
	}
	d->undo_head = (d->undo_head + 1) % DIAGRAM_UNDO_LEVELS;
	++d->undo_count;
	--d->redo_count;
	diagram_restore_snapshot(d, &d->undo_ring[d->undo_head]);
	return true;
}
