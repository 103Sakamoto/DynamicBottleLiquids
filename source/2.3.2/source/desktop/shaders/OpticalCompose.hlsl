Texture2D<float4> Background:register(t0);
Texture2D<float4> LocalLight:register(t1);
Texture2D<float4> Transmission:register(t2);
Texture2D<float4> Distortion:register(t3);
Texture2D<float> SceneDepth:register(t4);
Texture2D<float> BottleDepth:register(t5);
SamplerState LinearClamp:register(s0);
#ifdef UPSCALED_VIEWPORT
// ActiveExtent = renderViewport / fullAllocation; ModeFlags.x > 0.5 indicates
// Background and SceneDepth are already upscaled to full allocation dimensions
// while bottle optical MRTs remain in the [0..ActiveExtent] render sub-region.
cbuffer ActiveViewport:register(b11){float2 ActiveExtent;float2 ModeFlags;};
#endif
struct V {float4 position:SV_Position;float2 uv:TEXCOORD0;};
V VS(uint id:SV_VertexID){V o;o.uv=float2((id<<1)&2,id&2);o.position=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);return o;}
float4 PS(V v):SV_Target0 {
    uint2 pixel=uint2(v.position.xy);
    float4 unchanged=Background.SampleLevel(LinearClamp,v.uv,0);
    uint w,h;SceneDepth.GetDimensions(w,h);
    int2 opticalPixel=int2(pixel);
#ifdef UPSCALED_VIEWPORT
    bool postUpscale=ModeFlags.x>0.5;
    if(!postUpscale){
        if(any(v.uv>=ActiveExtent))return unchanged;
    }else{
        int2 maxOptical=max(int2(0,0),int2(floor(ActiveExtent*float2(w,h)+0.5))-1);
        opticalPixel=clamp(int2(floor((float2(pixel)+0.5)*ActiveExtent)),int2(0,0),maxOptical);
    }
#endif
    float sceneZ=SceneDepth.Load(int3(pixel,0));
    float4 d=Distortion.Load(int3(opticalPixel,0));if(d.a==0)return unchanged;
    float4 t=Transmission.Load(int3(opticalPixel,0));
    float3 local=LocalLight.Load(int3(opticalPixel,0)).rgb;
    float surfaceDepth=BottleDepth.Load(int3(opticalPixel,0));
    if(sceneZ+1e-7<surfaceDepth)return unchanged;
    // Opaque pixels or zero displacement bypass native screen-edge compression and background fetch.
    [branch] if(all(t.rgb==0))
        return float4(local,unchanged.a);
    [branch] if(d.b<=0||all(d.rg==.5))
        return float4(local+t.rgb*unchanged.rgb,unchanged.a);
    // FO4 native initial displacement and screen-edge policy, in UV coordinates.
    float2 delta=float2(-1,1)*.25*d.b*(d.rg-.5);
#ifdef UPSCALED_VIEWPORT
    float2 shifted=postUpscale?(v.uv+delta/max(ActiveExtent,1e-4)):((v.uv+delta)/ActiveExtent);
#else
    float2 shifted=v.uv+delta;
#endif
    float2 edge=shifted;
    edge=lerp(edge,(edge-.85)*.78+.85,step(.85,shifted));
    edge=lerp(edge,.15-(.15-shifted)*.78,1-step(.15,shifted));
    shifted=lerp(shifted,edge,d.b);
#ifdef UPSCALED_VIEWPORT
    if(!postUpscale)shifted*=ActiveExtent;
#endif
    // Reuse the background sample only when the displacement is exactly zero.
    [branch] if(all(shifted==v.uv))
        return float4(local+t.rgb*unchanged.rgb,unchanged.a);

    bool valid=all(shifted>=0)&&all(shifted<=1);
#ifdef UPSCALED_VIEWPORT
    // Bilinear footprint must stay inside the populated render region when pre-upscale.
    if(!postUpscale)
        valid=valid&&all(shifted>=.5/float2(w,h))&&all(shifted<=ActiveExtent-.5/float2(w,h));
#endif
    // Coverage belongs to the destination pixel. A cylinder lens may sample
    // background beyond the bottle silhouette; scene depth validates that ray.
    // Use the existing native depth, including intervening foreground coverage.
    float3 scene=valid?Background.SampleLevel(LinearClamp,shifted,0).rgb:unchanged.rgb;
    return float4(local+t.rgb*scene,unchanged.a);
}

#ifdef REGION_COMPOSE
ByteAddressBuffer RegionArgs:register(t6);
RWTexture2D<float4> RegionOutput:register(u0);
[numthreads(8,8,1)]void CS(uint3 id:SV_DispatchThreadID){
 uint4 r=RegionArgs.Load4(12);uint2 p=r.xy+id.xy;
 if(any(p>=r.zw))return;
 uint w,h;Background.GetDimensions(w,h);V v;v.position=float4(float2(p)+.5,0,1);v.uv=(float2(p)+.5)/float2(w,h);
 RegionOutput[p]=PS(v);
}
#endif
