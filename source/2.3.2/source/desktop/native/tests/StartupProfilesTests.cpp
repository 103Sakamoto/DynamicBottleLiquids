#include "PCH.h"
#include "Profiles.h"
#include "AppearanceEditorModel.h"
#include <iostream>

namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;

std::size_t CheckStartup(const fs::path& root){
    auto settings=nuka::LoadSettings(root);
    auto profiles=nuka::LoadDrinks(root,settings,nuka::LoadTuning(root));
    if(profiles.empty())throw std::runtime_error("No profiles loaded");
    const auto& tank=profiles.at("DynamicBottleLiquids:acidsoaker-tank");
    if(tank.vertices!=172||tank.indices!=642||std::abs(tank.settings.fill-.94f)>.00001f||
       std::abs(tank.settings.base.absorption.w-.45f)>.00001f||tank.empty)
        throw std::runtime_error("Acid tank profile was changed by drink group tuning");
    const auto& feed=profiles.at("DynamicBottleLiquids:acidsoaker-feed");
    if(feed.vertices!=644||feed.indices!=3240||feed.settings.fill!=1||feed.settings.intensity!=0||feed.settings.foamStrength!=0||feed.settings.shakingBubbles!=0)
        throw std::runtime_error("Static feed tube profile failed");
    return profiles.size();
}

void Expect(bool condition,const char* message){
    if(!condition)throw std::runtime_error(message);
}

std::string ReadFile(const fs::path& path){
    std::ifstream input(path,std::ios::binary);
    Expect(bool(input),"Cannot read the tuning fixture");
    return {std::istreambuf_iterator<char>(input),{}};
}

void WriteTuning(const fs::path& path,const Json& doc){
    std::ofstream output(path);
    output<<doc;
    output.close();
    Expect(bool(output),"Cannot write the tuning fixture");
}

void ExpectStartupError(const fs::path& root,const char* message){
    try{CheckStartup(root);}
    catch(const std::runtime_error& error){Expect(error.what()==std::string(message),error.what());return;}
    throw std::runtime_error("Invalid tuning unexpectedly loaded");
}

void CheckLegacyTuning(const fs::path& settings,const fs::path& fixture){
    const auto temp=fs::canonical(fs::temp_directory_path());
    const auto root=temp/("dbl-startup-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    Expect(fs::create_directory(root),"Cannot create an isolated startup fixture");
    struct Cleanup {
        const fs::path& root;
        ~Cleanup(){
            std::error_code error;
            const auto resolved=fs::canonical(root,error);
            if(!error&&resolved==root)fs::remove_all(resolved,error);
        }
    } cleanup{root};
    fs::copy(settings,root,fs::copy_options::recursive);
    const auto user=nuka::UserSettingsRoot(root);
    const auto newest=user/nuka::AppearanceTuningFile;
    const auto reflection=user/"glass-reflection-test1-tuning.json";
    const auto older=user/"tuning.json";
    fs::remove(newest);
    fs::copy_file(fixture,reflection,fs::copy_options::overwrite_existing);
    const auto source=ReadFile(fixture);
    const auto legacy=Json::parse(source);
    const auto& history=legacy.at("known_patch_groups");
    const auto groups=nuka::LoadTuning(root);
    Expect(groups.at("known_patch_groups")==history,"Legacy patch group history was dropped on load");
    Expect(groups.at("memberships")==legacy.at("memberships"),"Legacy memberships changed");
    Expect(groups.at("groups").size()==legacy.at("groups").size(),"Legacy groups were dropped");
    const auto count=CheckStartup(root);

    nuka::AppearanceEditorModel editor;
    editor.Initialize(root,[](auto){});
    Expect(editor.Select("NukaColaBottleFull.nif"),"Cannot select the cola fixture");
    editor.Edit("opacity",.37);
    editor.SaveParameter("opacity",0);
    auto current=Json::parse(ReadFile(newest));
    Expect(current.at("known_patch_groups")==history,"Appearance save lost patch group history");
    Expect(current.at("meshes").at(editor.mesh).at("opacity")==.37,"Appearance save lost the bottle override");
    editor.SaveParameter("opacity",2);
    const auto group=history.front().get<std::string>();
    editor.DeleteGroup(group);
    editor.Reload();
    current=nuka::LoadTuning(root);
    Expect(current.at("known_patch_groups")==history,"Applying a group or deleting a group lost patch group history");
    Expect(!current.at("meshes").at(editor.mesh).contains("opacity"),"Group reset kept the bottle override");
    Expect(!current.at("groups").contains(group),"Deleted group returned on reload");
    Expect(ReadFile(reflection)==source,"The original legacy save was overwritten");
    Expect(CheckStartup(root)==count,"Saving current settings changed the number of loaded profiles");

    current["unsupported_test_setting"]=true;
    WriteTuning(newest,current);
    ExpectStartupError(root,"Unknown setting: unsupported_test_setting");
    current.erase("unsupported_test_setting");
    current["known_patch_groups"]=Json::object();
    WriteTuning(newest,current);
    ExpectStartupError(root,"Invalid patch group history");
    current["known_patch_groups"]=Json::array({42});
    WriteTuning(newest,current);
    ExpectStartupError(root,"Invalid patch group history name");
    current.erase("known_patch_groups");
    WriteTuning(newest,current);
    Expect(CheckStartup(root)==count&&!nuka::LoadTuning(root).contains("known_patch_groups"),
           "A current save without legacy history changed or did not load");

    fs::remove(newest);
    fs::remove(reflection);
    fs::copy_file(fixture,older,fs::copy_options::overwrite_existing);
    Expect(CheckStartup(root)==count&&nuka::LoadTuning(root).at("known_patch_groups")==history,
           "The oldest settings filename did not preserve legacy history");
    std::cout<<"PASS startup compatibility: "<<count<<" profiles, legacy settings load and save, current settings, strict validation\n";
}
}

int main(int argc,char** argv){try{
    if(argc==3){CheckLegacyTuning(argv[1],argv[2]);return 0;}
    if(argc!=2)return 2;
    const auto count=CheckStartup(argv[1]);
    std::cout<<"PASS startup: "<<count<<" profiles loaded\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL startup: "<<e.what()<<'\n';return 1;}}
