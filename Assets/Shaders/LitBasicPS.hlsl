#include "Include/FrameConstants.hlsli"
#include "Include/BRDF.hlsli"

struct PSIn
{
    float4 pos : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 normalW : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float3 tangentW : TEXCOORD3;
    float tangentSign : TEXCOORD4;
};

Texture2D g_textures[] : register(t0, space1);
Texture2D<float> g_shadowMap : register(t1);
TextureCube<float4> g_irradianceTexture : register(t6);
Texture2D<float2> g_brdfLut : register(t7);
TextureCube<float4> g_prefilterTexture : register(t8);
SamplerState g_sampler : register(s0);
SamplerState g_brdfSampler : register(s1);

float SampleShadow(float3 worldPos)
{
    float4 lightClip = mul(float4(worldPos, 1.0), lightViewProjection);
    float3 ndc = lightClip.xyz / lightClip.w;
    float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
    {
        return 1.0;
    }

    float bias = shadowParams.x;
    int mapSize = (int)shadowParams.z;
    int2 basePixel = int2(uv * shadowParams.z);
    float receiverDepth = ndc.z;
    float litSamples = 0.0;
    float sampleCount = 0.0;

    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            int2 coord = basePixel + int2(x, y);
            if (coord.x < 0 || coord.y < 0 || coord.x >= mapSize || coord.y >= mapSize)
            {
                continue;
            }

            float closestDepth = g_shadowMap.Load(int3(coord, 0));
            litSamples += receiverDepth <= closestDepth + bias ? 1.0 : 0.0;
            sampleCount += 1.0;
        }
    }

    return sampleCount > 0.0 ? litSamples / sampleCount : 1.0;
}

cbuffer MaterialConstants : register(b2)
{
    float4 tint;
    float shininess;
    float3 _pad;
    uint albedoIndex;
    uint normalIndex;
    uint roughnessIndex;
    uint metallicIndex;
};

float3 EvaluateDirectLight(
    GpuLight light,
    float3 worldPos,
    float3 normal,
    float3 viewDirection,
    float3 albedo,
    float roughness,
    float metallic,
    float3 F0,
    float NdotV)
{
    uint lightType = (uint)(light.positionAndType.w + 0.5);
    float3 lightDirection = float3(0.0, 1.0, 0.0);
    float attenuation = 1.0;

    if (lightType == kLightTypeDirectional)
    {
        lightDirection = normalize(-light.directionAndRange.xyz);
        if (light.spotAndShadow.z >= 0.0)
        {
            attenuation *= SampleShadow(worldPos);
        }
    }
    else
    {
        float3 toLight = light.positionAndType.xyz - worldPos;
        float distSq = dot(toLight, toLight);
        float range = max(light.directionAndRange.w, 0.001);
        if (distSq >= range * range)
        {
            return float3(0.0, 0.0, 0.0);
        }

        float dist = sqrt(max(distSq, 1e-6));
        lightDirection = toLight / dist;

        float distRatio = dist / range;
        float distRatio2 = distRatio * distRatio;
        float window = saturate(1.0 - distRatio2 * distRatio2);
        attenuation = (window * window) / (distSq + 1.0);

        if (lightType == kLightTypeSpot)
        {
            float cosTheta = dot(-lightDirection, normalize(light.directionAndRange.xyz));
            float cosInner = light.spotAndShadow.x;
            float cosOuter = light.spotAndShadow.y;
            float t = saturate((cosTheta - cosOuter) / max(cosInner - cosOuter, 1e-4));
            float spotFactor = t * t * (3.0 - 2.0 * t);
            attenuation *= spotFactor;
        }
    }

    float NdotL = saturate(dot(normal, lightDirection));
    if (NdotL <= 0.0 || attenuation <= 0.0)
    {
        return float3(0.0, 0.0, 0.0);
    }

    float3 halfVector = normalize(lightDirection + viewDirection);
    float NdotH = saturate(dot(normal, halfVector));
    float VdotH = saturate(dot(viewDirection, halfVector));

    float3 Ks = FresnelSchlick(VdotH, F0);
    float3 Kd = (1.0 - Ks) * (1.0 - metallic);

    float3 diffuse = Kd * albedo / PI;
    float3 specular = BRDF(NdotL, NdotV, NdotH, VdotH, F0, roughness);

    return light.colorAndIntensity.rgb * light.colorAndIntensity.a * (diffuse + specular) * NdotL * attenuation;
}

float4 LitBasicPS(PSIn input) : SV_Target
{
    float3 vertexNormal = normalize(input.normalW);
    float3 tangent = normalize(input.tangentW - vertexNormal * dot(vertexNormal, input.tangentW));
    float3 bitangent = normalize(cross(vertexNormal, tangent) * input.tangentSign);
    float3 tangentNormal = g_textures[normalIndex].Sample(g_sampler, input.uv).xyz * 2.0 - 1.0;
    float3 normal = normalize(tangentNormal.x * tangent + tangentNormal.y * bitangent + tangentNormal.z * vertexNormal);

    float3 viewDirection = normalize(cameraPosition.xyz - input.worldPos);
    float NdotV = saturate(dot(normal, viewDirection));

    float4 albedoSample = g_textures[albedoIndex].Sample(g_sampler, input.uv);
    float3 albedo = albedoSample.rgb * tint.rgb;
    float roughness = g_textures[roughnessIndex].Sample(g_sampler, input.uv).g;
    roughness = clamp(roughness, 0.04, 1.0);
    float metallic = g_textures[metallicIndex].Sample(g_sampler, input.uv).b;
    float3 irradiance = g_irradianceTexture.Sample(g_sampler, normal).rgb;

    float3 F0 = lerp(
        float3(0.04, 0.04, 0.04),
        albedo,
        metallic
    );

    // 環境光用Fresnel
    float3 F_ibl = FresnelSchlick(NdotV, F0);
    float3 Kd_ibl = (1.0 - F_ibl) * (1.0 - metallic);

    // 環境光
    uint prefilterWidth, prefilterHeight, prefilterMips;
    g_prefilterTexture.GetDimensions(0, prefilterWidth, prefilterHeight, prefilterMips);
    float prefilterLod = prefilterMips > 1 ? roughness * float(prefilterMips - 1) : 0.0;
    float3 reflection = reflect(-viewDirection, normal);
    float3 prefiltered = g_prefilterTexture.SampleLevel(g_brdfSampler, reflection, prefilterLod).rgb;
    float2 envBRDF = g_brdfLut.Sample(g_brdfSampler, float2(NdotV, roughness)).rg;
    float3 specularIBL = prefiltered * (F0 * envBRDF.x + envBRDF.y);
    float3 ambient = Kd_ibl * albedo * irradiance + specularIBL;

    // 直接光（Directional / Point / Spot 複数ライト）
    float3 directTotal = float3(0.0, 0.0, 0.0);
    uint count = min(lightCount, kMaxLights);
    for (uint i = 0; i < count; ++i)
    {
        directTotal += EvaluateDirectLight(
            lights[i],
            input.worldPos,
            normal,
            viewDirection,
            albedo,
            roughness,
            metallic,
            F0,
            NdotV);
    }

    float3 lightColor = ambient + directTotal;

    return float4(lightColor, albedoSample.a * tint.a);
}
