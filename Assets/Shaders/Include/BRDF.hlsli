#ifndef BRDF_HLSLI
#define BRDF_HLSLI

#include "GGX.hlsli"

float3 FresnelSchlick(float VdotH, float3 F0)
{
    return F0 + (1.0 - F0) * pow(saturate(1.0 - VdotH), 5.0);
}

float3 BRDF(float NdotL, float NdotV, float NdotH, float VdotH, float3 F0, float roughness)
{
    if (NdotL <= 0.0 || NdotV <= 0.0)
    {
        return float3(0.0, 0.0, 0.0);
    }
    float D = DistributionGGX(NdotH, roughness);
    float G = GeometrySmith(NdotV, NdotL, roughness);
    float3 F = FresnelSchlick(VdotH, F0);
    float3 numerator = D * G * F;
    float denominator = 4.0 * NdotV * NdotL;
    return numerator / max(denominator, 0.0000001);
}
#endif