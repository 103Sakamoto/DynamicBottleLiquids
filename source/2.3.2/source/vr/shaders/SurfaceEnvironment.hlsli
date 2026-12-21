// Effect envmap composition verified against the captured vanilla PS:
// build/audit-refraction/baseline10461/ShaderStage.Pixel-21003.txt, ops 20-65.
// These are the original colour draw's b2 values already snapshotted at b12.
#ifdef STEREO_INSTANCED
// Fallout 4 VR Effect PS b2 (22 rows): the six positional/directional fields hold one row
// per eye (native PS 0x404 reads cb2[eye+2k]), row 12 is unused, the rest are unchanged.
// Light positions stay in mesh space; the native VS forwards the raw mesh position.
cbuffer SurfaceNativeLighting : register(b12) {
    float4 NativeLightPositionXEye[2],NativeLightPositionYEye[2],NativeLightPositionZEye[2];
    float4 NativeSpotDirectionXEye[2],NativeSpotDirectionYEye[2],NativeSpotDirectionZEye[2];
    float4 NativeUnusedRow;
    float4 NativeSpotExponent,NativeSpotCosHalfPhi,NativeRadiusInverse;
    float4 NativeLightRed,NativeLightGreen,NativeLightBlue;
    float4 NativeDirectionalColour,NativePropertyColour,NativeAlphaTest;
};
static uint NativeEye=0; // set from the producer VS eye at PSMain entry
#define NativeLightPositionX NativeLightPositionXEye[NativeEye]
#define NativeLightPositionY NativeLightPositionYEye[NativeEye]
#define NativeLightPositionZ NativeLightPositionZEye[NativeEye]
#define NativeSpotDirectionX NativeSpotDirectionXEye[NativeEye]
#define NativeSpotDirectionY NativeSpotDirectionYEye[NativeEye]
#define NativeSpotDirectionZ NativeSpotDirectionZEye[NativeEye]
#else
cbuffer SurfaceNativeLighting : register(b12) {
    float4 NativeLightPositionX,NativeLightPositionY,NativeLightPositionZ;
    float4 NativeSpotDirectionX,NativeSpotDirectionY,NativeSpotDirectionZ;
    float4 NativeSpotExponent,NativeSpotCosHalfPhi,NativeRadiusInverse;
    float4 NativeLightRed,NativeLightGreen,NativeLightBlue;
    float4 NativeDirectionalColour,NativePropertyColour,NativeAlphaTest;
};
#endif
SamplerState SurfaceCubeSampler : register(s5);

float3 effectSurfaceLighting(float3 localPosition) {
    if(SurfaceEnvironment.z<.5)return NativePropertyColour.rgb;
    float3 meshPosition=mul(SimulationToMesh,float4(localPosition,1));
    float4 x=meshPosition.x-NativeLightPositionX;
    float4 y=meshPosition.y-NativeLightPositionY;
    float4 z=meshPosition.z-NativeLightPositionZ;
    float4 distance=sqrt(x*x+y*y+z*z);
    float4 fade=saturate(distance*NativeRadiusInverse);
    fade=pow(max(1-fade*fade,0.0),2.2);
    distance=max(distance,.001);
    float4 spot=saturate((x*NativeSpotDirectionX+y*NativeSpotDirectionY+z*NativeSpotDirectionZ)/distance);
    spot=saturate(1-(1-spot)/max(1-NativeSpotCosHalfPhi,1e-4));
    float4 spotPower=float4(
        NativeSpotExponent.x!=0?min(pow(max(spot.x,0.0),NativeSpotExponent.x),1):1,
        NativeSpotExponent.y!=0?min(pow(max(spot.y,0.0),NativeSpotExponent.y),1):1,
        NativeSpotExponent.z!=0?min(pow(max(spot.z,0.0),NativeSpotExponent.z),1):1,
        NativeSpotExponent.w!=0?min(pow(max(spot.w,0.0),NativeSpotExponent.w),1):1);
    fade*=spotPower;
    return NativeDirectionalColour.rgb+float3(dot(fade,NativeLightRed),dot(fade,NativeLightGreen),dot(fade,NativeLightBlue));
}

float3 surfaceEnvironment(float3 nativeEye,float3 nativeNormal,float3 localPosition,float2 spec,float normalAlpha,float baseAlpha,float falloff,float overrideSmoothness=-1) {
    // Captured native Effect ops 16-20: E - 2*N*dot(N,E). Its cube convention
    // is view based. Do not reuse/negate the corrected WORLD liquid ray here.
    float3 direction=reflect(nativeEye,nativeNormal);
    float3 reflected;
    [branch] if(SurfaceResponse.z>.5){
        // Converted BGSM glass: preserve its R spec/G smoothness controls.
        float smoothness=overrideSmoothness>=0?saturate(overrideSmoothness):saturate(spec.y*SurfaceResponse.x);
        float3 cube=Environment.SampleLevel(SurfaceCubeSampler,direction,(1-smoothness)*6).rgb;
        reflected=cube*SurfaceEnvironment.x*spec.x*SurfaceSpecular.w*SurfaceSpecular.rgb*.4;
    }else{
        // Authored Effect ops 20-24, then native source-alpha/falloff weighting.
        float3 cube=overrideSmoothness>=0?Environment.SampleLevel(SurfaceCubeSampler,direction,(1-saturate(overrideSmoothness))*6).rgb
            :Environment.Sample(SurfaceCubeSampler,direction).rgb;
        float alpha=saturate(baseAlpha*SurfaceAlpha.x*NativePropertyColour.w*falloff);
        reflected=cube*SurfaceEnvironment.x*spec.x*normalAlpha*alpha;
    }
#ifdef INVENTORY_PREVIEW
    reflected*=2.5;
#endif
    return reflected*lerp(float3(1,1,1),effectSurfaceLighting(localPosition),SurfaceEnvironment.y);
}
