module camera;

public enum ProjectionType {
  Perspective,
  Orthographic,
};

public struct _CameraData {
  public float4x4 ViewMatrix;
  public float4x4 InverseViewMatrix;
  public float4x4 ProjectionMatrix;
  public float4x4 InverseProjectionMatrix;
  public float4x4 ViewProjectionMatrix;
  public float4x4 InverseViewProjectionMatrix;
  public float4x4 RotationProjectionMatrix;
  public float4x4 InverseRotationProjectionMatrix;

  public float3 Position;
  public float Near;

  public float Far;
  public float NearMulFar;
  public float FarMinusNear;

  // [Projection type: 0-0]
  // [History invalidated 1-1]
  // [Cascade count 2-9]
  // [Specular enabled 10-10]
  uint Settings;

  public float2 Jitter;

  public float4 Frustum[6];

  public float3 GetForward() { return -normalize(ViewMatrix[2].xyz); }
  public float3 GetRight() { return normalize(ViewMatrix[0].xyz); }
  public float3 GetUp() { return normalize(ViewMatrix[1].xyz); }

  public float GetDistance(float2 uvs, float depth) { return distance(GetWorldPosition(uvs, depth), Position); }

  public float3 GetWorldPosition(float2 uv, float depth) {
    float4 clipPos = float4(uv * 2.0 - 1.0, depth, 1.0);
    float4 worldPos = mul(clipPos, InverseViewProjectionMatrix);
    return worldPos.xyz / worldPos.w;
  }

  public float4 Project(float3 position) { return mul(ViewProjectionMatrix, float4(position, 1.0)); }
  public float3 ProjectToClip(float3 position) {
    float4 ndc = mul(ViewProjectionMatrix, float4(position, 1.0));
    float3 clip = ndc.xyz / ndc.w;
    return clip * 0.5 + 0.5;
  }
  public float3 ClipToView(float3 position) {
    float3 ndc = position * 2.0 - 1.0;
    float4 view = mul(InverseProjectionMatrix, float4(ndc, 1.0));
    return view.xyz / view.w;
  }

  public float3 WorldToView(float3 position) {
    float4 view = mul(ViewMatrix, float4(position, 1.0));
    return view.xyz;
  }

  public float3 ViewToWorld(float3 position) {
    float4 view = mul(InverseViewMatrix, float4(position, 1.0));
    return view.xyz;
  }

  public float3 GetRayDirection(float2 uv) {
    float4 clipPos = float4(uv * 2.0 - 1.0, 1.0, 1.0);
    float4 worldPos = mul(clipPos, InverseRotationProjectionMatrix);
    return normalize(worldPos.xyz);
  }

  public float3 GetPreviousNDC(float3 worldPos) {
    float4 clipPos = mul(CameraData[1].ViewProjectionMatrix, float4(worldPos, 1.0));
    return clipPos.xyz / clipPos.w;
  }

  public float3 ReprojectToPreviousNDC(float2 uv, float depth) {
    float3 worldPos = GetWorldPosition(uv, depth);
    return GetPreviousNDC(worldPos);
  }

  public float3 GetPreviousUVs(float3 worldPos) {
    float4 clipPos = mul(CameraData[1].ViewProjectionMatrix, float4(worldPos, 1.0));
    clipPos.xyz /= clipPos.w;
    return clipPos.xyz * 0.5f + 0.5f;
  }

  public float3 ReprojectToPreviousUVs(float2 uv, float depth) {
    float3 worldPos = GetWorldPosition(uv, depth);
    return GetPreviousUVs(worldPos);
  }

  public ProjectionType GetProjectionType() { return ProjectionType(Settings & 1); }
  public bool HistoryInvalidated() { return (Settings & 2) != 0; }
  public bool SpecularEnabled() { return (Settings & 4) != 0; }
  public bool DepthOnly() { return (Settings & 8) != 0; }
  public bool ForceOpaque() { return (Settings & 16) != 0; }
};

public uniform StructuredBuffer<_CameraData>.Handle CameraData;

// Reverse-Z
public static const float DepthFarPlane = 0.0;
public static const float DepthNearPlane = 1.0;
