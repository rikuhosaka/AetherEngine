#ifndef MATH_HLSLI
#define MATH_HLSLI

#define PI 3.14159265358979323846

float3 CubeDirection(uint face, float2 uv)
{
    float2 p = uv * 2.0 - 1.0;

    if (face == 0) return normalize(float3( 1, -p.y, -p.x));
    if (face == 1) return normalize(float3(-1, -p.y,  p.x));
    if (face == 2) return normalize(float3( p.x,  1,  p.y));
    if (face == 3) return normalize(float3( p.x, -1, -p.y));
    if (face == 4) return normalize(float3( p.x, -p.y,  1));
    return              normalize(float3(-p.x, -p.y, -1));
}

void BuildBasis(float3 N, out float3 B, out float3 T)
{
    float3 up = abs(N.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);
    B = normalize(cross(up, N));
    T = cross(N, B);
}

float RadicalInverseVdC(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}

float2 Hammersley2D(uint i, uint N)
{
    return float2(float(i) / float(N), RadicalInverseVdC(i));
}

#endif