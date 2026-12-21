#include "PCH.h"
#include "Profiles.h"
#include "SettledTilt.h"
#include "AdaptiveQuality.h"
#include <chrono>
#include <iostream>
using namespace nuka;
void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
int main(int argc,char** argv){try{
 check(argc==2,"profiles argument");auto s=LoadSettings(argv[1]);s.fill=.68f;MakeSamples(s);
 for(Vec up: {Vec{0,0,1},Vec{1,0,0},Vec{0,0,-1},Normalize(Vec{.3f,.6f,.7f})}){
  Motion excited;excited.lastUp=up;excited.slosh={.4f,-.2f,.1f};excited.surface.energy={.7f,.5f,.4f};
  float previous=100;
  for(float distance: {100.f,192.f,208.f,224.f,240.f,256.f,768.f}){
   DistanceLod lod;lod.Update(distance,1);
   auto m=excited;auto c=Simulate(s,m,{},up,0,lod.detailWeight>0,false,lod.detailWeight);
   Vec n{c.plane.x,c.plane.y,c.plane.z};float deviation=Length(n-up);
   check(deviation<=previous+1e-5f,"slosh fades monotonically");previous=deviation;
   if(distance>=256){check(deviation<1e-6f,"gravity tilt retained");check(c.wave.x==0&&c.wave.y==0&&c.waveDetail.x==0,"all waves zero");}
   double total=0,filled=0;
   for(auto p:s.samples){total+=p.w;float wave=SurfaceWaveHeight(c,{p.x,p.y,p.z});if(Dot({p.x,p.y,p.z},n)-wave-MeniscusHeight(c,{p.x,p.y,p.z})<=c.plane.w)filled+=p.w;}
   check(std::abs(filled/total-s.fill)<.03,"fill volume retained through motion fade");
  }
  SettledTiltCache cache;auto plane=cache.Get(s,up);for(int i=0;i<1000;i++)cache.Get(s,up);check(cache.solves==1,"stationary cache reused");
  auto other=Normalize(up+Vec{.2f,.3f,.4f});cache.Get(s,other);check(cache.solves==2,"rotation invalidates");s.fill=.5f;cache.Get(s,other);check(cache.solves==3,"fill invalidates");s.fill=.68f;
  Motion m;auto expected=Simulate(s,m,{},up,0,false,false,0).plane;check(std::memcmp(&expected,&plane,sizeof(plane))==0,"distant plane matches zero-motion solver");
 }
 std::array<SettledTiltCache,100> caches;for(auto& c:caches)c.Get(s,{0,0,1});
 auto start=std::chrono::steady_clock::now();for(int f=0;f<1000;f++)for(auto& c:caches)c.Get(s,{0,0,1});
 auto stationary=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/1000;
 start=std::chrono::steady_clock::now();for(int f=0;f<100;f++)for(auto& c:caches)c.Get(s,Normalize(Vec{std::sin(f*.03f),0,std::cos(f*.03f)}));
 auto moving=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/100;
 std::cout<<"PASS gravity tilt upright/sideways/inverted, 192-256 motion fade, fill conservation, cache reuse/invalidation.\n100-bottle cache CPU ms/frame: stationary="<<stationary<<" all rotating="<<moving<<" (synthetic CPU test, not game frame time)\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
