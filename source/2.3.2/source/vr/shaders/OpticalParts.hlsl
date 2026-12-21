#include "DirectAlpha.hlsli"
#if defined(DIRECT_DISTANT) && !defined(INVENTORY_PREVIEW)
#define OPTICS_MODE 2
#else
#define OPTICS_MODE Optics.w
#endif
#define DBL_TUNED_WAVES
#include "LiquidHighlight.hlsli"
#include "NativeDistortion.hlsli"
// Fallout 4 VR 1.2.72 stereo BSEffectShader adapter + Desktop 2.3.2 liquid core.
#define vec2 float2
#define vec3 float3
#define vec4 float4
#define mix lerp
#define TRACE_STEPS 96
#ifndef BUBBLE_CAPACITY
#define BUBBLE_CAPACITY 256
#endif
#define BUBBLE_GROUP_CULL
#define BUBBLE_DEFORMATION
#define NUKA_SCENE_TRANSMISSION
cbuffer BottleConstants : register(b13) {
    row_major float4x4 MeshToSimulation;
    float4 EyeLocal;
    float4 uPlane;
    float4 uRings[16];
    float4 Wave;                // primary and broad amplitudes, ripple seconds, trace steps
    float4 Optics;              // glass IOR, liquid IOR, glass thickness, mode
    float4 Trace;               // max local ray length, fill fraction, refraction, unused
    float4 Absorption;
    float4 Scatter;
    float4 Emission;
    float4 GlassAbsorption;
    float4 FoamColor;
    float4 uBubbles[BUBBLE_CAPACITY];
    int uBubbleCount;
    float3 BubblePadding;
    int uRingCount;
    float uCapZ;
    float uFoam;
    int uDebug;
    float4 MeshToWorld[3];
    float4 SurfaceDirection[4];
    float4 SurfaceLight[4];
    row_major float4x4 SunMatrices[4];
    float4 SunBounds[4],SunInfo,SunSlices,SunVolume,WorldOrigin,MaterialFlags;
    float4 BubbleGroups[(BUBBLE_CAPACITY+7)/8];
    float4 WetFilm[64];
    float4 WetInfo;
    float4 WetTuning;
    float4 WaveDetail;
    float4 SurfaceEnvironment; // authored cube strength, lighting influence, LIGHTING, reserved
    row_major float3x4 SimulationToMesh;
    float4 SurfaceSpecular,SurfaceResponse,SurfaceAlpha,SurfaceFalloff;
    float4 BubbleShape[BUBBLE_CAPACITY];
    float4 LiquidGradient[16];
    float4 GradientInfo;
    int4 CpuSubmissionCounts;
    float4 DropletSize;
    float4 DropletShape;
    float4 DropletLighting;
    float4 WaveModes[3];
};
#ifdef INVENTORY_PREVIEW
// Menu models live in a separate render space. Restore optical surface detail locally
// so VR inventory previews render full raymarched liquid, waves, meniscus and bubbles.
static const float4 PreviewOptics=float4(Optics.xyz,Optics.w==3?3:0);
static const float3 PreviewDetail=float3(0,0,BubblePadding.z);
#define Optics PreviewOptics
#define BubblePadding PreviewDetail
#endif
#define uWave Wave.xyz
#define SECONDARY_WAVE_AMPLITUDE WaveDetail.x
#define PRIMARY_WAVE_GAIN WaveDetail.y
#define SECONDARY_WAVE_GAIN WaveDetail.z
#define uOptics Optics.xyz
#define uTrace Trace.xy
#define uAbsorption Absorption.xyz
#define uScatter Scatter.xyz
#define uEmission float3(0,0,0) // Native emission is applied after incident lighting.
#define uGlassAbsorption GlassAbsorption.xyz
#define uFoamColor FoamColor.xyz
// Conservative cavity box + optional radial cylinder bound.
int colorTraceSteps(){return Wave.w>0?clamp((int)Wave.w,48,96):96;}
void traceRange(float3 origin,float3 direction,int steps,out int first,out int last) {
    float radius=uRings[0].z;
    if(radius<=0)for(int i=0;i<uRingCount;i++)radius=max(radius,uRings[i].y);
    float3 low=float3(-radius,-radius,uRings[0].x),high=float3(radius,radius,uRings[uRingCount-1].x);
    float nearT=-Trace.x*.5,farT=Trace.x*.5;
    for(int axis=0;axis<3;axis++){
        if(abs(direction[axis])<1e-8){if(origin[axis]<low[axis]||origin[axis]>high[axis]){first=0;last=0;return;}}
        else{float a=(low[axis]-origin[axis])/direction[axis],b=(high[axis]-origin[axis])/direction[axis];nearT=max(nearT,min(a,b));farT=min(farT,max(a,b));}
    }
    float stepSize=Trace.x/steps;
#ifdef DBL_CYLINDER_TRACE
    const float radialSpeed2=dot(direction.xy,direction.xy);
    if(radius>0 && stepSize>0 && farT>nearT && radialSpeed2>1e-6){
        const float mid=(nearT+farT)*.5;
        const float2 relative=origin.xy+mid*direction.xy;
        const float closestT=-dot(relative,direction.xy)/radialSpeed2;
        const float2 closest=relative+closestT*direction.xy;
        const float errorPadding=.0001*(1+radius+Trace.x+max(abs(origin.x),abs(origin.y)));
        const float paddedRadius=radius+errorPadding;
        const float remaining=paddedRadius*paddedRadius-dot(closest,closest);
        if(remaining>errorPadding*paddedRadius && abs(closestT)<=Trace.x){
            const float halfWidth=sqrt(remaining/radialSpeed2)+stepSize;
            const float center=mid+closestT;
            nearT=max(nearT,center-halfWidth);
            farT=min(farT,center+halfWidth);
        }
    }
#endif
#ifndef LIQUID_RANGE_REFERENCE
    if(Trace.y>0 && Trace.y<1){
        float slope=dot(direction,uPlane.xyz);
        float height=uPlane.w+Wave.x+WaveDetail.x+Wave.y+0.06+0.0001;
        float startHeight=dot(origin,uPlane.xyz);
        if(abs(slope)>1e-8){
            float crossing=(height-startHeight)/slope;
            if(slope>0)farT=min(farT,crossing+stepSize);
            else nearT=max(nearT,crossing-stepSize);
        }else if(startHeight-abs(slope)*Trace.x*.5>height){first=0;last=0;return;}
    }
#endif
    first=clamp((int)floor((nearT+Trace.x*.5)/stepSize),0,steps);
    last=clamp((int)ceil((farT+Trace.x*.5)/stepSize),0,steps);
    last=max(first,last);
}
#define LIQUID_SCATTER_AT(p) LayeredScatter(p)
#include "LiquidCore.inc"
#include "BottleLens.hlsli"
// Explicit snapshot of the original colour-pass transform. Never bind native utility b2 here.
#ifdef STEREO_INSTANCED
// Fallout 4 VR Effect VS b2: one WorldViewProj and one ModelView per eye, selected by
// SV_InstanceID & 1. b8[0].x is the native packed-stereo factor read by every VR VS.
cbuffer NativeGeometry : register(b10) {
    row_major float4x4 StereoWorldViewProj[2];
    row_major float3x4 StereoModelView[2];
};
cbuffer NativeStereo : register(b8) { float4 StereoParameters; };
// Native packed-stereo conversion: both eyes share one double-wide target and the
// x/w transform is linear, so clip-space basis vectors use the same mapping.
float4 packStereoClip(float4 clip,uint eye){
    float s=StereoParameters.x;
    clip.x=clip.x*(2-s)*.5-clip.w*(eye?-.5:.5)*s;
    return clip;
}
#else
cbuffer NativeGeometry : register(b10) {
    row_major float4x4 WorldViewProj;
    row_major float3x4 ModelView;
};
#endif
Texture2D<float4> SurfaceNoise : register(t16);
SamplerState NoiseSampler : register(s13);
cbuffer OpticalViewport : register(b11) { float2 TargetSize; float2 ViewportOrigin; };
SamplerState SceneSampler : register(s15);
TextureCube<float4> Environment : register(t14);
SamplerState EnvironmentSampler : register(s14);
Texture2D<float4> SurfaceBase : register(t0);
Texture2D<float4> SurfaceNormal : register(t1);
Texture2D<float4> SurfaceMask : register(t7);
#define SurfaceSampler EnvironmentSampler
#include "SurfaceEnvironment.hlsli"
Texture2DArray<float> SunDepth : register(t20);
SamplerComparisonState SunSampler : register(s10);
struct VertexIn { float4 position : POSITION; float4 normal : NORMAL; float2 uv:TEXCOORD0; float4 bitangent:BINORMAL;
#ifdef STEREO_INSTANCED
    uint instance:SV_InstanceID;
#endif
};
struct VertexOut { float4 position : SV_Position; float3 local : TEXCOORD0; float3 normal : TEXCOORD1; nointerpolation float3 eye : TEXCOORD2; float3 viewNormal : TEXCOORD3; float3 worldNormal : TEXCOORD4; float3 worldIncoming : TEXCOORD5; float2 uv:TEXCOORD6; float3 worldPosition:TEXCOORD7; nointerpolation float4 clipX:TEXCOORD8; nointerpolation float4 clipY:TEXCOORD9; nointerpolation float4 clipZ:TEXCOORD10; nointerpolation float4 clipOrigin:TEXCOORD11; float3 cubeTangent:TEXCOORD12; float3 cubeBitangent:TEXCOORD13; float3 cubeNormal:TEXCOORD14; float4 cubeEyeFalloff:TEXCOORD15; nointerpolation float4 rippleWeights:TEXCOORD17;
#ifdef STEREO_INSTANCED
    float cullDistance:SV_CullDistance0; float clipDistance:SV_ClipDistance0;
    nointerpolation uint eyeIndex:TEXCOORD16;
#endif
};
VertexOut VSMain(VertexIn v) {
    VertexOut o;
#ifdef STEREO_INSTANCED
    uint eyeIndex=v.instance&1;
    float4x4 WorldViewProj=StereoWorldViewProj[eyeIndex];
    float3x4 ModelView=StereoModelView[eyeIndex];
#endif
    o.position=mul(WorldViewProj,float4(v.position.xyz,1));
    o.local=mul(MeshToSimulation,float4(v.position.xyz,1)).xyz;
    // Reuse CPU-precomputed SimulationToMesh affine inverse instead of per-vertex 3x3 inversion.
    float3 ix=float3(SimulationToMesh[0].x,SimulationToMesh[1].x,SimulationToMesh[2].x);
    float3 iy=float3(SimulationToMesh[0].y,SimulationToMesh[1].y,SimulationToMesh[2].y);
    float3 iz=float3(SimulationToMesh[0].z,SimulationToMesh[1].z,SimulationToMesh[2].z);
    float3 center=float3(SimulationToMesh[0].w,SimulationToMesh[1].w,SimulationToMesh[2].w);
    o.clipX=mul(WorldViewProj,float4(ix,0));o.clipY=mul(WorldViewProj,float4(iy,0));o.clipZ=mul(WorldViewProj,float4(iz,0));o.clipOrigin=mul(WorldViewProj,float4(center,1));
    o.normal=mul((float3x3)MeshToSimulation,v.normal.xyz*2-1);
    float3 t=float3(ModelView[0].w,ModelView[1].w,ModelView[2].w);
    float3x3 r=(float3x3)ModelView;
    float3 eye=-mul(t,r)/max(dot(r[0],r[0]),1e-8);
    if(BubblePadding.z>0)eye=float3(MeshToWorld[0].w,MeshToWorld[1].w,MeshToWorld[2].w);
    o.eye=mul(MeshToSimulation,float4(eye,1)).xyz;
#ifdef STEREO_INSTANCED
    float meshScale=sqrt(max(dot(r[0],r[0]),1e-12));
    float4 clipNormal=mul(WorldViewProj,float4(v.normal.xyz*2-1,0));
    o.viewNormal=float3(clipNormal.x/max(length(WorldViewProj[0].xyz),1e-8),clipNormal.y/max(length(WorldViewProj[1].xyz),1e-8),
        clipNormal.w/max(length(WorldViewProj[3].xyz),1e-8))*meshScale;
    o.eyeIndex=eyeIndex;
#else
    o.viewNormal=mul(r,v.normal.xyz*2-1);
#endif
    float3x3 world=float3x3(MeshToWorld[0].xyz,MeshToWorld[1].xyz,MeshToWorld[2].xyz);
    o.worldNormal=mul(world,v.normal.xyz*2-1);
    o.worldIncoming=mul(world,v.position.xyz-eye);
    o.worldPosition=mul(world,v.position.xyz*WorldOrigin.w)+WorldOrigin.xyz;o.uv=v.uv;
    float3 packedTangent=float3(v.position.w,v.normal.w*2-1,v.bitangent.w*2-1);
    o.cubeTangent=mul(r,packedTangent);
    o.cubeBitangent=mul(r,v.bitangent.xyz*2-1);
    o.cubeNormal=mul(r,v.normal.xyz*2-1);
    float3 nativePosition=mul(ModelView,float4(v.position.xyz,1));
    float3 nativeEye=-nativePosition*rsqrt(max(dot(nativePosition,nativePosition),1e-12));
    float falloff=1;
    if(SurfaceAlpha.y>.5){
        float denominator=SurfaceFalloff.y-SurfaceFalloff.x;
        float x=abs(denominator)>1e-8?saturate((abs(dot(normalize(o.cubeNormal),nativeEye))-SurfaceFalloff.x)/denominator):0;
        falloff=lerp(SurfaceFalloff.z,SurfaceFalloff.w,x*x*(3-2*x));
    }
    o.cubeEyeFalloff=float4(nativeEye,falloff);
    o.rippleWeights=reflectionRippleWeights(Wave.z);
#ifdef STEREO_INSTANCED
    float side=eyeIndex?1:-1;
    float edge=StereoParameters.x>0?o.position.w+side*o.position.x:1;
    o.cullDistance=edge;o.clipDistance=edge;
    o.position=packStereoClip(o.position,eyeIndex);
    o.clipX=packStereoClip(o.clipX,eyeIndex);o.clipY=packStereoClip(o.clipY,eyeIndex);
    o.clipZ=packStereoClip(o.clipZ,eyeIndex);o.clipOrigin=packStereoClip(o.clipOrigin,eyeIndex);
#endif
    return o;
}
float sunVisibility(float3 position){
    float2 pad=1.5/max(SunInfo.zw,1);
    for(int i=0;i<(int)SunInfo.x;i++){
        float4 p=mul(float4(position,1),SunMatrices[i]);
        if(abs(p.w)<1e-6)continue;
        float3 q=p.xyz/p.w;
        if(all(q.xy>SunBounds[i].xy+pad)&&all(q.xy<SunBounds[i].zw-pad)&&q.z>0&&q.z<1){
            return SunDepth.SampleCmpLevelZero(SunSampler,float3(q.xy,SunSlices[i]),q.z-SunInfo.y);
        }
    }
    return 1;
}
#ifdef DBL_REUSE_NORMAL_SAMPLE
float3 mappedNormal(VertexOut v,float3 n,out float4 normalSample){
    normalSample=0;
    float3 mapped=n;
    [branch] if(MaterialFlags.y>=.5){
        normalSample=SurfaceNormal.Sample(SurfaceSampler,v.uv);
        float2 xy=normalSample.xy*2-1;
#else
float3 mappedNormal(VertexOut v,float3 n){
    if(MaterialFlags.y<.5)return n;
    float2 xy=SurfaceNormal.Sample(SurfaceSampler,v.uv).xy*2-1;
#endif
    float3 dp1=ddx(v.worldIncoming),dp2=ddy(v.worldIncoming);
    float2 uv1=ddx(v.uv),uv2=ddy(v.uv);
    float3 a=cross(dp2,n),b=cross(n,dp1);
    float3 T=a*uv1.x+b*uv2.x,B=a*uv1.y+b*uv2.y;
    float scale=rsqrt(max(max(dot(T,T),dot(B,B)),1e-12));
#ifdef DBL_REUSE_NORMAL_SAMPLE
        mapped=normalize(T*scale*xy.x+B*scale*xy.y+n*sqrt(saturate(1-dot(xy,xy))));
    }
    return mapped;
#else
    return normalize(T*scale*xy.x+B*scale*xy.y+n*sqrt(saturate(1-dot(xy,xy))));
#endif
}
struct CondensationField { float mask; float height; };
CondensationField condensationField(float3 p){
    float height=saturate((p.z-WetInfo.y)*WetInfo.z);
    float angle=atan2(p.y,p.x)/6.283185307+1;
    float span=1/max(WetInfo.z,1e-5);
    float circumference=6.283185307*max(length(p.xy),span*.01);
    float spacing=max(DropletShape.x,1e-4);
    float countScale=sqrt(max(1,DropletSize.w));
    float columns=max(16,floor(48*countScale/spacing+.5));
    float rows=36*countScale/spacing;
    float2 cellSize=float2(circumference/columns,span/rows);
    float radiusUnit=min(span/72,circumference/96);
    float2 grid=float2(angle*columns,height*rows);
    float pixelSize=max(length(ddx(p)),length(ddy(p)));
    float2 cell=floor(grid);
    CondensationField field=(CondensationField)0;
    float rcpColumns=1/columns;
    float densitySat=saturate(DropletSize.w);
    int2 searchRadius=int2(ceil(DropletSize.y*float2(columns/96*(1+DropletShape.w),rows/72*DropletShape.z)*1.5+DropletShape.y*.5+.5));
    [loop] for(int y=-searchRadius.y;y<=searchRadius.y;y++){
        [loop] for(int x=-searchRadius.x;x<=searchRadius.x;x++){
            float2 neighbour=cell+float2(x,y);
            float2 wrapped=float2(neighbour.x-columns*floor(neighbour.x*rcpColumns),neighbour.y);
            float4 h4=frac(float4(wrapped.xyxy)*float4(.1031,.1030,.0973,.1099));
            h4+=dot(h4,h4.wzxy+33.33);
            float4 rnd=frac((h4.xxyz+h4.yzzw)*h4.zywx);
            if((1-rnd.z)>=densitySat) continue;
            float2 centre=neighbour+.5+DropletShape.y*(rnd.xy-.5);
            float sizeVariation=pow(max(rnd.w,1e-6),DropletSize.z);
            float radius=max(lerp(DropletSize.x,DropletSize.y,sizeVariation)*radiusUnit,1e-5);
            float largeDrop=smoothstep(.18,.75,sizeVariation);
            float verticalRadius=max(radius*lerp(1,DropletShape.z,largeDrop),1e-5);
            float2 beadPosition=(grid-centre)*cellSize/float2(radius,verticalRadius);
            beadPosition.x/=max(1-DropletShape.w*largeDrop*clamp(beadPosition.y,-1,1),.1);
            float dist2=dot(beadPosition,beadPosition);
            float edge=clamp(pixelSize/radius,.08,.5);
            float outer=1+edge;
            if(dist2>=outer*outer) continue;
            float distance=sqrt(dist2);
            float bead=1-smoothstep(1-edge,outer,distance);
            field.mask=max(field.mask,bead);
            field.height=max(field.height,bead*sqrt(saturate(1-dist2)));
        }
    }
    float fade=smoothstep(0,.04,height)*(1-smoothstep(.94,1,height))*(1-BubblePadding.y);
    field.mask*=fade;
    field.height*=fade;
    return field;
}
float3 condensationSlope(float3 normal,float3 position,float height){
    float3 dx=ddx(position),dy=ddy(position);
    float3 tangentX=cross(dy,normal),tangentY=cross(normal,dx);
    float determinant=dot(dx,tangentX);
    float3 gradient=ddx(height)*tangentX+ddy(height)*tangentY;
    float strength=.004*DropletLighting.x/max(WetInfo.z,1e-5);
    float3 slope=sign(determinant)*gradient*strength/max(abs(determinant),1e-6);
    slope*=min(1.0,1.1/max(length(slope),1e-5));
    return slope;
}
// Keep wetSample + wetCoverage directly above #ifdef DIRECT_DISTANT for WetFilmTests.cpp extraction.
float wetSample(int row,int angle){int wrapped=angle&15;return WetFilm[row*4+(wrapped>>2)][wrapped&3];}
float wetCoverage(float3 p){
    if(WetInfo.z<=0 || BubblePadding.y>=1 || Trace.y<=0 || Trace.y>=1 || OPTICS_MODE>=2)return 0;
    // Use the local history, not a global exposed-sample switch.
    float above=liquidDistance(p);
    // Pixel-scale transition meets the liquid instead of leaving a fixed dry strip.
    float contactWidth=max(fwidth(above),1e-5);
    float row=clamp((p.z-WetInfo.y)*WetInfo.z,0,15);
    float angle=(atan2(p.y,p.x)/6.283185307+1)*16;
    int r=(int)floor(row),a=(int)floor(angle);float2 f=frac(float2(angle,row));
    float wet=lerp(lerp(wetSample(r,a),wetSample(r,a+1),f.x),lerp(wetSample(min(r+1,15),a),wetSample(min(r+1,15),a+1),f.x),f.y);
    float radius=max(cavityRadius(p.z),.001);
    float wall=smoothstep(.7,.95,length(p.xy)/radius);
    return wet*wall*smoothstep(-contactWidth,contactWidth,above)*(1-BubblePadding.y)*(1-BubblePadding.x);
}
#ifdef DIRECT_DISTANT
struct PixelOut { float4 light : SV_Target0; float4 transmission : SV_Target1; };
#else
struct PixelOut { float4 light : SV_Target0; float4 transmission : SV_Target1; float4 distortion : SV_Target2; };
#endif
Texture2D<float> NativeDepth : register(t17);
#ifdef DIRECT_DISTANT
PixelOut PSMain(VertexOut v,bool front:SV_IsFrontFace) {
    if(!front)discard;
#else
PixelOut PSMain(VertexOut v) {
#endif
#ifdef STEREO_INSTANCED
    NativeEye=v.eyeIndex;
#endif
    PixelOut o;o.light=float4(0,0,0,0);o.transmission=float4(0,0,0,0);
#ifndef DIRECT_DISTANT
    o.distortion=encodeNativeDistortion(float2(0,0));
    uint nativeW=0,nativeH=0;NativeDepth.GetDimensions(nativeW,nativeH);
#endif
    float3 transmission=0;
    if(uDebug==10){o.light=float4(0,0,0,1);o.transmission=0;return o;}
    float3 light=0;float liquidPresence=0;float4 surfaceHit=0;float liquidPath=0;
    [branch] if(OPTICS_MODE<2)light=shadeBottleParts(v.local,v.normal,v.eye,transmission,liquidPresence,surfaceHit,liquidPath);
    if(uDebug==11){o.light=float4(lerp(float3(.1,0,.1),float3(0,.1,0),liquidPresence),1);o.transmission=0;return o;}
    [branch] if(OPTICS_MODE>=2 || BubblePadding.x>0){
        float filled=Trace.y<=0?0:(Trace.y>=1?1:step(dot(v.local,uPlane.xyz),uPlane.w));
        float3 glass=exp(-GlassAbsorption.rgb*Optics.z);
        float3 liquidTransmission=exp(-Absorption.rgb*2)*(1-Absorption.w);
        float3 simpleTransmission=lerp(float3(1,1,1),liquidTransmission,filled)*glass;
        float3 simpleLight=LayeredScatter(v.local)*(1-liquidTransmission)*filled*glass;
        if(OPTICS_MODE>=2){light=simpleLight;transmission=simpleTransmission;liquidPresence=filled;}
        else{liquidPresence=lerp(liquidPresence,filled,BubblePadding.x);light=lerp(light,simpleLight,BubblePadding.x);transmission=lerp(transmission,simpleTransmission,BubblePadding.x);}
    }
    float sunShadow=sunVisibility(v.worldPosition);
    float3 lighting=max(EyeLocal.rgb-SunVolume.rgb*(1-sunShadow),0.0);
    float peak=max(lighting.r,max(lighting.g,lighting.b));
    lighting*=4.0/(4.0+max(peak-1.0,0.0));
    float3 incoming=safeNormalize3(v.local-v.eye,float3(0,0,-1)),normal=safeNormalize3(v.normal,float3(0,0,1));
    float rim=fresnel(abs(dot(normal,-incoming)),Optics.x);
#ifdef DBL_REUSE_NORMAL_SAMPLE
    float4 normalSample;
    float3 surfaceN=mappedNormal(v,safeNormalize3(v.worldNormal,float3(0,0,1)),normalSample);
#else
    float3 surfaceN=mappedNormal(v,safeNormalize3(v.worldNormal,float3(0,0,1)));
#endif
    float4 baseTex=MaterialFlags.x>.5?SurfaceBase.Sample(SurfaceSampler,v.uv):float4(1,1,1,1);
    float2 specTex=MaterialFlags.z>.5?SurfaceMask.Sample(SurfaceSampler,v.uv).rg:float2(1,1);
    float maskTex=specTex.r,smoothness=specTex.g;
#ifdef DBL_REUSE_NORMAL_SAMPLE
    float normalReflection=MaterialFlags.y>.5?normalSample.a:1;
#else
    float normalReflection=MaterialFlags.y>.5?SurfaceNormal.Sample(SurfaceSampler,v.uv).a:1;
#endif
    float wet=0;
    float filmHeight=0;
    float3 dropN=surfaceN,internalN=surfaceN;
    float dropMask=0;
    bool coldActive=WetInfo.w>0 && BubblePadding.y<1 && OPTICS_MODE<2;
    [branch] if(coldActive){
        CondensationField drops=condensationField(v.local);
        wet=drops.mask;filmHeight=drops.height;dropMask=drops.mask;
        float3 slope=condensationSlope(surfaceN,v.worldPosition,drops.height);
        dropN=safeNormalize3(surfaceN-slope,surfaceN);
        internalN=safeNormalize3(surfaceN+slope*DropletLighting.w,surfaceN);
    }else if(WetInfo.w<=0){
        wet=wetCoverage(v.local);
        filmHeight=wet;
        smoothness=lerp(smoothness,max(smoothness,.98),wet*WetTuning.y);
    }
    float3 surfaceDiffuse=0;
    [unroll] for(int d=0;d<4;d++)surfaceDiffuse+=SurfaceLight[d].rgb*saturate(dot(surfaceN,SurfaceDirection[d].xyz))*(SurfaceDirection[d].w>.5?sunShadow:1);
    float3 diffuseLighting=max(EyeLocal.rgb-SunVolume.rgb,0)+surfaceDiffuse*.25;
    diffuseLighting*=4/(4+max(max(diffuseLighting.r,max(diffuseLighting.g,diffuseLighting.b))-1,0));
    float3 glassLight=0;
    if(GlassAbsorption.w>0){
        float3 glassTransmission=exp(-GlassAbsorption.rgb*Optics.z);
        float3 tint=glassTransmission/max(1-GlassAbsorption.w,.001);
        glassLight=tint*baseTex.rgb*(1-glassTransmission)*.15*diffuseLighting;
    }
    light=light*lighting+glassLight;
    float3 filmTransmission=lerp(float3(1,1,1),1-WetTuning.x+WetTuning.x*saturate(Scatter.rgb),wet);
    light*=filmTransmission;transmission*=filmTransmission;
    // Fixed clear-glass surfaceCoverage: clear glass (GlassAbsorption.w == 0) never turns opaque.
    float surfaceCoverage=MaterialFlags.x>.5?saturate(baseTex.a*saturate(GlassAbsorption.w)*.1):0;
    light=lerp(light,baseTex.rgb*diffuseLighting,surfaceCoverage);
    transmission*=1-surfaceCoverage;
    if(EyeLocal.w>0 && SurfaceEnvironment.x>0){
#ifdef DBL_REUSE_NORMAL_SAMPLE
        float2 cubeNormalXY=MaterialFlags.y>.5?normalSample.xy*2-1:float2(0,0);
#else
        float2 cubeNormalXY=MaterialFlags.y>.5?SurfaceNormal.Sample(SurfaceSampler,v.uv).xy*2-1:float2(0,0);
#endif
        float3 cubeNormal=safeNormalize3(v.cubeTangent*cubeNormalXY.x+v.cubeBitangent*cubeNormalXY.y+v.cubeNormal*sqrt(saturate(1-dot(cubeNormalXY,cubeNormalXY))),float3(0,0,1));
        float3 reflection=surfaceEnvironment(v.cubeEyeFalloff.xyz,cubeNormal,v.local,specTex,normalReflection,baseTex.a,v.cubeEyeFalloff.w);
        if(coldActive){
            float3 viewPos=-v.cubeEyeFalloff.xyz*(length(v.worldIncoming)*max(abs(WorldOrigin.w),1e-4));
            float3 slope=condensationSlope(cubeNormal,viewPos,filmHeight);
            [branch] if(dropMask>0){
                float3 dropCubeNormal=safeNormalize3(cubeNormal-slope,cubeNormal);
                float3 dropReflection=surfaceEnvironment(v.cubeEyeFalloff.xyz,dropCubeNormal,v.local,specTex,normalReflection,baseTex.a,v.cubeEyeFalloff.w,DropletLighting.z);
                reflection=lerp(reflection,dropReflection,dropMask);
            }
        }
        light+=reflection;
    }
    if(OPTICS_MODE<2){
        float3 N=surfaceN,V=-safeNormalize3(v.worldIncoming,float3(0,0,-1));
        if(dot(N,V)<0)N=-N;
        float3 outerN=dot(dropN,V)<0?-dropN:dropN;
        float3 innerN=dot(internalN,V)<0?-internalN:internalN;
        float exponent=lerp(8,64,smoothness);
        float normScale=(exponent+8)/25.132741*maskTex;
        float dropExponent=lerp(8,64,DropletLighting.z);
        float dropNormScale=(dropExponent+8)/25.132741*maskTex;
        float effectScale=1-BubblePadding.x;
        [unroll] for(int i=0;i<4;i++){
            float3 L=SurfaceDirection[i].xyz,H=L+V;
            float h2=dot(H,H);
            if(SurfaceLight[i].w>0 && h2>1e-6){
                H*=rsqrt(h2);
                float nl=saturate(dot(N,L));
                float fr=fresnel(saturate(dot(V,H)),Optics.x);
                float highlight=nl>0?(pow(saturate(dot(N,H)),exponent)*normScale*nl*fr):0;
                [branch] if(dropMask>0){
                    float outerNl=saturate(dot(outerN,L));
                    float innerNl=saturate(dot(innerN,L));
                    float outer=outerNl>0?(pow(saturate(dot(outerN,H)),dropExponent)*outerNl):0;
                    float inner=innerNl>0?(pow(saturate(dot(innerN,H)),dropExponent)*innerNl):0;
                    float dropletHighlight=(outer+DropletLighting.y*inner)*dropNormScale*fr;
                    highlight=lerp(highlight,dropletHighlight,dropMask);
                }
                if(highlight>0){
                    float3 irradiance=max(SurfaceLight[i].rgb,0)*(SurfaceDirection[i].w>.5?sunShadow:1);
                    irradiance*=4/(4+max(max(irradiance.r,max(irradiance.g,irradiance.b))-1,0));
                    light+=irradiance*highlight*effectScale;
                }
            }
        }
    }
    // Continuous screen-space derivatives in uniform control flow before per-pixel surface branch.
    float3 surfaceLocalDx=ddx(v.local),surfaceLocalDy=ddy(v.local);
    float3 surfaceWorldNDx=ddx(surfaceN),surfaceWorldNDy=ddy(surfaceN);
    if(surfaceHit.w>0 && Trace.y>0 && Trace.y<1 && OPTICS_MODE<2 && BubblePadding.y<1){
        float3 p=surfaceHit.xyz;
        float3 gradient=uPlane.xyz;
#ifndef DBL_ZERO_WAVE
        gradient-=Wave.x*cos(dot(p,WaveModes[0].xyz)+WaveModes[0].w)*WaveModes[0].xyz
                 +WaveDetail.x*cos(dot(p,WaveModes[1].xyz)+WaveModes[1].w)*WaveModes[1].xyz
                 +Wave.y*cos(dot(p,WaveModes[2].xyz)+WaveModes[2].w)*WaveModes[2].xyz;
#endif
        float bottom=uRings[0].x,top=uRings[uRingCount-1].x;
        float wall=min(cavityRadius(clamp(p.z,bottom,top))-length(p.xy),min(p.z-bottom,top-p.z));
        if(wall<0.36){
            float e=.01;
            gradient-=float3(
                meniscusHeight(p+float3(e,0,0))-meniscusHeight(p-float3(e,0,0)),
                meniscusHeight(p+float3(0,e,0))-meniscusHeight(p-float3(0,e,0)),
                meniscusHeight(p+float3(0,0,e))-meniscusHeight(p-float3(0,0,e)))*(.5/e);
        }
        float3 planeUp=safeNormalize3(uPlane.xyz,float3(0,0,1));
        float noiseMotion=liquidSurfaceNoiseStrength(Wave,WaveDetail);
        [branch] if(noiseMotion>0){
            float2 noiseUV=liquidSurfaceNoiseUV(p,Wave);
            float2 footprint=max(abs(liquidSurfaceNoiseUV(surfaceLocalDx,Wave)),abs(liquidSurfaceNoiseUV(surfaceLocalDy,Wave)))*128;
            float lod=max(0,log2(max(max(footprint.x,footprint.y),1)));
            float4 fieldA=SurfaceNoise.SampleLevel(NoiseSampler,noiseUV,lod);
            float4 fieldB=SurfaceNoise.SampleLevel(NoiseSampler,noiseUV*1.37+float2(.31,.73),lod+.455);
            float2 slope=(fieldA.xy*v.rippleWeights.x+fieldA.zw*v.rippleWeights.y+fieldB.xy*v.rippleWeights.z+fieldB.zw*v.rippleWeights.w)*.5;
            float3 perturbation=liquidSurfaceNoiseSlope(planeUp,slope,Wave,WaveDetail);
            gradient=safeNormalize3(gradient,planeUp)+perturbation*.65*noiseMotion*(1-BubblePadding.y);
        }
        float3 meshN=mul(gradient,(float3x3)MeshToSimulation);
        float3x3 world=float3x3(MeshToWorld[0].xyz,MeshToWorld[1].xyz,MeshToWorld[2].xyz);
        float3 N=safeNormalize3(mul(world,meshN),surfaceN),V=-safeNormalize3(v.worldIncoming,float3(0,0,-1));
        float pixelStep=max(length(surfaceLocalDx),length(surfaceLocalDy));
        float waveVariation=pixelStep*(WaveDetail.z+.25);
        float variation=min(max(dot(surfaceWorldNDx,surfaceWorldNDx),dot(surfaceWorldNDy,surfaceWorldNDy))+waveVariation*waveVariation,4.0);
        float roughness=liquidSurfaceRoughness(Wave,WaveDetail,variation);
        float fresnelLiquid=fresnel(saturate(dot(N,V)),Optics.y);
        float glassPath=Optics.z/max(abs(dot(normal,-incoming)),.15);
        float3 weight=surfaceHit.w*(1-surfaceCoverage)*(1-BubblePadding.x)*(1-BubblePadding.y)*(1-rim)*exp(-GlassAbsorption.rgb*glassPath);
        float3 reflected=0;
        if(EyeLocal.w>0){
            reflected=max(Environment.SampleLevel(EnvironmentSampler,reflect(-V,N),roughness*3).rgb,0);
            reflected/=max(1.0,max(reflected.r,max(reflected.g,reflected.b)));
            reflected*=lighting*fresnelLiquid;
        }
        [unroll] for(int i=0;i<4;i++){
            if(SurfaceLight[i].w>0){
                float3 irradiance=max(SurfaceLight[i].rgb,0)*(SurfaceDirection[i].w>.5?sunShadow:1);
                irradiance*=4/(4+max(max(irradiance.r,max(irradiance.g,irradiance.b))-1,0));
                reflected+=liquidHighlight(N,V,SurfaceDirection[i].xyz,irradiance,Optics.y,roughness);
            }
        }
        light+=reflected*weight;
        transmission*=1-saturate(weight*fresnelLiquid);
    }
    light+=Emission.rgb*liquidPresence;
#ifndef DIRECT_DISTANT
    if(Trace.z>0 && all(TargetSize>0)){
        float width=TargetSize.x,height=TargetSize.y;
        float2 fullSize=(nativeW>0 && nativeH>0)?float2(nativeW,nativeH):TargetSize;
        float3 n=safeNormalize3(v.viewNormal,float3(0,0,1));
        float wallPath=Optics.z/max(abs(dot(normal,-incoming)),.25);
        float glassBend=max(0.0,1.0-1.0/max(Optics.x,1.0));
        float glassShift=glassBend*(1.0-exp(-wallPath*4.0))*2.0;
        float2 shift=float2(n.x,-n.y)*Trace.z*glassShift/fullSize;
        float2 filmGradient=float2(ddx(filmHeight),ddy(filmHeight));
        shift+=(float2(n.x,-n.y)*filmHeight*3.0+clamp(filmGradient*24.0,-2.0,2.0))*WetTuning.z*min(Trace.z,3.0)/fullSize;
        float4 currentClip=v.clipOrigin+v.clipX*v.local.x+v.clipY*v.local.y+v.clipZ*v.local.z;
        float2 currentNdc=currentClip.xy/max(abs(currentClip.w),1e-6)*sign(currentClip.w);
        float2 ndcPerPixel=float2(ddx(currentNdc.x),ddy(currentNdc.y));
        float radius=cavityRadius(clamp(v.local.z,uRings[0].x,uRings[uRingCount-1].x));
        float3 lensTarget;
        if(liquidPath>0 && any(transmission>0) && liquidLensTarget(v.local,incoming,radius,Optics.y,lensTarget)){
            float4 targetClip=v.clipOrigin+v.clipX*lensTarget.x+v.clipY*lensTarget.y+v.clipZ*lensTarget.z;
            if(targetClip.w*currentClip.w>0 && abs(targetClip.w)>1e-6 && all(abs(ndcPerPixel)>1e-8)){
                float2 lensPixels=(targetClip.xy/targetClip.w-currentNdc)/ndcPerPixel;
                float coverage=smoothstep(0,.15,liquidPath);
                float endOnFade=smoothstep(.04,.25,dot(incoming.xy,incoming.xy));
                shift+=lensPixels/float2(width,height)*coverage*endOnFade*min(Trace.z/3,2);
            }
        }
        float refractionWeight=saturate(1-BubblePadding.y);
        shift*=refractionWeight;
        if(!any(transmission>1e-5))shift=0;
        o.distortion=encodeNativeDistortion(shift);
    }
#endif
    o.light=float4(light,OpticalCoverage(transmission));
    o.transmission=float4(transmission,v.position.z);
#if defined(DIRECT_DISTANT) && !defined(INVENTORY_PREVIEW)
    o.light.a=0;o.transmission.a=1;
#endif
    return o;
}

void DepthMain(VertexOut v) {
    if(uDebug==10 || uDebug==11)return;
    clip(Absorption.w-0.99999);
    clip(Trace.y-0.000001);
    float3 direction=safeNormalize3(v.local-v.eye,float3(0,0,-1));
    int steps=colorTraceSteps();
    float stepSize=Trace.x/float(steps),lengthLiquid=0;
    int first,last;traceRange(v.local,direction,steps,first,last);
    vec2 previous=boundaryFields(v.local+direction*(float(first)*stepSize-Trace.x*0.5));
    for(int j=first;j<last;j++){
        vec2 next=boundaryFields(v.local+direction*(float(j+1)*stepSize-Trace.x*0.5));
        lengthLiquid+=boundaryFraction(previous,next)*stepSize;
        previous=next;
        if(lengthLiquid>=0.15)return;
    }
    clip(lengthLiquid-0.15);
}
