$input v_normal, v_wpos, v_uv

#include <bgfx_shader.sh>

SAMPLER2D(s_paint, 0);
SAMPLER2D(s_selectionMask, 1);
uniform vec4 u_camPos;
uniform vec4 u_fog;
uniform vec4 u_paintGrid;
uniform vec4 u_selection;

// Local texel mask at the maximum cloth resolution. Leave everything
// outside the active subrectangle unselected, including previous uploads.
float selectedAt(vec2 p)
{
    vec2 inside = step(vec2_splat(0.0), p) * (1.0 - step(u_selection.zw, p));
    return inside.x * inside.y * texture2D(s_selectionMask,(floor(p)+0.5)/512.0).r;
}

void main()
{
    // Dye follows the cloth on both tacks. Keep the same fold lighting and
    // atmospheric fade as the unpainted canvas.
    vec3 base = texture2D(s_paint, v_uv).rgb;
    float fold = 0.96 + 0.04 * cos(v_uv.x * 43.9823);
    float light = abs(dot(normalize(v_normal), vec3(0.42,0.68,-0.55)));
    vec3 col = base * fold * (0.85 + 0.24 * light);
    // Registration lines are a temporary aid in the yard. They use the
    // same coordinates as the brush so they bend with the fabric.
    if (u_paintGrid.x > 0.5)
    {
        vec2 grid = v_uv * vec2(8.0,u_paintGrid.y);
        vec2 d = abs(fract(grid - 0.5) - 0.5) / max(fwidth(grid),vec2_splat(0.0001));
        float stroke = 1.0 - smoothstep(0.1,1.25,min(d.x,d.y));
        vec3 guide = (col.r + col.g + col.b > 1.5) ? vec3(0.0,0.13,0.18) : vec3(0.74,0.94,1.0);
        col = mix(col,guide,stroke * 0.42);
    }
    // Keep the selection frame on the actual fabric, including its folds.
    if (u_selection.z > 0.0)
    {
        vec2 p = v_uv * u_paintGrid.zw - u_selection.xy;
        vec2 dx = dFdx(p) * 1.25;
        vec2 dy = dFdy(p) * 1.25;
        float center = selectedAt(p);
        float around = selectedAt(p-dx) + selectedAt(p+dx) + selectedAt(p-dy) + selectedAt(p+dy);
        if (abs(4.0*center-around) > 0.5)
        {
            float stripe = step(0.5,fract((gl_FragCoord.x+gl_FragCoord.y)/10.0));
            col = mix(vec3(0.035,0.09,0.12),vec3(1.0,0.94,0.72),stripe);
        }
    }
    if (u_fog.w > 1.0)
    {
        float dist = length(u_camPos.xyz - v_wpos);
        col = mix(col,u_fog.xyz,smoothstep(u_fog.w * 0.32,u_fog.w,dist));
    }
    gl_FragColor = vec4(col,1.0);
}
