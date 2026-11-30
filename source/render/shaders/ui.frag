#version 450

layout(location = 0) in vec2 v_local;
layout(location = 1) in vec2 v_half;
layout(location = 2) in vec2 v_uv;
layout(location = 3) flat in vec4 v_params;
layout(location = 4) in vec4 v_color;

layout(set = 0, binding = 0) uniform sampler2D atlas;

layout(push_constant) uniform PushConstants {
	vec2  viewport;
	float text_gamma; // < 1 bolder, > 1 thinner (settings: text weight)
	float inv_atlas;
	float bg_lum;     // the clear color's brightness
	float pad0, pad1, pad2;
} pc;

layout(location = 0) out vec4 out_color;

#define KIND_RECT     0.0
#define KIND_GLYPH    1.0
#define KIND_TRIANGLE 2.0
#define KIND_CIRCLE   3.0
#define KIND_LINE     4.0
#define KIND_DIAMOND  5.0
#define KIND_ARROW    6.0
#define KIND_ELLIPSE  7.0
#define KIND_HEXAGON  8.0  // points left and right, params.x = how far the points stick out
#define KIND_PARALLEL 9.0  // parallelogram leaning right, params.x = the skew

float ndot(vec2 a, vec2 b) { return a.x * b.x - a.y * b.y; }

float sd_round_box(vec2 p, vec2 half_size, float radius)
{
	vec2 q = abs(p) - half_size + radius;
	return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

float sd_segment(vec2 p, vec2 a, vec2 b)
{
	vec2  pa = p - a;
	vec2  ba = b - a;
	float h  = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
	return length(pa - ba * h);
}

// NOTE: exact Euclidean SDF of a rhombus centered at origin with half-extents b
float sd_diamond(vec2 p, vec2 b)
{
	b = max(abs(b), vec2(1e-4));
	p = abs(p);
	float h = clamp(ndot(b - 2.0 * p, b) / max(dot(b, b), 1e-6), -1.0, 1.0);
	float d = length(p - 0.5 * b * vec2(1.0 - h, 1.0 + h));
	return d * sign(p.x * b.y + p.y * b.x - b.x * b.y);
}

// NOTE: distance to the line a->b, positive on the side away from the inside point
float sd_edge(vec2 p, vec2 a, vec2 b, vec2 inside)
{
	vec2  n = normalize(vec2(b.y - a.y, a.x - b.x));
	float s = sign(dot(inside - a, n));
	return -s * dot(p - a, n);
}

// right pointing triangle filling the rect, exact inside, close enough outside for aa
float sd_triangle(vec2 p, vec2 h)
{
	vec2 a = vec2(-h.x, -h.y);
	vec2 b = vec2(-h.x,  h.y);
	vec2 c = vec2( h.x, 0.0);
	vec2 m = (a + b + c) / 3.0;
	return max(max(sd_edge(p, a, b, m), sd_edge(p, b, c, m)), sd_edge(p, c, a, m));
}

// NOTE: close to the distance near the outline (what aa and borders need), from iq
float sd_ellipse_approx(vec2 p, vec2 h)
{
	h = max(abs(h), vec2(1e-3));
	float k0 = length(p / h);
	float k1 = length(p / (h * h));
	return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

// convex polygons as the max of their edge half planes: exact inside, slightly off outside corners
float sd_hexagon(vec2 p, vec2 h, float inset)
{
	inset = clamp(inset, 0.0, h.x);
	vec2 a = vec2(-h.x, 0.0), b = vec2(-h.x + inset, -h.y), c = vec2(h.x - inset, -h.y);
	vec2 d = vec2(h.x, 0.0),  e = vec2(h.x - inset, h.y),   f = vec2(-h.x + inset, h.y);
	vec2 m = vec2(0.0);
	float r = max(max(sd_edge(p, a, b, m), sd_edge(p, b, c, m)), max(sd_edge(p, c, d, m), sd_edge(p, d, e, m)));
	return max(r, max(sd_edge(p, e, f, m), sd_edge(p, f, a, m)));
}

float sd_parallelogram(vec2 p, vec2 h, float skew)
{
	skew = clamp(skew, 0.0, h.x * 1.8);
	vec2 a = vec2(-h.x + skew, -h.y), b = vec2(h.x, -h.y), c = vec2(h.x - skew, h.y), d = vec2(-h.x, h.y);
	vec2 m = vec2(0.0);
	return max(max(sd_edge(p, a, b, m), sd_edge(p, b, c, m)), max(sd_edge(p, c, d, m), sd_edge(p, d, a, m)));
}

void main()
{
	float kind = v_params.w;

	if(kind == KIND_GLYPH) {
		// NOTE: blending happens in srgb, which thins light text on a dark background and thickens dark
		// text on a light one. text lighter than the background takes the text weight setting (< 1 =
		// bolder), darker text the inverse
		float coverage = texture(atlas, v_uv).r;
		vec3  rgb      = v_color.rgb / max(v_color.a, 1e-4);
		float lum      = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
		float g        = max(pc.text_gamma, 0.05);
		coverage  = pow(coverage, lum >= pc.bg_lum ? g : 1.0 / g);
		out_color = v_color * coverage;
		return;
	}

	float softness = max(v_params.z, 0.5);

	if(kind == KIND_LINE) {
		vec2  pa   = v_local;
		vec2  ba   = v_half;
		float len2 = max(dot(ba, ba), 1e-6);
		float t    = clamp(dot(pa, ba) / len2, 0.0, 1.0);
		float d    = length(pa - ba * t) - v_params.x;
		float alpha = 1.0 - smoothstep(-softness, softness, d);
		if(v_params.y > 0.5) {
			float period     = v_params.y;
			float duty       = period * 0.58;
			float dist_along = t * sqrt(len2) - v_uv.x * period;
			float wrapped    = mod(dist_along + 0.5 * (period - duty), period) - 0.5 * period;
			float dash_d     = abs(wrapped) - 0.5 * duty;
			alpha *= 1.0 - smoothstep(-softness, softness, dash_d);
		}
		out_color = v_color * alpha;
		return;
	}

	if(kind == KIND_ARROW) {
		float style  = v_uv.x;
		float border = v_params.y;
		float alpha;
		if(style > 0.5 && style < 1.5) {
			// open chevron >
			float d1 = sd_segment(v_local, vec2(-v_half.x, -v_half.y), vec2(v_half.x, 0.0));
			float d2 = sd_segment(v_local, vec2(-v_half.x,  v_half.y), vec2(v_half.x, 0.0));
			float d  = min(d1, d2) - max(border * 0.5, 0.75);
			alpha    = 1.0 - smoothstep(-softness, softness, d);
		} else {
			float d = (style >= 1.5) ? sd_diamond(v_local, v_half) : sd_triangle(v_local, v_half);
			alpha   = 1.0 - smoothstep(-softness, softness, d);
			if(border > 0.0) {
				alpha *= smoothstep(-softness, softness, d + border);
			}
		}
		out_color = v_color * alpha;
		return;
	}

	float radius = min(v_params.x, min(abs(v_half.x), abs(v_half.y)));
	float border = v_params.y;

	float d;
	if(kind == KIND_TRIANGLE)     d = sd_triangle(v_local, v_half);
	else if(kind == KIND_CIRCLE)  d = length(v_local) - min(abs(v_half.x), abs(v_half.y));
	else if(kind == KIND_DIAMOND) d = sd_diamond(v_local, v_half);
	else if(kind == KIND_ELLIPSE) d = sd_ellipse_approx(v_local, abs(v_half));
	else if(kind == KIND_HEXAGON) d = sd_hexagon(v_local, abs(v_half), v_params.x);
	else if(kind == KIND_PARALLEL) d = sd_parallelogram(v_local, abs(v_half), v_params.x);
	else                          d = sd_round_box(v_local, abs(v_half), radius);

	float alpha = 1.0 - smoothstep(-softness, softness, d);
	if(border > 0.0) {
		alpha *= smoothstep(-softness, softness, d + border);
	}

	out_color = v_color * alpha;
}
