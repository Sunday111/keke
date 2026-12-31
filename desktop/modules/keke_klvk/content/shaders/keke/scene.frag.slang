[[vk::binding(0, 0)]] Sampler2D surface;

struct Input
{
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float3 normal : NORMAL;
};

[shader("fragment")]
float4 main(Input input) : SV_Target
{
    float4 color = input.color * surface.Sample(input.uv);
    if (color.a < 0.001) discard;
    if (dot(input.normal, input.normal) > 0)
    {
        const float3 light = normalize(float3(-0.50, -0.3, 0.85));
        const float lambert = saturate(dot(normalize(input.normal), light));
        color.rgb *= 0.5 + 0.5 * lambert;
    }
    return color;
}
