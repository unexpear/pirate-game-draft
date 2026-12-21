$input v_wpos
#include <bgfx_shader.sh>

uniform vec4 u_skyTop;     // rgb zenith, w time
uniform vec4 u_skyHorizon;
SAMPLER2D(s_cloudNoise, 0);

float cloudNoise(vec2 p)
{
	vec2 f = fract(p);
	vec2 cell = floor(p) + f * f * (3.0 - 2.0 * f);
	vec2 scale = vec2_splat(1.0) / textureSize(s_cloudNoise, 0);
	return texture2DLod(s_cloudNoise, vec2_splat(0.5) + (cell + vec2_splat(0.5)) * scale, 0.0).x;
}

void main()
{
	vec3 ray = normalize(v_wpos);
	vec3 col = mix(u_skyHorizon.rgb, u_skyTop.rgb, 1.0 - exp(-max(0.0, ray.y) * 6.0));
	vec3 light = normalize(vec3(0.42, 0.68, -0.55));
	float sun = max(dot(ray, light), 0.0);
	col += vec3(1.0, 0.79, 0.46) * (0.23 * pow(sun, 12.0) + 0.75 * smoothstep(0.998, 1.0, sun));

	// Tilt the fine cloud detail across the main layer to break up the
	// lattice. Sample towards the sun for bright rims and shaded interiors.
	vec2 p = ray.xz / max(0.03, ray.y) * vec2(0.65, 0.84) - vec2(0.012, 0.006) * u_skyTop.w;
	vec2 q = vec2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8);
	float mass = cloudNoise(p);
	float cloud = 0.50 * mass + 0.25 * cloudNoise(q * 2.31)
	            + 0.15 * cloudNoise(p * 5.17) + 0.10 * cloudNoise(q * 12.37);
	float cover = smoothstep(0.51, 0.62, cloud) * smoothstep(0.02, 0.16, ray.y);
	float rim = mass - cloudNoise(p + light.xz * 0.38);
	float shade = smoothstep(0.52, 0.86, cloud - 0.45 * rim);
	vec3 vapour = mix(vec3(1.0, 0.97, 0.88), vec3(0.68, 0.76, 0.84), shade);
	gl_FragColor = vec4(mix(col, vapour, cover * 0.89), 1.0);
}
