#include "Include/GGX.hlsli"

TextureCube<float4> g_environmentTexture : register(t0);
RWTexture2DArray<float4> g_prefilteredTexture : register(u0);

SamplerState g_sampler : register(s0);

cbuffer PrefilterConstants : register(b0)
{
    uint outputSize;
    uint sampleCount;
    float roughness;
    uint padding;
}

[numthreads(8, 8, 1)]
void PrefilterCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint2 pixel = dispatchThreadId.xy;
    uint face = dispatchThreadId.z;

    if (pixel.x >= outputSize || pixel.y >= outputSize || face >= 6)
    {
        return;
    }

    float2 uv = float2(pixel + 0.5) / float(outputSize);
    float3 N = CubeDirection(face, uv);
    float3 V = N;

    float3 result = float3(0, 0, 0);
    float totalWeight = 0.0;
    for (uint i = 0; i < sampleCount; i++)
    {
        float2 Xi = Hammersley2D(i, sampleCount);
        float3 H = ImportanceSampleGGX(Xi, N, roughness);
        float3 L = 2.0 * dot(V, H) * H - V;
        float NdotL = saturate(dot(N, L));
        if (NdotL > 0.0)
        {
            result += g_environmentTexture.SampleLevel(g_sampler, L, 0).rgb * NdotL;
            totalWeight += NdotL;
        }
    }

    result /= max(totalWeight, 0.000001);
    g_prefilteredTexture[uint3(pixel, face)] = float4(result, 1.0);
}
