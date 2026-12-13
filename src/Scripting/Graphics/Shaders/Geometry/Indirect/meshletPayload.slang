module meshletPayload;

public struct TaskPayload {
  public uint ClusterCount;
  public uint32_t[64] RenderInfoIndices;
  public uint16_t[64] ClusterOffset;
};
