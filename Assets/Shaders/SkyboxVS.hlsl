#include "Include/FrameConstants.hlsli"

struct VSOut
{
    float4 position : SV_Position;
    float3 direction : TEXCOORD0;
};

VSOut SkyboxVS(uint vertexId : SV_VertexID)
{
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    float2 ndc = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);

    float3 right = float3(viewMatrix[0][0], viewMatrix[1][0], viewMatrix[2][0]);
    float3 up = float3(viewMatrix[0][1], viewMatrix[1][1], viewMatrix[2][1]);
    float3 forward = float3(viewMatrix[0][2], viewMatrix[1][2], viewMatrix[2][2]);
    float3 viewDirection = float3(
        ndc.x / projectionMatrix[0][0],
        ndc.y / projectionMatrix[1][1],
        1.0f);

    VSOut output;
    output.position = float4(ndc, 1.0f, 1.0f);
    output.direction = viewDirection.x * right + viewDirection.y * up + viewDirection.z * forward;
    return output;
}
