#include "PCH.h"
#include "Profiles.h"
#include "AdaptiveQuality.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <fstream>
#include <iostream>
using namespace nuka;
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int main(int argc,char** argv){try{
 auto s=LoadSettings(argv[1]);s.fill=.65f;s.foamStrength=s.shakingBubbles=s.intensity=1;s.baseline=s.movement=0;
 Motion m;auto c=Simulate(s,m,{},{0,0,1},0);float z=c.plane.w;
 m.shaking.assign(64,{});for(auto& p:m.shaking){p.position={0,0,z-1};p.radius=p.baseRadius=.01f;}
 m.surfaceBubbles.assign(64,{{0,0,z-.0065f},.01f,0,.01f});
 m.bubbles.assign(128,{{0,0,z-1},.01f,1,1,.01f});
 c=Simulate(s,m,{},{0,0,1},0,true,true);
 check(c.bubbleCount==256,"all 256 slots available");check(m.carbBudget==0 && m.bubbles.size()==128,"no carbonation eviction");
 auto smaller=c;FadeBubbles(smaller,128,1,true);check(smaller.bubbleCount==128,"independent category screen quotas");
 check(smaller.bubbles[127].w>0,"carbonation survives full foam and shaking");
 PrepareBubbleGroups(c);check(c.bubbleGroups[31].w>0,"32nd group populated");
 Motion wave;Particle p{{0,0,z+.05f},.05f,1,1,.05f};wave.bubbles.push_back(p);s.foamStrength=0;s.rise=0;
 Simulate(s,wave,{},{0,0,1},.001f);check(wave.bubbles.size()==1 && wave.bubbles[0].radius>0,"surface crossing fades instead of deletion");
 for(int i=0;i<60;i++)Simulate(s,wave,{},{0,0,1},1.f/60);
 check(wave.bubbles.empty(),"surface fade completes");
 for(auto name:{"OpticalParts.vs.cso","OpticalParts.ps.cso","OpticalParts.zero-wave.ps.cso","OpticalParts.preview.ps.cso","OpticalParts.direct.ps.cso","OpticalParts.depth-bypass.ps.cso"}){
  std::ifstream f(std::string(argv[2])+"/"+name,std::ios::binary);std::string data((std::istreambuf_iterator<char>(f)),{});
  ID3D11ShaderReflection* reflection=nullptr;check(SUCCEEDED(D3DReflect(data.data(),data.size(),__uuidof(ID3D11ShaderReflection),(void**)&reflection)),"shader reflection");
  if(std::string(name)=="OpticalParts.vs.cso"){
   D3D11_SHADER_BUFFER_DESC nativeDesc{};check(SUCCEEDED(reflection->GetConstantBufferByName("NativeGeometry")->GetDesc(&nativeDesc))&&nativeDesc.Size==224,"stereo transform layout");
   D3D11_SHADER_INPUT_BIND_DESC stereo{};check(SUCCEEDED(reflection->GetResourceBindingDescByName("NativeStereo",&stereo))&&stereo.BindPoint==8,"stereo packing slot");
  }
  if(std::string(name)=="OpticalParts.ps.cso"){
   D3D11_SHADER_BUFFER_DESC nativeDesc{};check(SUCCEEDED(reflection->GetConstantBufferByName("SurfaceNativeLighting")->GetDesc(&nativeDesc))&&nativeDesc.Size==352,"stereo lighting layout");
  }
  auto cb=reflection->GetConstantBufferByName("BottleConstants");D3D11_SHADER_BUFFER_DESC bd{};
  if(SUCCEEDED(cb->GetDesc(&bd))){
   for(auto field:{std::pair{"uBubbles",offsetof(Constants,bubbles)},std::pair{"BubbleGroups",offsetof(Constants,bubbleGroups)},std::pair{"BubbleShape",offsetof(Constants,bubbleShape)}}){
    D3D11_SHADER_VARIABLE_DESC vd{};if(SUCCEEDED(cb->GetVariableByName(field.first)->GetDesc(&vd)))check(vd.StartOffset==field.second,"CPU GPU offset mismatch");
   }
   check(bd.Size<=sizeof(Constants),"GPU buffer exceeds CPU buffer");
  }
  reflection->Release();
 }
 std::cout<<"PASS 256 budget, no eviction, independent screen quotas, surface fade, shader layouts\n";
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

