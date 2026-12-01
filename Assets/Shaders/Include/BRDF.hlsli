#ifndef BRDF_HLSLI
#define BRDF_HLSLI

float DistributionGGX(float NdotH, float roughness)
{
    float PI = 3.14159265358979323846;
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

float GeometrySmith(float NdotV, float NdotL, float roughness)
{
    float ggx1 = GeometrySchlickGGX(NdotV, roughness);
    float ggx2 = GeometrySchlickGGX(NdotL, roughness);
    return ggx1 * ggx2;
}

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