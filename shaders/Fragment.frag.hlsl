Texture2D<float4> tex : register(t0, space2);
SamplerState samp : register(s0, space2);

struct Input {
  float4 color : COLOR;
  float2 uv : TEXCOORD;
};

float4 main(Input input) : SV_Target {
  return input.color; // * tex.Sample(samp, input.uv);
}
