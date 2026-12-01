Texture2DArray<float4> g_source : register(t0);
RWTexture2DArray<float4> g_copy : register(u0);

[numthreads(8, 8, 1)]
void CubeCopyCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint width;
    uint height;
    uint faces;
    g_source.GetDimensions(width, height, faces);
    if (dispatchThreadId.x >= width || dispatchThreadId.y >= height || dispatchThreadId.z >= faces)
    {
        return;
    }

    g_copy[dispatchThreadId] = g_source.Load(int4(dispatchThreadId, 0));
}
