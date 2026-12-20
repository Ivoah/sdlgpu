Texture2D<float4> tex : register(t0, space2);
SamplerState samp : register(s0, space2);

float4 main(float2 uv : TEXCOORD0) : SV_Target0 {
  return tex.Sample(samp, uv);
}
