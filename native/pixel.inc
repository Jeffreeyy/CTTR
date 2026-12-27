R"shader(
#ifdef FXAA_HLSL
cbuffer Scene : register(b0) {
    float4 rightRay, upRay, front, nearOrigin, farOrigin, source0, tint, source1;
};
Texture2D atlas;
float4 readAt(int2 p) { return atlas.Load(int3(p,0)); }
#define blendValue lerp
#else
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define int2 ivec2
#define blendValue mix
layout(push_constant) uniform Scene {
    vec4 rightRay, upRay, front, nearOrigin, farOrigin, source0, tint, source1;
};
layout(set=0,binding=0) uniform sampler2D atlas;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 resultColor;
vec4 readAt(ivec2 p) { return texelFetch(atlas,p,0); }
#endif
float readDepth(int2 p) {
    return dot(readAt(p),float4(255.,65280.,16711680.,4278190080.));
}
float viewDistance(int2 p) {
    int2 dim=int2(rightRay.w,tint.w);
    return 16008004.0/(7992.0+readDepth(clamp(p,int2(0,0),dim-int2(1,1))+int2(dim.x,0)));
}
float occlusion(int2 p,float d,float bias) {
    float z=readDepth(p)*(1.0/4294967296.0);
    return smoothstep(bias,2.4*bias,z-d);
}
float filtered(float2 p,float d,float bias) {
    int2 i=int2(p);
    float2 f=p-floor(p);
    return blendValue(blendValue(occlusion(i,d,bias),occlusion(i+int2(1,0),d,bias),f.x),
                      blendValue(occlusion(i+int2(0,1),d,bias),occlusion(i+int2(1,1),d,bias),f.x),f.y);
}
float cascade(float3 lp,float3 origin,float span,float offset,float slope,out float weight) {
    float2 xy=lp.xy*(512./span)-origin.xy;
    weight=1.-smoothstep(222.,252.,max(abs(xy.x),abs(xy.y)));
    float result=0.;
    if (weight>0.) {
        float2 p=xy+float2(255.5+offset,255.5+upRay.w);
        float d=.5+(lp.z-origin.z)/256.;
        float bias=(.7+1.6*slope)*span/(512.*256.);
        // Average four bilinear depth comparisons in light space. Keep the
        // samples inside this tile even at the edge of a cascade.
        float radius=offset>1500. ? 1.15 : .72;
        float2 a=float2(radius,radius*.42), b=float2(-a.y,a.x);
        result=.25*(filtered(p+a,d,bias)+filtered(p-a,d,bias)+
                    filtered(p+b,d,bias)+filtered(p-b,d,bias));
    }
    return result;
}
float cubeShadow(float3 delta) {
    float3 mag=abs(delta);
    float3 f=delta;
    float face=4.;
    if (mag.x>=mag.y && mag.x>=mag.z) {f=delta.yzx;face=0.;}
    else if (mag.y>=mag.z) {f=delta.zxy;face=2.;}
    if (f.z<0.) face+=1.;
    float z=abs(f.z);
    float result=0.;
    if (z>=.24) {
        float2 p=clamp(f.xy/z*64.+63.5,0.,126.99)+float2(1024.+128.*face,upRay.w);
        result=filtered(p,.18/z,.18*(.021+.042/z)/z);
    }
    return result;
}
float3 lamp(float3 pos,float3 n,float4 src,float3 color,bool castShadow) {
    float3 v=src.xyz-pos;
    float d=dot(v,v), r=src.w*src.w;
    float3 result=float3(0.,0.,0.);
    if (d<r && r>=.01) {
        float a=1.-d/r;
        float k=max(dot(n,v)/sqrt(d+.001),0.);
        if (castShadow && front.w>0.) a*=1.-.68*cubeShadow(-v);
        result=color*a*a*(.04+.26*k);
    }
    return result;
}
// Combine both derivatives on continuous surfaces. A hard switch
// between almost equal quantized depth slopes makes flat paint sparkle.
float slopeAt(float a,float b,float z) {
    float nearest=abs(a)<abs(b)?a:b;
    float edge=smoothstep(.00035,.002,abs(a-b)/z);
    return blendValue((a+b)*.5,nearest,edge);
}
float4 shadePixel(float2 uv0) {
    float2 dim=float2(rightRay.w,tint.w);
    int2 p=int2(uv0*float2(rightRay.w,upRay.w));
    float4 base=readAt(p);
    if (p.y>=int(dim.y)) return base;
    float z=viewDistance(p);
    if (z>=1. && z<=110.) {
        float2 clip=((float2(p)+.5)/dim)*2.-1.;
        float3 ray=front.xyz+rightRay.xyz*clip.x-upRay.xyz*clip.y;
        float3 pos=ray*z;
        // Use the nearest depth neighbour on each axis to avoid bridging a silhouette.
        float l=z-viewDistance(p-int2(2,0)),r=viewDistance(p+int2(2,0))-z;
        float t=z-viewDistance(p-int2(0,2)),b=viewDistance(p+int2(0,2))-z;
        float dx=slopeAt(l,r,z),dy=slopeAt(t,b,z);
        float3 n=normalize(cross(rightRay.xyz*(4.*z/dim.x)+ray*dx,-upRay.xyz*(4.*z/dim.y)+ray*dy));
        float3 sun=normalize(float3(-.48,.84,-.27));
        float3 across=normalize(cross(sun,float3(0.,0.,1.)));
        float3 lp=float3(dot(pos,across),dot(pos,cross(sun,across)),dot(pos,sun));
        float diffuse=max(0.,dot(n,sun)), shadow=0.;
        if (front.w==1. || front.w==3.) {
            float a,bw;
            float closeMask=cascade(lp,nearOrigin.xyz,28.,0.,1.-diffuse,a);
            shadow=closeMask*a;
            if (a<1.) {
                float farMask=cascade(lp,farOrigin.xyz,92.,512.,1.-diffuse,bw);
                shadow+=farMask*bw*(1.-a);
            }
        }
        float3 gain=-float3(.068,.063,.055)*shadow;
        if (front.w>=2.) {
            float weight;
            float contact=cascade(lp,nearOrigin.xyz,28.,1792.,1.-diffuse,weight);
            // Fade on vertical surfaces and avoid stacking two full shadows.
            float ground=smoothstep(.15,.65,n.y);
            gain-=float3(.155,.145,.13)*contact*ground*weight;
        }
        if (nearOrigin.w>0.) {
            gain+=float3(1.,.94,.81)*(.064*diffuse*(1.-shadow));
            gain+=lamp(pos,n,source0,tint.rgb,true);
            float packedColor=farOrigin.w;
            float3 rgb=floor(float3(packedColor,packedColor/256.,packedColor/65536.));
            rgb-=floor(rgb/256.)*256.;
            gain+=lamp(pos,n,source1,rgb/128.,false);
        }
        base.rgb=clamp(base.rgb*(1.+clamp(gain,front.w>=2.?-.19:-.105,.22)*(1.-smoothstep(82.,110.,z))),0.,1.);
    }
    return base;
}
#ifdef FXAA_HLSL
float4 main(float4 pos:SV_Position,float2 uv:TEXCOORD0):SV_Target0 {return shadePixel(uv);}
#else
void ps_main(){resultColor=shadePixel(uv);}
#endif
)shader"
