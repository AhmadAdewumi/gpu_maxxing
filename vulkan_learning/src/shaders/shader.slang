
[[vk::binding(1, 0)]]//binding =1, desc. set = 0
Sampler2D textureSampler;

struct VSInput
{
    [[vk::location(0)]]
    float2 inPosition;

    [[vk::location(1)]]
    float3 inColor;

    [[vk::location(2)]]
    float2 inTexCoord;
};

struct UniformBuffer
{
    float4x4 model;
    float4x4 view;
    float4x4 proj;
};
[[vk::binding(0, 0)]]
ConstantBuffer<UniformBuffer> ubo;

struct VSOutput
{
    float4 pos : SV_Position;
    float3 color;
    float2 fragTexCoord;
};

[shader("vertex")]
VSOutput vertMain(VSInput input)
{
    VSOutput output;

    output.pos = mul(ubo.proj, mul(ubo.view, mul(ubo.model, float4(input.inPosition, 0.0, 1.0))));
    output.color = input.inColor;
    output.fragTexCoord = input.inTexCoord;

    return output;
}

[shader("fragment")]
float4 fragMain(VSOutput vertexIn) : SV_Target
{
    return textureSampler.Sample(vertexIn.fragTexCoord);
}
