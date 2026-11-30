#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

// NOTE: every tweakable lives in one plain struct, identical to mp3_player's settings architecture.
// the Settings views, inline editing, h/l stepping, clamping and persistence are all driven by
// one descriptor table (app_settings.cpp).

typedef enum UIColor {
	UI_COLOR_BG,
	UI_COLOR_PANEL,
	UI_COLOR_PANEL_EDGE,
	UI_COLOR_FOCUS_EDGE,
	UI_COLOR_TAB,
	UI_COLOR_TAB_ACTIVE,
	UI_COLOR_HEADER,
	UI_COLOR_HOVER,
	UI_COLOR_SELECTED,
	UI_COLOR_ZEBRA,
	UI_COLOR_TEXT,
	UI_COLOR_TEXT_DIM,
	UI_COLOR_TEXT_FAINT,
	UI_COLOR_ACCENT,
	UI_COLOR_TRACK,
	UI_COLOR_DROP,
	UI_COLOR_ON_ACCENT,
	UI_COLOR_MARKED,
	UI_COLOR_COUNT,
} UIColor;

typedef enum UIScheme {
	UI_SCHEME_MONO_DARK,
	UI_SCHEME_MONO_LIGHT,
	UI_SCHEME_AMBER,
	UI_SCHEME_PHOSPHOR,
	UI_SCHEME_GRUVBOX,
	UI_SCHEME_NORD,
	UI_SCHEME_SOLARIZED,
	UI_SCHEME_HIGH_CONTRAST,
	UI_SCHEME_CUSTOM,
	UI_SCHEME_COUNT,
} UIScheme;

typedef enum GridStyle {
	GRID_DOTS,
	GRID_LINES,
	GRID_OFF,
	GRID_STYLE_COUNT,
} GridStyle;

typedef enum PortVis {
	PORT_VIS_HOVER,
	PORT_VIS_ALWAYS,
	PORT_VIS_OFF,
	PORT_VIS_COUNT,
} PortVis;

typedef struct FontChoice FontChoice;
struct FontChoice {
	const char *name;
	const char *path;
};

#define UI_FONT_CHOICES 24

typedef struct Settings Settings;
struct Settings {
	//- appearance
	f32 zoom;
	u32 scheme;
	f32 text_gamma;
	u32 font_ui;
	u32 font_bold;
	u32 font_mono;
	f32 font_size;
	f32 font_size_small;
	u32 colors[UI_COLOR_COUNT];

	//- canvas
	u32 grid_style;      // GridStyle
	u32 grid_size;       // world units (16..64)
	b32 snap_to_grid;
	b32 show_minimap;
	b32 show_toolbar;
	b32 show_edge_labels;
	b32 show_shadows;
	b32 smart_guides;
	b32 floating_inspector;
	b32 auto_revert;
	b32 wheel_zooms;     // mouse wheel zooms (the old way), else it scrolls and ctrl+wheel zooms     // reload the open file when it changes on disk (no unsaved edits)
	u32 port_visibility; // PortVis
	u32 default_routing; // EdgeRouting (1..3)
	u32 focus_hops;      // 1 or 2

	//- layout
	f32 row_height;
	f32 tab_height;
	f32 column_height;
	f32 status_height;
	f32 gap;
	f32 tree_indent;
	b32 show_columns;
	b32 show_scrollbars;
	b32 zebra;

	//- behaviour
	f32 scroll_speed;
	u32 scroll_lines;
	u32 double_click_ms;
	f32 message_seconds;

	//- performance
	u32 fps_cap;
	b32 lod_enabled;
};

typedef enum SettingKind {
	SETTING_KIND_SECTION,
	SETTING_KIND_F32,
	SETTING_KIND_U32,
	SETTING_KIND_BOOL,
	SETTING_KIND_ENUM,
	SETTING_KIND_CHOICE,
	SETTING_KIND_COLOR,
	SETTING_KIND_FONT,
	SETTING_KIND_ACTION,
	SETTING_KIND_INFO,
} SettingKind;

typedef enum SettingAction {
	SETTING_ACTION_NONE,
	SETTING_ACTION_RESET_LAYOUT,
	SETTING_ACTION_RESET_SETTINGS,
	SETTING_ACTION_RESET_COLORS,
	SETTING_INFO_FRAME,
	SETTING_INFO_DIAGRAM,
	SETTING_INFO_DATA_DIR,
	SETTING_INFO_RELOADS,
} SettingAction;

typedef struct SettingDesc SettingDesc;
struct SettingDesc {
	u8           kind;
	const char  *name;
	u32          offset;
	f32          min, max, step;
	const char **names;
	const u32   *values;
	u32          count;
	u32          action;
	const char  *note;
};

global_variable Settings *ui_settings = 0;
global_variable Settings  ui_theme    = {};

internal void              settings_default(Settings *settings);
internal void              settings_apply_scheme(Settings *settings, u32 scheme);
internal void              settings_clamp(Settings *settings);
internal u32               settings_desc_count(void);
internal SettingDesc      *settings_desc(u32 index);
internal String8           settings_format(Arena *arena, Settings *settings, SettingDesc *desc);
internal void              settings_adjust(Settings *settings, SettingDesc *desc, s32 direction);
internal b32               settings_parse(Settings *settings, SettingDesc *desc, const char *text);
internal b32               settings_set(Settings *settings, const char *assignment);
internal String8           settings_serialize(Arena *arena, Settings *settings);
internal void              settings_deserialize(Settings *settings, String8 data);
internal const FontChoice *font_choice(u32 index);

#endif // APP_SETTINGS_H
