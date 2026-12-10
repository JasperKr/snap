module drawlists;

import utils;
import constants;
import camera;
import Geometry.transform;
import material;

static const uint MaxLods = 8;

public struct Vertex {
  public float3 Position;
  uint Normal;

  public float2 TexCoords;
  uint Tangent;
  uint Color;

  public half3 GetNormal() { return UnpackNormal(Normal); }
  public half4 GetTangent() { return UnpackTangent(Tangent); }
  public half4 GetColor() { return UnpackColor(Color); }
};

public struct Cluster {
  public float3 center;
  public int refined;

  public float radius;
  public float error;

  public uint VertexOffset;
  public uint VertexCount;

  public uint TriangleOffset;
  public uint TriangleCount;
};

public struct ClodGroup {
  // sphere bounds, in mesh coordinate space
  public float3 center;
  public float radius;

  // combined simplification error, in mesh coordinate space
  public float error;

  public int depth;
};

// A mesh is part of one buffer, lod's are ranges into that buffer
// this is done as an optimisation, so a mesh can be part of a big buffer storing multiple meshes
public struct Mesh {
  public StructuredBuffer<Vertex>.Handle Vertices;
  public StructuredBuffer<CullData>.Handle ClusterCullData;
  public StructuredBuffer<Cluster>.Handle Clusters;     // Parent cluster, bounds, vtx cnt and indices offset
  public StructuredBuffer<uint>.Handle ClusterVertices; // Mesh indices

  public StructuredBuffer<uint>.Handle ClusterTriangles;
  public StructuredBuffer<ClodGroup>.Handle Groups;   // Group = tree depth + bounds
  public StructuredBuffer<uint>.Handle ClusterRanges; // [Group] = cluster range

  public uint MaterialIndex;
  public uint TransformIndex;

  public float4 Bounds;

  // Range area for each lod, lod 0 is range [1 to v] and the rest is [v:N-1 to v]
  // The last lod MUST end at 0, thus lod 0 can be set to 0 to disable LOD's.
  // If a range is set to < 0, the object is culled.
  public float LodAreaRange[MaxLods];

  public bool ScreenSpaceBounds(float3 pos, out float4 aabb) {
    if (pos.z < CameraData[0].Near - Bounds.w) {
      aabb = float4(0.5);
      return false;
    }

    if (pos.z < Bounds.w + CameraData[0].Near) {
      aabb = float4(0.0, 0.0, 1.0, 1.0);
      return true;
    }

    float3 cr = pos.xyz * Bounds.w;
    float czr2 = pos.z * pos.z - Bounds.w * Bounds.w;

    float vx = sqrt(pos.x * pos.x + czr2);
    float minx = (vx * pos.x - cr.z) / (vx * pos.z + cr.x);
    float maxx = (vx * pos.x + cr.z) / (vx * pos.z - cr.x);

    float vy = sqrt(pos.y * pos.y + czr2);
    float miny = (vy * pos.y - cr.z) / (vy * pos.z + cr.y);
    float maxy = (vy * pos.y + cr.z) / (vy * pos.z - cr.y);

    float p00 = CameraData[0].ProjectionMatrix._m00;
    float p11 = CameraData[0].ProjectionMatrix._m11;

    aabb = float4(minx * p00, miny * p11, maxx * p00, maxy * p11);
    // clip space -> uv space
    aabb = aabb.xwzy * float4(0.5f) + float4(0.5f);

    return true;
  }

  public float CalculateScreenSpaceArea(float3 pos) {
    float4 bounds;
    bool visible = ScreenSpaceBounds(pos, bounds);

    if (any(bounds.xy < 0.0f) || any(bounds.zw > 1.0f)) {
      return 1.0f;
    }

    float2 size = abs(bounds.zw - bounds.xy);
    return visible ? saturate(size.y) : 0.0f;
  }

  public int CalculateLODIndex(float3 pos) {
    float area = CalculateScreenSpaceArea(pos);
    if (area <= 0.0) {
      return -1;
    }

    if (true)
      return 0;

    for (int i = 0; i < MaxLods; i++) {
      float current = LodAreaRange[i];
      if (area >= current) {
        return i;
      }

      if (current <= 0.0) {
        return -1;
      }
    }

    return -1;
  }

  public float4x4 GetTransform() { return ModelTransforms[TransformIndex].ModelMatrix; }
  public float4x4 GetNormalMatrix() { return ModelTransforms[TransformIndex].NormalMatrix; }
  public MaterialData GetMaterial() { return MaterialBuffer[MaterialIndex]; }
};

public struct DrawItem {
  public StructuredBuffer<Vertex>.Handle Vertices;
  public StructuredBuffer<CullData>.Handle ClusterCullData;
  public StructuredBuffer<Cluster>.Handle Clusters;     // Parent cluster, bounds, vtx cnt and indices offset
  public StructuredBuffer<uint>.Handle ClusterVertices; // Mesh indices
  public StructuredBuffer<uint>.Handle ClusterTriangles;
  public StructuredBuffer<ClodGroup>.Handle Groups;   // Group = tree depth + bounds
  public StructuredBuffer<uint>.Handle ClusterRanges; // [Group] = cluster range

  public uint MaterialIndex;
  public uint TransformIndex;

  public uint ArrayOffset;
  public uint MeshletCount;
  public uint PrefixOffset; // Offset into global draw array
  uint padding1;

  public float4x4 GetTransform() { return ModelTransforms[TransformIndex].ModelMatrix; }
  public float4x4 GetNormalMatrix() { return ModelTransforms[TransformIndex].NormalMatrix; }
  public MaterialData GetMaterial() { return MaterialBuffer[MaterialIndex]; }

  public uint3 GetTriangle(uint index) {
    uint idx = ClusterTriangles[index];
    return uint3(idx & 0xFFU, (idx >> 8U) & 0xFFU, (idx >> 16U) & 0xFFU);
  }

  public uint GetVertex(uint index) { return ClusterVertices[index]; }
};

public struct CullData {
  public float3 BoundingSpherePosition;
  public float BoundingSphereRadius;

  public float3 ConePosition;
  uint ConeData;

  public half4 GetCone() { return unpackSnorm4x8ToHalf(ConeData); }
};

public bool IsVisible(CullData cullData, uint transformIndex, CullMode cullmode) {
  float4x4 worldMatrix = GetModelMatrix(transformIndex);
  float4 center = mul(float4(cullData.BoundingSpherePosition, 1), worldMatrix);
  float4 coneCenter = mul(float4(cullData.ConePosition, 1), worldMatrix);

  float scale = length(float3(worldMatrix._m00, worldMatrix._m11, worldMatrix._m22));

  for (int i = 0; i < 6; ++i) {
    if (dot(center, CameraData[0].Frustum[i]) < -cullData.BoundingSphereRadius * scale) {
      return false;
    }
  }

  if (cullmode == CullMode.None) {
    return true;
  }

  float4 normalCone = cullData.GetCone();
  if (normalCone.w == 1.0) {
    return true;
  }

  float3 axis = normalize(mul(float4(normalCone.xyz, 0), worldMatrix)).xyz;
  float3 view = normalize(coneCenter.xyz - CameraData[0].Position);

  if (cullmode == CullMode.Back) {
    axis *= -1.0f;
  }

  if (dot(view, axis) >= normalCone.w) {
    return false;
  }

  return true;
}

#ifdef __DEBUG
[[Flags]]
public enum RenderError : uint32_t {
  None = 0,
  Invalid_Binary_Search_Not_Found,
  Invalid_Binary_Search_Iteration_Limit,
  Invalid_Prefix_Sum,
};

public struct RenderDebugInfo {
  public uint MeshletCount;
  public uint ModelCount;
  public uint MeshletsCulled;
  public uint ModelsCulled;

  uint3 padding;
  public uint ErrorCode;

  public uint DrawVariantCounts[9];
};

public uniform RWStructuredBuffer<RenderDebugInfo>.Handle DebugOutput;
#endif
