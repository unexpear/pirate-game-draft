$input a_position, a_normal, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_normal, v_wpos, v_uv, v_color, v_surface, v_local

#include <bgfx_shader.sh>

// The instance buffer contains one town::Box per object in island space.
// Only the translation of the entire island changes as the player moves.
void main()
{
    mat4 transform = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 local = mul(transform, vec4(a_position, 1.0));
    gl_Position = mul(u_modelViewProj, local);
    v_normal = normalize(mul(transform, vec4(a_normal, 0.0)).xyz);
    v_wpos = mul(u_model[0], local).xyz;
    v_local = local.xyz;
    v_uv = a_position.xy + 0.5;
    v_color = vec4(i_data4.xyz, 1.0);
    v_surface = vec4(i_data4.w, 0.0, 1.0, 1.0);
}
