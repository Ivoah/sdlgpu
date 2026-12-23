Texture2D<float4> tex : register(t0, space2);
SamplerState samp : register(s0, space2);

struct Input {
  float3 normal : NORMAL;
  float2 uv : TEXCOORD;
};

static const float PI = 3.14159265f;

float4 main(Input input) : SV_Target {
  float theta = acos(dot(float3(0, -1, 0), input.normal)/length(input.normal));
	float brightness = theta/PI;
	float4 color = float4(brightness, brightness, brightness, 1);

  return tex.Sample(samp, input.uv);
}
