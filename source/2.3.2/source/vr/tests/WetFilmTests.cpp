#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include "Simulation.h"
using Microsoft::WRL::ComPtr;
using namespace nuka;
void check(HRESULT h){if(FAILED(h))throw std::runtime_error("D3D failure");}
int failures=0;
void expect(bool ok,const char* message){std::cout<<(ok?"PASS ":"FAIL ")<<message<<'\n';failures+=!ok;}
Settings fixture(){Settings s{};s.fill=.5f;s.frequency=2;s.damping=.8f;s.gain=1;s.maxTilt=.5f;s.settle=1;
 s.base.ringCount=2;s.base.rings[0]={0,2,0,0};s.base.rings[1]={10,2,0,0};s.base.trace.y=.5f;MakeSamples(s);return s;}
int main(int argc,char** argv){try{
 if(argc!=2)throw std::runtime_error("OpticalParts.hlsl path required");
 auto s=fixture();Motion m;Simulate(s,m,{},{0,0,1},.01f);
 float first=*std::max_element(m.wetFilm.begin(),m.wetFilm.end());
 expect(first>0&&first<.3f,"new wall contact accumulates instead of snapping fully wet in 10 ms");
 for(int i=0;i<60;i++)Simulate(s,m,{},{0,0,1},1.f/60);
 expect(*std::max_element(m.wetFilm.begin(),m.wetFilm.end())>.99f,"sustained contact fully wets wall");
 float wet=m.wetFilm[0];Simulate(s,m,{},{0,0,-1},.01f);
 expect(std::abs(m.wetFilm[0]-wet*std::exp(-.01f/s.base.wetTuning.w))<1e-5f,"newly exposed film retains original drying lifetime");
 Motion zero;Simulate(s,zero,{},{0,0,1},0);
 expect(*std::max_element(zero.wetFilm.begin(),zero.wetFilm.end())==0,"zero time cannot create new wet history");
 Motion a,b;for(int i=0;i<30;i++)Simulate(s,a,{},{0,0,1},1.f/30);for(int i=0;i<120;i++)Simulate(s,b,{},{0,0,1},1.f/120);
 expect(std::abs(a.wetFilm[0]-b.wetFilm[0])<1e-5f,"contact buildup independent of update rate");
 Simulate(s,a,{},{0,0,1},.02f,false);expect(*std::max_element(a.wetFilm.begin(),a.wetFilm.end())==0,"distant detail cutoff clears wet history");
 std::ifstream file(argv[1]);std::string source((std::istreambuf_iterator<char>(file)),{});
 auto begin=source.find("float wetSample("),end=source.find("#ifdef DIRECT_DISTANT",begin);
 if(begin==std::string::npos||end==std::string::npos)throw std::runtime_error("Cannot extract production wet coverage function");
 std::string shader=R"(
 cbuffer C:register(b0){float4 WetFilm[64];float4 WetInfo;float4 Params;}
 static const float3 BubblePadding=float3(0,0,0);
 static const float4 Trace=float4(0,.5,0,0);
 #define OPTICS_MODE 0
 float liquidDistance(float3 p){return p.z;}
 float cavityRadius(float z){return 1;}
 )"+source.substr(begin,end-begin)+R"(
 float4 VS(uint i:SV_VertexID):SV_Position {float2 uv=float2((i<<1)&2,i&2);return float4(uv*float2(2,-2)+float2(-1,1),0,1);}
 float PS(float4 p:SV_Position):SV_Target {return wetCoverage(float3(1,0,Params.x+p.x*.001));}
 )";
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c));
 auto compile=[&](const char* entry,const char* target){ComPtr<ID3DBlob>blob,err;auto h=D3DCompile(shader.data(),shader.size(),nullptr,nullptr,nullptr,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&err);if(FAILED(h)&&err)std::cerr<<(char*)err->GetBufferPointer();check(h);return blob;};
 auto v=compile("VS","vs_5_0"),p=compile("PS","ps_5_0");ComPtr<ID3D11VertexShader>vs;ComPtr<ID3D11PixelShader>ps;
 check(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));check(d->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps.Get(),nullptr,0);
 D3D11_TEXTURE2D_DESC td{};td.Width=8;td.Height=4;td.MipLevels=td.ArraySize=1;td.Format=DXGI_FORMAT_R32_FLOAT;td.SampleDesc.Count=1;td.BindFlags=D3D11_BIND_RENDER_TARGET;
 ComPtr<ID3D11Texture2D>color,read;ComPtr<ID3D11RenderTargetView>rt;check(d->CreateTexture2D(&td,nullptr,&color));check(d->CreateRenderTargetView(color.Get(),nullptr,&rt));td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;check(d->CreateTexture2D(&td,nullptr,&read));auto* target=rt.Get();c->OMSetRenderTargets(1,&target,nullptr);D3D11_VIEWPORT vp{0,0,8,4,0,1};c->RSSetViewports(1,&vp);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
 struct Data{V4 wet[64];V4 info,params;} data{};for(auto& x:data.wet)x={1,1,1,1};data.info={0,-1,7.5f,0};data.params.x=.03f;
 D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(data);bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;ComPtr<ID3D11Buffer>cb;check(d->CreateBuffer(&bd,nullptr,&cb));auto* buf=cb.Get();c->PSSetConstantBuffers(0,1,&buf);
 auto draw=[&](){c->UpdateSubresource(cb.Get(),0,nullptr,&data,0,0);c->Draw(3,0);c->CopyResource(read.Get(),color.Get());D3D11_MAPPED_SUBRESOURCE map{};check(c->Map(read.Get(),0,D3D11_MAP_READ,0,&map));float value=((float*)map.pData)[2];c->Unmap(read.Get(),0);return value;};
 float before=draw();data.info.x=1;float after=draw();
 expect(std::abs(before-after)<1e-6f,"another wall sample becoming exposed cannot switch this pixel on abruptly");
 expect(after>.9f,"wet film reaches surface without 0.12-unit dry gap");
 data.params.x=-.1f;expect(draw()==0,"no film below liquid surface");
 data.params.x=.03f;for(auto& x:data.wet)x={};expect(draw()==0,"uncontacted dry wall stays dry");
 std::cout<<"Failures: "<<failures<<'\n';return failures?1:0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 99;}}
