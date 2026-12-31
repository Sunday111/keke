struct Camera
{
    float4 horizontal;
    float4 vertical;
    float4 depth;
    float4 distance;
};

#ifdef KLVK_OPENGL
[[vk::binding(7, 0)]] ConstantBuffer<Camera> camera;
#else
[[vk::push_constant]] Camera camera;
#endif

struct Vertex
{
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float3 normal;
    [[vk::location(2)]] float2 uv;
    [[vk::location(3)]] float3 center;
    [[vk::location(4)]] float3 size;
    [[vk::location(5)]] float2 rotation;
    [[vk::location(6)]] float4 color;
};

struct Output
{
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float3 normal : NORMAL;
};

float3 rotateZ(float3 v, float2 cs)
{
    return float3(v.x * cs.x - v.y * cs.y, v.x * cs.y + v.y * cs.x, v.z);
}

[shader("vertex")]
Output main(Vertex v)
{
    Output output;
    const float4 point = float4(v.center + rotateZ(v.position * v.size, v.rotation), 1.0);
    output.position = float4(dot(camera.horizontal, point), dot(camera.vertical, point),
                             dot(camera.depth, point), dot(camera.distance, point));
    output.color = v.color;
    output.uv = v.uv;
    output.normal = rotateZ(v.normal / max(abs(v.size), 1e-6) * sign(v.size), v.rotation);
    return output;
}
