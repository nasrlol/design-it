#version 450

// NOTE: one instance = one quad. no vertex buffer for the corners, they come from
// gl_VertexIndex (triangle strip, 4 vertices). everything is in physical pixels.

layout(location = 0) in vec4  in_rect;    // x0 y0 x1 y1 (or segment/arrow endpoints)
layout(location = 1) in uvec2 in_data;    // packed per kind, see DrawInstance in render_draw.h
layout(location = 2) in uvec2 in_colors;  // top, bottom (rgba8, r in the low byte)

layout(push_constant) uniform PushConstants {
	vec2  viewport;
	float text_gamma;
	float inv_atlas;  // 1 / atlas size in pixels
	float bg_lum;     // the clear color's brightness
	float pad0, pad1, pad2;
} pc;

layout(location = 0) out vec2 v_local;  // shape-local position
layout(location = 1) out vec2 v_half;   // half size (or segment vector AB for KIND_LINE)
layout(location = 2) out vec2 v_uv;     // atlas uv, or extra per-kind scalar (dash phase / arrow style)
layout(location = 3) flat out vec4 v_params;
layout(location = 4) out vec4 v_color;  // premultiplied

void main()
{
	vec2 corner = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1));

	// NOTE: unpack. kind is the top byte of data.y for every kind
	float kind = float(in_data.y >> 24);
	vec4  params;
	vec4  uv;
	vec2  pos;

	if(kind == 1.0) {
		// GLYPH
		vec2 at   = vec2(float(in_data.x & 0xFFFFu), float(in_data.x >> 16));
		vec2 size = vec2(float(in_data.y & 0xFFFu), float((in_data.y >> 12) & 0xFFFu));
		uv        = vec4(at, at + size) * pc.inv_atlas;
		params    = vec4(0.0, 0.0, 0.0, kind);
		vec2 p0   = min(in_rect.xy, in_rect.zw);
		vec2 p1   = max(in_rect.xy, in_rect.zw);
		pos       = mix(p0, p1, corner);
		v_local   = vec2(0.0);
		v_half    = vec2(0.0);
		v_uv      = mix(uv.xy, uv.zw, corner);
	} else if(kind == 4.0) {
		// LINE: rect = (A.x, A.y, B.x, B.y), data.x = f16(half_thick) | f16(dash_period)<<16,
		//       data.y = f16(softness) | dash_phase_u8<<16 | 4<<24
		vec2  thick_dash = unpackHalf2x16(in_data.x);
		float softness   = unpackHalf2x16(in_data.y & 0xFFFFu).x;
		float phase      = float((in_data.y >> 16) & 0xFFu) / 255.0;
		params           = vec4(thick_dash.x, thick_dash.y, softness, kind);
		float pad        = thick_dash.x + softness + 1.5;
		vec2  p0         = min(in_rect.xy, in_rect.zw) - pad;
		vec2  p1         = max(in_rect.xy, in_rect.zw) + pad;
		pos              = mix(p0, p1, corner);
		v_local          = pos - in_rect.xy;
		v_half           = in_rect.zw - in_rect.xy;
		v_uv             = vec2(phase, 0.0);
	} else if(kind == 6.0) {
		// ARROW: rect = (tail.x, tail.y, tip.x, tip.y), data.x = f16(half_width) | f16(border)<<16,
		//        data.y = f16(softness) | style_u8<<16 | 6<<24
		vec2  hw_border = unpackHalf2x16(in_data.x);
		float softness  = unpackHalf2x16(in_data.y & 0xFFFFu).x;
		float style     = float((in_data.y >> 16) & 0xFFu);
		params          = vec4(hw_border.x, hw_border.y, softness, kind);
		vec2  tail      = in_rect.xy;
		vec2  tip       = in_rect.zw;
		vec2  dir       = tip - tail;
		float len       = max(length(dir), 1e-4);
		vec2  fwd       = dir / len;
		vec2  side      = vec2(-fwd.y, fwd.x);
		float pad       = hw_border.x + hw_border.y + softness + 2.0;
		vec2  p0        = min(tail, tip) - pad;
		vec2  p1        = max(tail, tip) + pad;
		pos             = mix(p0, p1, corner);
		vec2  rel       = pos - 0.5 * (tail + tip);
		v_local         = vec2(dot(rel, fwd), dot(rel, side));
		v_half          = vec2(len * 0.5, hw_border.x);
		v_uv            = vec2(style, 0.0);
	} else {
		// RECT (0), TRIANGLE (2), CIRCLE (3), DIAMOND (5), ELLIPSE (7), HEXAGON (8), PARALLELOGRAM (9)
		vec2  radius_border = unpackHalf2x16(in_data.x);
		float softness      = unpackHalf2x16(in_data.y & 0xFFFFu).x;
		params              = vec4(radius_border, softness, kind);
		float pad           = params.z + 1.0;
		vec2  p0            = min(in_rect.xy, in_rect.zw) - pad;
		vec2  p1            = max(in_rect.xy, in_rect.zw) + pad;
		pos                 = mix(p0, p1, corner);
		vec2  center        = (in_rect.xy + in_rect.zw) * 0.5;
		v_local             = pos - center;
		v_half              = (in_rect.zw - in_rect.xy) * 0.5;
		v_uv                = vec2(0.0);
	}

	v_params = params;

	vec2  bp0   = min(in_rect.xy, in_rect.zw);
	vec2  bp1   = max(in_rect.xy, in_rect.zw);
	float t     = clamp((pos.y - bp0.y) / max(bp1.y - bp0.y, 1.0), 0.0, 1.0);
	vec4  color = mix(unpackUnorm4x8(in_colors.x), unpackUnorm4x8(in_colors.y), t);
	v_color     = vec4(color.rgb * color.a, color.a);

	gl_Position = vec4(pos / pc.viewport * 2.0 - 1.0, 0.0, 1.0);
}
