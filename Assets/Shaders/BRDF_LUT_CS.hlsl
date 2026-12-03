#include "Include/Math.hlsli"
#include "Include/GGX.hlsli"

RWTexture2D<float2> g_brdfLUT : register(u0);


[numthreads(8, 8, 1)]
void BRDF_LUT_CS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint sampleCount = 1024;

    uint width, height;
    g_brdfLUT.GetDimensions(width, height);
    if (dispatchThreadId.x >= width || dispatchThreadId.y >= height)
    {
        return;
    }
    float NdotV = max((float(dispatchThreadId.x) + 0.5) / float(width), 0.0000001);
    float roughness = max((float(dispatchThreadId.y) + 0.5) / float(height), 0.0000001);

    float3 V;
    V.x = sqrt(max(0.0, 1.0 - NdotV * NdotV));
    V.y = 0.0;
    V.z = NdotV;

    float A = 0;
    float B = 0;
    float3 N = float3(0.0, 0.0, 1.0);

    for (uint i = 0; i < sampleCount; i++)
    {
        float2 Xi = Hammersley2D(i, sampleCount);
        float3 H = ImportanceSampleGGX(Xi, N, roughness);
        float3 L = 2.0 * dot(V, H) * H - V;

        float NdotL = max(dot(N, L), 0.0);
        float NdotH = max(dot(N, H), 0.0);
        float VdotH = max(dot(V, H), 0.0);

        if (NdotL > 0.0)
        {
            float G = GeometrySmith_IBL(NdotV, NdotL, roughness);
            float G_Vis = (G * VdotH) / max(NdotH * NdotV, 0.0000001);
            float Fc = pow(saturate(1.0 - VdotH), 5.0);
            A += (1 - Fc) * G_Vis;
            B += Fc * G_Vis;
        }
    }
    A /= sampleCount;
    B /= sampleCount;
    g_brdfLUT[dispatchThreadId.xy] = float2(A, B);
}