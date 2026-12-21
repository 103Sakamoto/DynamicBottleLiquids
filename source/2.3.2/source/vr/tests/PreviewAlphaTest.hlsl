#include "../shaders/DirectAlpha.hlsli"
struct O {float4 light:SV_Target0;float4 transmission:SV_Target1;};
O PS(){O o;o.light=float4(.1,.1,.1,OpticalCoverage(float3(.2,.4,.6)));o.transmission=float4(.2,.4,.6,1);return o;}

