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

Texture2D g_texture : register(t0);
Texture2D<float> g_shadowMap : register(t1);
Texture2D normalMap : register(t2);
Texture2D roughnessMap : register(t4);
Texture2D metallicMap : register(t5);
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
};

float4 LitBasicPS(PSIn input) : SV_Target
{

    float3 vertexNormal = normalize(input.normalW);
    float3 tangent = normalize(input.tangentW - vertexNormal * dot(vertexNormal, input.tangentW));
    float3 bitangent = normalize(cross(vertexNormal, tangent) * input.tangentSign);
    float3 tangentNormal = normalMap.Sample(g_sampler, input.uv).xyz * 2.0 - 1.0;
    float3 normal = normalize(tangentNormal.x * tangent + tangentNormal.y * bitangent + tangentNormal.z * vertexNormal);

    float3 lightDirection = normalize(-mainLightDirection.xyz);
    float3 viewDirection = normalize(cameraPosition.xyz - input.worldPos);
    float3 halfVector = normalize(lightDirection + viewDirection);

    float NdotL = saturate(dot(normal, lightDirection));
    float NdotV = saturate(dot(normal, viewDirection));
    float NdotH = saturate(dot(normal, halfVector));
    float VdotH = saturate(dot(viewDirection, halfVector));

    float4 albedoSample = g_texture.Sample(g_sampler, input.uv);
    float3 albedo = albedoSample.rgb * tint.rgb;
    float roughness = roughnessMap.Sample(g_sampler, input.uv).g;
    roughness = clamp(roughness, 0.04, 1.0);
    float metallic = metallicMap.Sample(g_sampler, input.uv).b;
    float shadow = SampleShadow(input.worldPos);
    float3 irradiance = g_irradianceTexture.Sample(g_sampler, normal).rgb;

    float3 F0 = lerp(
        float3(0.04, 0.04, 0.04),
        albedo,
        metallic
    );  
    // 直接光用Fresnel
    float3 Ks = FresnelSchlick(VdotH, F0);
    float3 Kd = (1.0 - Ks) * (1.0 - metallic);

    // 環境光用Fresnel
    float3 F_ibl = FresnelSchlick(NdotV, F0);
    float3 Kd_ibl = (1.0 - F_ibl) * (1.0 - metallic);

    // 直接光
    float3 diffuse = Kd * albedo / PI;
    float3 specular = BRDF(NdotL, NdotV, NdotH, VdotH, F0, roughness);

    // 環境光
    uint prefilterWidth, prefilterHeight, prefilterMips;
    g_prefilterTexture.GetDimensions(0, prefilterWidth, prefilterHeight, prefilterMips);
    float prefilterLod = prefilterMips > 1 ? roughness * float(prefilterMips - 1) : 0.0;
    float3 reflection = reflect(-viewDirection, normal);
    float3 prefiltered = g_prefilterTexture.SampleLevel(g_brdfSampler, reflection, prefilterLod).rgb;
    float2 envBRDF = g_brdfLut.Sample(g_brdfSampler, float2(NdotV, roughness)).rg;
    float3 specularIBL = prefiltered * (F0 * envBRDF.x + envBRDF.y);
    float3 ambient = Kd_ibl * albedo * irradiance + specularIBL;
    
    float3 directLight =(diffuse + specular) * NdotL * shadow;

    float3 lightColor = ambient + mainLightColor.rgb * mainLightColor.a * directLight;
    
    return float4(lightColor, albedoSample.a * tint.a);   
}
