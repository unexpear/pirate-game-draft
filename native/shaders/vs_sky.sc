$input a_position
$output v_wpos
#include <bgfx_shader.sh>

void main()
{
	// Reconstruct a world-space viewing ray for the full-screen triangle.
	// Ignoring the camera translation keeps the sky on the horizon during turns.
	gl_Position = vec4(a_position.xy, 0.999999, 1.0);
	vec4 eye = mul(u_invProj, vec4(a_position.xy, 1.0, 1.0));
	v_wpos = mul(u_invView, vec4(eye.xyz, 0.0)).xyz;
}
