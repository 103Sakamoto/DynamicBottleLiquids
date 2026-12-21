#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstring>
#include "FrostQueue.h"
using Microsoft::WRL::ComPtr;
void check(HRESULT h){if(FAILED(h))throw std::runtime_error("D3D test failure");}
void STDMETHODCALLTYPE unusedInstanced(ID3D11DeviceContext*,UINT,UINT,UINT,INT,UINT){}
int main(){try{
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c));
 const char* code="cbuffer C:register(b0){float4 color;} struct O{float4 p:SV_Position;float clip:SV_ClipDistance0;}; O VS(uint i:SV_VertexID,uint eye:SV_InstanceID) {uint j=i%3;float2 p=float2((j<<1)&2,j&2);O o;o.p=float4(p*float2(2,-2)+float2(-1,1),.5+.1*(i/3),1);float side=(eye&1)?1:-1;o.clip=o.p.w+side*o.p.x;o.p.x=o.p.x*.5+side*.5;return o;} float4 PS():SV_Target{return color;}";
 ComPtr<ID3DBlob>v,p;check(D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,"VS","vs_5_0",0,0,&v,nullptr));check(D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,"PS","ps_5_0",0,0,&p,nullptr));
 ComPtr<ID3D11VertexShader>vs;ComPtr<ID3D11PixelShader>ps;check(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));check(d->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps.Get(),nullptr,0);
 D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=4;td.MipLevels=td.ArraySize=1;td.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;td.SampleDesc.Count=1;td.BindFlags=D3D11_BIND_RENDER_TARGET;
 ComPtr<ID3D11Texture2D>color,depth,readback;ComPtr<ID3D11RenderTargetView>rt;ComPtr<ID3D11DepthStencilView>dv;check(d->CreateTexture2D(&td,nullptr,&color));check(d->CreateRenderTargetView(color.Get(),nullptr,&rt));td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;check(d->CreateTexture2D(&td,nullptr,&readback));td.Usage=D3D11_USAGE_DEFAULT;td.CPUAccessFlags=0;td.Format=DXGI_FORMAT_D32_FLOAT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;check(d->CreateTexture2D(&td,nullptr,&depth));check(d->CreateDepthStencilView(depth.Get(),nullptr,&dv));auto* target=rt.Get();c->OMSetRenderTargets(1,&target,dv.Get());
 float black[4]{};c->ClearRenderTargetView(rt.Get(),black);c->ClearDepthStencilView(dv.Get(),D3D11_CLEAR_DEPTH,1,0);D3D11_VIEWPORT vp{0,0,4,4,0,1};c->RSSetViewports(1,&vp);
 D3D11_BLEND_DESC bd{};auto& b=bd.RenderTarget[0];b.BlendEnable=TRUE;b.SrcBlend=D3D11_BLEND_SRC_ALPHA;b.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;b.BlendOp=b.BlendOpAlpha=D3D11_BLEND_OP_ADD;b.SrcBlendAlpha=D3D11_BLEND_ONE;b.DestBlendAlpha=D3D11_BLEND_ZERO;b.RenderTargetWriteMask=15;ComPtr<ID3D11BlendState>blend;check(d->CreateBlendState(&bd,&blend));c->OMSetBlendState(blend.Get(),nullptr,~0u);
 D3D11_DEPTH_STENCIL_DESC dd{};dd.DepthEnable=TRUE;dd.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;ComPtr<ID3D11DepthStencilState>ds;check(d->CreateDepthStencilState(&dd,&ds));c->OMSetDepthStencilState(ds.Get(),0);
 UINT indices[]={0,1,2};D3D11_BUFFER_DESC ib{};ib.ByteWidth=12;ib.BindFlags=D3D11_BIND_INDEX_BUFFER;D3D11_SUBRESOURCE_DATA initial{indices};ComPtr<ID3D11Buffer>index;check(d->CreateBuffer(&ib,&initial,&index));c->IASetIndexBuffer(index.Get(),DXGI_FORMAT_R32_UINT,0);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
 float red[]={1,0,0,1},green[]={0,1,0,1};ib.ByteWidth=16;ib.BindFlags=D3D11_BIND_CONSTANT_BUFFER;initial.pSysMem=red;ComPtr<ID3D11Buffer>cb;check(d->CreateBuffer(&ib,&initial,&cb));auto* buffer=cb.Get();c->PSSetConstantBuffers(0,1,&buffer);
 nuka::FrostQueue q;if(!q.Capture(c.Get(),1,nuka::DrawCall::Instanced(unusedInstanced,3,2,0,0,0))||q.Pending()!=1)return 1;
 c->UpdateSubresource(cb.Get(),0,nullptr,green,0,0);q.Replay(1);if(q.replayed!=1||q.Pending())return 2;
 c->CopyResource(readback.Get(),color.Get());D3D11_MAPPED_SUBRESOURCE map{};check(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));auto* px=static_cast<unsigned short*>(map.pData);bool redPixel=px[0]==0x3c00&&px[1]==0&&px[12]==0x3c00&&px[13]==0;c->Unmap(readback.Get(),0);if(!redPixel)return 3;
 ComPtr<ID3D11Buffer>after;c->PSGetConstantBuffers(0,1,&after);if(after.Get()!=cb.Get())return 4;
 c->OMSetBlendState(nullptr,nullptr,~0u);if(q.Capture(c.Get(),2,nuka::DrawCall::Instanced(unusedInstanced,3,2,0,0,0))||q.rejected!=1)return 5;
 c->OMSetBlendState(blend.Get(),nullptr,~0u);if(!q.Capture(c.Get(),3,nuka::DrawCall::Instanced(unusedInstanced,3,2,0,0,0)))return 6;q.Replay(4);if(q.expired!=1)return 7;

 float halfRed[]={1,0,0,.5f},blue[]={0,0,1,1};c->UpdateSubresource(cb.Get(),0,nullptr,halfRed,0,0);
 if(!q.Capture(c.Get(),5,nuka::DrawCall::Instanced(unusedInstanced,3,2,0,0,0)))return 8;
 c->ClearRenderTargetView(rt.Get(),blue);c->UpdateSubresource(cb.Get(),0,nullptr,green,0,0);q.Replay(5);
 c->CopyResource(readback.Get(),color.Get());check(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));px=static_cast<unsigned short*>(map.pData);bool mixed=px[0]==0x3800&&px[1]==0&&px[2]==0x3800;c->Unmap(readback.Get(),0);if(!mixed)return 9;
 if(!q.Capture(c.Get(),6,nuka::DrawCall::Instanced(unusedInstanced,3,2,0,0,0)))return 10;c->ClearRenderTargetView(rt.Get(),black);c->ClearDepthStencilView(dv.Get(),D3D11_CLEAR_DEPTH,.25f,0);q.Replay(6);
 c->CopyResource(readback.Get(),color.Get());check(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));px=static_cast<unsigned short*>(map.pData);bool occluded=px[0]==0&&px[1]==0&&px[2]==0;c->Unmap(readback.Get(),0);if(!occluded)return 11;

 // Match the captured failure: three overlapping surfaces, additive SrcAlpha/One,
 // no native depth writes. Only the nearest should contribute after composition.
 b.DestBlend=D3D11_BLEND_ONE;check(d->CreateBlendState(&bd,&blend));c->OMSetBlendState(blend.Get(),nullptr,~0u);
 UINT layered[]={0,1,2,3,4,5,6,7,8};ib.ByteWidth=sizeof(layered);ib.BindFlags=D3D11_BIND_INDEX_BUFFER;initial.pSysMem=layered;
 check(d->CreateBuffer(&ib,&initial,&index));c->IASetIndexBuffer(index.Get(),DXGI_FORMAT_R32_UINT,0);
 c->ClearDepthStencilView(dv.Get(),D3D11_CLEAR_DEPTH,1,0);c->ClearRenderTargetView(rt.Get(),blue);c->UpdateSubresource(cb.Get(),0,nullptr,halfRed,0,0);
 if(!q.Capture(c.Get(),7,nuka::DrawCall::Instanced(unusedInstanced,9,2,0,0,0)))return 12;q.Replay(7);
 c->CopyResource(readback.Get(),color.Get());check(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));px=static_cast<unsigned short*>(map.pData);
 bool singleLayer=px[0]==0x3800&&px[1]==0&&px[2]==0x3c00;c->Unmap(readback.Get(),0);if(!singleLayer)return 13;
 // Native depth must still be 1: a subsequent .6 surface must not be occluded.
 c->ClearRenderTargetView(rt.Get(),black);c->DrawIndexed(3,3,0);
 c->CopyResource(readback.Get(),color.Get());check(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&map));px=static_cast<unsigned short*>(map.pData);
 bool depthIntact=px[0]==0x3800;c->Unmap(readback.Get(),0);if(!depthIntact)return 14;
 puts("PASS nearest-only additive shell, native depth unchanged;  post-composition alpha blending, foreground depth rejection, frozen CB contents, native draw replay, restored immediate state, rejection fallback, stale-frame release (WARP; not game verified)");return 0;
}catch(const std::exception& e){puts(e.what());return 99;}}
