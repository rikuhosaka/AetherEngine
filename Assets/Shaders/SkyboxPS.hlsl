TextureCube<float4> g_environment : register(t0);
SamplerState g_sampler : register(s0);

struct PSIn
{
    float4 position : SV_Position;
    float3 direction : TEXCOORD0;
};

float4 SkyboxPS(PSIn input) : SV_Target
{
    return g_environment.Sample(g_sampler, normalize(input.direction));
}
