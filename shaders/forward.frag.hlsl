#include "common/frame.hlsli"

[[vk::binding(0, 0)]] ConstantBuffer<FrameUniforms> frame;
[[vk::binding(3, 0)]] StructuredBuffer<PointLight> lights;
[[vk::binding(4, 0)]] StructuredBuffer<uint> tileCounts;
[[vk::binding(5, 0)]] StructuredBuffer<uint> tileIndices;
[[vk::binding(6, 0)]] StructuredBuffer<MaterialData> materials;
[[vk::binding(0, 1)]] Texture2D textures[kMaxTextures];
[[vk::binding(1, 1)]] SamplerState linearRepeatSampler;
[[vk::binding(2, 1)]] Texture2D shadowMap;
[[vk::binding(3, 1)]] SamplerState linearClampSampler;

struct PSInput {
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    nointerpolation uint materialIndex : TEXCOORD3;
};

float DistributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (kPi * denom * denom + 1e-6);
}

float GeometrySchlickGGX(float NdotX, float k) {
    return NdotX / (NdotX * (1.0 - k) + k + 1e-6);
}

float3 FresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) * pow(saturate(1.0 - cosTheta), 5.0);
}

float3 EvaluateDirectLight(float3 N, float3 V, float3 L, float3 radiance, float3 baseColor, float metallic,
                           float roughness, float3 F0) {
    float NdotL = saturate(dot(N, L));
    float NdotV = saturate(dot(N, V));
    if (NdotL <= 0.0 || NdotV <= 0.0) {
        return float3(0.0, 0.0, 0.0);
    }
    float3 H = normalize(V + L);
    float NdotH = saturate(dot(N, H));
    float HdotV = saturate(dot(H, V));
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float D = DistributionGGX(NdotH, roughness);
    float G = GeometrySchlickGGX(NdotV, k) * GeometrySchlickGGX(NdotL, k);
    float3 F = FresnelSchlick(HdotV, F0);
    float3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    float3 kD = (1.0 - F) * (1.0 - metallic);
    return (kD * baseColor / kPi + specular) * radiance * NdotL;
}

float ComputeShadow(float3 worldPosition, float3 worldNormal) {
    const float3 biasedPosition = worldPosition + worldNormal * frame.shadowParams.y;
    const float4 clip = mul(frame.lightViewProjection, float4(biasedPosition, 1.0));
    if (clip.w <= 0.0) {
        return 1.0;
    }
    const float3 ndc = clip.xyz / clip.w;
    const float2 uv = ndc.xy * 0.5 + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z < 0.0 || ndc.z > 1.0) {
        return 1.0;
    }
    const float depth = ndc.z - frame.shadowParams.z;
    const float texel = frame.shadowParams.x;
    float shadow = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float2 offset = float2(x, y) * texel;
            const float storedDepth = shadowMap.SampleLevel(linearClampSampler, uv + offset, 0.0).r;
            shadow += (depth <= storedDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

float3 SampleMappedNormal(float3 worldPosition, float3 worldNormal, float2 uv, float3 sampledNormal, float scale) {
    const float3 dp1 = ddx(worldPosition);
    const float3 dp2 = ddy(worldPosition);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ddy(uv);
    const float3 dp2perp = cross(dp2, worldNormal);
    const float3 dp1perp = cross(worldNormal, dp1);
    const float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    const float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    const float invMax = rsqrt(max(dot(T, T), dot(B, B)) + 1e-8);
    float3 tangentNormal = sampledNormal * 2.0 - 1.0;
    tangentNormal.xy *= scale;
    return normalize(T * tangentNormal.x * invMax + B * tangentNormal.y * invMax + worldNormal * tangentNormal.z);
}

float4 main(PSInput input) : SV_Target {
    MaterialData material = materials[input.materialIndex];

    const float4 baseSample = textures[material.baseColorTex].Sample(linearRepeatSampler, input.uv);
    const float3 baseColor = material.baseColorFactor.rgb * baseSample.rgb;
    const float4 ormSample = textures[material.ormTex].Sample(linearRepeatSampler, input.uv);
    const float occlusion = lerp(1.0, ormSample.r, material.occlusionStrength);
    const float roughness = clamp(material.roughnessFactor * ormSample.g, 0.04, 1.0);
    const float metallic = clamp(material.metallicFactor * ormSample.b, 0.0, 1.0);

    float3 worldNormal = normalize(input.worldNormal);
    if ((material.flags & 1u) != 0u) {
        const float3 sampledNormal = textures[material.normalTex].Sample(linearRepeatSampler, input.uv).rgb;
        worldNormal = SampleMappedNormal(input.worldPosition, worldNormal, input.uv, sampledNormal, material.normalScale);
    }

    const float3 V = normalize(frame.cameraPositionTime.xyz - input.worldPosition);
    const float3 F0 = lerp(float3(0.04, 0.04, 0.04), baseColor, metallic);
    float3 Lo = float3(0.0, 0.0, 0.0);

    // Directional light (shadowed).
    {
        const float3 L = normalize(-frame.lightDirectionIntensity.xyz);
        const float shadow = ComputeShadow(input.worldPosition, worldNormal);
        const float3 radiance = frame.lightColorShadow.rgb * frame.lightDirectionIntensity.w * shadow;
        Lo += EvaluateDirectLight(worldNormal, V, L, radiance, baseColor, metallic, roughness, F0);
    }

    // Tile-local point lights (forward+).
    const uint2 tileCoord = uint2(input.position.xy) / kTileSize;
    const uint tilesX = frame.tileGrid.y;
    const uint tilesY = frame.tileGrid.z;
    if (tileCoord.x < tilesX && tileCoord.y < tilesY) {
        const uint tileIndex = tileCoord.y * tilesX + tileCoord.x;
        const uint maxLights = frame.tileGrid.w;
        const uint lightCount = min(tileCounts[tileIndex], maxLights);
        for (uint i = 0; i < lightCount; ++i) {
            const uint lightIndex = tileIndices[tileIndex * maxLights + i];
            const PointLight light = lights[lightIndex];
            const float3 toLight = light.positionRadius.xyz - input.worldPosition;
            const float dist2 = dot(toLight, toLight);
            const float radius = light.positionRadius.w;
            const float dist = sqrt(dist2);
            if (dist >= radius) {
                continue;
            }
            const float ratio = dist / radius;
            const float window = saturate(1.0 - ratio * ratio * ratio * ratio);
            const float attenuation = (window * window) / (dist2 + 0.5);
            const float3 L = toLight / max(dist, 1e-4);
            const float3 radiance = light.colorIntensity.rgb * light.colorIntensity.w * attenuation;
            Lo += EvaluateDirectLight(worldNormal, V, L, radiance, baseColor, metallic, roughness, F0);
        }
    }

    const float3 ambient = frame.ambientExposure.rgb * baseColor * occlusion;
    const float3 emissive = material.emissiveFactor.rgb * material.emissiveFactor.w;
    return float4(ambient + Lo + emissive, 1.0);
}
