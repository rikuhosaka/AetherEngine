#ifndef FRAME_CONSTANTS_HLSLI
#define FRAME_CONSTANTS_HLSLI

static const uint kMaxLights = 16;
static const uint kLightTypeDirectional = 0;
static const uint kLightTypePoint = 1;
static const uint kLightTypeSpot = 2;

struct GpuLight
{
    float4 positionAndType;   // xyz: world position, w: light type
    float4 directionAndRange; // xyz: normalized direction, w: range
    float4 colorAndIntensity; // rgb: color, a: intensity
    float4 spotAndShadow;     // x: cosInner, y: cosOuter, z: shadowIndex (>=0 for shadow map), w: pad
};

cbuffer FrameConstants : register(b0)
{
    float4x4 viewMatrix;
    float4x4 projectionMatrix;
    float4x4 viewProjectionMatrix;
    float4 cameraPosition;
    float4 ambientColor;
    float4x4 lightViewProjection;
    float4 shadowParams;
    uint lightCount;
    uint3 lightPadding;
    GpuLight lights[kMaxLights];
    float4 framePadding[12];
};

#endif
