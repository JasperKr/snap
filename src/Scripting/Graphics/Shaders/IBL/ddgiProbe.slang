module ddgiProbe;

public struct Cascade {
  public static const uint Resolution = 16;

  public float3 Position;
  uint padding0;

  public float3 Size;
  uint padding1;

  public StructuredBuffer<Probe>.Handle Probes;
  uint2 padding2;
}

public struct Probe {
  public uint Index;      // 12-bit index, active
  public uint AtlasIndex; // 6-bit x, 6-bit y, 3-bit cascade

  public uint3 GetAltasCoords() {
    uint x = AtlasIndex & 0x3FU;
    uint y = (AtlasIndex >> 6U) & 0x3FU;
    uint cascade = (AtlasIndex >> 12U) & 0x7U;

    return uint3(x, y, cascade);
  }

  public uint GetIndex() { return Index & 0xFFFU; }
  public bool GetIsActive() { return (Index & 0x1000U) != 0U; }
};
