#pragma once
#include "SceneColour.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>
namespace nuka {
class ForwardScene {
    template<class T>using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11Resource> identity;
    Ptr<ID3D11Texture2D> copy;
    Ptr<ID3D11ShaderResourceView> view;
    Ptr<ID3D11Buffer> boundsBuffer;
    float bounds[4]{};
    unsigned frame=~0u;
    D3D11_VIEWPORT viewport{};
public:
    ID3D11ShaderResourceView* Snapshot(ID3D11DeviceContext* c,ID3D11RenderTargetView* rt,unsigned f,ID3D11Buffer** outBounds=nullptr){
        if(outBounds)*outBounds=nullptr;
        if(!rt||c->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE)return nullptr;
        Ptr<ID3D11Resource> source;rt->GetResource(&source);
        Ptr<ID3D11Texture2D> tex;if(FAILED(source.As(&tex)))return nullptr;
        D3D11_TEXTURE2D_DESC td{};tex->GetDesc(&td);
        D3D11_RENDER_TARGET_VIEW_DESC rd{};rt->GetDesc(&rd);
        if(!SupportedSceneColour(td.Format)||td.ArraySize!=1||td.MipLevels!=1||td.SampleDesc.Count!=1||rd.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D)return nullptr;
        UINT n=1;D3D11_VIEWPORT vp{};c->RSGetViewports(&n,&vp);if(n!=1||td.Width==0||td.Height==0)return nullptr;
        Ptr<ID3D11Device> d;
        if(source!=identity){
            c->GetDevice(&d);
            td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;td.CPUAccessFlags=0;td.MiscFlags=0;
            Ptr<ID3D11Texture2D> next;Ptr<ID3D11ShaderResourceView> nextView;
            if(FAILED(d->CreateTexture2D(&td,nullptr,&next))||FAILED(d->CreateShaderResourceView(next.Get(),nullptr,&nextView)))return nullptr;
            copy=next;view=nextView;identity=source;frame=~0u;
        }
        const float invW=1.f/float(td.Width),invH=1.f/float(td.Height);
        float nextBounds[4]{
            std::clamp((vp.TopLeftX+.5f)*invW,0.f,1.f),
            std::clamp((vp.TopLeftY+.5f)*invH,0.f,1.f),
            std::clamp((vp.TopLeftX+vp.Width-.5f)*invW,0.f,1.f),
            std::clamp((vp.TopLeftY+vp.Height-.5f)*invH,0.f,1.f)
        };
        if(nextBounds[2]<nextBounds[0])nextBounds[0]=nextBounds[2]=std::clamp((vp.TopLeftX+vp.Width*.5f)*invW,0.f,1.f);
        if(nextBounds[3]<nextBounds[1])nextBounds[1]=nextBounds[3]=std::clamp((vp.TopLeftY+vp.Height*.5f)*invH,0.f,1.f);
        if(!boundsBuffer||std::memcmp(bounds,nextBounds,sizeof(bounds))!=0){
            if(!d)c->GetDevice(&d);
            D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(nextBounds);bd.Usage=D3D11_USAGE_IMMUTABLE;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA init{nextBounds,0,0};
            Ptr<ID3D11Buffer> nextBuf;
            if(SUCCEEDED(d->CreateBuffer(&bd,&init,&nextBuf))){boundsBuffer=nextBuf;std::memcpy(bounds,nextBounds,sizeof(bounds));}
        }
        if(frame!=f||std::memcmp(&viewport,&vp,sizeof(vp))!=0){
            c->CopyResource(copy.Get(),source.Get());frame=f;viewport=vp;
        }
        if(outBounds)*outBounds=boundsBuffer.Get();
        return view.Get();
    }
    void Reset(){identity.Reset();copy.Reset();view.Reset();boundsBuffer.Reset();std::memset(bounds,0,sizeof(bounds));frame=~0u;viewport={};}
};
}
