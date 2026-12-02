#include "Include/Math.hlsli"

TextureCube<float4> g_environmentTexture : register(t0);
RWTexture2DArray<float4> g_irradianceTexture : register(u0);

SamplerState g_sampler : register(s0);

cbuffer IrradianceMapConstants : register(b0)
{
    uint outputSize;
    uint sampleCount;
    float roughness;
}


[numthreads(8, 8, 1)]
void IrradianceMapCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint2 pixel = dispatchThreadId.xy;
    uint face = dispatchThreadId.z;

    if (pixel.x >= outputSize || pixel.y >= outputSize || face >= 6)
    {
        return;
    }


    float2 uv = float2(pixel + 0.5) / float(outputSize);
    float3 N = CubeDirection(face, uv);
    float3 B, T;
    BuildBasis(N, B, T);

    float3 sum = float3(0, 0, 0);
    for (uint i = 0; i < sampleCount; i++)
    {
        float u1 = (i + 0.5) / float(sampleCount);
        float u2 = frac(i * 0.61803398875);
        float phi = 2.0 * PI * u2;
        float r = sqrt(u1);

        float3 localDir = float3(
            r * cos(phi), 
            r * sin(phi), 
            sqrt(1.0 - u1));
        
        float3 worldDir = normalize(
        localDir.x * B +
           localDir.y * T +
           localDir.z * N);

        sum += g_environmentTexture.SampleLevel(g_sampler, worldDir, 0).rgb;

    }

    float3 irradiance = sum / float(sampleCount);

    g_irradianceTexture[uint3(pixel, face)] = float4(irradiance, 1.0);
}