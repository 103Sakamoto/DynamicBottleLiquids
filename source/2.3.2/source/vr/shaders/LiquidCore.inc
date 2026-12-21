// Shared algorithm compiled as GLSL ES 3.0 and HLSL SM5 via type aliases.
// Positions, absorption lengths, cavity radii and wave amplitude use NIF local units.
// Prototype uses a procedural studio environment; game integration must supply scene lighting.
vec3 safeNormalize3(vec3 v,vec3 fallback) {
    float len2=dot(v,v);
    return len2>1e-12 ? v/sqrt(len2) : fallback;
}
int findCavityRing(float z) {
    // Profiles have 2..16 strictly ascending rings. Find the first upper
    // endpoint >= z in at most four comparisons, preserving the old interval
    // choice at exact ring heights and the original interpolation arithmetic.
    int low=1,high=uRingCount-1;
    for(int search=0;search<4;++search){
        if(low>=high)break;
        int mid=(low+high)>>1;
        if(z>uRings[mid].x)low=mid+1;else high=mid;
    }
    return low;
}
float cavityRadius(float z) {
    if(uRingCount<2 || z<uRings[0].x || z>uRings[uRingCount-1].x) return 0.0;
    int low=findCavityRing(z);
    float denom=max(uRings[low].x-uRings[low-1].x,1e-6);
    float t=(z-uRings[low-1].x)/denom;
    return mix(uRings[low-1].y,uRings[low].y,t);
}
#ifdef DBL_REUSE_RING_ENDPOINTS
float cachedCavityRadius(float z,inout vec4 endpoints) {
    if(uRingCount<2 || z<uRings[0].x || z>uRings[uRingCount-1].x) return 0.0;
    // A segment owns its upper endpoint. Crossing its lower endpoint,
    // including an exact match (except the clamped bottom ring), selects the preceding segment.
    [branch] if(z>endpoints.z || (z<=endpoints.x && (z!=endpoints.x || z!=uRings[0].x))){
        int ring=findCavityRing(z);
        endpoints=vec4(uRings[ring-1].xy,uRings[ring].xy);
    }
    float t=(z-endpoints.x)/max(endpoints.z-endpoints.x,1e-6);
    return mix(endpoints.y,endpoints.w,t);
}
#endif
float waveHeight(vec3 p) {
#ifdef DBL_ZERO_WAVE
    return 0.0;
#elif defined(DBL_TUNED_WAVES)
    return Wave.x*sin(dot(p,WaveModes[0].xyz)+WaveModes[0].w)
        +WaveDetail.x*sin(dot(p,WaveModes[1].xyz)+WaveModes[1].w)
        +Wave.y*sin(dot(p,WaveModes[2].xyz)+WaveModes[2].w);
#else
#ifdef SECONDARY_WAVE_AMPLITUDE
    float secondary=SECONDARY_WAVE_AMPLITUDE;
#ifdef LIQUID_SHARED_WAVE_PHASES
    vec2 phase=liquidWavePhases(p,uWave.y,uWave.z);
#ifdef DBL_GODRAY_MASK
    return uWave.x*PRIMARY_WAVE_GAIN*sin(phase.x)+secondary*SECONDARY_WAVE_GAIN*sin(phase.y);
#else
    return uWave.x*PRIMARY_WAVE_GAIN*sin(phase.x)+secondary*SECONDARY_WAVE_GAIN*sin(phase.y)+.3*uWave.x*PRIMARY_WAVE_GAIN*sin(dot(p,vec3(.36,-.48,.8))*uWave.y*.4+uWave.z*7.5);
#endif
#else
    return uWave.x*PRIMARY_WAVE_GAIN*sin(dot(p,vec3(.8,.6,0.0))*uWave.y+uWave.z*3.0)
        +secondary*SECONDARY_WAVE_GAIN*sin(dot(p,vec3(-.48,.64,.6))*uWave.y*1.73-uWave.z*5.1);
#endif
#else
    // Legacy standalone preview retains its matching host-side wave equation.
    return uWave.x*(sin(p.x*uWave.y+uWave.z*3.0)+.5*sin(p.y*uWave.y*1.37-uWave.z*2.3));
#endif
#endif
}
float meniscusFromWall(float wall) {
    // Cubic contact rise: flat interior joins smoothly, finite slope at glass.
    // Keep the 0.06 maximum shared by conservative tracing bounds.
    float t=clamp(1.0-wall/0.35,0.0,1.0);
    return 0.06*t*t*t;
}
float meniscusHeight(vec3 p) {
    float bottom=uRings[0].x,top=uRings[uRingCount-1].x;
    float wall=min(cavityRadius(clamp(p.z,bottom,top))-length(p.xy),min(p.z-bottom,top-p.z));
    return meniscusFromWall(wall);
}
float liquidDistance(vec3 p) { return dot(p,uPlane.xyz)-uPlane.w-waveHeight(p)-meniscusHeight(p); }
#ifdef LIQUID_SCATTER_AT
float3 LayeredScatter(float3 p){
    float3 colour=Scatter.rgb;
    [branch] if(GradientInfo.x>=2){
        float height=saturate(1+liquidDistance(p)*GradientInfo.z);
        float index=height*(GradientInfo.x-1);
        int lo=clamp((int)index,0,(int)GradientInfo.x-2);
        colour=lerp(LiquidGradient[lo].rgb,LiquidGradient[lo+1].rgb,index-lo);
    }
    return colour;
}
#endif
// Endpoint fields: negative inside the cavity / below the liquid surface.
// Clamp radius lookup to the end rings so cap crossings interpolate continuously.
vec2 boundaryFields(vec3 p) {
    float bottom=uRings[0].x, top=uRings[uRingCount-1].x;
    float radial=length(p.xy)-cavityRadius(clamp(p.z,bottom,top));
    float cavity=max(radial,max(bottom-p.z,p.z-top));
    return vec2(cavity,dot(p,uPlane.xyz)-uPlane.w-waveHeight(p)-meniscusFromWall(-cavity));
}
#ifdef DBL_REUSE_RING_ENDPOINTS
vec2 marchBoundaryFields(vec3 p,float planeDist,float surfaceBand,inout vec4 endpoints) {
    float bottom=uRings[0].x, top=uRings[uRingCount-1].x;
    float radial=length(p.xy)-cachedCavityRadius(clamp(p.z,bottom,top),endpoints);
    float cavity=max(radial,max(bottom-p.z,p.z-top));
    if(uTrace.y>=1.0 || abs(planeDist)>surfaceBand)return vec2(cavity,planeDist);
    return vec2(cavity,planeDist-waveHeight(p)-meniscusFromWall(-cavity));
}
#else
vec2 marchBoundaryFields(vec3 p,float planeDist,float surfaceBand,inout vec4 endpoints) {
    float bottom=uRings[0].x, top=uRings[uRingCount-1].x;
    float radial=length(p.xy)-cavityRadius(clamp(p.z,bottom,top));
    float cavity=max(radial,max(bottom-p.z,p.z-top));
    if(uTrace.y>=1.0 || abs(planeDist)>surfaceBand)return vec2(cavity,planeDist);
    return vec2(cavity,planeDist-waveHeight(p)-meniscusFromWall(-cavity));
}
#endif
void clipBoundary(float a,float b,inout float enter,inout float leave) {
    if(a>0.0 && b>0.0){leave=enter;return;}
    if(a>0.0)enter=max(enter,a/(a-b));
    else if(b>0.0)leave=min(leave,a/(a-b));
}
float boundaryFraction(vec2 a,vec2 b) {
    if(uTrace.y<=0.0)return 0.0;
    float enter=0.0,leave=1.0;
    clipBoundary(a.x,b.x,enter,leave);
    if(uTrace.y<1.0)clipBoundary(a.y,b.y,enter,leave);
    return max(leave-enter,0.0);
}
vec3 studio(vec3 d) {
#ifdef NUKA_SCENE_TRANSMISSION
    // Game lighting is applied by the adapter; no self-lit studio environment.
    return vec3(0.0,0.0,0.0);
#else
    vec3 c = mix(vec3(0.018,0.025,0.031), vec3(0.14,0.19,0.21), smoothstep(-0.65,0.8,d.z));
    vec3 horizontal=vec3(d.x,d.y,0.0)/max(length(d.xy),0.0001);
    float a = pow(max(dot(horizontal,normalize(vec3(-0.6,-0.8,0.0))),0.0),100.0);
    float b = pow(max(dot(horizontal,normalize(vec3(0.95,0.31,0.0))),0.0),150.0);
    float extent=1.0-smoothstep(0.65,0.95,abs(d.z));
    return c + extent*(vec3(1.0,0.88,0.7)*a*5.0 + vec3(0.4,0.8,1.0)*b*4.0);
#endif
}
float fresnel(float cosTheta,float ior) {
    float f=(ior-1.0)/(ior+1.0); f*=f;
    float g=1.0-clamp(cosTheta,0.0,1.0);
    float g2=g*g;
    return f+(1.0-f)*(g2*g2*g);
}
vec3 shadeBottleParts(vec3 p,vec3 normal,vec3 eye,out vec3 transmission,out float liquidPresence,out vec4 surfaceHit,out float liquidPath) {
    liquidPath=0.0;
    surfaceHit=vec4(0.0,0.0,0.0,0.0);
    transmission=vec3(0.0,0.0,0.0);liquidPresence=0.0;
    vec3 incoming=safeNormalize3(p-eye,vec3(0.0,0.0,-1.0)), N=safeNormalize3(normal,vec3(0.0,0.0,1.0));
    if(dot(N,incoming)>0.0) N=-N;
    float f=fresnel(dot(N,-incoming),uOptics.x);
    vec3 reflected=studio(reflect(incoming,N));
#ifndef NUKA_SCENE_TRANSMISSION
    if(p.z>uCapZ) {
        return vec3(0.29,0.035,0.025)*(0.25+0.75*max(dot(N,normalize(vec3(-1.0,-1.0,2.0))),0.0))+reflected*0.18;
    }
#endif
    // Effective air-to-liquid bending is intentionally approximate (no internal reflection tracing).
    float invIor=1.0/max(uOptics.y,1.0);
    vec3 refracted=refract(incoming,N,invIor);
    if(dot(refracted,refracted)<=1e-12) refracted=incoming;
#ifdef NUKA_SCENE_TRANSMISSION
    vec3 dir=Optics.w>0.0?incoming:safeNormalize3(mix(incoming,refracted,clamp(1.0-BubblePadding.y,0.0,1.0)),incoming);
#else
    vec3 dir=refracted;
#endif
    vec3 transmitted=studio(dir);
#ifdef NUKA_SCENE_TRANSMISSION
    transmitted=vec3(0.0,0.0,0.0);
#endif
    float lengthLiquid=0.0, topLight=0.0;
    float straightLength=0.0;
    int steps=TRACE_STEPS;
#ifdef NUKA_SCENE_TRANSMISSION
    steps=colorTraceSteps();
#endif
    float dt=uTrace.x/float(steps);
    int first=0,last=steps;
#ifdef NUKA_SCENE_TRANSMISSION
    [branch] if(uTrace.y>0.0){
    bool bent=Optics.w<=0.0 && BubblePadding.y<1.0;
    traceRange(p,dir,steps,first,last);
#ifdef DBL_ZERO_WAVE
    float waveBound=0.0;
#elif defined(DBL_TUNED_WAVES)
    float waveBound=abs(Wave.x)+abs(WaveDetail.x)+abs(Wave.y);
#else
    float waveBound=1.0;
#endif
    float dirPlaneStep=dot(dir,uPlane.xyz)*dt;
    float dirSurfaceBand=waveBound+0.06+abs(dirPlaneStep)+0.001;
    // Reuse segment endpoints: one new field evaluation per ray and step.
    vec4 endpoints=vec4(1e30,0.0,-1e30,0.0);
    bool foundSurface=false;
    if(first<last){
        float t0=float(first)*dt-uTrace.x*0.5;
        vec3 pos=p+dir*t0;
        vec3 posStep=dir*dt;
        float planeDist=dot(pos,uPlane.xyz)-uPlane.w;
        vec2 previous=marchBoundaryFields(pos,planeDist,dirSurfaceBand,endpoints);
        for(int j=first;j<last;++j){
            pos+=posStep;
            planeDist+=dirPlaneStep;
            vec2 next=marchBoundaryFields(pos,planeDist,dirSurfaceBand,endpoints);
            if(!bent && !foundSurface && uTrace.y<1.0 && previous.y>0.0 && next.y<=0.0){
                float crossing=previous.y/(previous.y-next.y);
                vec3 hit=pos-posStep*(1.0-crossing);
                if(boundaryFields(hit).x<=0.0){
                    surfaceHit=vec4(hit,exp(-max(uAbsorption.x,max(uAbsorption.y,uAbsorption.z))*lengthLiquid));
                    foundSurface=true;
                }
            }
            lengthLiquid+=boundaryFraction(previous,next)*dt;
            previous=next;
        }
    }
    if(bent){
        int straightFirst,straightLast;
        traceRange(p,incoming,steps,straightFirst,straightLast);
        if(straightFirst<straightLast){
            float incPlaneStep=dot(incoming,uPlane.xyz)*dt;
            float incSurfaceBand=waveBound+0.06+abs(incPlaneStep)+0.001;
            endpoints=vec4(1e30,0.0,-1e30,0.0);
            float t0=float(straightFirst)*dt-uTrace.x*0.5;
            vec3 pos=p+incoming*t0;
            vec3 posStep=incoming*dt;
            float planeDist=dot(pos,uPlane.xyz)-uPlane.w;
            vec2 previousStraight=marchBoundaryFields(pos,planeDist,incSurfaceBand,endpoints);
            for(int j=straightFirst;j<straightLast;++j){
                pos+=posStep;
                planeDist+=incPlaneStep;
                vec2 nextStraight=marchBoundaryFields(pos,planeDist,incSurfaceBand,endpoints);
                if(!foundSurface && uTrace.y<1.0 && previousStraight.y>0.0 && nextStraight.y<=0.0){
                    float crossing=previousStraight.y/(previousStraight.y-nextStraight.y);
                    vec3 hit=pos-posStep*(1.0-crossing);
                    if(boundaryFields(hit).x<=0.0){
                        surfaceHit=vec4(hit,exp(-max(uAbsorption.x,max(uAbsorption.y,uAbsorption.z))*straightLength));
                        foundSurface=true;
                    }
                }
                straightLength+=boundaryFraction(previousStraight,nextStraight)*dt;
                previousStraight=nextStraight;
            }
        }
    }else straightLength=lengthLiquid;
    lengthLiquid=max(lengthLiquid,straightLength);
    }
#else
    for(int j=first;j<last;++j) {
        #ifdef NUKA_SCENE_TRANSMISSION
        // Screen-space refraction must not reveal scenery through the opaque
        // liquid on the original sightline when its bent ray misses the cavity.
        vec3 straight=p+incoming*((float(j)+0.5)*dt-uTrace.x*0.5);
        float sr=Optics.w>0.0?0.0:cavityRadius(straight.z);
        if(sr>0.0 && dot(straight.xy,straight.xy)<sr*sr && uTrace.y>0.0){
            float span=max(abs(dot(incoming,uPlane.xyz))*dt,0.07);
            straightLength+=(uTrace.y>=1.0?1.0:clamp(0.5-liquidDistance(straight)/span,0.0,1.0))*dt;
        }
#endif
        #ifdef NUKA_SCENE_TRANSMISSION
        // The source glass can rasterize its far shell. Trace both sides of
        // that shell point rather than assuming it is the ray entry point.
        vec3 q=p+dir*((float(j)+0.5)*dt-uTrace.x*0.5);
#else
        vec3 q=p+dir*((float(j)+0.5)*dt);
#endif
        float r=cavityRadius(q.z);
        if(r>0.0 && dot(q.xy,q.xy)<r*r) {
            float d=liquidDistance(q);
            // Integrate a linear surface crossing over this ray segment, instead
            // of counting entire samples. This removes contour bands at the meniscus.
            float halfSpan=max(abs(dot(dir,uPlane.xyz))*dt*0.5,0.035);
            float inside=clamp(0.5-d/(2.0*halfSpan),0.0,1.0);
            if(uTrace.y<=0.0) inside=0.0;
            if(uTrace.y>=1.0) inside=1.0;
            lengthLiquid+=inside*dt;
            if(uTrace.y>0.0 && uTrace.y<1.0) topLight=max(topLight,1.0-smoothstep(0.0,max(halfSpan,0.035),abs(d)));
        }
    }
    #ifdef NUKA_SCENE_TRANSMISSION
    lengthLiquid=max(lengthLiquid,straightLength);
#endif
#endif
    liquidPath=lengthLiquid;
    liquidPresence=smoothstep(0.0,0.15,lengthLiquid);
    vec3 attenuation=exp(-uAbsorption*lengthLiquid);
#ifdef NUKA_SCENE_TRANSMISSION
    // Opacity is a coverage control in addition to optical depth. An opaque
    // profile has exactly zero transmission once the ray enters the liquid.
    attenuation*=1.0-Absorption.w*smoothstep(0.0,0.15,lengthLiquid);
#endif
#ifdef LIQUID_SCATTER_AT
    vec3 liquidScatter=LIQUID_SCATTER_AT(p);
#else
    vec3 liquidScatter=uScatter;
#endif
    vec3 liquid=transmitted*attenuation+liquidScatter*(vec3(1.0,1.0,1.0)-attenuation);
#ifdef NUKA_SCENE_TRANSMISSION
    // Finite-slab approximation: reuse the view-ray thickness to estimate a
    // representative incident path. Beer extinction is independent of the
    // artistic opaque-coverage control, which previously flattened all shading.
    if(Scatter.w>0.0){
    vec3 sigma=min(uAbsorption,vec3(2.0,3.0,4.0));
    vec3 pathTransmission=exp(-sigma*lengthLiquid*0.35);
    vec3 slabScatter=liquidScatter*(vec3(1.0,1.0,1.0)-attenuation)*(vec3(0.12,0.12,0.12)+0.88*pathTransmission)
        *(1.0-exp(-lengthLiquid*8.0));
    liquid=mix(liquid,slabScatter,Scatter.w);
    }
#endif
#ifndef NUKA_SCENE_TRANSMISSION
    liquid+=uEmission*(1.0-exp(-lengthLiquid*0.15));
#endif
#ifndef DBL_COMPACT_ZERO_BUBBLE
    // Analytic ray/sphere intersections avoid missing small bubbles between ray-march steps.
    // Centers are advanced against gravity and clipped to the liquid by the CPU.
    [branch] if(uBubbleCount>0 && uTrace.y>0.0){
    vec3 bubbleLight=vec3(0.0,0.0,0.0);
    float foamDistance=1.0,foamAlong=0.0;
#ifndef BUBBLE_CAPACITY
#define BUBBLE_CAPACITY 96
#endif
    for(int k=0;k<BUBBLE_CAPACITY;++k) {
        if(k>=uBubbleCount) break;
#ifdef BUBBLE_GROUP_CULL
        if((k&7)==0){
            vec4 bound=BubbleGroups[k>>3];
            // A zero bound permits reference/debug callers to use the brute-force path.
            if(bound.w>0){
                vec3 delta=bound.xyz-p;float projection=dot(delta,dir);
                float perpendicular=max(0.0,dot(delta,delta)-projection*projection);
                if(projection+bound.w<=0 || perpendicular>bound.w*bound.w){k+=7;continue;}
            }
        }
#endif
        bool surfaceFoam=false;
        vec3 offset=uBubbles[k].xyz-p;
        float along=dot(offset,dir), radiusBubble=uBubbles[k].w;
        float offset2=dot(offset,offset);
        float distance2=max(0.0,offset2-along*along);
        float r2=radiusBubble*radiusBubble;
        // Conservative reject before loading BubbleShape[k] (max axial stretch <= 2.5).
        if(along+radiusBubble*2.5<=0.0 || distance2>r2*6.25) continue;
#ifdef BUBBLE_DEFORMATION
        // Analytic spheroid intersection: axial radius r*s, perpendicular
        // radii r/sqrt(s), so abc=r^3. No new ray march or texture samples.
        // Zero shape keeps the original spherical calculation exactly.
        vec4 shape=BubbleShape[k];
        surfaceFoam=shape.w<0.0;shape.w=abs(shape.w);
        if(shape.w>0.0 && abs(shape.w-1.0)>.002){
            float axial=1.0/(shape.w*shape.w),perpendicular=shape.w;
            float qa=dot(offset,shape.xyz),da=dot(dir,shape.xyz);
            float A=perpendicular+(axial-perpendicular)*da*da;
            float B=perpendicular*along+(axial-perpendicular)*qa*da;
            float C=perpendicular*offset2+(axial-perpendicular)*qa*qa;
            along=B/A;distance2=max(0.0,C-B*along);
        }
#endif
        if(along>0.0 && distance2<r2) {
            float q=distance2/r2;
            if(surfaceFoam){
                if(q<foamDistance){foamDistance=q;foamAlong=along;}
                continue;
            }
            float rim=smoothstep(0.1,1.0,q);
            float edge=1.0-smoothstep(0.85,1.0,q);
            vec3 visibility=exp(-uAbsorption*min(along,lengthLiquid)*0.65);
            bubbleLight+=vec3(0.65,0.77,0.8)*(0.14+rim*0.9)*edge*visibility;
        }
    }
    // Union of projected foam footprints: internal overlapping rims disappear,
    // and duplicate bubbles cannot multiply highlight brightness.
    if(foamDistance<1.0){
        float rim=smoothstep(0.1,1.0,foamDistance);
        float edge=1.0-smoothstep(0.85,1.0,foamDistance);
        bubbleLight+=vec3(0.65,0.77,0.8)*(0.14+rim*0.9)*edge*exp(-uAbsorption*min(foamAlong,lengthLiquid)*0.65);
    }
    liquid+=bubbleLight;
    }
#endif
#ifndef NUKA_SCENE_TRANSMISSION
    liquid=mix(liquid,liquid+uFoamColor*0.45,topLight*uFoam);
#endif
    // The old unconditional pale addition made the entire surface look like foam.
    // Keep the absorbed liquid color, with only a restrained angle-dependent reflection.
    float surfaceReflection=0.0; // No repeated bright bands from ray samples near the surface.
    liquid=mix(liquid,studio(reflect(dir,uPlane.xyz)),topLight*surfaceReflection*(1.0-uFoam));
    float thickness=uOptics.z/max(abs(dot(N,-incoming)),0.15);
    vec3 glassAtten=exp(-uGlassAbsorption*thickness);
    liquid*=glassAtten;
    if(uDebug==1) return mix(vec3(0.1,0.16,0.23),vec3(0.06,0.65,0.8),clamp(lengthLiquid/5.0,0.0,1.0))+topLight*0.2;
    if(uDebug==2) return N*0.5+0.5;
    transmission=attenuation*glassAtten*(1.0-f)*(1.0-topLight*surfaceReflection*(1.0-uFoam));
    return mix(liquid,reflected,f);
}
vec3 shadeBottle(vec3 p,vec3 normal,vec3 eye) {
    vec3 transmission;
    float liquidPresence;
    vec4 surfaceHit;
    float liquidPath;
    return shadeBottleParts(p,normal,eye,transmission,liquidPresence,surfaceHit,liquidPath);
}
