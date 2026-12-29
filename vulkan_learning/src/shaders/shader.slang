
struct VSInput
{
    [[vk::location(0)]]
    float2 inPosition;
    
    [[vk::location(1)]]
    float3 inColor;
};

struct VSOutput
{
    float4 pos : SV_Position;
    float3 color;
};

[shader("vertex")]
VSOutput vertMain(VSInput input)
{
    VSOutput output;

    output.pos = float4(input.inPosition, 0.0, 1.0);
    output.color = input.inColor;

    return output;
}

[shader("fragment")]
float4 fragMain(VSOutput vertexIn) : SV_Target
{
    return float4(vertexIn.color, 1.0);
}
