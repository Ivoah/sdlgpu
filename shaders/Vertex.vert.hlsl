cbuffer Uniforms : register(b0, space1) {
    float4x4 mvp;
};

struct Input {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float2 uv : TEXCOORD;
};

struct Output {
	float3 normal : NORMAL;
	float2 uv : TEXCOORD;
	float4 position : SV_Position;
};

Output main(Input input) {
	Output output;
	output.normal = input.normal;
	output.uv = input.uv;
	output.position = mul(mvp, float4(input.position, 1.0));
	return output;
}
