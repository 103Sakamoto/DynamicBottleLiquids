#include "PCH.h"
#include "Profiles.h"
#include <iostream>
#include <chrono>
using namespace nuka;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){try{
 check(argc==3,"profile root and writable audit directory required");
 auto root=std::filesystem::path(argv[2])/"material-rule-fixture";
 std::filesystem::create_directories(root);
 std::filesystem::copy(argv[1],root,std::filesystem::copy_options::recursive|std::filesystem::copy_options::overwrite_existing);
 std::filesystem::remove(root/"tuning.json");
 std::filesystem::create_directories(root/"materials.d");auto file=root/"materials.d/trial.json";
 auto write=[&](nlohmann::json rules){std::ofstream f(file);f<<nlohmann::json{{"schema_version",1},{"rules",rules}};};
 write(nlohmann::json::array());auto settings=LoadSettings(root);auto tuning=LoadTuning(root);auto baseline=LoadDrinks(root,settings,tuning);
 std::string shape,emptyShape;unsigned vertices=0,indices=0,emptyVertices=0,emptyIndices=0;
 for(const auto& [name,p]:baseline){if(!p.empty&&shape.empty()){shape=name;vertices=p.vertices;indices=p.indices;}if(p.empty&&emptyShape.empty()){emptyShape=name;emptyVertices=p.vertices;emptyIndices=p.indices;}}
 check(!shape.empty()&&!emptyShape.empty(),"full and empty fixtures");
 auto rule=nlohmann::json{{"shape",shape},{"vertices",vertices},{"indices",indices},{"source_texture","Textures/Props/Variant_D.dds"},{"liquid",{{"opacity",0.25},{"liquid_color","#1ACC33"},{"bubble_density",0.0},{"shaking_bubbles",0.0},{"liquid_level",0.6}}}};
 write(nlohmann::json::array({rule}));auto drinks=LoadDrinks(root,settings,tuning);auto* base=FindProfile(drinks,shape,vertices,indices);auto* original=FindProfile(baseline,shape,vertices,indices);
 check(base&&std::memcmp(&base->settings.base,&original->settings.base,sizeof(Constants))==0,"unmatched base constants unchanged");
 auto* variant=FindMaterialProfile(*base,"DATA\\textures\\PROPS\\variant_d.DDS");
 check(variant!=base&&variant->settings.base.absorption.w==0.25f,"normalized material match and opacity");
 check(variant->settings.intensity==0&&variant->settings.fill==0.6f,"liquid controls");
 check(std::memcmp(base->settings.base.matrix,variant->settings.base.matrix,sizeof(base->settings.base.matrix))==0,"transform unchanged");
 check(std::memcmp(base->settings.base.rings,variant->settings.base.rings,sizeof(base->settings.base.rings))==0,"cavity unchanged");
 check(std::memcmp(&base->settings.base.glassAbsorption,&variant->settings.base.glassAbsorption,sizeof(V4))==0,"glass tint unchanged");
 check(std::memcmp(&base->settings.base.surfaceResponse,&variant->settings.base.surfaceResponse,sizeof(V4))==0,"surface response unchanged");
 check(variant->distant.absorption.w==0.25f&&variant->distant.optics.w==2,"distant liquid consistent");
 check(FindMaterialProfile(*base,"props/other.dds")==base&&FindMaterialProfile(*base,"")==base,"unknown and missing identity fall back");
 check(FindMaterialProfile(*base,"props/variant_d.dds")==variant&&FindMaterialProfile(*base,"props/other.dds")==base,"same geometry independently resolves both materials");
 auto emptyRule=rule;emptyRule["shape"]=emptyShape;emptyRule["vertices"]=emptyVertices;emptyRule["indices"]=emptyIndices;emptyRule["liquid"]["liquid_level"]=1;emptyRule["liquid"]["bubble_density"]=1;
 write(nlohmann::json::array({emptyRule}));auto empties=LoadDrinks(root,settings,tuning);auto* empty=FindMaterialProfile(*FindProfile(empties,emptyShape,emptyVertices,emptyIndices),"props/variant_d.dds");check(empty->empty&&empty->settings.fill==0&&empty->settings.intensity==0,"empty bottles cannot acquire liquid");
 auto rejects=[&](nlohmann::json rules){write(rules);bool rejected=false;try{auto invalid=LoadDrinks(root,settings,tuning);}catch(const std::exception&){rejected=true;}check(rejected,"invalid rules rejected");};
 auto siblingRule=rule;siblingRule["source_shape"]={{"name","Inside_Liquid_Low:0"},{"vertices",1763},{"indices",8868}};
 write(nlohmann::json::array({siblingRule}));auto siblings=LoadDrinks(root,settings,tuning);auto* sibling=FindProfile(siblings,shape,vertices,indices);
 check(sibling->materialSourceShape=="Inside_Liquid_Low:0"&&sibling->materialSourceVertices==1763&&sibling->materialSourceIndices==8868,"explicit sibling identity loaded");
 check(FindMaterialProfile(*sibling,"props/variant_d.dds")!=sibling&&FindMaterialProfile(*sibling,"")==sibling,"sibling matching and unavailable source fallback");
 auto conflict=rule;conflict["source_texture"]="props/another.dds";rejects(nlohmann::json::array({siblingRule,conflict}));
 auto invalidSource=siblingRule;invalidSource["source_shape"]["indices"]=1;rejects(nlohmann::json::array({invalidSource}));
 std::cout<<"PASS: sibling source metadata, missing-source fallback and conflicting selectors rejected.\n";
 auto duplicate=rule;duplicate["source_texture"]="data\\textures\\props\\VARIANT_D.dds";rejects(nlohmann::json::array({rule,duplicate}));
 auto bad=rule;bad["indices"]=1;rejects(nlohmann::json::array({bad}));bad=rule;bad["liquid"]["glass_opacity"]=0.5;rejects(nlohmann::json::array({bad}));bad=rule;bad["liquid"]["opacity"]=2;rejects(nlohmann::json::array({bad}));
 auto gradientRule=rule;gradientRule["liquid_gradient"]={"#FF0000","#0000FF","#FF00FF"};
 write(nlohmann::json::array({gradientRule}));auto layered=LoadDrinks(root,settings,tuning);
 auto* gradient=FindMaterialProfile(*FindProfile(layered,shape,vertices,indices),"props/variant_d.dds");
 check(gradient->settings.base.gradientInfo.x==3&&gradient->settings.base.liquidGradient[1].z==1,"gradient loaded in linear RGB");
 check(gradient->distant.gradientInfo.z>0&&std::isfinite(gradient->distant.gradientInfo.z),"distant gradient depth is finite");
 check(gradient->settings.base.absorption.w==.25f,"gradient preserves opacity");
 auto invalidGradient=gradientRule;invalidGradient["liquid_gradient"]={"#FFFFFF"};rejects(nlohmann::json::array({invalidGradient}));
 invalidGradient["liquid_gradient"]=std::vector<std::string>(17,"#FFFFFF");rejects(nlohmann::json::array({invalidGradient}));
 invalidGradient["liquid_gradient"]={"#FFFFFF","broken"};rejects(nlohmann::json::array({invalidGradient}));
 std::cout<<"PASS: optional layered colour loads, preserves opacity, computes finite depth and rejects invalid gradients.\n";
 write(nlohmann::json::array({rule}));
 auto start=std::chrono::steady_clock::now();size_t matches=0;
 for(unsigned i=0;i<1000000;i++)matches+=FindMaterialProfile(*base,(i&1)?"props/variant_d.dds":"props/unmatched.dds")!=base;
 auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/1000000;
 check(matches==500000,"lookup benchmark result");std::cout<<"PASS: material matching/fallback, independent shared geometry variants, unchanged geometry/glass, distant properties, empty protection, invalid rules. Lookup us="<<us<<" (one rule; microbenchmark, not in-game timing).\n";
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
