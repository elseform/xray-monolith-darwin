// Same bus layout in the vertex stage, including a texture lane.
uniform float bus_scalar;
uniform float2 bus_pair[2];
uniform float4 bus_rows[2];
uniform row_major float3x4 bus_matrix;
uniform uint4 bus_unsigned[2];
uniform float4 bus_obj_hotness;
uniform float4 shader_param_1;
Texture2D bus_texture : register(t0);
SamplerState bus_sampler : register(s0);

float4 main(float4 position : POSITION) : SV_POSITION
{
    uint row = uint(position.x) & 1;
    float4 result = bus_rows[row] + bus_matrix[0] + bus_matrix[2];
    result.xy += bus_pair[row] + bus_scalar;
    result += float4(bus_unsigned[row]) + bus_obj_hotness + shader_param_1;
    return position + result + bus_texture.SampleLevel(bus_sampler, position.xy, 0);
}
