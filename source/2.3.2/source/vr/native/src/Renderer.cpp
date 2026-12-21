#include "PCH.h"
#include "Renderer.h"
#include "NativeOptics.h"
#include "SurfaceNoise.h"
#include "Performance.h"
#include <d3d11_1.h>
namespace nuka {
static void Check(HRESULT hr){if(FAILED(hr))throw std::runtime_error(std::format("D3D failure: {:08X}",unsigned(hr)));}
void Renderer::Initialize(ID3D11Device* device,const std::filesystem::path& path,UINT indices){
    Native().Initialize(device,path);
    expectedIndices=indices;
    if(extensiveLogging)Perf().Initialize(device);
    D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sd.MaxLOD=D3D11_FLOAT32_MAX;
    Check(device->CreateSamplerState(&sd,&noiseSampler));
    auto noise=MakeSurfaceNoise();D3D11_SUBRESOURCE_DATA noiseData[8]{};
    for(unsigned i=0;i<8;i++){noiseData[i].pSysMem=noise[i].data();noiseData[i].SysMemPitch=(128u>>i)*8;}
    D3D11_TEXTURE2D_DESC nt{};nt.Width=nt.Height=128;nt.MipLevels=8;nt.ArraySize=1;
    nt.Format=DXGI_FORMAT_R16G16B16A16_SNORM;nt.SampleDesc.Count=1;nt.Usage=D3D11_USAGE_IMMUTABLE;nt.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> noiseTexture;Check(device->CreateTexture2D(&nt,noiseData,&noiseTexture));
    Check(device->CreateShaderResourceView(noiseTexture.Get(),nullptr,&surfaceNoise));
    sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;sd.ComparisonFunc=D3D11_COMPARISON_LESS_EQUAL;
    Check(device->CreateSamplerState(&sd,&shadowSampler));
}
bool Renderer::Draw(ID3D11DeviceContext* ctx,Constants& drawConstants,const DrawCall& call){
    if(!surfaceNoise||ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE||call.indexCount!=expectedIndices)return false;
    ComPtr<ID3D11Buffer> vb,native,nativeLighting;UINT stride{},offset{};ctx->IAGetVertexBuffers(0,1,&vb,&stride,&offset);ctx->VSGetConstantBuffers(2,1,&native);
    if(!vb||stride!=20||!native)return false;D3D11_BUFFER_DESC desc{};native->GetDesc(&desc);if(desc.ByteWidth<224)return false;
    ctx->PSGetConstantBuffers(2,1,&nativeLighting);
    if(!nativeLighting)return false;
    D3D11_BUFFER_DESC lightingDesc{};nativeLighting->GetDesc(&lightingDesc);if(lightingDesc.ByteWidth<352)return false;
    D3D11_PRIMITIVE_TOPOLOGY topology;ctx->IAGetPrimitiveTopology(&topology);if(topology!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST)return false;
    ComPtr<ID3D11GeometryShader> gs;ComPtr<ID3D11HullShader> hs;ComPtr<ID3D11DomainShader> ds;
    ctx->GSGetShader(&gs,nullptr,nullptr);ctx->HSGetShader(&hs,nullptr,nullptr);ctx->DSGetShader(&ds,nullptr,nullptr);if(gs||hs||ds)return false;
    ID3D11RenderTargetView* targets[8]{};ctx->OMGetRenderTargets(8,targets,nullptr);
    bool singleTarget=targets[0]!=nullptr;for(int i=1;i<8;i++)if(targets[i])singleTarget=false;
    for(auto* t:targets)if(t)t->Release();if(!singleTarget)return false;
    drawConstants.trace.w=0;
    drawConstants.materialFlags={0,0,0,drawConstants.materialFlags.w};
    for(unsigned i=0;i<3;i++){
        ComPtr<ID3D11ShaderResourceView> view;ctx->PSGetShaderResources(i==2?7:i,1,&view);
        D3D11_SHADER_RESOURCE_VIEW_DESC vd{};if(view)view->GetDesc(&vd);
        (&drawConstants.materialFlags.x)[i]=vd.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D?1.f:0.f;
    }
    ID3D11ShaderResourceView* activeSun=nullptr;
    if(sunSource&&drawConstants.sunInfo.x>0){
        ComPtr<ID3D11Resource> resource;sunSource->GetResource(&resource);
        if(resource&&resource!=sunResource){
            sunArray.Reset();sunResource=resource;D3D11_SHADER_RESOURCE_VIEW_DESC vd{};sunSource->GetDesc(&vd);
            ComPtr<ID3D11Texture2D> tex;if(SUCCEEDED(resource.As(&tex))){
                D3D11_TEXTURE2D_DESC td{};tex->GetDesc(&td);
                vd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;vd.Texture2DArray={0,1,0,td.ArraySize};
                ComPtr<ID3D11Device> d;ctx->GetDevice(&d);
                if(d)d->CreateShaderResourceView(resource.Get(),&vd,&sunArray);
            }
        }
        activeSun=sunArray.Get();
    }
    if(!activeSun)drawConstants.sunInfo.x=0;
    // Effect materials bind their environment cube at t5. Validate the view;
    // never interpret a stale 2D binding as a cube. Keep engine slot t5 untouched.
    ComPtr<ID3D11ShaderResourceView> environment;
    ctx->PSGetShaderResources(5,1,&environment);
    D3D11_SHADER_RESOURCE_VIEW_DESC environmentDesc{};
    if(environment)environment->GetDesc(&environmentDesc);
    if(environmentDesc.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURECUBE)environment.Reset();
    drawConstants.eye.w=environment?1.f:0.f;
    static bool loggedCube=false,loggedMissingCube=false;
    if(environment&&!loggedCube){loggedCube=true;REX::INFO("Glass reflections: validated engine cubemap at Effect t5.");}
    if(!environment&&!loggedMissingCube){loggedMissingCube=true;REX::WARN("Glass reflection skipped for a draw: Effect t5 has no texture-cube view.");}
    if(drawConstants.optics.w>=2||Native().IsPreviewGeometry()){
        // Preserve the engine shadow & noise samplers around the direct/preview draw.
        ComPtr<ID3D11SamplerState> oldShadow,oldNoise;
        ctx->PSGetSamplers(10,1,&oldShadow);
        ctx->PSGetSamplers(13,1,&oldNoise);
        auto* sShadow=shadowSampler.Get();ctx->PSSetSamplers(10,1,&sShadow);
        auto* sNoise=noiseSampler.Get();ctx->PSSetSamplers(13,1,&sNoise);
        bool result=false;
        try{
            result=Native().DrawDistant(ctx,drawConstants,environment.Get(),activeSun,surfaceNoise.Get(),call);
        }catch(...){
            sShadow=oldShadow.Get();ctx->PSSetSamplers(10,1,&sShadow);
            sNoise=oldNoise.Get();ctx->PSSetSamplers(13,1,&sNoise);
            throw;
        }
        sShadow=oldShadow.Get();ctx->PSSetSamplers(10,1,&sShadow);
        sNoise=oldNoise.Get();ctx->PSSetSamplers(13,1,&sNoise);
        return result;
    }
    bool accepted=false;
    {NativeTiming timing(ctx,1);accepted=Native().Capture(ctx,drawConstants,environment.Get(),activeSun,surfaceNoise.Get(),shadowSampler.Get(),noiseSampler.Get());}
    Perf().CaptureResult(accepted);if(accepted)return true;
    static unsigned rejected=0;
    if(rejected++<8)REX::WARN("Native-only test: capture rejected; retaining original glass draw, no scene-copy fallback. Rejection {}",rejected);
    return false;
}
}
