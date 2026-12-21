#include "PCH.h"
#include "AppearanceEditorModel.h"
#include "EditorHotkeys.h"
#include <iostream>
namespace nuka {bool TuningLayoutTest(const std::filesystem::path&);}
using namespace nuka;
void Check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
int main(int argc,char** argv){try{
 Check(argc==3,"Expected source profiles and scratch path");auto src=std::filesystem::path(argv[1]),root=std::filesystem::path(argv[2])/"editor-model";std::filesystem::create_directories(root);
 std::filesystem::copy_file(src/"drinks.json",root/"drinks.json",std::filesystem::copy_options::overwrite_existing);
 if(std::filesystem::exists(src/"profiles"))std::filesystem::copy(src/"profiles",root/"profiles",std::filesystem::copy_options::recursive|std::filesystem::copy_options::overwrite_existing);
 std::filesystem::remove(root/"tuning.json");

 auto legacy=root/"migration-source",external=root/"migration-destination";std::filesystem::create_directories(legacy);std::filesystem::create_directories(external);
 for(auto name:{"migration-v1.complete","tuning.json","ui.json","DynamicBottleLiquids.ini"})std::filesystem::remove(external/name);
 {std::ofstream(legacy/"tuning.json")<<"legacy tuning";std::ofstream(legacy/"ui.json")<<"legacy shortcuts";std::ofstream(legacy.parent_path()/"DynamicBottleLiquids.ini")<<"[Logging]\nMode=Extensive\n";std::ofstream(external/"ui.json")<<"new shortcuts";}
 auto previous=root/"previous-appdata";std::filesystem::create_directories(previous);std::ofstream(previous/"tuning.json")<<"newer tuning";
 MigrateUserSettings(legacy,external,previous);
 auto contents=[](const std::filesystem::path& path){std::ifstream in(path);return std::string(std::istreambuf_iterator<char>(in),{});};
 Check(contents(external/"tuning.json")=="newer tuning"&&contents(external/"ui.json")=="new shortcuts","Migration lost preferences or overwrote external settings");
 Check(contents(external/"DynamicBottleLiquids.ini").find("Extensive")!=std::string::npos,"Migration lost logging preference");
 std::filesystem::remove(external/"tuning.json");MigrateUserSettings(legacy,external);Check(!std::filesystem::exists(external/"tuning.json"),"Migration restored stale legacy data after reset");
 Check(std::filesystem::exists(legacy/"tuning.json"),"Migration modified legacy source");
 int published=0;AppearanceEditorModel model;model.Initialize(root,[&](DrinkMap map){Check(!map.empty(),"Empty live profiles");published++;});
 Check(model.Select("NukaColaBottleFull.nif"),"Held drink not resolved");model.Edit("opacity",.37);model.Edit("glass_opacity",.2);model.Publish();Check(published==1,"Live edit did not publish");
 model.SaveParameter("opacity",0);auto saved=LoadTuning(root);Check(saved["meshes"][model.mesh]["opacity"]==.37,"Save missed edited parameter");Check(!saved["meshes"][model.mesh].contains("glass_opacity"),"Row save committed unrelated parameter");
 model.CreateGroup("Custom soda");model.AssignGroup("Custom soda");model.SaveParameter("opacity",1);saved=LoadTuning(root);Check(saved["groups"]["Custom soda"]["opacity"]==.37&&!saved["meshes"][model.mesh].contains("opacity"),"Group save failed");
 model.Edit("opacity",.8);model.SaveParameter("opacity",0);model.SaveParameter("opacity",2);Check(std::abs(model.Values()["opacity"].get<double>()-.37)<1e-6,"Apply from group failed");
 model.AssignGroup("");Check(model.Group().empty(),"Ungroup failed");model.SaveGroupParameter("Custom soda","reflection_strength",3.0);model.AssignGroup("Custom soda");Check(model.Values()["reflection_strength"]==3.0,"Group edit did not resolve");model.DeleteGroup("Custom soda");Check(model.Group().empty(),"Deleted group left membership");model.Reload();Check(model.Group().empty(),"Membership changed on reload");
 auto before=model.Document();bool rejected=false;try{model.Edit("opacity",2.0);}catch(...){rejected=true;}Check(rejected&&model.Document()==before,"Invalid edit changed live model");
 auto editor=EditorHotkey::Parse("Ctrl+F7"),overlay=EditorHotkey::Parse("Ctrl+F8");Check(editor.Text()=="Ctrl+F7"&&!(editor==overlay),"Defaults invalid");Check(editor.Matches(true,true,true,false,false),"Default chord does not match");Check(!editor.Matches(true,true,false,false,false)&&!editor.Matches(false,true,true,false,false)&&!editor.Matches(true,true,true,true,false),"Modifier/focus mismatch fired");
 auto combo=EditorHotkey::Parse("Ctrl+Shift+Alt+F12");Check(combo.Text()=="Ctrl+Shift+Alt+F12","Combination roundtrip failed");rejected=false;try{EditorHotkey::Parse("Ctrl+F13");}catch(...){rejected=true;}Check(rejected,"Invalid function key accepted");HotkeyEdge edge;Check(edge.Update(true)&&!edge.Update(true)&&!edge.Update(false)&&edge.Update(true),"Held key repeated toggle");
 rejected=false;try{EditorHotkey::Parse("Alt+F4");}catch(...){rejected=true;}Check(rejected,"System close shortcut accepted");
 Check(TuningLayoutTest(root),"ImGui layout or overlay input-capture test failed");
 std::cout<<"PASS live edits, parameter save isolation, custom groups, inheritance, reload, hotkey chords/edges and six native ImGui layouts\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
