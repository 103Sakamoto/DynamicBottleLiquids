// Captured FO4 refraction consumer: delta = (-1,+1)*0.25*B*(RG-0.5).
// This encodes the initial displacement, before native screen-edge/coverage policy.
float4 encodeNativeDistortion(float2 delta) {
    if (any((asuint(delta) & 0x7f800000u) == 0x7f800000u)) delta=0;
    // B=0 when displacement is zero so screen-edge compression cannot warp
    // zero-refraction pixels. Alpha marks valid coverage.
    float active=any(delta!=0)?1.0:0.0;
    return float4(float2(.5,.5)+float2(-4,4)*delta,active,1);
}
float2 decodeNativeDistortion(float4 field) {
    return float2(-1,1)*.25*field.z*(field.xy-.5);
}
float3 composeOpticalAppearance(float3 localLight,float3 transmission,float3 background) {
    return localLight+transmission*background;
}

