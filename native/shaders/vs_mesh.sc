$input a_position, a_normal
$output v_normal, v_wpos, v_uv, v_color, v_surface, v_local

// Lit-mesh vertex shader: transform position by the model-view-proj, and the
// normal by the model matrix (good enough for the ship's box pieces). The world
// position feeds the procedural plank/stone texturing in the fragment shader.
#include <bgfx_shader.sh>

uniform vec4 u_color;
uniform vec4 u_mat;

void main()
{
	gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0) );
	v_color = u_color;
	v_surface = u_mat;
	v_uv = a_position.xy + 0.5;
	v_normal = normalize(mul(u_model[0], vec4(a_normal, 0.0) ).xyz);
	v_wpos = mul(u_model[0], vec4(a_position, 1.0) ).xyz;
	v_local = v_wpos;
}
