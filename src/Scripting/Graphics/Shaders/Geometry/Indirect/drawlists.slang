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

public struct Meshlet {
  public uint VertexOffset;
  public uint TriangleOffset;

  public uint VertexCount;
  public uint TriangleCount;
};

// A mesh is part of one buffer, lod's are ranges into that buffer
// this is done as an optimisation, so a mesh can be part of a big buffer storing multiple meshes
public struct Mesh {
  public StructuredBuffer<Vertex>.Handle Vertices;
  public StructuredBuffer<CullData>.Handle MeshletCullData;
  public StructuredBuffer<Meshlet>.Handle Meshlets;
  public StructuredBuffer<uint>.Handle MeshletVertices;

  public float4 Bounds;
  public StructuredBuffer<uint>.Handle MeshletTriangles;

  public uint MaterialIndex;
  public uint TransformIndex;

  public uint2 LodMeshletRanges[MaxLods];

  // Range area for each lod, lod 0 is range [1 to v] and the rest is [v:N-1 to v]
  // The last lod MUST end at 0, thus lod 0 can be set to 0 to disable LOD's.
  // If a range is set to < 0, the object is culled.
  public float LodAreaRange[MaxLods];

  public bool ScreenSpaceBounds(float3 pos, out float4 aabb) {
    if (pos.z < Bounds.w + CameraData[0].Near) {
      aabb = float4(0.5);
      return false;
    }

    float3 cr = pos.xyz * Bounds.w;
    float czr2 = pos.z * pos.z - Bounds.w * Bounds.w;

    float vx = sqrt(pos.x * pos.x + czr2);
    float minx = (vx * pos.x - cr.z) / (vx * pos.z + cr.x);
    float maxx = (vx * pos.x + cr.z) / (vx * pos.z - cr.x);

    float vy = sqrt(pos.y * pos.y + czr2);
    float miny = (vy * pos.y - cr.z) / (vy * pos.z + cr.y);
    float maxy = (vy * pos.y + cr.z) / (vy * pos.z - cr.y);

    aabb = float4(minx * CameraData[0].ProjectionMatrix._m00, miny * CameraData[0].ProjectionMatrix._m11, maxx * CameraData[0].ProjectionMatrix._m00,
                  maxy * CameraData[0].ProjectionMatrix._m11);
    // clip space -> uv space
    aabb = aabb.xwzy * float4(0.5f, -0.5f, 0.5f, -0.5f) + float4(0.5f);

    return true;
  }

  public float CalculateScreenSpaceArea(float3 pos) {
    float4 bounds;
    bool visible = ScreenSpaceBounds(pos, bounds);
    float2 size = bounds.zw - bounds.xy;
    return visible ? saturate(size.x * size.y) : 0.0;
  }

  public int CalculateLODIndex(float3 pos) {
    float area = CalculateScreenSpaceArea(pos);
    if (area == 0.0) {
      return -1;
    }

    float previous = 1.0;

    for (int i = 0; i < MaxLods; i++) {
      float current = LodAreaRange[i];
      if (area <= previous && area >= current) {
        return i;
      }

      if (current < 0.0) {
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
  public StructuredBuffer<Meshlet>.Handle Meshlets;
  public StructuredBuffer<CullData>.Handle MeshletCullData;
  public StructuredBuffer<uint>.Handle MeshletVertices;
  public StructuredBuffer<uint>.Handle MeshletTriangles;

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
    uint idx = MeshletTriangles[index];
    return uint3(idx & 0xFFU, (idx >> 8U) & 0xFFU, (idx >> 16U) & 0xFFU);
  }

  public uint GetVertex(uint index) { return MeshletVertices[index]; }
};

public struct CullData {
  public float3 BoundingSpherePosition;
  public float BoundingSphereRadius;

  public float3 ConePosition;
  uint ConeData;

  public half4 GetCone() { return unpackSnorm4x8ToHalf(ConeData); }
};
