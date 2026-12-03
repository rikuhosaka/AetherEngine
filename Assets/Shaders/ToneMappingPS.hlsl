Texture2D<float4> g_hdrTexture : register(t0);
SamplerState g_sampler : register(s1);

float3 ACESFilm(float3 x)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;

    return saturate(
        (x * (a * x + b)) /
        (x * (c * x + d) + e)
    );
}

float3 LinearToSrgb(float3 linearColor)
{
    float3 clamped = saturate(linearColor);
    float3 below = clamped * 12.92;
    float3 above = 1.055 * pow(clamped, 1.0 / 2.4) - 0.055;
    return lerp(below, above, step(0.0031308, clamped));
}

float4 ToneMappingPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float3 hdr = max(g_hdrTexture.SampleLevel(g_sampler, uv, 0).rgb, 0.0);
    return float4(LinearToSrgb(ACESFilm(hdr)), 1.0);
}
