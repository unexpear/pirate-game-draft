$input a_position
$output v_normal, v_wpos, v_worldxz
#include <bgfx_shader.sh>

uniform vec4 u_waveA[6];   // xy = direction (cos,sin), z = amplitude, w = wavelength
uniform vec4 u_waveB[6];   // x = speed, y = phase
uniform vec4 u_waveTime;   // x = time
uniform vec4 u_waveOffset; // xy = ship virtual world position

void main()
{
	vec3 p = a_position;
	vec2 world = p.xz + u_waveOffset.xy;
	// Same height and derivatives as sea::sampleWater. Moving XZ after
	// sampling would put the rendered wave crest ahead of the floating hull.
	vec2 slope = vec2_splat(0.0);
	for (int i = 0; i < 6; ++i)
	{
		vec2 dir = u_waveA[i].xy;
		float amp = u_waveA[i].z;
		float k = 6.2831853 / u_waveA[i].w;
		float phase = k * dot(dir, world) + u_waveB[i].y + u_waveTime.x * u_waveB[i].x;
		p.y += amp * sin(phase);
		slope += dir * (amp * k * cos(phase));
	}

	v_normal = vec3(-slope.x, 1.0, -slope.y);
	v_wpos = p;
	v_worldxz = vec3(world, 0.0);
	gl_Position = mul(u_modelViewProj, vec4(p, 1.0));
}
