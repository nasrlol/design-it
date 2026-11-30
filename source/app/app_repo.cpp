//- per node repos: :clone, the auto-link scan, the review list
// NOTE: a node with repo= owns the source links of everything inside it. :clone fetches that repo
// into the shared clone folder (diagram_clone_dir), in the background, then scans it for code that
// defines what the nodes are called and shows what it found. nothing is linked until you check it,
// and a link someone set by hand is never touched.

internal void start_edit(App *app, EditTargetKind kind, s32 index, const char *initial);
internal void app_absolute_path(const char *in, char *out, u64 cap);
internal b32  app_open_file(App *app, const char *path);

#if PLATFORM_WINDOWS
#define repo_popen  _popen
#define repo_pclose _pclose
#define REPO_NULL_ERR " 2>NUL"
#else
#define repo_popen  popen
#define repo_pclose pclose
#define REPO_NULL_ERR " 2>&1"
#endif

// NOTE: a shell word: single quotes on unix (a ' becomes '\''), double quotes on windows
internal void repo_quote(const char *in, char *out, u32 cap)
{
	u32 n = 0;
#if PLATFORM_WINDOWS
	out[n++] = '"';
	for(const char *c = in; *c && n + 3 < cap; ++c) if(*c != '"') out[n++] = *c;
	out[n++] = '"';
#else
	out[n++] = '\'';
	for(const char *c = in; *c && n + 6 < cap; ++c) {
		if(*c == '\'') { out[n++] = '\''; out[n++] = '\\'; out[n++] = '\''; out[n++] = '\''; }
		else out[n++] = *c;
	}
	out[n++] = '\'';
#endif
	out[n] = 0;
}

// NOTE: runs a command, keeps the tail of what it printed. the exit status
internal int repo_run(const char *cmd, char *tail, u32 cap)
{
	tail[0] = 0;
	FILE *f = repo_popen(cmd, "r");
	if(!f) return -1;
	char line[512];
	while(fgets(line, sizeof(line), f)) {
		u32 have = (u32)strlen(tail), add = (u32)strlen(line);
		if(have + add + 1 > cap) { u32 drop = Min(have, have + add + 1 - cap); memmove(tail, tail + drop, have - drop + 1); }
		strncat(tail, line, cap - strlen(tail) - 1);
	}
	int status = repo_pclose(f);
#if PLATFORM_WINDOWS
	return status;
#else
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1; // the exit code: 0 ok, 1 cancelled, 127 not found
#endif
}

//- the scan

internal char repo_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
internal b32  repo_ident_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

// NOTE: a name flattened for comparing: lowercase letters and digits only. "Merge queue", MergeQueue,
// merge_queue and merge-queue are all "mergequeue". text in () or [] is left out
internal void repo_flatten(const char *in, u32 len, char *out, u32 cap)
{
	u32 n = 0, depth = 0;
	for(u32 i = 0; i < len && in[i] && n + 1 < cap; ++i) {
		char c = in[i];
		if(c == '(' || c == '[') { ++depth; continue; }
		if(c == ')' || c == ']') { if(depth) --depth; continue; }
		if(depth) continue;
		c = repo_lower(c);
		if((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[n++] = c;
	}
	out[n] = 0;
}

internal b32 repo_source_file(const char *path)
{
	const char *dot = strrchr(path, '.');
	if(!dot) return false;
	static const char *exts[] = {".c", ".h", ".cc", ".cpp", ".cxx", ".hpp", ".hh", ".rs", ".go", ".java", ".kt", ".kts", ".scala",
	                             ".py", ".ts", ".tsx", ".js", ".jsx", ".mjs", ".cs", ".fs", ".swift", ".m", ".mm", ".rb", ".php",
	                             ".zig", ".odin", ".jai", ".ex", ".exs", ".erl", ".hs", ".ml", ".dart", ".lua", ".nim", ".v", ".sql", ".proto"};
	for(u32 i = 0; i < ArrayCount(exts); ++i) if(!strcasecmp(dot, exts[i])) return true;
	return false;
}

// NOTE: the keyword before a name says how sure a match is: a type is what a box in a diagram
// usually is, a module next, a function last
internal u32 repo_keyword_score(const char *word, u32 len)
{
	static const struct { const char *w; u32 score; } words[] = {
		{"struct", 100}, {"class", 100}, {"enum", 100}, {"trait", 100}, {"interface", 100}, {"union", 100},
		{"record", 100}, {"object", 100}, {"type", 95}, {"protocol", 95}, {"actor", 95},
		{"mod", 70}, {"module", 70}, {"namespace", 70}, {"package", 60},
		{"fn", 45}, {"func", 45}, {"def", 45}, {"function", 45}, {"proc", 45}, {"service", 80}, {"message", 80}, {"table", 80},
	};
	for(u32 i = 0; i < ArrayCount(words); ++i) if(strlen(words[i].w) == len && !strncmp(words[i].w, word, len)) return words[i].score;
	return 0;
}

typedef struct RepoNodeKey RepoNodeKey;
struct RepoNodeKey { char flat[80]; u32 index; };

internal int repo_key_cmp(const void *a, const void *b) { return strcmp(((const RepoNodeKey *)a)->flat, ((const RepoNodeKey *)b)->flat); }

internal void repo_offer(LinkProposal *p, u32 score, const char *link, const char *why)
{
	if(score > p->score) {
		// a clearly better kind of match replaces everything below it
		p->alternatives = 0;
		p->score        = score;
		snprintf(p->link, sizeof(p->link), "%s", link);
		snprintf(p->why, sizeof(p->why), "%s", why);
	} else if(score == p->score && strcmp(p->link, link) != 0) {
		++p->alternatives;
	}
}

internal void repo_scan(BgJob *job)
{
	u32 count = job->count;
	if(!count) return;
	RepoNodeKey *keys = (RepoNodeKey *)calloc(count, sizeof(RepoNodeKey));
	u32 key_count = 0;
	for(u32 i = 0; i < count; ++i) {
		LinkProposal *p = &job->proposals[i];
		p->link[0] = p->why[0] = 0;
		p->score = p->alternatives = 0;
		p->checked = false;
		repo_flatten(p->name, (u32)strlen(p->name), keys[key_count].flat, sizeof(keys[key_count].flat));
		if(strlen(keys[key_count].flat) < 4) continue; // "API", "UI": too generic to look for
		keys[key_count].index = i;
		++key_count;
	}
	qsort(keys, key_count, sizeof(RepoNodeKey), repo_key_cmp);

	char quoted[2200], cmd[2600], tail[256];
	repo_quote(job->root, quoted, sizeof(quoted));
	snprintf(cmd, sizeof(cmd), "git -C %s ls-files" REPO_NULL_ERR, quoted);
	FILE *list = repo_popen(cmd, "r");
	(void)tail;
	if(!list) { free(keys); return; }
	char rel[1024];
	u64  budget = MiB(256); // bytes read at most
	char *buffer = (char *)malloc(MiB(1) + 1);
	while(fgets(rel, sizeof(rel), list)) {
		u32 rl = (u32)strlen(rel);
		while(rl && (rel[rl - 1] == '\n' || rel[rl - 1] == '\r')) rel[--rl] = 0;
		if(!rl) continue;

		// folder and file names: merge_queue/ or merge_queue.rs
		const char *start = rel;
		for(u32 i = 0; i <= rl; ++i) {
			if(rel[i] != '/' && rel[i] != 0) continue;
			b32  last = rel[i] == 0;
			u32  len  = (u32)(rel + i - start);
			if(last) { for(u32 k = len; k > 0; --k) if(start[k - 1] == '.') { len = k - 1; break; } }
			RepoNodeKey probe = {};
			repo_flatten(start, len, probe.flat, sizeof(probe.flat));
			RepoNodeKey *hit = probe.flat[0] ? (RepoNodeKey *)bsearch(&probe, keys, key_count, sizeof(RepoNodeKey), repo_key_cmp) : NULL;
			u32 score = last ? 75 : 55;
			// "app_canvas.cpp" for Canvas: the name is the last words of the file name (lower)
			for(u32 k = 1; !hit && last && k < len; ++k) {
				if(start[k - 1] != '_' && start[k - 1] != '-' && start[k - 1] != '.') continue;
				repo_flatten(start + k, len - k, probe.flat, sizeof(probe.flat));
				hit   = probe.flat[0] ? (RepoNodeKey *)bsearch(&probe, keys, key_count, sizeof(RepoNodeKey), repo_key_cmp) : NULL;
				score = 50;
			}
			if(hit) {
				char link[DIAGRAM_LINK_SIZE], why[64];
				snprintf(link, sizeof(link), "%.*s", last ? (int)rl : (int)i, rel);
				snprintf(why, sizeof(why), "%s %.*s", last ? "file" : "folder", (int)Min(len, 48u), start);
				repo_offer(&job->proposals[hit->index], score, link, why);
			}
			start = rel + i + 1;
		}
		if(!repo_source_file(rel)) continue;

		// definitions: a keyword, then the name it defines
		char path[2200];
		snprintf(path, sizeof(path), "%s/%s", job->root, rel);
		FILE *f = fopen(path, "rb");
		if(!f) continue;
		u64 size = fread(buffer, 1, MiB(1), f);
		fclose(f);
		if(size >= MiB(1) || size > budget) continue; // generated or vendored: skip
		budget -= size;
		buffer[size] = 0;
		++job->files_scanned;
		u32 line = 1;
		const char *prev = NULL; u32 prev_len = 0;
		for(u64 at = 0; at < size;) {
			char c = buffer[at], next = (at + 1 < size) ? buffer[at + 1] : 0;
			if(c == '\n') { ++line; ++at; prev = NULL; continue; }
			// comments and strings say "struct Foo" without defining it
			if((c == '/' && next == '/') || c == '#') { while(at < size && buffer[at] != '\n') ++at; prev = NULL; continue; }
			if(c == '/' && next == '*') {
				at += 2;
				while(at + 1 < size && !(buffer[at] == '*' && buffer[at + 1] == '/')) { if(buffer[at] == '\n') ++line; ++at; }
				at += 2; prev = NULL; continue;
			}
			if(c == '"') {
				++at;
				while(at < size && buffer[at] != '"' && buffer[at] != '\n') at += (buffer[at] == '\\') ? 2 : 1;
				if(at < size && buffer[at] == '"') ++at;
				prev = NULL; continue;
			}
			if(c == '\'' && at + 2 < size && (buffer[at + 2] == '\'' || (next == '\\' && at + 3 < size && buffer[at + 3] == '\''))) { at += (next == '\\') ? 4 : 3; continue; }
			if(!repo_ident_char(c)) { ++at; continue; }
			u64 begin = at;
			while(at < size && repo_ident_char(buffer[at])) ++at;
			const char *word = buffer + begin;
			u32         len  = (u32)(at - begin);
			u32         score = prev ? repo_keyword_score(prev, prev_len) : 0;
			if(score) {
				// a declaration ("struct Foo;", "typedef struct Foo Foo;") reaches a ';' before anything
				// that opens a body, parameters, a base, an alias or generics
				for(u64 after = at; after < size && buffer[after] != '\n'; ++after) {
					char a = buffer[after];
					if(a == ';') { score = 0; break; }
					if(a == '{' || a == '(' || a == ':' || a == '=' || a == '<') break;
				}
			}
			if(score) {
				RepoNodeKey probe = {};
				repo_flatten(word, len, probe.flat, sizeof(probe.flat));
				RepoNodeKey *hit = probe.flat[0] ? (RepoNodeKey *)bsearch(&probe, keys, key_count, sizeof(RepoNodeKey), repo_key_cmp) : NULL;
				if(hit) {
					char link[DIAGRAM_LINK_SIZE], why[64];
					snprintf(link, sizeof(link), "%s:%u", rel, line);
					snprintf(why, sizeof(why), "%.*s %.*s", (int)Min(prev_len, 12u), prev, (int)Min(len, 40u), word);
					repo_offer(&job->proposals[hit->index], score, link, why);
				}
			}
			prev = word; prev_len = len;
		}
	}
	repo_pclose(list);
	free(buffer);
	free(keys);
	// one clear winner: checked. a tie: shown, unchecked, you pick
	for(u32 i = 0; i < count; ++i) job->proposals[i].checked = job->proposals[i].link[0] && job->proposals[i].alternatives == 0;
}

//- the worker

internal void repo_job_thread(void *param)
{
	App   *app = (App *)param;
	BgJob *job = &app->job;
	if(job->kind == JOB_CLONE || job->kind == JOB_FILE_DIALOG) {
		job->status = repo_run(job->cmd, job->output, sizeof(job->output));
		if(job->status != 0 && job->fallback[0]) job->status = repo_run(job->fallback, job->output, sizeof(job->output));
	}
	if((job->kind == JOB_SCAN || (job->kind == JOB_CLONE && job->status == 0 && job->scan_after))) repo_scan(job);
	__atomic_store_n(&job->state, (u32)JOB_DONE, __ATOMIC_RELEASE);
	wake_main();
}

internal b32 repo_job_busy(App *app)
{
	return __atomic_load_n(&app->job.state, __ATOMIC_ACQUIRE) != JOB_IDLE;
}

internal void repo_job_start(App *app)
{
	__atomic_store_n(&app->job.state, (u32)JOB_RUNNING, __ATOMIC_RELEASE);
	Thread thread = thread_launch(app->arena, repo_job_thread, app);
	thread_detach(thread);
}

internal s32 repo_node_by_id(Diagram *dia, u32 id)
{
	for(u32 i = 0; i < dia->node_count; ++i) if(dia->nodes[i].alive && dia->nodes[i].id == id) return (s32)i;
	return -1;
}

// NOTE: the nodes whose links come from owner's repo: inside it, not inside another repo node, no
// link yet. the owner itself only when it has no link either
internal void repo_collect_nodes(App *app, s32 owner)
{
	Diagram *dia = app->diagram;
	BgJob   *job = &app->job;
	job->count = 0;
	for(u32 i = 0; i < dia->node_count && job->count < REPO_SCAN_MAX_NODES; ++i) {
		DiagramNode *n = &dia->nodes[i];
		if(!n->alive || (s32)i == owner || n->link[0] || !n->name[0]) continue;
		if(n->kind == NODE_NOTE || n->kind == NODE_POINT || n->kind == NODE_SKETCH || node_kind_is_drawing(n->kind)) continue;
		if(diagram_node_repo_owner(dia, (s32)i) != owner) continue;
		LinkProposal *p = &job->proposals[job->count++];
		MemSetZero(p, sizeof(*p));
		p->node_id = n->id;
		snprintf(p->name, sizeof(p->name), "%s", n->name);
	}
}

// NOTE: :clone [url [ref]]: the selected node's repo (set it first when a url is given), or the repo
// of the node it sits in. fetched in the background, then scanned
internal void repo_clone(App *app, const char *arg)
{
	Diagram *dia  = app->diagram;
	s32      node = app->active_node;
	if(repo_job_busy(app)) { app_message(app, "busy: %s", app->job.label); return; }
	if(node < 0 || node >= (s32)dia->node_count || !dia->nodes[node].alive) { app_message(app, "select the node the repo belongs to (a system, a module), then :clone <url>"); return; }
	if(arg && arg[0]) {
		char url[256] = {}, ref[64] = {};
		const char *rest = dsl_read_quoted(arg, url, sizeof(url));
		dsl_read_quoted(rest, ref, sizeof(ref));
		diagram_push_undo(dia);
		snprintf(dia->nodes[node].repo, sizeof(dia->nodes[node].repo), "%s", url);
		snprintf(dia->nodes[node].repo_ref, sizeof(dia->nodes[node].repo_ref), "%s", ref);
		dia->dirty = true;
		++dia->version;
	}
	s32 owner = diagram_node_repo_owner(dia, node);
	if(owner < 0) { app_message(app, "%s has no repo: :clone <url> [ref]  (or set repo in the inspector)", dia->nodes[node].name); return; }
	DiagramNode *o   = &dia->nodes[owner];
	BgJob       *job = &app->job;
	MemSetZero(job, sizeof(*job));
	job->kind       = JOB_CLONE;
	job->owner_id   = o->id;
	job->scan_after = true;
	diagram_clone_dir(o->repo, job->root, sizeof(job->root));
	snprintf(job->label, sizeof(job->label), "%s", o->repo);

	char q_root[2200], q_url[600], q_ref[160], git[1100];
	repo_quote(job->root, q_root, sizeof(q_root));
	repo_quote(o->repo, q_url, sizeof(q_url));
	repo_quote(o->repo_ref, q_ref, sizeof(q_ref));
	snprintf(git, sizeof(git), "%s/.git", job->root);
	b32 local = path_is_absolute(o->repo) || !strncmp(o->repo, "file://", 7);
#if PLATFORM_WINDOWS
	const char *env = "set GIT_TERMINAL_PROMPT=0&& ";
#else
	const char *env = "GIT_TERMINAL_PROMPT=0 GIT_SSH_COMMAND='ssh -o BatchMode=yes' ";
#endif
	if(local) {
		if(!file_exists(job->root)) { app_message(app, "no folder at %s", job->root); return; }
		job->kind = JOB_SCAN; // a local checkout: nothing to fetch
	} else if(file_exists(git)) {
		snprintf(job->cmd, sizeof(job->cmd), "%sgit -C %s fetch --prune" REPO_NULL_ERR " && %sgit -C %s merge --ff-only" REPO_NULL_ERR, env, q_root, env, q_root);
	} else {
		snprintf(job->cmd, sizeof(job->cmd), "%sgit clone --filter=blob:none %s%s %s %s" REPO_NULL_ERR, env, o->repo_ref[0] ? "--branch " : "", o->repo_ref[0] ? q_ref : "", q_url, q_root);
		// https wants a password we can't ask for: the same repo over ssh, like most dev setups
		char base[512];
		repo_normalize_url(o->repo, base, sizeof(base));
		if(!strncmp(base, "https://", 8)) {
			const char *host = base + 8, *slash = strchr(host, '/');
			if(slash) {
				char ssh[600], q_ssh[700];
				snprintf(ssh, sizeof(ssh), "git@%.*s:%s.git", (int)(slash - host), host, slash + 1);
				repo_quote(ssh, q_ssh, sizeof(q_ssh));
				snprintf(job->fallback, sizeof(job->fallback), "%sgit clone --filter=blob:none %s%s %s %s" REPO_NULL_ERR, env, o->repo_ref[0] ? "--branch " : "", o->repo_ref[0] ? q_ref : "", q_ssh, q_root);
			}
		}
	}
	repo_collect_nodes(app, owner);
	app_message(app, "%s %s ...", job->kind == JOB_SCAN ? "scanning" : (file_exists(git) ? "fetching" : "cloning"), o->repo);
	repo_job_start(app);
}

// NOTE: :relink: scan the selected node's repo again (already cloned), for nodes without a link
internal void repo_relink(App *app)
{
	Diagram *dia = app->diagram;
	if(repo_job_busy(app)) { app_message(app, "busy: %s", app->job.label); return; }
	s32 owner = diagram_node_repo_owner(dia, app->active_node);
	if(owner < 0) { app_message(app, "select a node with a repo (or inside one)"); return; }
	BgJob *job = &app->job;
	MemSetZero(job, sizeof(*job));
	job->kind     = JOB_SCAN;
	job->owner_id = dia->nodes[owner].id;
	diagram_clone_dir(dia->nodes[owner].repo, job->root, sizeof(job->root));
	snprintf(job->label, sizeof(job->label), "%s", dia->nodes[owner].repo);
	if(!file_exists(job->root)) { app_message(app, "%s is not cloned yet: :clone", dia->nodes[owner].repo); return; }
	repo_collect_nodes(app, owner);
	if(!job->count) { app_message(app, "every node in %s already has a link", dia->nodes[owner].name); return; }
	app_message(app, "scanning %s ...", job->root);
	repo_job_start(app);
}

internal void app_open_file_dialog_done(App *app, BgJob *job);

// NOTE: called every frame: a finished job shows its result
internal void repo_job_poll(App *app)
{
	BgJob *job = &app->job;
	if(__atomic_load_n(&job->state, __ATOMIC_ACQUIRE) != JOB_DONE) return;
	__atomic_store_n(&job->state, (u32)JOB_IDLE, __ATOMIC_RELEASE);
	if(job->kind == JOB_FILE_DIALOG) { app_open_file_dialog_done(app, job); return; }
	if(job->kind == JOB_CLONE && job->status != 0) {
		// the last line git printed says why
		char *last = job->output;
		u32   len  = (u32)strlen(last);
		while(len && (last[len - 1] == '\n' || last[len - 1] == ' ')) last[--len] = 0;
		char *nl = strrchr(last, '\n');
		app_message(app, "clone failed: %s", nl ? nl + 1 : (last[0] ? last : "git not found?"));
		return;
	}
	u32 found = 0;
	for(u32 i = 0; i < job->count; ++i) if(job->proposals[i].link[0]) ++found;
	if(!job->count) { app_message(app, "%s: ready in %s (no unlinked nodes inside to look for)", job->label, job->root); return; }
	app_message(app, "%s: %u of %u nodes matched in %u files", job->label, found, job->count, job->files_scanned);
	app->links_cursor   = 0;
	app->links_first    = 0;
	app->overlay        = UI_OVERLAY_LINKS;
	app->overlay_opened = true;
}

//- the review list

internal void links_apply(App *app)
{
	Diagram *dia = app->diagram;
	BgJob   *job = &app->job;
	u32 applied = 0;
	b32 pushed  = false;
	for(u32 i = 0; i < job->count; ++i) {
		LinkProposal *p = &job->proposals[i];
		if(!p->checked || !p->link[0]) continue;
		s32 node = repo_node_by_id(dia, p->node_id);
		if(node < 0 || dia->nodes[node].link[0]) continue; // gone, or linked by hand meanwhile
		if(!pushed) { diagram_push_undo(dia); pushed = true; }
		snprintf(dia->nodes[node].link, sizeof(dia->nodes[node].link), "%s", p->link);
		++applied;
	}
	if(applied) { dia->dirty = true; ++dia->version; }
	app_message(app, applied ? "linked %u node(s)  (u undoes)" : "nothing linked", applied);
}

internal void links_keys(App *app, PlatformInput *input)
{
	BgJob *job = &app->job;
	s32    count = (s32)job->count;
	for(u32 k = 0; k < input->key_count; ++k) {
		u32 sym  = input->keys[k].keysym;
		b32 ctrl = (input->keys[k].mods & PLATFORM_MOD_CTRL) != 0;
		if(sym == XKB_KEY_Escape || sym == XKB_KEY_q) { app->overlay = UI_OVERLAY_NONE; app_message(app, "nothing linked"); return; }
		if(sym == XKB_KEY_Down || sym == XKB_KEY_j || (ctrl && sym == XKB_KEY_n)) app->links_cursor = count ? (app->links_cursor + 1) % count : 0;
		if(sym == XKB_KEY_Up || sym == XKB_KEY_k || (ctrl && sym == XKB_KEY_p)) app->links_cursor = count ? (app->links_cursor - 1 + count) % count : 0;
		if(sym == XKB_KEY_Page_Down) app->links_cursor = Min(app->links_cursor + 8, Max(count - 1, 0));
		if(sym == XKB_KEY_Page_Up)   app->links_cursor = Max(app->links_cursor - 8, 0);
		if(sym == XKB_KEY_space && app->links_cursor < count) {
			LinkProposal *p = &job->proposals[app->links_cursor];
			if(p->link[0]) p->checked = !p->checked;
		}
		if(sym == XKB_KEY_a) {
			b32 all = true;
			for(s32 i = 0; i < count; ++i) if(job->proposals[i].link[0] && !job->proposals[i].checked) all = false;
			for(s32 i = 0; i < count; ++i) job->proposals[i].checked = !all && job->proposals[i].link[0];
		}
		if(sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) { app->overlay = UI_OVERLAY_NONE; links_apply(app); return; }
		if((sym == XKB_KEY_e || sym == XKB_KEY_Tab) && app->links_cursor < count) {
			// link the checked ones, then pick a file for this one by hand
			u32 id = job->proposals[app->links_cursor].node_id;
			app->overlay = UI_OVERLAY_NONE;
			links_apply(app);
			s32 node = repo_node_by_id(app->diagram, id);
			if(node >= 0) {
				app->active_node = node;
				start_edit(app, EDIT_NODE_LINK, node, app->diagram->nodes[node].link[0] ? app->diagram->nodes[node].link : job->proposals[app->links_cursor].link);
			}
			return;
		}
	}
}

internal void links_draw(App *app, PlatformInput *input, Rect window)
{
	DrawList   *d     = &app->draw;
	FontSystem *fonts = &app->fonts;
	BgJob      *job   = &app->job;
	ScratchArena scratch = ScratchGet();
	u32 count  = job->count;
	u32 shown  = Min(count, 14u);
	f32 w      = Min(820.0f, rect_w(window) - 40.0f);
	f32 h      = 40.0f + (f32)shown * UI_ROW_H + 8.0f + UI_ROW_H + 4.0f;
	Rect box   = {window.x0 + (rect_w(window) - w) * 0.5f, window.y0 + rect_h(window) * 0.14f, 0, 0};
	box.x1 = box.x0 + w;
	box.y1 = box.y0 + h;
	draw_rect(d, window, 0x00000066u, 0);
	draw_shadow(d, box, 0x000000AAu, 0, 18);
	draw_rect(d, box, COLOR_TAB_ACTIVE, 0);
	draw_border(d, box, COLOR_FOCUS_EDGE, 0, 1);

	u32 checked = 0, found = 0;
	for(u32 i = 0; i < count; ++i) { if(job->proposals[i].checked) ++checked; if(job->proposals[i].link[0]) ++found; }
	f32 base = ui_baseline(app, FONT_SEMIBOLD, UI_FONT + 1, box.y0, 40);
	f32 tx   = box.x0 + 14 + draw_text(d, fonts, FONT_SEMIBOLD, UI_FONT + 1, box.x0 + 14, base, str8((char *)"Source links found"), COLOR_TEXT);
	draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, tx + 14, base, box.x1 - tx - 28, ui_format(scratch.arena, "%u of %u nodes  ·  %u files  ·  %s", found, count, job->files_scanned, job->label), COLOR_TEXT_DIM);

	// rows: [x] name   link   why. the list scrolls with the cursor and the wheel
	Rect list = {box.x0 + 4, box.y0 + 40, box.x1 - 4, box.y0 + 40 + (f32)shown * UI_ROW_H};
	s32  max_first = (s32)count - (s32)shown;
	if(ui_hovered(input, list) && input->scroll_y != 0.0f) app->links_first += input->scroll_y > 0 ? 2 : -2;
	else {
		if(app->links_cursor < app->links_first) app->links_first = app->links_cursor;
		if(app->links_cursor >= app->links_first + (s32)shown) app->links_first = app->links_cursor - (s32)shown + 1;
	}
	app->links_first = Clamp(app->links_first, 0, Max(max_first, 0));
	f32 name_w = rect_w(list) * 0.28f, link_w = rect_w(list) * 0.44f;
	for(u32 row = 0; row < shown; ++row) {
		s32           index = app->links_first + (s32)row;
		LinkProposal *p     = &job->proposals[index];
		Rect          r     = {list.x0, list.y0 + (f32)row * UI_ROW_H, list.x1 - 6, list.y0 + (f32)(row + 1) * UI_ROW_H};
		b32           cur   = index == app->links_cursor;
		b32           hov   = ui_hovered(input, r);
		if(cur) draw_rect(d, r, COLOR_SELECTED, 0);
		else if(hov) draw_rect(d, r, COLOR_HOVER, 0);
		if(cur) draw_rect(d, Rect{r.x0, r.y0, r.x0 + 2, r.y1}, COLOR_ACCENT, 0);
		f32 b = ui_baseline(app, FONT_MONO, UI_FONT, r.y0, UI_ROW_H);
		draw_text(d, fonts, FONT_MONO, UI_FONT, r.x0 + 10, b, str8((char *)(p->link[0] ? (p->checked ? "[x]" : "[ ]") : " - ")), p->checked ? COLOR_ACCENT : COLOR_TEXT_FAINT);
		f32 x = r.x0 + 46;
		draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT, x, b, name_w - 10, str8(p->name), p->link[0] ? COLOR_TEXT : COLOR_TEXT_DIM);
		x += name_w;
		if(p->link[0]) {
			draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, x, b, link_w - 10, str8(p->link), COLOR_TEXT);
			String8 why = p->alternatives ? ui_format(scratch.arena, "%s  (+%u more: e picks)", p->why, p->alternatives) : str8(p->why);
			draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, x + link_w, b, r.x1 - x - link_w - 8, why, p->alternatives ? COLOR_ACCENT : COLOR_TEXT_FAINT);
		} else {
			draw_text_fit(d, fonts, FONT_REGULAR, UI_FONT_SMALL, x, b, r.x1 - x - 8, str8((char *)"nothing found  (e: pick a file)"), COLOR_TEXT_FAINT);
		}
		if(hov && ButtonPressed(input->mouse[0]) && !app->overlay_opened) {
			app->links_cursor = index;
			if(p->link[0]) p->checked = !p->checked;
		}
	}
	if(max_first > 0) {
		f32 track = (f32)shown * UI_ROW_H, th = Max(track * (f32)shown / (f32)count, 14.0f);
		f32 ty    = list.y0 + (track - th) * ((f32)app->links_first / (f32)max_first);
		draw_rect(d, Rect{list.x1 - 3, ty, list.x1, ty + th}, COLOR_TRACK, 0);
	}

	Rect foot = {box.x0 + 1, box.y1 - UI_ROW_H - 3, box.x1 - 1, box.y1 - 1};
	draw_rect(d, foot, COLOR_PANEL, 0);
	draw_rect(d, Rect{foot.x0, foot.y0, foot.x1, foot.y0 + 1}, COLOR_PANEL_EDGE, 0);
	f32 fb = ui_baseline(app, FONT_MONO, UI_FONT_SMALL, foot.y0, rect_h(foot));
	draw_text(d, fonts, FONT_MONO, UI_FONT_SMALL, foot.x0 + 13, fb, ui_format(scratch.arena, "%u checked", checked), COLOR_TEXT_FAINT);
	String8 keys = str8((char *)"space / click  check    a  all    e  pick a file    enter  link    esc  cancel");
	f32     kw   = font_measure(fonts, FONT_MONO, UI_FONT_SMALL, keys);
	draw_text_fit(d, fonts, FONT_MONO, UI_FONT_SMALL, Max(foot.x1 - 13 - kw, foot.x0 + 120), fb, foot.x1 - 13 - Max(foot.x1 - 13 - kw, foot.x0 + 120), keys, COLOR_TEXT_DIM);
	scratch_end(&scratch);
}

//- the file dialog (Ctrl+o)
// NOTE: the desktop's own open dialog, through zenity (gtk) or kdialog (kde), in the background so
// the window keeps drawing. without either (or on windows / macos) the command bar's :open, which
// completes paths, like before

internal void command_prefill(App *app, const char *text);

internal void app_open_file_dialog(App *app)
{
#if PLATFORM_WINDOWS || PLATFORM_APPLE
	command_prefill(app, "open ");
#else
	if(repo_job_busy(app)) { command_prefill(app, "open "); return; }
	b32 zenity = app_on_path("zenity"), kdialog = !zenity && app_on_path("kdialog");
	if(!zenity && !kdialog) { command_prefill(app, "open "); return; }
	char dir[1024], q_dir[2200];
	if(app->diagram->file_path[0]) path_dirname(app->diagram->file_path, dir, sizeof(dir));
	else if(!getcwd(dir, sizeof(dir))) snprintf(dir, sizeof(dir), ".");
	char abs[1024];
	app_absolute_path(dir, abs, sizeof(abs));
	snprintf(dir, sizeof(dir), "%s/", abs);
	repo_quote(dir, q_dir, sizeof(q_dir));
	BgJob *job = &app->job;
	MemSetZero(job, sizeof(*job));
	job->kind = JOB_FILE_DIALOG;
	snprintf(job->label, sizeof(job->label), "the open dialog");
	if(zenity) snprintf(job->cmd, sizeof(job->cmd), "zenity --file-selection --title='Open a diagram' --filename=%s --file-filter='Diagrams | *.dit *.dit.txt *.mmd *.puml' --file-filter='All files | *' 2>/dev/null", q_dir);
	else       snprintf(job->cmd, sizeof(job->cmd), "kdialog --title 'Open a diagram' --getopenfilename %s 'Diagrams (*.dit *.dit.txt *.mmd *.puml)' 2>/dev/null", q_dir);
	repo_job_start(app);
#endif
}

internal void app_open_file_dialog_done(App *app, BgJob *job)
{
	// the chosen path is the last line printed; cancel exits 1 with nothing
	char *out = job->output;
	u32   len = (u32)strlen(out);
	while(len && (out[len - 1] == '\n' || out[len - 1] == '\r' || out[len - 1] == ' ')) out[--len] = 0;
	char *line = strrchr(out, '\n');
	line = line ? line + 1 : out;
	if(job->status == 0 && line[0]) app_open_file(app, line);
	else if(job->status != 0 && job->status != 1) command_prefill(app, "open "); // the dialog itself failed (1 = cancelled)
}
