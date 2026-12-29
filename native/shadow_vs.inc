R"(
cbuffer Projection : register(b0)
{
    float3 origin; float span;
    float3 across; float lampFace;
    float3 along; float pad0;
    float3 sun; float pad1;
};

// Keep the same operation order as Vec::dot, including at the shadow
// texel boundaries. The rasterizer clips triangles crossing a map edge.
precise float component(float3 v, float3 axis)
{
    precise float p = v.x * axis.x + v.y * axis.y + v.z * axis.z;
    return p;
}

// A shader divide can become a reciprocal multiply even with precise.
// For the two fixed half-widths, round the 24-bit significand directly.
// The shifted numerator is even and both half-divisors are odd, so
// there are no halfway cases. Keep ordinary division for other spans.
precise float scaleAxis(float x)
{
    uint bits = asuint(x);
    uint m = (bits & 0x7fffffu) | 0x800000u;
    uint shift, q;
    if ((bits & 0x7fffffffu) < 0x03800000u || (span != 28 && span != 92))
        return x * 2 / span;
    if (span == 28) {
        shift = m >= (14u << 20) ? 3u : 4u;
        q = ((m << shift) + 7u) / 14u;
    } else {
        shift = m >= (46u << 18) ? 5u : 6u;
        q = ((m << shift) + 23u) / 46u;
    }
    return asfloat(((bits & 0xff800000u) - (shift << 23)) | (q & 0x7fffffu));
}

float4 main(float3 v : POSITION) : SV_Position
{
    precise float4 p;
    if (span > 0) {
        p.x = scaleAxis(component(v, across) - origin.x);
        p.y = -scaleAxis(component(v, along) - origin.y);
        p.z = 0.5 + (component(v, sun) - origin.z) / 256;
        p.w = 1;
    } else {
        uint face = (uint)lampFace;
        float3 d = v - origin;
        float3 q = face < 2 ? d.yzx : face < 4 ? d.zxy : d;
        p = float4(q.x, -q.y, 0.18, (face & 1u) ? -q.z : q.z);
    }
    return p;
}
)"
