#include "PCH.h"
#include "Profiles.h"
#include <iostream>
using namespace nuka;
using Json=nlohmann::json;
void Check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv){try{
 Check(argc==3,"Expected profile root and scratch directory");
 auto original=LoadTuning(argv[1]);auto tuning=original;
 Check(TuningGroup(tuning,"NukaColaBottleFull.nif")=="cola","Legacy group lost");
 AddTuningGroup(tuning,"Custom sodas",Json{{"reflection_strength",3.0}});
 SetTuningMembership(tuning,"NUKACOLABOTTLEFULL.NIF","Custom sodas");
 Check(TuningGroup(tuning,"NukaColaBottleFull.nif")=="Custom sodas","Case-insensitive membership failed");
 auto verify=[&](const Json& t,float reflection){auto profiles=LoadDrinks(argv[1],LoadSettings(argv[1]),t);bool found=false;
  for(auto& [name,p]:profiles)if(p.meshName=="NukaColaBottleFull.nif"){found=true;Check(std::abs(p.settings.base.surfaceEnvironment.w-reflection)<1e-6f,"Resolved reflection mismatch");}
  Check(found,"Test bottle missing");};
 verify(tuning,3.f);
 tuning["meshes"]["NukaColaBottleFull.nif"]["reflection_strength"]=4.0;verify(tuning,4.f);
 SetTuningMembership(tuning,"NukaColaBottleFull.nif","");verify(tuning,4.f);
 Check(TuningGroup(tuning,"NukaColaBottleFull.nif").empty(),"Ungroup failed");
 SetTuningMembership(tuning,"NukaColaBottleFull.nif","Custom sodas");
 RemoveTuningGroup(tuning,"Custom sodas");Check(TuningGroup(tuning,"NukaColaBottleFull.nif").empty(),"Deleted group left member");verify(tuning,4.f);
 RemoveTuningGroup(tuning,"cola");Check(TuningGroup(tuning,"NukaColaQuantum.nif").empty(),"Removed built-in group still resolves");
 auto before=tuning;bool rejected=false;try{SetTuningMembership(tuning,"NukaColaBottleFull.nif","missing");}catch(...){rejected=true;}
 Check(rejected&&tuning==before,"Invalid group mutated document");
 AddTuningGroup(tuning,"Soda",Json::object());before=tuning;rejected=false;try{AddTuningGroup(tuning,"soda",Json::object());}catch(...){rejected=true;}
 Check(rejected&&tuning==before,"Duplicate group not rejected transactionally");
 auto scratch=std::filesystem::path(argv[2])/"group-management";std::filesystem::create_directories(scratch);
 std::filesystem::copy_file(std::filesystem::path(argv[1])/"drinks.json",scratch/"drinks.json",std::filesystem::copy_options::overwrite_existing);
 {std::ofstream out(scratch/"tuning.json");out<<tuning.dump(2);}
 auto loaded=LoadTuning(scratch);Check(!loaded["groups"].contains("cola"),"Deleted group returned after restart");
 Check(loaded["memberships"]==tuning["memberships"],"Memberships did not survive restart");
 Check(loaded["groups"].contains("Soda"),"Custom group did not survive restart");
 std::cout<<"PASS legacy groups, custom groups, membership, ungroup, overrides, validation, reload\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
