$input v_normal, v_wpos, v_worldxz
#include <bgfx_shader.sh>

uniform vec4 u_lightDir; // xyz = direction to the sun
uniform vec4 u_camPos;   // xyz = eye position
uniform vec4 u_landCut;  // xy = land centre (world), z = cut radius, w = seabed UV scale
uniform vec4 u_fog;      // xyz = horizon fog colour, w = fog far distance
uniform vec4 u_ship;     // xy = heading (sin,cos), z = hull half-length, w = hull half-beam
uniform vec4 u_shipDyn;  // x = speed factor (0..1), y = time
SAMPLER2D(s_seabed, 3);

#include "shadow_filter.sh"

// Four smoothly interpolated lattice values. The same drift is applied to
// ripples and breaking foam, so patches follow the water during turns.
float froth(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	vec4 h = dot(i, vec2(37.0, 67.0)) + vec4(0.0, 37.0, 67.0, 104.0);
	h = fract(sin(h) * 43758.5453);
	return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}

void main()
{
	vec2 land = v_worldxz.xy - u_landCut.xy;
	if (u_landCut.z > 0.5 && length(land) < u_landCut.z) discard;

	// Follow the actual submerged shelf. The empty outer band fades to open
	// water before the texture edge, including along the northern cliffs.
	float depth = 12.0;
	vec2 bed = land * u_landCut.w;
	float edge = max(abs(bed.x), abs(bed.y));
	if (u_landCut.w > 0.0 && edge < 0.5)
	{
		float floorY = texture2DLod(s_seabed, bed + vec2_splat(0.5), 0.0).x * 15.0 - 12.0;
		depth = mix(v_wpos.y - floorY, 12.0, smoothstep(0.47, 0.50, edge));
	}
	float shallow = 1.0 - smoothstep(0.2, 10.0, depth);

	vec3 toEye = u_camPos.xyz - v_wpos;
	float dist = length(toEye);
	vec3 V = normalize(toEye);
	vec3 L = normalize(u_lightDir.xyz);
	float time = u_shipDyn.y;
	vec2 swell = v_worldxz.xy + vec2(0.51, 0.26) * time;
	// Wind ripples perturb the reflection only. Fade the short detail out
	// before it becomes subpixel to prevent sparkles flickering in the distance.
	float nearby = 1.0 - smoothstep(22.0, 72.0, dist);
	float streak = froth(swell * vec2(2.3, 5.8));
	float fleck = froth(swell.yx * vec2(7.9, 4.7) + vec2(0.0, 0.4) * time);
	float ripple = mix(0.5, 0.66 * streak + 0.34 * fleck, nearby);
	vec2 chop = (vec2(streak, fleck) - vec2_splat(0.5)) * nearby;
	vec3 N = normalize(v_normal + vec3(chop.x * 0.105, 0.0, chop.y * 0.145));

	// Dark troughs, translucent green crests and a lighter turquoise shelf.
	float ndl = max(dot(N, L), 0.0);
	float swellLight = smoothstep(-0.65, 0.75, v_wpos.y);
	vec3 deep = mix(vec3(0.018, 0.14, 0.24), vec3(0.015, 0.38, 0.48), swellLight);
	vec3 col = mix(deep, vec3(0.12, 0.63, 0.58), shallow * 0.86);
	col *= 0.48 + 0.75 * ndl;
	float fres = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0);
	vec3 reflected = mix(vec3(0.22, 0.55, 0.77), u_fog.xyz, 0.36 * fres);
	col = mix(col, reflected, 0.08 + 0.66 * fres);
	vec3 H = normalize(L + V);
	float spec = pow(max(dot(N, H), 0.0), 130.0);
	col += spec * vec3(1.0, 0.91, 0.68) * 0.65;

	// Whitecaps need height and a steep face. In shallow water the waves
	// also break into a narrow, irregular surf line as they meet the sand.
	float slope = length(v_normal.xz);
	float foam = smoothstep(0.29, 0.48, slope) * smoothstep(0.22, 0.66, v_wpos.y);
	foam *= 0.25 + 0.55 * ripple;
	float shore = 1.0 - smoothstep(0.05, 0.64, depth + (0.5 - ripple) * 0.4);
	foam += shore * (0.54 + 0.42 * ripple);

	if (u_ship.z > 0.1 && u_ship.w > 0.1)
	{
		float hl = u_ship.z, hb = u_ship.w, spd = u_shipDyn.x;
		float slon = dot(v_wpos.xz, u_ship.xy);
		float slat = v_wpos.x * u_ship.y - v_wpos.z * u_ship.x;
		float side = abs(slat);

		// Displaced water runs down the sides to join the wake.
		float e = (slat / hb) * (slat / hb) + (slon / hl) * (slon / hl);
		float ring = 1.0 - smoothstep(0.0, 0.42, abs(e - 0.83 + 0.16 * ripple));
		float shipFoam = ring * (0.07 + spd * 0.65);
		float bow = smoothstep(hl * 0.33, hl * 0.75, slon) * (1.0 - smoothstep(hl * 0.78, hl * 1.30, slon));
		shipFoam += bow * (1.0 - smoothstep(0.0, hb * 1.28, side)) * spd;

		float wd = -slon - hl * 0.42;
		if (wd > 0.0)
		{
			// The wake widens and breaks up behind the stern. Leave a softer
			// streak of aerated water inside the pair of curling outer ridges.
			float arm = hb * 0.64 + wd * 0.34 + (ripple - 0.5) * 0.76;
			float spread = hb * 0.31 + wd * 0.038;
			float crossWake = (side - arm) / spread;
			float wake = smoothstep(0.0, 1.6, wd) * exp(-wd * 0.035) * spd;
			float churn = 1.0 - smoothstep(0.0, arm, side);
			shipFoam += wake * (1.18 * exp(-crossWake * crossWake) + 0.76 * churn);
			col += vec3(0.05, 0.25, 0.22) * churn * wake;
		}

		foam += shipFoam * smoothstep(0.18, 0.72, ripple);
	}
	col = mix(col, vec3(0.91, 0.97, 0.96), clamp(foam, 0.0, 1.0));
	col *= mix(0.60, 1.0, sunVisibility(v_wpos));

	float fog = smoothstep(u_fog.w * 0.5, u_fog.w, dist);
	gl_FragColor = vec4(mix(col, u_fog.xyz, fog), 1.0);
}
