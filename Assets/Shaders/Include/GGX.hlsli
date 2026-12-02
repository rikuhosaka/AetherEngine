#ifndef GGX_HLSLI
#define GGX_HLSLI

#include "Math.hlsli"

float DistributionGGX(float NdotH, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    denom = PI * denom * denom;
    return a2 / max(denom, 0.0000001);
}

float GeometrySchlickGGX(float NdotX, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float denom = NdotX * (1.0 - k) + k;
    return NdotX / max(denom, 0.0000001);
}

float GeometrySchlickGGX_IBL(float NdotX, float roughness)
{
    float a = roughness;
    float k = (a * a) / 2.0;
    float denom = NdotX * (1.0 - k) + k;
    return NdotX / max(denom, 0.0000001);
}

float GeometrySmith(float NdotV, float NdotL, float roughness)
{
    float ggx1 = GeometrySchlickGGX(NdotV, roughness);
    float ggx2 = GeometrySchlickGGX(NdotL, roughness);
    return ggx1 * ggx2;
}

float GeometrySmith_IBL(float NdotV, float NdotL, float roughness)
{
    float ggx1 = GeometrySchlickGGX_IBL(NdotV, roughness);
    float ggx2 = GeometrySchlickGGX_IBL(NdotL, roughness);
    return ggx1 * ggx2;
}

float3 ImportanceSampleGGX(float2 Xi, float3 N, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float phi = 2.0 * PI * Xi.x;
    float denom = 1.0 + (a2 - 1.0) * Xi.y;
    float cosTheta = denom > 0.0 ? sqrt((1.0 - Xi.y) / denom) : 1.0;
    float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    float3 H = float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
    float3 B, T;
    BuildBasis(N, B, T);
    return normalize(B * H.x + T * H.y + N * H.z);
}

#endif