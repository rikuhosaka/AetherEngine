Texture2D<float4> g_inputTexture : register(t0);
RWTexture2D<float4> g_outputTexture : register(u0);

[numthreads(8, 8, 1)]
void IrradianceMapCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint2 pixel = dispatchThreadId.xy;

    g_outputTexture[pixel] = g_inputTexture.Load(int3(pixel, 0));
}