//- built in fonts
// NOTE: noto sans / noto sans mono (SIL OFL 1.1, data/fonts/OFL.txt), baked in so the app
// never depends on what the system has installed. system fonts still win when present.

EMBED_FILE(font_builtin_sans, "data/fonts/NotoSans-Regular.ttf");
EMBED_FILE(font_builtin_bold, "data/fonts/NotoSans-Bold.ttf");
EMBED_FILE(font_builtin_mono, "data/fonts/NotoSansMono-Regular.ttf");

internal String8 font_builtin(const char *path)
{
	if(!strcmp(path, "builtin:sans")) return EmbeddedString8(font_builtin_sans);
	if(!strcmp(path, "builtin:bold")) return EmbeddedString8(font_builtin_bold);
	if(!strcmp(path, "builtin:mono")) return EmbeddedString8(font_builtin_mono);
	return str8_zero();
}

//- font files

#if PLATFORM_WINDOWS
// NOTE: first one that exists wins. segoe ui, consolas and arial ship with every windows install.
global_variable const char *font_paths_regular[] = {
	"%WINDIR%/Fonts/segoeui.ttf",
	"%WINDIR%/Fonts/arial.ttf",
	"%WINDIR%/Fonts/tahoma.ttf",
};
global_variable const char *font_paths_semibold[] = {
	"%WINDIR%/Fonts/seguisb.ttf",
	"%WINDIR%/Fonts/segoeuib.ttf",
	"%WINDIR%/Fonts/arialbd.ttf",
};
global_variable const char *font_paths_mono[] = {
	"%WINDIR%/Fonts/CascadiaMono.ttf",
	"%WINDIR%/Fonts/consola.ttf",
	"%WINDIR%/Fonts/cour.ttf",
};
#elif PLATFORM_APPLE
// NOTE: first one that exists wins. SF Pro (a variable font, freetype takes its default
// instance), helvetica and menlo ship with every macos.
global_variable const char *font_paths_regular[] = {
	"/System/Library/Fonts/SFNS.ttf",
	"/System/Library/Fonts/Helvetica.ttc",
	"/System/Library/Fonts/Supplemental/Arial.ttf",
};
global_variable const char *font_paths_semibold[] = {
	"/System/Library/Fonts/Supplemental/Arial Bold.ttf",
	"/System/Library/Fonts/SFNS.ttf",
};
global_variable const char *font_paths_mono[] = {
	"/System/Library/Fonts/SFNSMono.ttf",
	"/System/Library/Fonts/Menlo.ttc",
	"/System/Library/Fonts/Monaco.ttf",
};
#else
// NOTE: first one that exists wins. noto is on basically every linux desktop.
global_variable const char *font_paths_regular[] = {
	"/usr/share/fonts/noto/NotoSans-Regular.ttf",
	"/usr/share/fonts/noto/NotoSans-Regular.otf",
	"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
	"/usr/share/fonts/TTF/DejaVuSans.ttf",
	"/usr/share/fonts/dejavu/DejaVuSans.ttf",
	"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
};
global_variable const char *font_paths_semibold[] = {
	"/usr/share/fonts/noto/NotoSans-SemiBold.ttf",
	"/usr/share/fonts/noto/NotoSans-Medium.ttf",
	"/usr/share/fonts/truetype/noto/NotoSans-SemiBold.ttf",
	"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
	"/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
	"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
};
global_variable const char *font_paths_mono[] = {
	"/usr/share/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf",
	"/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
	"/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
	"/usr/share/fonts/TTF/DejaVuSansMono.ttf",
	"/usr/share/fonts/dejavu/DejaVuSansMono.ttf",
	"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
};

#endif

// NOTE: windows font paths are written as %WINDIR%/Fonts/..., windows isn't always on C:
internal const char *font_resolve_path(const char *path, char *buffer, u32 size)
{
#if PLATFORM_WINDOWS
	const char *prefix = "%WINDIR%";
	u64         length = strlen(prefix);
	if(strncmp(path, prefix, length) == 0) {
		WCHAR wide[MAX_PATH];
		UINT  got = GetWindowsDirectoryW(wide, ArrayCount(wide));
		char  windir[MAX_PATH * 4];
		if(got == 0 || got >= ArrayCount(wide)) snprintf(windir, sizeof(windir), "C:/Windows");
		else win32_wide_to_utf8(wide, (s64)got, windir, sizeof(windir));
		snprintf(buffer, size, "%s%s", windir, path + length);
		return buffer;
	}
#endif
	return path;
}

internal b32 font_path_readable(const char *path)
{
	if(!strncmp(path, "builtin:", 8)) return font_builtin(path).size > 0;
	char buffer[1024];
	return access(font_resolve_path(path, buffer, sizeof(buffer)), R_OK) == 0;
}

internal String8 font_load_path(Arena *arena, const char *path)
{
	if(!strncmp(path, "builtin:", 8)) return font_builtin(path);
	char buffer[1024];
	return FileLoad(arena, str8((char *)font_resolve_path(path, buffer, sizeof(buffer))));
}

internal String8 font_load_first(Arena *arena, const char **paths, u32 count)
{
	for(u32 index = 0; index < count; ++index) {
		char    buffer[1024];
		String8 path = str8((char *)font_resolve_path(paths[index], buffer, sizeof(buffer)));
		if(FileExists(arena, path)) {
			String8 data = FileLoad(arena, path);
			if(data.size > 0) {
				return data;
			}
		}
	}
	return str8_zero();
}

//- hashing
// NOTE: fnv-1a, 64 bit. text is short (names), good enough and branch free

// NOTE: 8 bytes per step (fnv-1a was one byte per multiply, a 4 cycle dependency per byte)
internal u64 hash_bytes(const u8 *data, u64 size, u64 seed)
{
	u64 hash = (0x9E3779B97F4A7C15ull ^ seed) + size;
	u64 index = 0;
	for(; index + 8 <= size; index += 8) {
		u64 word = 0;
		MemCpy(&word, data + index, 8);
		hash = (hash ^ word) * 0xFF51AFD7ED558CCDull;
		hash ^= hash >> 32;
	}
	if(index < size) {
		u64 word = 0;
		MemCpy(&word, data + index, size - index);
		hash = (hash ^ word) * 0xC4CEB9FE1A85EC53ull;
	}
	hash ^= hash >> 29;
	hash *= 0xBF58476D1CE4E5B9ull;
	hash ^= hash >> 32;
	return hash ? hash : 1;
}

//- init

internal void font_reset_caches(FontSystem *fonts)
{
	MemSetZero(fonts->atlas, FONT_ATLAS_SIZE * FONT_ATLAS_SIZE);
	MemSetZero(fonts->glyphs, sizeof(GlyphEntry) * FONT_GLYPH_SLOTS);
	fonts->glyph_count = 0;
	fonts->shelf_x     = 1;
	fonts->shelf_y     = 1;
	fonts->shelf_h     = 0;
	fonts->dirty_y0    = 0;
	fonts->dirty_y1    = FONT_ATLAS_SIZE;
	++fonts->atlas_generation; // every run's cached placement is stale now
	++fonts->stats.atlas_resets;
}

internal void font_reset_runs(FontSystem *fonts)
{
	MemSetZero(fonts->runs, sizeof(ShapedRun) * FONT_RUN_SLOTS);
	fonts->run_count = 0;
	arena_clear(fonts->run_arena);
	++fonts->runs_generation; // every recent entry points at a cleared run now
	++fonts->stats.run_resets;
}

internal b32 font_init(Arena *arena, FontSystem *fonts)
{
	MemSetZero(fonts, sizeof(*fonts));
	if(FT_Init_FreeType(&fonts->library) != 0) {
		Log("freetype init failed");
		return false;
	}

	fonts->font_data[FONT_REGULAR]  = font_load_first(arena, font_paths_regular, ArrayCount(font_paths_regular));
	fonts->font_data[FONT_SEMIBOLD] = font_load_first(arena, font_paths_semibold, ArrayCount(font_paths_semibold));
	fonts->font_data[FONT_MONO]     = font_load_first(arena, font_paths_mono, ArrayCount(font_paths_mono));
	// NOTE: nothing installed (or not where we look): the built in faces
	if(fonts->font_data[FONT_REGULAR].size == 0)  fonts->font_data[FONT_REGULAR]  = font_builtin("builtin:sans");
	if(fonts->font_data[FONT_SEMIBOLD].size == 0) fonts->font_data[FONT_SEMIBOLD] = font_builtin("builtin:bold");
	if(fonts->font_data[FONT_MONO].size == 0)     fonts->font_data[FONT_MONO]     = font_builtin("builtin:mono");

	for(u32 kind = 0; kind < FONT_KIND_COUNT; ++kind) fonts->face_index[kind] = -1;
	fonts->buffer    = hb_buffer_create();
	fonts->atlas     = PushArrayAligned(arena, u8, FONT_ATLAS_SIZE * FONT_ATLAS_SIZE);
	fonts->glyphs    = PushArrayAligned(arena, GlyphEntry, FONT_GLYPH_SLOTS);
	fonts->runs      = PushArrayAligned(arena, ShapedRun, FONT_RUN_SLOTS);
	fonts->run_arena = ArenaCreate(MiB(8));
	fonts->recent    = PushArrayAligned(arena, RecentRun, FONT_RECENT_SLOTS);
	fonts->scale     = 1.0f;
	fonts->runs_generation  = 1; // zeroed entries (generation 0) never match
	fonts->atlas_generation = 1;
	for(u32 kind = 0; kind < FONT_KIND_COUNT; ++kind) fonts->last_face[kind] = FONT_NO_FACE;
	font_reset_caches(fonts);
	return true;
}

internal void font_drop_faces(FontSystem *fonts)
{
	if(fonts->face_count) ++fonts->stats.face_drops;
	for(u32 index = 0; index < fonts->face_count; ++index) {
		hb_font_destroy(fonts->faces[index].hb);
		FT_Done_Face(fonts->faces[index].face);
	}
	fonts->face_count = 0;
	for(u32 kind = 0; kind < FONT_KIND_COUNT; ++kind) fonts->last_face[kind] = FONT_NO_FACE;
	MemSetZero(fonts->face_by_px, sizeof(fonts->face_by_px));
	MemSetZero(fonts->reference_face, sizeof(fonts->reference_face));
	font_reset_caches(fonts);
	font_reset_runs(fonts);
}

internal void font_set_scale(FontSystem *fonts, f32 scale)
{
	if(scale == fonts->scale) {
		return;
	}
	// NOTE: every physical size changes, drop all faces and caches
	fonts->scale = scale;
	font_drop_faces(fonts);
}

// NOTE: swap the font file behind a kind. a no-op unless it actually changed, so the ui can call
// it every frame with whatever the settings say.
internal void font_set_data(FontSystem *fonts, FontKind kind, String8 data)
{
	if(data.size == 0 || data.data == fonts->font_data[kind].data) {
		return;
	}
	fonts->font_data[kind]  = data;
	fonts->face_index[kind] = -1;
	font_drop_faces(fonts);
}

// NOTE: a .ttc collection holds many faces (iosevka: 100+, the first one is "Thin"). pick the
// one whose style is plain "Regular", once per file, not once per size.
internal s32 font_pick_face(FontSystem *fonts, String8 data)
{
	FT_Face face = NULL;
	if(FT_New_Memory_Face(fonts->library, data.data, (FT_Long)data.size, -1, &face) != 0) {
		return 0;
	}
	FT_Long count = face->num_faces;
	FT_Done_Face(face);
	for(FT_Long index = 0; index < count; ++index) {
		if(FT_New_Memory_Face(fonts->library, data.data, (FT_Long)data.size, index, &face) != 0) continue;
		b32 regular = face->style_name && strcmp(face->style_name, "Regular") == 0;
		FT_Done_Face(face);
		if(regular) return (s32)index;
	}
	return 0;
}

internal u32 font_face_lookup(FontSystem *fonts, FontKind kind, f32 size);
internal u32 font_face(FontSystem *fonts, FontKind kind, f32 size)
{
	if(fonts->last_face[kind] != FONT_NO_FACE && fonts->last_size[kind] == size) {
		return fonts->last_face[kind];
	}
	u32 face = font_face_lookup(fonts, kind, size);
	fonts->last_size[kind] = size;
	fonts->last_face[kind] = face;
	return face;
}

internal u32 font_face_create(FontSystem *fonts, FontKind kind, u32 px, b32 reference);

// NOTE: the face for a physical pixel size (hinted, drawn). small sizes are a table lookup
internal u32 font_face_px(FontSystem *fonts, FontKind kind, u32 px)
{
	px = Max(px, 1u);
	if(px < FONT_PX_TABLE && fonts->face_by_px[kind][px]) return fonts->face_by_px[kind][px] - 1u;
	for(u32 index = 0; index < fonts->face_count; ++index) {
		if(fonts->faces[index].kind == kind && fonts->faces[index].px == px && !fonts->faces[index].reference) {
			if(px < FONT_PX_TABLE) fonts->face_by_px[kind][px] = (u16)(index + 1);
			return index;
		}
	}
	u32 face = font_face_create(fonts, kind, px, false);
	if(px < FONT_PX_TABLE) fonts->face_by_px[kind][px] = (u16)(face + 1);
	return face;
}

internal u32 font_face_reference(FontSystem *fonts, FontKind kind)
{
	if(fonts->reference_face[kind]) return fonts->reference_face[kind] - 1u;
	u32 face = font_face_create(fonts, kind, FONT_REF_PX, true);
	fonts->reference_face[kind] = (u16)(face + 1);
	return face;
}

internal u32 font_face_lookup(FontSystem *fonts, FontKind kind, f32 size)
{
	return font_face_px(fonts, kind, (u32)(size * fonts->scale + 0.5f));
}

internal u32 font_face_create(FontSystem *fonts, FontKind kind, u32 px, b32 reference)
{

	if(fonts->face_count >= FONT_MAX_FACES) {
		// NOTE: font sizes are user settings now, so faces can pile up while someone drags a size
		// around. start over: drop every face and both caches, they refill on demand.
		font_drop_faces(fonts);
	}

	u64       t0   = time_now_ns();
	FontFace *face = &fonts->faces[fonts->face_count];
	String8   data = fonts->font_data[kind];
	if(fonts->face_index[kind] < 0) {
		fonts->face_index[kind] = font_pick_face(fonts, data);
	}
	if(FT_New_Memory_Face(fonts->library, data.data, (FT_Long)data.size, fonts->face_index[kind], &face->face) != 0) {
		return 0;
	}
	FT_Set_Pixel_Sizes(face->face, 0, px);
	face->hb          = hb_ft_font_create_referenced(face->face);
	// NOTE: shaping is unhinted everywhere: advances are the design's (fractional), and glyphs land on
	// them to a quarter pixel. the bitmaps are still light hinted (vertical only, crisp baselines)
	hb_ft_font_set_load_flags(face->hb, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING);
	face->kind        = kind;
	face->px          = px;
	face->reference   = reference;
	face->ascent      = (f32)face->face->size->metrics.ascender / 64.0f;
	face->descent     = (f32)-face->face->size->metrics.descender / 64.0f;
	face->line_height = (f32)face->face->size->metrics.height / 64.0f;
	++fonts->stats.faces_created;
	fonts->stats.ns_faces += time_now_ns() - t0;
	return fonts->face_count++;
}

//- glyph atlas

// NOTE: sub = which quarter pixel the glyph is rendered shifted right by (0-3), for text positioned
// between pixels: the canvas places glyphs at exact advances and picks the nearest quarter
internal GlyphEntry *font_glyph_sub(FontSystem *fonts, u32 face_index, u32 glyph, u32 sub);
internal GlyphEntry *font_glyph(FontSystem *fonts, u32 face_index, u32 glyph)
{
	return font_glyph_sub(fonts, face_index, glyph, 0);
}

internal GlyphEntry *font_glyph_sub(FontSystem *fonts, u32 face_index, u32 glyph, u32 sub)
{
	u32 key  = ((face_index << 22) | ((sub & 3) << 20) | (glyph & 0xFFFFF)) + 1;
	u32 slot = (key * 2654435761u) & (FONT_GLYPH_SLOTS - 1);

	for(;;) {
		GlyphEntry *entry = &fonts->glyphs[slot];
		if(entry->key == key) {
			return entry;
		}
		if(entry->key == 0) {
			break;
		}
		slot = (slot + 1) & (FONT_GLYPH_SLOTS - 1);
	}

	if(fonts->glyph_count >= FONT_GLYPH_SLOTS * 3 / 4) {
		font_reset_caches(fonts);
		return font_glyph_sub(fonts, face_index, glyph, sub);
	}

	//- rasterize
	u64       t0   = time_now_ns();
	FontFace *face = &fonts->faces[face_index];
	if(FT_Load_Glyph(face->face, glyph, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) != 0) return NULL;
	// light hinting only snaps vertically, so a horizontal shift of the outline keeps the hinting
	if(sub && face->face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) FT_Outline_Translate(&face->face->glyph->outline, (FT_Pos)(sub & 3) * 16, 0);
	if(FT_Render_Glyph(face->face->glyph, FT_RENDER_MODE_LIGHT) != 0) return NULL;
	FT_GlyphSlot slot_data = face->face->glyph;
	FT_Bitmap   *bitmap    = &slot_data->bitmap;
	u32          w         = Min(bitmap->width, 255u);
	u32          h         = Min(bitmap->rows, 255u);

	//- pack, 1px gutter so bilinear never bleeds a neighbour in
	if(fonts->shelf_x + w + 1 > FONT_ATLAS_SIZE) {
		fonts->shelf_x = 1;
		fonts->shelf_y += fonts->shelf_h + 1;
		fonts->shelf_h = 0;
	}
	if(fonts->shelf_y + h + 1 > FONT_ATLAS_SIZE) {
		font_reset_caches(fonts);
		return font_glyph_sub(fonts, face_index, glyph, sub);
	}

	u32 x = fonts->shelf_x;
	u32 y = fonts->shelf_y;
	for(u32 row = 0; row < h; ++row) {
		MemCpy(fonts->atlas + (u64)(y + row) * FONT_ATLAS_SIZE + x, bitmap->buffer + (s64)row * bitmap->pitch, w);
	}
	fonts->shelf_x += w + 1;
	fonts->shelf_h  = Max(fonts->shelf_h, h);

	if(fonts->dirty_y0 >= fonts->dirty_y1) {
		fonts->dirty_y0 = (s32)y;
		fonts->dirty_y1 = (s32)(y + h);
	} else {
		fonts->dirty_y0 = Min(fonts->dirty_y0, (s32)y);
		fonts->dirty_y1 = Max(fonts->dirty_y1, (s32)(y + h));
	}

	GlyphEntry *entry = &fonts->glyphs[slot];
	entry->key        = key;
	entry->x          = (u16)x;
	entry->y          = (u16)y;
	entry->w          = (u8)w;
	entry->h          = (u8)h;
	entry->bearing_x  = (s16)slot_data->bitmap_left;
	entry->bearing_y  = (s16)slot_data->bitmap_top;
	++fonts->glyph_count;
	++fonts->stats.glyphs_rasterized;
	fonts->stats.ns_raster += time_now_ns() - t0;
	return entry;
}

//- shaping

internal ShapedRun *font_shape_slow(FontSystem *fonts, u32 face_index, String8 text);
internal ShapedRun *font_shape(FontSystem *fonts, u32 face_index, String8 text)
{
	u64        key    = ((u64)(uintptr_t)text.data >> 3) ^ ((u64)text.size << 40) ^ ((u64)face_index << 56);
	RecentRun *recent = &fonts->recent[(u32)((key * 0x9E3779B97F4A7C15ull) >> 54) & (FONT_RECENT_SLOTS - 1)];
	if(recent->generation == fonts->runs_generation && recent->text == text.data && recent->size == text.size &&
	   recent->face == face_index && memcmp(recent->run->text, text.data, text.size) == 0) {
		return recent->run;
	}
	ShapedRun *run = font_shape_slow(fonts, face_index, text);
	// NOTE: shaping can clear the run table (bumping the generation), so record after
	recent->text       = text.data;
	recent->size       = (u32)text.size;
	recent->face       = face_index;
	recent->run        = run;
	recent->generation = fonts->runs_generation;
	return run;
}

internal ShapedRun *font_shape_slow(FontSystem *fonts, u32 face_index, String8 text)
{
	u64 hash = hash_bytes(text.data, text.size, face_index * 0x9E3779B97F4A7C15ull);
	u32 slot = (u32)hash & (FONT_RUN_SLOTS - 1);

	for(;;) {
		ShapedRun *run = &fonts->runs[slot];
		if(run->hash == hash && run->face == face_index && run->text_size == text.size &&
		   memcmp(run->text, text.data, text.size) == 0) {
			return run;
		}
		if(run->hash == 0) {
			break;
		}
		slot = (slot + 1) & (FONT_RUN_SLOTS - 1);
	}

	if(fonts->run_count >= FONT_RUN_SLOTS / 2 || arena_position(fonts->run_arena) > MiB(6)) {
		font_reset_runs(fonts);
		return font_shape_slow(fonts, face_index, text);
	}

	u64       t0   = time_now_ns();
	FontFace *face = &fonts->faces[face_index];
	hb_buffer_clear_contents(fonts->buffer);
	hb_buffer_add_utf8(fonts->buffer, (const char *)text.data, (int)text.size, 0, (int)text.size);
	hb_buffer_guess_segment_properties(fonts->buffer);
	hb_shape(face->hb, fonts->buffer, NULL, 0);

	u32                  count     = 0;
	hb_glyph_info_t     *infos     = hb_buffer_get_glyph_infos(fonts->buffer, &count);
	hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(fonts->buffer, &count);

	ShapedRun *run   = &fonts->runs[slot];
	run->hash        = hash;
	run->face        = face_index;
	run->glyph_count = count;
	run->text_size   = (u32)text.size;
	run->text        = PushArray(fonts->run_arena, u8, Max(text.size, 1ull));
	MemCpy(run->text, text.data, text.size);
	run->glyphs = PushArray(fonts->run_arena, ShapedGlyph, Max(count, 1u));
	run->placed = PushArray(fonts->run_arena, RunGlyph, Max(count, 1u));
	run->atlas_generation = 0; // placed on first draw

	f32 pen = 0.0f;
	for(u32 index = 0; index < count; ++index) {
		ShapedGlyph *out = &run->glyphs[index];
		out->glyph       = infos[index].codepoint;
		out->face        = face_index;
		out->x           = pen + (f32)positions[index].x_offset / 64.0f;
		out->y           = -(f32)positions[index].y_offset / 64.0f;
		pen += (f32)positions[index].x_advance / 64.0f;
	}
	run->width = pen;
	++fonts->run_count;
	++fonts->stats.runs_shaped;
	fonts->stats.ns_shape += time_now_ns() - t0;
	return run;
}

//- public

internal f32 font_measure(FontSystem *fonts, FontKind kind, f32 size, String8 text)
{
	u32        face = font_face(fonts, kind, size);
	ShapedRun *run  = font_shape(fonts, face, text);
	return run->width / fonts->scale;
}

internal f32 font_line_height(FontSystem *fonts, FontKind kind, f32 size)
{
	return fonts->faces[font_face(fonts, kind, size)].line_height / fonts->scale;
}

internal f32 font_ascent(FontSystem *fonts, FontKind kind, f32 size)
{
	return fonts->faces[font_face(fonts, kind, size)].ascent / fonts->scale;
}

// NOTE: a pen position split into the whole pixel and the quarter pixel (0-3) the bitmap is shifted by
internal u32 font_subpixel(f32 x, f32 *whole)
{
	f32 w   = floorf(x);
	u32 sub = (u32)floorf((x - w) * 4.0f + 0.5f);
	if(sub == 4) { sub = 0; w += 1.0f; }
	*whole = w;
	return sub;
}

internal void draw_run(DrawList *list, FontSystem *fonts, u32 face, ShapedRun *run, u32 glyph_count, f32 x, f32 baseline, u32 color)
{
	// NOTE: snap the origin to the physical grid. the glyphs inside keep their fractional advances to
	// a quarter pixel (pre-shifted bitmaps), which only depends on the run: cached with the placement
	f32 ox    = floorf(x * fonts->scale + 0.5f);
	f32 oy    = floorf(baseline * fonts->scale + 0.5f);

	// NOTE: place the whole run once per atlas generation. rasterizing can fill the atlas and
	// reset it halfway through, then the earlier placements are stale: go again (rare, bounded:
	// one run always fits an empty atlas).
	for(u32 attempt = 0; run->atlas_generation != fonts->atlas_generation && attempt < 3; ++attempt) {
		u32 generation = fonts->atlas_generation;
		for(u32 index = 0; index < run->glyph_count; ++index) {
			f32         whole = 0.0f;
			u32         sub   = font_subpixel(run->glyphs[index].x, &whole);
			GlyphEntry *glyph = font_glyph_sub(fonts, run->glyphs[index].face, run->glyphs[index].glyph, sub);
			RunGlyph   *place = &run->placed[index];
			if(glyph) {
				*place = RunGlyph{glyph->x, glyph->y, glyph->w, glyph->h, glyph->bearing_x, glyph->bearing_y};
			} else {
				*place = RunGlyph{};
			}
		}
		if(fonts->atlas_generation == generation) run->atlas_generation = generation;
	}

	for(u32 index = 0; index < glyph_count; ++index) {
		ShapedGlyph *shaped = &run->glyphs[index];
		RunGlyph    *glyph  = &run->placed[index];
		if(glyph->w == 0 || glyph->h == 0) {
			continue;
		}
		f32 whole = 0.0f;
		font_subpixel(shaped->x, &whole);
		f32 x0 = ox + whole + glyph->bearing_x;
		f32 y0 = floorf(oy + shaped->y + 0.5f) - glyph->bearing_y;
		draw_glyph_physical(list, x0, y0, x0 + glyph->w, y0 + glyph->h, glyph->x, glyph->y, color);
	}
}

internal f32 draw_text(DrawList *list, FontSystem *fonts, FontKind kind, f32 size, f32 x, f32 baseline, String8 text, u32 color)
{
	if(text.size == 0) {
		return 0.0f;
	}
	u32        face = font_face(fonts, kind, size);
	ShapedRun *run  = font_shape(fonts, face, text);
	draw_run(list, fonts, face, run, run->glyph_count, x, baseline, color);
	return run->width / fonts->scale;
}

internal f32 draw_text_fit(DrawList *list, FontSystem *fonts, FontKind kind, f32 size, f32 x, f32 baseline, f32 max_width, String8 text, u32 color)
{
	if(text.size == 0) {
		return 0.0f;
	}
	u32        face  = font_face(fonts, kind, size);
	ShapedRun *run   = font_shape(fonts, face, text);
	f32        limit = max_width * fonts->scale;

	if(run->width <= limit) {
		draw_run(list, fonts, face, run, run->glyph_count, x, baseline, color);
		return run->width / fonts->scale;
	}

	ShapedRun *dots      = font_shape(fonts, face, str8("…"));
	f32        available = limit - dots->width;
	u32        keep      = 0;
	while(keep < run->glyph_count && run->glyphs[keep].x < available) {
		++keep;
	}
	keep = (keep > 0) ? keep - 1 : 0;

	draw_run(list, fonts, face, run, keep, x, baseline, color);
	f32 cut = (keep < run->glyph_count) ? run->glyphs[keep].x : run->width;
	draw_run(list, fonts, face, dots, dots->glyph_count, x + cut / fonts->scale, baseline, color);
	return (cut + dots->width) / fonts->scale;
}

//- scaled text (canvas)

// NOTE: the rasterized sizes canvas text is drawn from: every pixel up to 24 (small text keeps its
// hinting, the nearest one is drawn 1:1), then steps of ~19% up to 128. above that, upscaled
global_variable const u16 font_ladder[] = {
	4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
	28, 34, 40, 48, 57, 68, 81, 96, 114, 128,
};

internal u32 font_ladder_px(f32 target)
{
	// up to 24: the nearest whole pixel, drawn 1:1 (a mismatch of at most ~4%, either way)
	if(target < 24.5f) return (u32)Max(floorf(target + 0.5f), 4.0f);
	for(u32 i = 0; i < ArrayCount(font_ladder); ++i) if((f32)font_ladder[i] >= target - 0.02f) return font_ladder[i];
	return font_ladder[ArrayCount(font_ladder) - 1];
}

internal f32 font_measure_scaled(FontSystem *fonts, FontKind kind, f32 size, String8 text)
{
	if(text.size == 0) return 0.0f;
	u32        face = font_face_reference(fonts, kind);
	ShapedRun *run  = font_shape(fonts, face, text);
	return run->width * (size / (f32)FONT_REF_PX);
}

internal f32 font_line_height_scaled(FontSystem *fonts, FontKind kind, f32 size)
{
	return fonts->faces[font_face_reference(fonts, kind)].line_height * (size / (f32)FONT_REF_PX);
}

internal f32 font_ascent_scaled(FontSystem *fonts, FontKind kind, f32 size)
{
	return fonts->faces[font_face_reference(fonts, kind)].ascent * (size / (f32)FONT_REF_PX);
}

// NOTE: the reference face and the ladder rung for a size. creating a face can drop them all when
// the table is full, so both are looked up before shaping, again if a drop happened in between
internal void font_scaled_faces(FontSystem *fonts, FontKind kind, f32 size, u32 *reference, u32 *rung_face)
{
	for(u32 attempt = 0; attempt < 2; ++attempt) {
		u64 drops  = fonts->stats.face_drops;
		*reference = font_face_reference(fonts, kind);
		*rung_face = font_face_px(fonts, kind, font_ladder_px(size * fonts->scale));
		if(drops == fonts->stats.face_drops) return;
	}
}

// NOTE: the first count glyphs of a reference run at (x, baseline), logical, bitmaps from face
internal void draw_run_scaled(DrawList *list, FontSystem *fonts, u32 face, f32 size, ShapedRun *run, u32 count, f32 x, f32 baseline, u32 color)
{
	f32 target = size * fonts->scale; // physical pixel size
	if(target < 1.5f) return;         // a smudge either way
	u32 rung   = fonts->faces[face].px;
	f32 k      = target / (f32)FONT_REF_PX; // reference pixels -> physical
	f32 s      = target / (f32)rung;        // rung bitmap -> physical
	// NOTE: a rung within 5% (always the case up to 24 px, where the ladder has every size) draws its
	// hinted bitmaps 1:1 on the pixel grid, crisp like ui text. the pen still follows the exact
	// advances, so widths stay proportional to the zoom. bigger text is scaled, where softness hides
	// while the camera moves, everything is fractional and filtered: text glides with its box. a frame
	// after it stops, it settles back on the pixel grid. widths are the same either way
	b32 exact  = !fonts->moving && fabsf(s - 1.0f) <= 0.05f;
	f32 ox     = x * fonts->scale;
	f32 oy     = baseline * fonts->scale;
	if(exact) oy = floorf(oy + 0.5f);
	// NOTE: if the atlas fills up and is cleared halfway, what was already queued shows stale pixels
	// for one frame. the entry font_glyph returns is always fresh
	for(u32 index = 0; index < count; ++index) {
		ShapedGlyph *shaped = &run->glyphs[index];
		f32          px     = ox + shaped->x * k;
		f32          py     = oy + shaped->y * k;
		// NOTE: 1:1 glyphs keep their exact pen position to a quarter pixel (a pre-shifted bitmap), so
		// the spacing is even even where the advances don't land on whole pixels
		f32          whole  = 0.0f;
		u32          sub    = font_subpixel(px, &whole);
		if(!exact) sub = 0;
		GlyphEntry  *glyph  = font_glyph_sub(fonts, face, shaped->glyph, sub);
		if(!glyph || glyph->w == 0 || glyph->h == 0) continue;
		if(exact) {
			f32 x0 = whole + glyph->bearing_x;
			f32 y0 = floorf(py + 0.5f) - glyph->bearing_y;
			draw_glyph_scaled(list, x0, y0, x0 + glyph->w, y0 + glyph->h, glyph->x, glyph->y, glyph->w, glyph->h, color);
		} else {
			f32 x0 = px + (f32)glyph->bearing_x * s;
			f32 y0 = py - (f32)glyph->bearing_y * s;
			draw_glyph_scaled(list, x0, y0, x0 + (f32)glyph->w * s, y0 + (f32)glyph->h * s, glyph->x, glyph->y, glyph->w, glyph->h, color);
		}
	}
}

internal f32 draw_text_scaled(DrawList *list, FontSystem *fonts, FontKind kind, f32 size, f32 x, f32 baseline, String8 text, u32 color)
{
	if(text.size == 0) return 0.0f;
	u32 reference = 0, face = 0;
	font_scaled_faces(fonts, kind, size, &reference, &face);
	ShapedRun *run = font_shape(fonts, reference, text);
	draw_run_scaled(list, fonts, face, size, run, run->glyph_count, x, baseline, color);
	return run->width * (size / (f32)FONT_REF_PX);
}

internal f32 draw_text_fit_scaled(DrawList *list, FontSystem *fonts, FontKind kind, f32 size, f32 x, f32 baseline, f32 max_width, String8 text, u32 color)
{
	if(text.size == 0 || size <= 0.0f) return 0.0f;
	u32 reference = 0, face = 0;
	font_scaled_faces(fonts, kind, size, &reference, &face);
	ShapedRun *run   = font_shape(fonts, reference, text);
	f32        k     = size / (f32)FONT_REF_PX; // reference pixels -> logical
	f32        limit = max_width / k;
	if(run->width <= limit) {
		draw_run_scaled(list, fonts, face, size, run, run->glyph_count, x, baseline, color);
		return run->width * k;
	}
	ShapedRun *dots      = font_shape(fonts, reference, str8("…"));
	f32        available = limit - dots->width;
	u32        keep      = 0;
	while(keep < run->glyph_count && run->glyphs[keep].x < available) ++keep;
	keep = (keep > 0) ? keep - 1 : 0;
	draw_run_scaled(list, fonts, face, size, run, keep, x, baseline, color);
	f32 cut = (keep < run->glyph_count) ? run->glyphs[keep].x : run->width;
	draw_run_scaled(list, fonts, face, size, dots, dots->glyph_count, x + cut * k, baseline, color);
	return (cut + dots->width) * k;
}
