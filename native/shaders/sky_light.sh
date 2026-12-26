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

vec3 daylight(vec3 ray)
{
	return mix(u_skyHorizon.rgb, u_skyTop.rgb, 1.0 - exp(-max(0.0, ray.y) * 6.0));
}

vec2 cloudPosition(vec3 ray)
{
	return ray.xz / max(0.03, ray.y) * vec2(0.65, 0.84) - vec2(0.012, 0.006) * u_skyTop.w;
}
