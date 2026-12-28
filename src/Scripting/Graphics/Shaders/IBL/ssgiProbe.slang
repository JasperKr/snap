module ssgiProbe;

public struct Cascade {
  public static const uint Resolution = 16;

  public float3 Position;
  public float3 Size;

  public StructuredBuffer<Probe>.Handle Probes;
}

public struct Probe {
  public uint Index; // 12-bit index, 3-bit cascade, active
  public uint2 TextureCoords;
};
