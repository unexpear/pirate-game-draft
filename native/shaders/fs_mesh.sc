$input v_normal, v_wpos, v_uv, v_color, v_surface, v_local

// Lit-mesh fragment shader: a warm sun gated by the shadow map, plus a
// hemispheric sky/ground ambient, tinted by v_color, with a procedural surface
// texture (v_surface): plank courses for timber, block courses for stone/masonry.
// Keeps the flat-shaded look but breaks up the solid colours.
#include <bgfx_shader.sh>

uniform vec4 u_lightDir; // xyz = direction to the sun
uniform vec4 u_camPos;   // xyz = eye position (for distance fog)
uniform vec4 u_fog;      // xyz = horizon fog colour, w = fog far distance

#include "shadow_filter.sh"

// Soft highlight shoulder: everything below 0.82 is left exactly as-is (so sky,
// fog and shade match), and brighter values roll smoothly toward 1 instead of
// clipping sunlit whitewash to a flat, detail-less white.
vec3 shoulder(vec3 c) {
	vec3 over = max(c - vec3_splat(0.82), vec3_splat(0.0));
	return min(c, vec3_splat(0.82)) + vec3_splat(0.18) * (vec3_splat(1.0) - exp(-over / 0.18));
}

float hash21(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = hash21(i), b = hash21(i + vec2(1.0, 0.0));
	float c = hash21(i + vec2(0.0, 1.0)), d = hash21(i + vec2(1.0, 1.0));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main()
{
	vec3 N = normalize(v_normal);
	vec3 L = normalize(u_lightDir.xyz);
	float ndl = max(dot(N, L), 0.0);
	vec3 base = v_color.xyz;

	if (v_surface.x > 0.5 && v_surface.x < 2.5)
	{
		// Courses run horizontally on walls/hull; on near-flat faces (decks,
		// roofs, ground) they run along world X instead so they still read.
		float up = abs(N.y);
		float coord = mix(v_local.y, v_local.x, step(0.6, up));
		float plankH = (v_surface.x > 1.5) ? 1.6 : 0.85; // stone courses taller than planks
		float f = fract(coord / plankH);
		// Dark seam line between courses.
		float seam = smoothstep(0.0, 0.07, f) * smoothstep(0.0, 0.07, 1.0 - f);
		base *= mix(0.70, 1.0, seam);

		if (v_surface.x > 1.5)
		{
			// Stone: stagger vertical joints every other course.
			float row = floor(coord / plankH);
			float along = mix(v_local.x, v_local.z, step(0.6, up));
			float jointPhase = along / 3.0 + 0.5 * mod(row, 2.0);
			float jf = fract(jointPhase);
			float vjoint = smoothstep(0.0, 0.06, jf) * smoothstep(0.0, 0.06, 1.0 - jf);
			base *= mix(0.74, 1.0, vjoint);
			base *= 0.94 + 0.12 * vnoise(v_local.xz * 1.3 + row); // block-to-block tone
		}
		else
		{
			// Timber: lengthwise grain streaks.
			float along = mix(v_local.z, v_local.x, step(0.6, abs(N.z)));
			float grain = vnoise(vec2(along * 4.0, coord * 1.5));
			base *= 0.90 + 0.16 * grain;
		}
	}

	vec3 col;
	if (v_surface.x > 2.5)
	{
		// Stitch all the strips together in sail space. A compass rose on
		// canvas identifies the player, red bands identify a patrol.
		vec2 uv = vec2((v_surface.y + v_uv.x) / v_surface.z, v_uv.y);
		vec2 q = abs(uv - 0.5);
		float border = smoothstep(0.426, 0.44, q.y) - smoothstep(0.47, 0.49, q.y);
		vec3 dye = vec3(0.045, 0.22, 0.25);
		if (v_surface.x > 3.5)
		{
			dye = vec3(0.61, 0.13, 0.08);
			border = max(border, 1.0 - smoothstep(0.085, 0.10, q.y));
		}
		else
		{
			q *= vec2(max(1.0, v_surface.w), max(1.0, 1.0 / v_surface.w));
			float star = max(q.x, q.y) + 3.0 * min(q.x, q.y);
			float ring = abs(length(q) - 0.212);
			border = max(border, 1.0 - smoothstep(0.34, 0.39, star));
			border = max(border, 1.0 - smoothstep(0.011, 0.022, ring));
		}
		float fold = 0.96 + 0.04 * cos(uv.x * 43.9823);
		col = mix(base, dye, border) * fold * (0.85 + 0.24 * abs(dot(N, L)));
	}
	else
	{
		// Warm afternoon sun, gated by the shadow map (sampled with a small normal
		// offset so lit faces don't self-shadow), plus a HEMISPHERIC ambient: cool
		// sky light from above, warm bounce off the sand and stone from below — so
		// roofs, walls and eaves each get a different fill and read as form.
		float vis = sunVisibility(v_wpos + N * 0.30);
		vec3 sun = vec3(1.30, 1.16, 0.94);
		vec3 sky = vec3(0.52, 0.64, 0.82);
		vec3 gnd = vec3(0.50, 0.44, 0.35);
		vec3 amb = mix(gnd, sky, N.y * 0.5 + 0.5) * 0.90;
		col = base * (amb + sun * (ndl * vis * 0.95));
	}
	col = shoulder(col);

	// Aerial-perspective fog: distant structures/land recede into the horizon
	// colour (matches the water + sky), so depth reads and nothing sits flat.
	if (u_fog.w > 1.0)
	{
		float dist = length(u_camPos.xyz - v_wpos);
		float fog = smoothstep(u_fog.w * 0.32, u_fog.w, dist); // land recedes into haze earlier than the sea
		col = mix(col, u_fog.xyz, fog);
	}

	gl_FragColor = vec4(col, v_color.w); // w<1 for translucent contact shadows
}
