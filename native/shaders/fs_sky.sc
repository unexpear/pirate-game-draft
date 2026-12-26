$input v_wpos
#include <bgfx_shader.sh>

#include "sky_light.sh"

void main()
{
	vec3 ray = normalize(v_wpos);
	vec3 col = daylight(ray);
	vec3 light = normalize(vec3(0.42, 0.68, -0.55));
	float sun = max(dot(ray, light), 0.0);
	col += vec3(1.0, 0.79, 0.46) * (0.23 * pow(sun, 12.0) + 0.75 * smoothstep(0.998, 1.0, sun));

	// Tilt the fine cloud detail across the main layer to break up the
	// lattice. Sample towards the sun for bright rims and shaded interiors.
	vec2 p = cloudPosition(ray);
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
