module material;

public enum AlphaMode : uint {
  Opaque = 0,
  Mask = 1,
  Blend = 2,
};

public enum CullMode : uint {
  None = 0,
  Front = 1,
  Back = 2,
  All = 3,
};

public struct Material {
  public float4 albedoFactor;

  public float roughnessFactor;
  public float metallicFactor;
  public float reflectanceFactor;
  uint padding0;

  public float3 emissiveFactor;
  public AlphaMode alphaMode;

  public float alphaCutoff;
  public CullMode cullMode;
  public uint2 textureUVIndices;

  public Sampler2D<float4>.Handle AlbedoTexture;
  public Sampler2D<float4>.Handle NormalTexture;
  public Sampler2D<float4>.Handle MetallicRoughnessTexture;
  public Sampler2D<float>.Handle AmbientOcclusionTexture;
  public Sampler2D<float>.Handle ReflectanceTexture;
  public Sampler2D<float4>.Handle EmissiveTexture;

  public bool HasAlbedoTexture() { return uint2(AlbedoTexture).x != 0; }
  public bool HasNormalTexture() { return uint2(NormalTexture).x != 0; }
  public bool HasMetallicRoughnessTexture() { return uint2(MetallicRoughnessTexture).x != 0; }
  public bool HasAmbientOcclusionTexture() { return uint2(AmbientOcclusionTexture).x != 0; }
  public bool HasReflectanceTexture() { return uint2(ReflectanceTexture).x != 0; }
  public bool HasEmissiveTexture() { return uint2(EmissiveTexture).x != 0; }

  public half4 AlbedoOrDefault(float2 uv) { return HasAlbedoTexture() ? (half4)AlbedoTexture.Sample(uv) : half4(1.0F); }
  public half3 NormalOrDefault(float2 uv) { return HasNormalTexture() ? (half3)NormalTexture.Sample(uv).xyz : half3((half)0.5F, (half)0.5F, (half)1.0F); }
  public half2 MetallicRoughnessOrDefault(float2 uv) { return HasMetallicRoughnessTexture() ? (half2)MetallicRoughnessTexture.Sample(uv).bg : half2(1.0F); }
  public half AmbientOcclusionOrDefault(float2 uv) { return HasAmbientOcclusionTexture() ? (half)AmbientOcclusionTexture.Sample(uv).r : half(1.0F); }
  public half ReflectanceOrDefault(float2 uv) { return HasReflectanceTexture() ? (half)ReflectanceTexture.Sample(uv).r : half(1.0F); }
  public half3 EmissiveOrDefault(float2 uv) { return HasEmissiveTexture() ? (half3)EmissiveTexture.Sample(uv).rgb : half3(1.0F); }

  public half4 AlbedoOrDefault(float3 uv) { return HasAlbedoTexture() ? (half4)AlbedoTexture.SampleLevel(uv.xy, uv.z) : half4(1.0F); }
  public half3 NormalOrDefault(float3 uv) {
    return HasNormalTexture() ? (half3)NormalTexture.SampleLevel(uv.xy, uv.z).xyz : half3((half)0.5F, (half)0.5F, (half)1.0F);
  }
  public half2 MetallicRoughnessOrDefault(float3 uv) {
    return HasMetallicRoughnessTexture() ? (half2)MetallicRoughnessTexture.SampleLevel(uv.xy, uv.z).bg : half2(1.0F);
  }
  public half AmbientOcclusionOrDefault(float3 uv) {
    return HasAmbientOcclusionTexture() ? (half)AmbientOcclusionTexture.SampleLevel(uv.xy, uv.z).r : half(1.0F);
  }
  public half ReflectanceOrDefault(float3 uv) { return HasReflectanceTexture() ? (half)ReflectanceTexture.SampleLevel(uv.xy, uv.z).r : half(1.0F); }
  public half3 EmissiveOrDefault(float3 uv) { return HasEmissiveTexture() ? (half3)EmissiveTexture.SampleLevel(uv.xy, uv.z).rgb : half3(1.0F); }
};

public uniform StructuredBuffer<Material>.Handle Materials;
