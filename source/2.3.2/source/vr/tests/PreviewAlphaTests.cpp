#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include "DirectBlend.h"
using Microsoft::WRL::ComPtr;
void check(HRESULT h){if(FAILED(h))throw std::runtime_error("D3D operation failed");}
int main(int argc,char**){try{
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;
 check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c));
 const char* vs="float4 VS(uint id:SV_VertexID):SV_Position {return float4(id==2?3:-1,id==1?3:-1,0,1);}";
 ComPtr<ID3DBlob>b,e;check(D3DCompile(vs,strlen(vs),nullptr,nullptr,nullptr,"VS","vs_5_0",0,0,&b,&e));
 ComPtr<ID3D11VertexShader>v;check(d->CreateVertexShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&v));
 b.Reset();check(D3DCompileFromFile(L"PreviewAlphaTest.hlsl",nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,"PS","ps_5_0",0,0,&b,&e));
 ComPtr<ID3D11PixelShader>p;check(d->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&p));
 D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=1;td.MipLevels=td.ArraySize=1;td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;td.BindFlags=D3D11_BIND_RENDER_TARGET;
 ComPtr<ID3D11Texture2D>t,read;check(d->CreateTexture2D(&td,nullptr,&t));td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;check(d->CreateTexture2D(&td,nullptr,&read));
 ComPtr<ID3D11RenderTargetView>rt;check(d->CreateRenderTargetView(t.Get(),nullptr,&rt));
 D3D11_VIEWPORT vp{0,0,1,1,0,1};c->RSSetViewports(1,&vp);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);c->VSSetShader(v.Get(),nullptr,0);c->PSSetShader(p.Get(),nullptr,0);
 float trans[]={.2f,.4f,.6f};float coverage=1-(.2126f*trans[0]+.7152f*trans[1]+.0722f*trans[2]);
 for(bool preview:{false,true})for(float initial:{0.f,.35f,1.f}){
  auto desc=nuka::DirectBlend(argc>1?false:preview);ComPtr<ID3D11BlendState>blend;check(d->CreateBlendState(&desc,&blend));c->OMSetBlendState(blend.Get(),nullptr,~0u);
  float clear[]={.3f,.5f,.7f,initial};c->ClearRenderTargetView(rt.Get(),clear);auto* out=rt.Get();c->OMSetRenderTargets(1,&out,nullptr);c->Draw(3,0);c->OMSetRenderTargets(0,nullptr,nullptr);c->CopyResource(read.Get(),t.Get());
  D3D11_MAPPED_SUBRESOURCE m{};check(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));auto* f=static_cast<float*>(m.pData);
  for(int i=0;i<3;i++)if(fabs(f[i]-(.1f+clear[i]*trans[i]))>1e-5)throw std::runtime_error("RGB changed");
  float expected=preview?coverage+initial*(1-coverage):initial;if(fabs(f[3]-expected)>1e-5)throw std::runtime_error("Alpha mismatch");
  printf("PASS %s alpha %.2f -> %.6f; RGB preserved\n",preview?"preview":"world",initial,f[3]);c->Unmap(read.Get(),0);
 }
 return 0;
}catch(const std::exception& e){puts(e.what());return 1;}}


