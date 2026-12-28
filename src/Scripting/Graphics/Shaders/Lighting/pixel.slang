module pixel;

// TODO: Is it not better to store half's here to reduce vgpr usage?
public struct Pixel {
  public float3 Albedo;
  public float PerceptualRoughness;
  public float3 Normal;
  public float Roughness;
  public float3 Fresnel0;
  public float Metallic;
  public float NoV;
  public float LambdaV;
};
