cbuffer Uniforms : register(b0, space1) {
    float4x4 mvp;
};

struct Input {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD;
};

struct Output {
	float4 color : COLOR;
	float2 uv : TEXCOORD;
	float4 position : SV_Position;
};

static const float PI = 3.14159265f;

Output main(Input input) {
	Output output;
	output.uv = input.uv;
	float theta = acos(dot(float3(0, -1, 0), input.normal)/length(input.normal));
	float brightness = theta/PI;
	output.color = float4(brightness, brightness, brightness, 1);
	output.position = mul(mvp, float4(input.position, 1.0));
	return output;
}
