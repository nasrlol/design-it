//- source link picker
// NOTE: while a node's source link is edited, the files under its link root show under the box,
// fuzzy matched against what is typed. up / down (or the mouse) pick one, tab puts it in the box,
// enter links it. ":42" (or "#L42") after the path is the line and survives a pick. urls and paths
// outside the root are typed as before, an absolute path inside the root is stored relative.

#if PLATFORM_WINDOWS
#define link_popen  _popen
#define link_pclose _pclose
#else
#define link_popen  popen
#define link_pclose pclose
#endif

internal b32 link_picker_visible(App *app)
{
	return app->overlay == UI_OVERLAY_EDIT && app->edit_kind == EDIT_NODE_LINK && app->link_picker.active;
}

// NOTE: the length of the path part of a link: a trailing ":<digits>[-<digits>]" or "#L<digits>"
// is the line. a bare ':' at the end counts as the start of one (being typed)
internal u32 link_query_split(const char *in, u32 size)
{
	for(u32 i = 0; i + 1 < size; ++i) if(in[i] == '#' && in[i + 1] == 'L') return i;
	for(s32 i = (s32)size - 1; i > 0; --i) {
		char c = in[i];
		if(c == ':') return (u32)i;
		if(!((c >= '0' && c <= '9') || c == '-')) break;
	}
	return size;
}

internal void link_picker_add(LinkPicker *lp, const char *rel, u32 len)
{
	while(len && (rel[len - 1] == '\n' || rel[len - 1] == '\r')) --len;
	if(rel[0] == '.' && rel[1] == '/') { rel += 2; len -= Min(len, 2u); }
	if(!len) return;
	if(lp->file_count >= LINK_PICKER_MAX_FILES || lp->pool_used + len + 1 > LINK_PICKER_POOL) { lp->truncated = true; return; }
	lp->files[lp->file_count++] = lp->pool_used;
	MemCpy(lp->pool + lp->pool_used, rel, len);
	lp->pool[lp->pool_used + len] = 0;
	lp->pool_used += len + 1;
}

internal b32 link_walk_skip(const char *name)
{
	if(name[0] == '.') return true; // .git, .cache, .venv, ...
	return !strcmp(name, "node_modules") || !strcmp(name, "target") || !strcmp(name, "build") ||
	       !strcmp(name, "dist") || !strcmp(name, "out") || !strcmp(name, "__pycache__") || !strcmp(name, "zig-out") || !strcmp(name, "zig-cache");
}

// NOTE: no git: walk the tree, breadth limited by the file cap and a budget of directory entries
internal void link_picker_walk(LinkPicker *lp, const char *root, const char *rel, u32 depth, u32 *budget)
{
	if(depth > 12 || lp->truncated) return;
	char dir[1400];
	if(rel[0]) snprintf(dir, sizeof(dir), "%s/%s", root, rel);
	else snprintf(dir, sizeof(dir), "%s", root);
#if PLATFORM_WINDOWS
	WCHAR pattern[MAX_PATH * 2];
	int   length = win32_utf8_to_wide(dir, -1, pattern, ArrayCount(pattern) - 3);
	if(length <= 0) return;
	if(pattern[length - 1] == 0) --length;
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
		b32 is_reg = !is_dir;
#else
	DIR *handle = opendir(dir);
	if(!handle) return;
	struct dirent *ent;
	while((ent = readdir(handle)) != NULL) {
		const char *name = ent->d_name;
		b32 is_dir = (ent->d_type == DT_DIR);
		b32 is_reg = (ent->d_type == DT_REG);
		if(ent->d_type == DT_LNK || ent->d_type == DT_UNKNOWN) {
			char full[1700];
			snprintf(full, sizeof(full), "%s/%s", dir, name);
			struct stat st;
			if(stat(full, &st) == 0) { is_dir = S_ISDIR(st.st_mode); is_reg = S_ISREG(st.st_mode); }
		}
#endif
		if(*budget == 0) { lp->truncated = true; break; }
		--*budget;
		if(!strcmp(name, ".") || !strcmp(name, "..")) continue;
		char path[1024];
		if(rel[0]) snprintf(path, sizeof(path), "%s/%s", rel, name);
		else snprintf(path, sizeof(path), "%s", name);
		if(is_dir) {
			if(!link_walk_skip(name)) link_picker_walk(lp, root, path, depth + 1, budget);
		} else if(is_reg && name[0] != '.') {
			link_picker_add(lp, path, (u32)strlen(path));
		}
		if(lp->truncated) break;
#if PLATFORM_WINDOWS
	} while(FindNextFileW(find, &data));
	FindClose(find);
#else
	}
	closedir(handle);
#endif
}

// NOTE: tracked and untracked-but-not-ignored files, relative to root even when root is a subfolder
internal b32 link_picker_git(LinkPicker *lp, const char *root)
{
	char top[1024];
	if(!repo_find_toplevel(root, top, sizeof(top))) return false;
	char cmd[2400];
#if PLATFORM_WINDOWS
	snprintf(cmd, sizeof(cmd), "git -C \"%s\" ls-files --cached --others --exclude-standard 2>NUL", root);
#else
	char quoted[2200];
	u32  n = 0;
	quoted[n++] = '\'';
	for(const char *c = root; *c && n + 5 < sizeof(quoted); ++c) {
		if(*c == '\'') { quoted[n++] = '\''; quoted[n++] = '\\'; quoted[n++] = '\''; quoted[n++] = '\''; }
		else quoted[n++] = *c;
	}
	quoted[n++] = '\'';
	quoted[n]   = 0;
	snprintf(cmd, sizeof(cmd), "git -C %s ls-files --cached --others --exclude-standard 2>/dev/null", quoted);
#endif
	FILE *f = link_popen(cmd, "r");
	if(!f) return false;
	char line[1024];
	u32  got = 0;
	while(fgets(line, sizeof(line), f)) {
		link_picker_add(lp, line, (u32)strlen(line));
		++got;
	}
	int status = link_pclose(f);
	if(status != 0 && got == 0) return false; // no git on PATH, or not really a repo
	return true;
}

internal void link_picker_update(App *app, b32 typed);

// NOTE: the file list for a node's link root. kept for a few seconds when nothing changed, so the
// command bar (which asks every frame while :link completes) doesn't list the repo every frame
internal void link_picker_load(App *app, s32 node)
{
	LinkPicker *lp = &app->link_picker;
	if(!lp->pool) {
		lp->pool  = PushArray(app->arena, char, LINK_PICKER_POOL);
		lp->files = PushArray(app->arena, u32, LINK_PICKER_MAX_FILES);
	}
	char root[1024];
	diagram_node_link_root(app->diagram, node, root, sizeof(root));
	u32 rl = (u32)strlen(root);
	while(rl > 1 && (root[rl - 1] == '/' || root[rl - 1] == '\\')) root[--rl] = 0;
	u64 now = time_now_ns();
	if(!strcmp(root, lp->root) && lp->loaded_ns && now - lp->loaded_ns < 5000000000ull) return;
	snprintf(lp->root, sizeof(lp->root), "%s", root);
	lp->loaded_ns  = now;
	lp->pool_used  = 0;
	lp->file_count = 0;
	lp->truncated  = false;
	lp->from_git = link_picker_git(lp, lp->root);
	if(!lp->from_git) {
		lp->pool_used = lp->file_count = 0;
		lp->truncated = false;
		u32 budget    = 200000;
		link_picker_walk(lp, lp->root, "", 0, &budget);
	}
}

internal void link_picker_open(App *app)
{
	LinkPicker *lp = &app->link_picker;
	lp->loaded_ns = 0; // opening the box always lists afresh
	link_picker_load(app, app->edit_index);
	lp->active = true;
	lp->cursor = -1;
	lp->first  = 0;
	link_picker_update(app, false);
}

internal char link_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

internal b32 link_char_boundary(const char *path, u32 at)
{
	if(at == 0) return true;
	char p = path[at - 1], c = path[at];
	if(p == '/' || p == '\\' || p == '_' || p == '-' || p == '.' || p == ' ') return true;
	return (p >= 'a' && p <= 'z') && (c >= 'A' && c <= 'Z'); // camelCase
}

// NOTE: higher is better, -1 = no match. a whole substring beats scattered letters, the file name
// beats the folders, a hit at the start of a word beats one inside it, shorter paths win ties
internal s32 link_fuzzy_score(const char *path, u32 plen, const char *q, u32 qlen)
{
	if(qlen == 0) return 0;
	u32 base = 0;
	for(u32 i = 0; i < plen; ++i) if(path[i] == '/' || path[i] == '\\') base = i + 1;
	s32 len_penalty = (s32)Min(plen, 200u);
	if(plen == qlen && !strncasecmp(path, q, qlen)) return 100000;

	// substring: the last occurrence, so a hit in the file name is preferred over one in a folder
	s32 at = -1;
	for(u32 i = 0; i + qlen <= plen; ++i) if(!strncasecmp(path + i, q, qlen)) at = (s32)i;
	if(at >= 0) {
		s32 score = 10000 - len_penalty;
		if((u32)at >= base) score += 3000;
		if((u32)at == base) score += 2000;
		if(link_char_boundary(path, (u32)at)) score += 1000;
		if((u32)at + qlen == plen) score += 200;
		return score;
	}

	// letters in order: each one, more for runs and word starts, more inside the file name
	s32 score = 0, run = 0;
	u32 qi = 0;
	for(u32 i = 0; i < plen && qi < qlen; ++i) {
		if(link_lower(path[i]) != link_lower(q[qi])) { run = 0; continue; }
		score += 10 + run * 15;
		if(link_char_boundary(path, i)) score += 40;
		if(i >= base) score += 10;
		++run;
		++qi;
	}
	if(qi < qlen) return -1;
	return score - len_penalty;
}

// NOTE: re-runs the match. typed = the text changed: the best match is picked, else (opening on an
// existing link) nothing is, so enter keeps the link as it was
internal void link_picker_match(LinkPicker *lp, const char *in, u32 size);
internal void link_picker_update(App *app, b32 typed)
{
	LinkPicker *lp = &app->link_picker;
	lp->match_count = 0;
	lp->first       = 0;
	lp->cursor      = -1;
	if(!lp->active) return;
	link_picker_match(lp, app->input, app->input_size);
	u32 len = link_query_split(app->input, app->input_size);
	if(typed && lp->match_count && len) lp->cursor = 0;
}

// NOTE: the best matches for what is typed (a line suffix and an absolute root prefix ignored)
internal void link_picker_match(LinkPicker *lp, const char *in, u32 size)
{
	lp->match_count = 0;
	u32 len = link_query_split(in, size);
	while(len && *in == ' ') { ++in; --len; }
	for(u32 i = 0; i + 2 < len; ++i) if(in[i] == ':' && in[i + 1] == '/' && in[i + 2] == '/') return; // a url
	// an absolute path inside the root matches as the relative path it will become
	u32 rl = (u32)strlen(lp->root);
	if(rl && len > rl && !strncmp(in, lp->root, rl) && (in[rl] == '/' || in[rl] == '\\')) { in += rl + 1; len -= rl + 1; }
	while(len >= 2 && in[0] == '.' && in[1] == '/') { in += 2; len -= 2; }

	s32 scores[LINK_PICKER_MAX_PICKS];
	for(u32 f = 0; f < lp->file_count; ++f) {
		const char *path = lp->pool + lp->files[f];
		s32 s = link_fuzzy_score(path, (u32)strlen(path), in, len);
		if(s < 0) continue;
		if(lp->match_count == LINK_PICKER_MAX_PICKS && s <= scores[lp->match_count - 1]) continue;
		u32 at = (lp->match_count < LINK_PICKER_MAX_PICKS) ? lp->match_count++ : lp->match_count - 1;
		while(at > 0 && scores[at - 1] < s) { scores[at] = scores[at - 1]; lp->matches[at] = lp->matches[at - 1]; --at; }
		scores[at]      = s;
		lp->matches[at] = f;
	}
}


internal void link_picker_fill(App *app, u32 match)
{
	LinkPicker *lp     = &app->link_picker;
	const char *path   = lp->pool + lp->files[lp->matches[match]];
	u32         split  = link_query_split(app->input, app->input_size);
	char        suffix[64];
	u32         slen   = Min(app->input_size - split, (u32)sizeof(suffix) - 1);
	MemCpy(suffix, app->input + split, slen);
	suffix[slen] = 0;
	snprintf(app->input, sizeof(app->input), "%s%s", path, suffix);
	app->input_size   = (u32)strlen(app->input);
	app->input_cursor = app->input_size;
}

// NOTE: what gets stored: the picked file (with the typed line), else the typed text with an
// absolute path inside the root made relative
internal void link_picker_resolve(App *app, const char *text, char *out, u32 cap)
{
	LinkPicker *lp = &app->link_picker;
	text = dsl_skip_ws(text);
	u32 tlen  = (u32)strlen(text);
	u32 split = link_query_split(text, tlen);
	const char *suffix = text + split;
	if(suffix[0] == ':' && !suffix[1]) suffix = ""; // a ':' with no line yet
	if(lp->active && lp->cursor >= 0 && lp->cursor < (s32)lp->match_count) {
		snprintf(out, cap, "%s%s", lp->pool + lp->files[lp->matches[lp->cursor]], suffix);
		return;
	}
	u32 rl = (u32)strlen(lp->root);
	if(rl && split > rl && !strncmp(text, lp->root, rl) && (text[rl] == '/' || text[rl] == '\\')) {
		snprintf(out, cap, "%.*s%s", (int)(split - rl - 1), text + rl + 1, suffix);
		return;
	}
	snprintf(out, cap, "%.*s%s", (int)split, text, suffix);
}

// NOTE: the picker's keys, ahead of the line editing ones. true = used
internal b32 link_picker_key(App *app, u32 sym, u32 mods)
{
	LinkPicker *lp = &app->link_picker;
	if(!link_picker_visible(app) || !lp->match_count) return false;
	b32 ctrl  = (mods & PLATFORM_MOD_CTRL) != 0;
	b32 shift = (mods & PLATFORM_MOD_SHIFT) != 0;
	if(sym == XKB_KEY_Tab && !shift) {
		u32 pick = (u32)Max(lp->cursor, 0);
		u32 file = lp->matches[pick];
		link_picker_fill(app, pick);
		link_picker_update(app, true);
		for(u32 i = 0; i < lp->match_count; ++i) if(lp->matches[i] == file) { lp->cursor = (s32)i; break; }
		return true;
	}
	s32 step = 0;
	if(sym == XKB_KEY_Down || (ctrl && (sym == XKB_KEY_n || sym == XKB_KEY_j))) step = 1;
	if(sym == XKB_KEY_Up || sym == XKB_KEY_ISO_Left_Tab || (sym == XKB_KEY_Tab && shift) || (ctrl && (sym == XKB_KEY_p || sym == XKB_KEY_k))) step = -1;
	if(sym == XKB_KEY_Page_Down) step = 8;
	if(sym == XKB_KEY_Page_Up)   step = -8;
	if(!step) return false;
	s32 count = (s32)lp->match_count;
	s32 next  = (lp->cursor < 0) ? (step > 0 ? 0 : count - 1) : lp->cursor + step;
	lp->cursor = (step == 1 || step == -1) ? (next + count) % count : Clamp(next, 0, count - 1); // arrows wrap, pages stop
	return true;
}

// NOTE: the rows under the link box. returns true when a click picked one (the caller accepts)
internal b32 link_picker_draw(App *app, PlatformInput *input, Rect list, u32 shown)
{
	LinkPicker *lp    = &app->link_picker;
	DrawList   *d     = &app->draw;
	FontSystem *fonts = &app->fonts;
	s32 max_first = (s32)lp->match_count - (s32)shown;
	local_persist s32 seen_cursor = -1;
	if(ui_hovered(input, list) && input->scroll_y != 0.0f) {
		lp->first += (input->scroll_y > 0) ? 2 : -2;
	} else if(seen_cursor != lp->cursor && lp->cursor >= 0) {
		if(lp->cursor < lp->first) lp->first = lp->cursor;
		if(lp->cursor >= lp->first + (s32)shown) lp->first = lp->cursor - (s32)shown + 1;
	}
	seen_cursor = lp->cursor;
	lp->first   = Clamp(lp->first, 0, Max(max_first, 0));

	f32 y = list.y0;
	for(u32 row = 0; row < shown; ++row) {
		s32  index = lp->first + (s32)row;
		Rect rect  = {list.x0, y, list.x1 - 6, y + UI_ROW_H};
		b32  cur   = index == lp->cursor;
		b32  hov   = ui_hovered(input, rect);
		if(cur) draw_rect(d, rect, COLOR_SELECTED, 0);
		else if(hov) draw_rect(d, rect, COLOR_HOVER, 0);
		if(cur) draw_rect(d, Rect{rect.x0, rect.y0, rect.x0 + 2, rect.y1}, COLOR_ACCENT, 0);
		const char *path = lp->pool + lp->files[lp->matches[index]];
		const char *name = path;
		for(const char *c = path; *c; ++c) if(*c == '/' || *c == '\\') name = c + 1;
		f32 b = ui_baseline(app, FONT_MONO, UI_FONT, y, UI_ROW_H);
		f32 x = rect.x0 + 10;
		// the file name bright, the folder it is in dim after it
		x += draw_text(d, fonts, FONT_MONO, UI_FONT, x, b, str8((char *)name), COLOR_TEXT);
		if(name != path) draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, x + 14, b, rect.x1 - x - 24, ToString8Size((u8 *)path, (u64)(name - path - 1)), COLOR_TEXT_DIM);
		if(hov && ButtonPressed(input->mouse[0])) { lp->cursor = index; return true; }
		y += UI_ROW_H;
	}
	if(max_first > 0) {
		f32 track = (f32)shown * UI_ROW_H;
		f32 th    = Max(track * (f32)shown / (f32)lp->match_count, 14.0f);
		f32 ty    = list.y0 + (track - th) * ((f32)lp->first / (f32)max_first);
		draw_rect(d, Rect{list.x1 - 3, ty, list.x1, ty + th}, COLOR_TRACK, 0);
	}
	return false;
}
