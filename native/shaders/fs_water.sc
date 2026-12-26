$input v_normal, v_wpos, v_worldxz
#include <bgfx_shader.sh>

uniform vec4 u_lightDir; // xyz = direction to the sun
uniform vec4 u_camPos;   // xyz = eye position
uniform vec4 u_landCut;  // xy = land centre (world), z = cut radius, w = seabed UV scale
uniform vec4 u_fog;      // xyz = horizon fog colour, w = fog far distance
uniform vec4 u_wind;       // xy = wind direction, z = active trails
uniform vec4 u_ship[2];    // xy = heading (sin,cos), zw = half waterline length and beam
uniform vec4 u_shipDyn[2]; // xy = hull centre, z = wash strength
uniform vec4 u_wake[24];   // 12 points per hull. xy = stern position, z = age, w = initial strength
uniform vec4 u_wakeBounds[2];
SAMPLER2D(s_waterDetail, 1);
SAMPLER2D(s_seabed, 3);

#include "shadow_filter.sh"
#include "sky_light.sh"

// Find the closest piece of the actual course. Measure age and strength at
// that point even after the helm comes over or the ship stops.
vec2 sternWash(vec2 pos, float fleck, int start, float beam)
{
	float best = 1.0e6;
	vec2 state = vec2(8.0, 0.0);
	for (int i = 1; i < 12; ++i)
	{
		vec4 a = u_wake[start + i - 1];
		vec4 b = u_wake[start + i];
		if (b.z < 0.0) break;
		vec2 segment = b.xy - a.xy;
		float len2 = dot(segment, segment);
		if (len2 > 0.0001 && max(a.w, b.w) > 0.0)
		{
			float f = clamp(dot(pos - a.xy, segment) / len2, 0.0, 1.0);
			vec2 offset = pos - (a.xy + segment * f);
			float d2 = dot(offset, offset);
			if (d2 < best)
			{
				best = d2;
				state = mix(a.zw, b.zw, f);
			}
		}
	}
	float age = state.x;
	float wash = state.y * (1.0 - smoothstep(0.5, 8.0, age));
	float arm = beam * 0.94 + age * (0.42 + 1.12 * state.y);
	float width = beam * 0.37 + age * 0.15;
	float side = sqrt(best) + (fleck - 0.5) * (0.55 + age * 0.21);
	float ridge = 1.0 - smoothstep(0.0, width, abs(side - arm));
	float churn = 1.0 - smoothstep(0.0, arm, side);
	return vec2(ridge, churn) * wash;
}

void main()
{
	vec2 world = v_worldxz.xy;
	vec2 land = world - u_landCut.xy;
	if (u_landCut.z > 0.5 && length(land) < u_landCut.z) discard;

	// Follow the submerged shelf and fade to open sea before the texture edge.
	float depth = 12.0;
	vec2 bed = land * u_landCut.w;
	float edge = max(abs(bed.x), abs(bed.y));
	if (u_landCut.w > 0.0 && edge < 0.5)
	{
		float floorY = texture2DLod(s_seabed, bed + vec2_splat(0.5), 0.0).x * 15.0 - 12.0;
		depth = mix(v_wpos.y - floorY, 12.0, smoothstep(0.47, 0.50, edge));
	}
	float shallow = 1.0 - smoothstep(0.2, 11.0, depth);
	vec3 toEye = u_camPos.xyz - v_wpos;
	float dist = length(toEye);
	vec3 V = normalize(toEye);
	vec3 L = normalize(u_lightDir.xyz);
	float time = u_skyTop.w;
	float nearby = 1.0 - smoothstep(24.0, 88.0, dist);

	// Cross two scales of short waves, travelling independently of the camera.
	// Their slopes affect the light only. The long waves carry the hull.
	vec2 crossSea = vec2(0.6 * world.x + 0.8 * world.y, -0.8 * world.x + 0.6 * world.y);
	vec4 a = texture2D(s_waterDetail, (world + vec2(0.83, 0.29) * time) / 15.3);
	vec4 b = texture2D(s_waterDetail, (crossSea + vec2(0.47, -0.22) * time) / 7.4);
	vec2 fine = b.xy - vec2_splat(0.5);
	vec2 chop = (a.xy - vec2_splat(0.5)) + vec2(0.6 * fine.x - 0.8 * fine.y, 0.8 * fine.x + 0.6 * fine.y) * 0.67;
	vec2 wind = u_wind.xy;
	chop = (chop + wind * dot(chop, wind) * 0.4) * (0.21 * nearby);
	vec3 N = normalize(v_normal + vec3(chop.x, 0.0, chop.y));
	float fleck = 0.56 * a.z + 0.44 * b.z;
	float lace = max(a.w, b.w);

	// A sunlit face transmits green light through the crest. Pale sand and
	// shifting caustics show through close to shore, strongest looking down.
	float facing = clamp(dot(N, V), 0.0, 1.0);
	float ndl = max(dot(N, L), 0.0);
	float swellLight = smoothstep(-0.64, 0.80, v_wpos.y);
	vec3 deep = mix(vec3(0.012, 0.115, 0.225), vec3(0.016, 0.405, 0.47), swellLight);
	deep += vec3(0.015, 0.14, 0.095) * max(0.0, -dot(V, L)) * swellLight;
	vec3 shelf = mix(vec3(0.02, 0.58, 0.57), vec3(0.46, 0.85, 0.69), 1.0 - smoothstep(0.0, 4.0, depth));
	shelf += vec3(0.14, 0.15, 0.09) * lace * nearby * facing;
	vec3 col = mix(deep, shelf, shallow) * (0.50 + 0.76 * ndl);

	// Reflect the sky gradient and the low-frequency cloud cover. Broaden
	// the solar highlight as the small waves disappear into the mip chain.
	vec3 ray = reflect(-V, N);
	// A downward ray sees other wave faces. Blend through the horizon
	// gradually so ripples at grazing angles don't flash between sky and sea.
	vec3 sky = daylight(vec3(ray.x, 0.5 * (ray.y + sqrt(ray.y * ray.y + 0.018)), ray.z));
	float clouds = smoothstep(0.46, 0.78, cloudNoise(cloudPosition(ray))) * smoothstep(0.04, 0.22, ray.y);
	sky = mix(sky, vec3(0.94, 0.95, 0.94), 0.58 * clouds);
	sky = mix(vec3(0.08, 0.32, 0.44), sky, smoothstep(-0.35, 0.22, ray.y));
	float fres = 0.06 + 0.74 * pow(1.0 - facing, 3.5);
	col = mix(col, sky, fres);
	float sun = max(dot(ray, L), 0.0);
	col += vec3(1.0, 0.90, 0.68) * (0.19 * pow(sun, 18.0) + 1.22 * pow(sun, 90.0 + 430.0 * nearby));

	// Compression can peak at a horizontal crest. Use the same short waves
	// for lacy whitecaps, the surf edge and the streaks of aerated water.
	float bubbles = smoothstep(0.33, 0.74, fleck + 0.20 * lace);
	// Let foam trail over the receding face after the crest has passed.
	float falling = smoothstep(0.0, 0.82, -v_worldxz.w);
	float foam = smoothstep(0.31 - 0.09 * falling, 0.49, v_worldxz.z) * (0.15 + 0.79 * bubbles);
	float shore = 1.0 - smoothstep(0.08, 0.95, depth + (0.5 - fleck) * 0.76);
	foam += shore * (0.48 + 0.54 * bubbles) + falling * bubbles * (1.0 - smoothstep(0.3, 2.0, depth)) * 0.35;

	for (int i = 0; i < int(u_wind.z); ++i)
	{
		vec4 ship = u_ship[i];
		float drive = u_shipDyn[i].z;
		if (drive > 0.0)
		{
			vec2 pos = v_wpos.xz - u_shipDyn[i].xy;
			float along = dot(pos, ship.xy) / ship.z;
			float side = abs(pos.x * ship.y - pos.y * ship.x) / ship.w;
			float hull = side * side + along * along;
			float ring = 1.0 - smoothstep(0.0, 0.6, abs(hull - 1.10 + 0.26 * (fleck - 0.5)));
			float bow = smoothstep(0.4, 0.8, along) * (1.0 - smoothstep(0.85, 1.22, along));
			foam += drive * (0.35 + 0.76 * bubbles) * (ring + bow * (1.0 - smoothstep(0.0, 1.2, side)));
		}
		vec4 box = u_wakeBounds[i];
		if (v_wpos.x >= box.x && v_wpos.z >= box.y && v_wpos.x <= box.z && v_wpos.z <= box.w)
		{
			vec2 wash = sternWash(v_wpos.xz, fleck, i * 12, ship.w);
			col += vec3(0.04, 0.25, 0.21) * (wash.y + wash.x * 0.5);
			foam += (1.25 * wash.x + 0.92 * wash.y) * (0.15 + 0.92 * bubbles);
		}
	}
	col = mix(col, vec3(0.90, 0.975, 0.97), clamp(foam, 0.0, 1.0));
	col *= mix(0.60, 1.0, sunVisibility(v_wpos));
	float fog = smoothstep(u_fog.w * 0.5, u_fog.w, dist);
	gl_FragColor = vec4(mix(col, u_fog.xyz, fog), 1.0);
}
