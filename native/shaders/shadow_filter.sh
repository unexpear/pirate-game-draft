// Shared directional-light filter. u_lightMtx maps world positions directly
// into texture coordinates and depth in [0, 1], including the backend Y flip.
uniform mat4 u_lightMtx;
SAMPLER2D(s_shadowMap, 4);

float sunVisibility(vec3 wpos)
{
	vec4 light = mul(u_lightMtx, vec4(wpos, 1.0));
	vec3 p = light.xyz / light.w;
	if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z < 0.0 || p.z > 1.0)
		return 1.0;

	// 3x3 percentage-closer filtering. Read the actual shadow map resolution.
	vec2 texel = vec2_splat(1.0) / textureSize(s_shadowMap, 0);
	float depth = p.z - 0.0006;
	float blocked = 0.0;
	for (int y = -1; y <= 1; ++y)
	for (int x = -1; x <= 1; ++x)
	{
		vec2 uv = p.xy + vec2(float(x), float(y)) * texel;
		blocked += (depth > texture2DLod(s_shadowMap, uv, 0.0).x) ? 1.0 : 0.0;
	}
	return 1.0 - blocked / 9.0;
}
