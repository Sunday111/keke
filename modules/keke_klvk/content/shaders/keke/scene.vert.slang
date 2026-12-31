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
    [[vk::location(4)]] float3 axisX;
    [[vk::location(5)]] float3 axisY;
    [[vk::location(6)]] float3 axisZ;
    [[vk::location(7)]] float4 color;
};

struct Output
{
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : COLOR0;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float3 normal : NORMAL;
};

[shader("vertex")]
Output main(Vertex v)
{
    Output output;
    const float4 point = float4(v.center + v.axisX * v.position.x + v.axisY * v.position.y + v.axisZ * v.position.z, 1.0);
    output.position = float4(dot(camera.horizontal, point), dot(camera.vertical, point),
                             dot(camera.depth, point), dot(camera.distance, point));
    output.color = v.color;
    output.uv = v.uv;
    const float3 nx = cross(v.axisY, v.axisZ);
    const float3 ny = cross(v.axisZ, v.axisX);
    const float3 nz = cross(v.axisX, v.axisY);
    output.normal = (nx * v.normal.x + ny * v.normal.y + nz * v.normal.z) * sign(dot(v.axisX, nx));
    return output;
}
