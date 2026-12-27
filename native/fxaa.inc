// Shared directional edge filter. The surrounding utility pass supplies a
// linear clamp sampler and a single full-size color attachment.
R"shader(
#ifdef FXAA_HLSL
cbuffer Controls : register(b0) { float4 controls; };
Texture2D sourceColor;
SamplerState linearClamp;
float4 fetchColor(float2 p) { return sourceColor.SampleLevel(linearClamp, p, 0); }
#else
#define float2 vec2
#define float3 vec3
#define float4 vec4
layout(push_constant) uniform Controls { vec4 controls; };
layout(set=0, binding=0) uniform sampler2D sourceColor;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 resultColor;
vec4 fetchColor(vec2 p) { return textureLod(sourceColor, p, 0.0); }
#endif

float brightness(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

float4 edgeAA(float2 p, float2 pixel) {
    float4 center = fetchColor(p);
    float y = brightness(center.rgb);
    float nw = brightness(fetchColor(p - pixel).rgb);
    float se = brightness(fetchColor(p + pixel).rgb);
    float ne = brightness(fetchColor(p + float2(pixel.x, -pixel.y)).rgb);
    float sw = brightness(fetchColor(p + float2(-pixel.x, pixel.y)).rgb);
    float lowY = min(y, min(min(nw, ne), min(sw, se)));
    float highY = max(y, max(max(nw, ne), max(sw, se)));
    float3 resolved = center.rgb;
    if (highY - lowY >= max(0.045, highY * 0.14)) {
        // Follow the edge tangent. Limit the search in texture pixels to
        // preserve thin lines and reject wide taps that cross another edge.
        float2 tangent = float2(sw + se - nw - ne, nw + sw - ne - se);
        float norm = min(abs(tangent.x), abs(tangent.y)) + 0.04;
        float2 stepUV = pixel * clamp(tangent / norm, -6.0, 6.0);
        float3 nearPair = (fetchColor(p - stepUV / 6.0).rgb + fetchColor(p + stepUV / 6.0).rgb) * 0.5;
        float3 wide = nearPair * 0.5 + (fetchColor(p - stepUV * 0.5).rgb + fetchColor(p + stepUV * 0.5).rgb) * 0.25;
        float level = brightness(wide);
        resolved = (level < lowY || level > highY) ? nearPair : wide;
        if (controls.y == 2.0) resolved = center.rgb;
        if (controls.y > 1.5) {
            // Suppress isolated subpixel highlights while keeping long ink lines crisp.
            float3 pairX = fetchColor(p + float2(pixel.x,0)).rgb + fetchColor(p - float2(pixel.x,0)).rgb;
            float3 pairY = fetchColor(p + float2(0,pixel.y)).rgb + fetchColor(p - float2(0,pixel.y)).rgb;
            float3 crossMean = (pairX+pairY)*0.25;
            float contrast = abs(y-brightness(crossMean))/(highY-lowY);
            resolved += (crossMean-resolved)*smoothstep(0.18,0.75,contrast)*0.32;
        }
    }
    return float4(resolved,center.a);
}
float4 beforeShadow(float2 p, float2 pixel) {
    return fetchColor(clamp(p, pixel*0.5, float2(0.5,1.0)-pixel*0.5));
}
float4 afterShadow(float2 p, float2 pixel) {
    return fetchColor(clamp(p, pixel*0.5, float2(0.5,1.0)-pixel*0.5)+float2(0.5,0.0));
}
float maskAt(float2 p, float2 pixel) {
    float a=brightness(beforeShadow(p,pixel).rgb);
    float b=brightness(afterShadow(p,pixel).rgb);
    return clamp((a-b)/max(a,0.05),0.0,0.7);
}
float4 composite(float2 p, float2 pixel) {
    float4 color = float4(0.0,0.0,0.0,0.0);
    if (controls.x > 0.0) {
        p.x *= 0.5;
        float4 lit=beforeShadow(p,pixel);
        float4 shaded=afterShadow(p,pixel);
        float2 r=pixel*controls.x;
        float neighbor = 2.0*(maskAt(p+float2(r.x,0),pixel)+maskAt(p-float2(r.x,0),pixel)+
                             maskAt(p+float2(0,r.y),pixel)+maskAt(p-float2(0,r.y),pixel));
        neighbor += maskAt(p+r,pixel)+maskAt(p-r,pixel)+maskAt(p+float2(r.x,-r.y),pixel)+maskAt(p+float2(-r.x,r.y),pixel);
        float center = clamp(brightness(lit.rgb-shaded.rgb)/max(brightness(lit.rgb),0.05),0.0,0.7);
        float correction = (12.0*center-neighbor)/16.0;
        if (controls.y > 0.5) {
            // Two-scale coverage. Keep the dense core grounded and soften
            // silhouette transitions with a rotated outer ring.
            float2 u = r*float2(1.85,0.75);
            float2 v = r*float2(-0.75,1.85);
            float outer = (maskAt(p+u,pixel)+maskAt(p-u,pixel)+
                           maskAt(p+v,pixel)+maskAt(p-v,pixel))*0.25;
            float inner = center-correction;
            float dense = smoothstep(0.10,0.38,min(inner,outer));
            float coverage = inner+(outer-inner)*(0.32-0.24*dense);
            correction = center-min(0.72,coverage*(1.0+0.065*dense));
        }
        color = float4(clamp(shaded.rgb+lit.rgb*correction,0.0,1.0),shaded.a);
    } else {
        color = controls.y > 0.5 ? edgeAA(p,pixel) : fetchColor(p);
        if (controls.z > 0.5) {
            // A bounded luminance detail pass. Reduce sharpening at high contrast edges.
            float2 d = pixel * 1.75;
            float3 avg = 0.25*(fetchColor(p+d).rgb+fetchColor(p-d).rgb+
                               fetchColor(p+float2(d.x,-d.y)).rgb+fetchColor(p+float2(-d.x,d.y)).rgb);
            float diff = brightness(color.rgb-avg);
            color.rgb += clamp(diff*0.36,-0.018,0.018)*(1.0-smoothstep(0.04,0.18,abs(diff)));
        }
        if (controls.w > 0.5) {
            float y = brightness(color.rgb);
            // Gentle S curve with a slight chroma lift. Protect black and white.
            color.rgb += (color.rgb-y)*0.035 + (y-0.5)*y*(1.0-y)*0.14;
        }
    }
    return float4(clamp(color.rgb,0.0,1.0),color.a);
}
#ifdef FXAA_HLSL
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    uint w, h;
    sourceColor.GetDimensions(w, h);
    return composite(uv, 1.0 / float2(w, h));
}
#else
void ps_main() { resultColor = composite(uv, 1.0 / vec2(textureSize(sourceColor, 0))); }
#endif
)shader"
