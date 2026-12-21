$input a_position, i_data0, i_data1, i_data2, i_data3

#include <bgfx_shader.sh>

void main()
{
    mat4 transform = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    gl_Position = mul(u_modelViewProj, mul(transform, vec4(a_position, 1.0)));
}
