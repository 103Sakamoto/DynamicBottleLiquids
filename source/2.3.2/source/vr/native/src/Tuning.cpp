#include "PCH.h"
#include "UserSettings.h"
#include "Tuning.h"
#include <thread>
#include <atomic>
namespace nuka {
namespace {
using Json=nlohmann::json;
std::atomic_bool visible=false;
std::mutex targetMutex;
std::string targetMesh;
struct Field {const char* key;const char* label;};
constexpr Field fields[]={
 {"liquid_level","Liquid level (0-1)"},{"opacity","Liquid opacity (0-1)"},
 {"glass_thickness","Glass thickness (0.01-1)"},{"glass_opacity","Glass opacity (0-0.95)"},
 {"bubble_density","Bubble density (0-10)"},{"refraction_strength","Refraction (0-20)"},
 {"wet_absorption","Wet absorption (0-1)"},
 {"wet_smoothness","Wet smoothness (0-1)"},{"wet_refraction","Wet refraction (0-1)"},
 {"wet_drying","Wet drying seconds (0.1-20)"},
 {"glass_color","Bottle color (#RRGGBB)"},{"liquid_color","Liquid color (#RRGGBB)"},{"glow_strength","Glow (0-10)"},
 {"shaking_bubbles","Shaking bubbles (0-1)"},
 {"reflection_strength","Reflection strength (0-10x)"}};
std::string Lower(std::string s){std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});return s;}
struct Panel {
 std::filesystem::path root;std::function<void(DrinkMap)> publish;std::function<bool(bool)> session;
 Json draft,saved,base;HWND window{},heading{},status{},edits[std::size(fields)]{};
 std::string mesh;bool filling=false,dirty=false;ULONGLONG due=0;
 void Status(const std::string& s){SetWindowTextA(status,s.c_str());}
 Json Values(bool overrides=true){auto v=base["defaults"];if(base["meshes"].contains(mesh))v.update(base["meshes"][mesh]);auto group=TuningGroup(draft,mesh);if(!group.empty())v.update(draft["groups"][group]);if(overrides&&draft["meshes"].contains(mesh))v.update(draft["meshes"][mesh]);return v;}
 void Fill(){filling=true;auto v=Values();for(int i=0;i<std::size(fields);i++){auto value=v.value(fields[i].key,i==10?Json("#FFFFFF"):Json(0));auto s=value.is_string()?value.get<std::string>():value.dump();SetWindowTextA(edits[i],s.c_str());EnableWindow(edits[i],!mesh.empty());}SetWindowTextA(heading,(mesh.empty()?"Pick up a supported bottle, then press F7.":mesh+"  |  Group: "+TuningGroup(draft,mesh)).c_str());filling=false;}
 bool Select(std::string name){for(auto it=base["meshes"].begin();it!=base["meshes"].end();++it)if(Lower(it.key())==Lower(name)){mesh=it.key();Fill();return true;}return false;}
 bool Publish(){ValidateTuning(draft);publish(LoadDrinks(root,LoadSettings(root),draft));return true;}
 Json ReadField(int i){char buffer[256]{};GetWindowTextA(edits[i],buffer,256);if(i==10||i==11)return std::string(buffer);size_t used=0;std::string s=buffer;double v=std::stod(s,&used);if(s.find_first_not_of(" \t",used)!=std::string::npos||!std::isfinite(v))throw std::runtime_error("Enter a finite number");return v;}
 bool Apply(){try{if(mesh.empty())throw std::runtime_error("Pick up a supported bottle first");auto next=draft;for(int i=0;i<std::size(fields);i++)next["meshes"][mesh][fields[i].key]=ReadField(i);ValidateTuning(next);auto profiles=LoadDrinks(root,LoadSettings(root),next);draft=std::move(next);publish(std::move(profiles));dirty=false;Status("Live preview. Each row's buttons choose where that value is saved.");return true;}catch(const std::exception& e){Status(std::string("Not applied: ")+e.what());dirty=false;return false;}}
 void Write(const Json& next){ValidateTuning(next);auto temp=UserSettingsRoot(root)/"tuning.json.tmp",file=UserSettingsRoot(root)/"tuning.json";{std::ofstream out(temp);out<<next.dump(2);out.flush();if(!out)throw std::runtime_error("Could not write tuning file");}if(!MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Could not replace tuning.json");saved=next;}
 bool Action(int row,int action){try{if(!Apply())return false;auto key=fields[row].key;auto next=saved;auto value=draft["meshes"][mesh][key];auto group=TuningGroup(draft,mesh);if(action!=0&&group.empty())throw std::runtime_error("Assign this drink to a group first");
  if(action==0)next["meshes"][mesh][key]=value;
  if(action==1){next["groups"][group][key]=value;draft["groups"][group][key]=value;for(auto* doc:{&next,&draft})for(auto it=(*doc)["meshes"].begin();it!=(*doc)["meshes"].end();++it)if(TuningGroup(*doc,it.key())==group)it.value().erase(key);}
  if(action==2){next["meshes"][mesh].erase(key);draft["meshes"][mesh].erase(key);}
  Write(next);Publish();Fill();Status(action==0?"This parameter saved to this mesh.":action==1?"This parameter saved to the group; matching mesh overrides removed.":"This mesh now inherits this parameter from its group (saved).");return true;
 }catch(const std::exception& e){Status(e.what());return false;}}
 void Close(){if(dirty)Apply();ShowWindow(window,SW_HIDE);visible=false;if(session)session(false);}
 void Open(){std::string name;{std::lock_guard lock(targetMutex);name=targetMesh;}if(!Select(name)){Status("No supported held bottle detected. Pick one up, then press F7.");return;}if(session&&!session(true)){Status("Could not enable frozen live preview; see the log.");return;}visible=true;ShowWindow(window,SW_SHOW);SetForegroundWindow(window);Status("Motion frozen; rendering and live preview continue. F7 or X resumes.");}
};
HWND Control(HWND p,const wchar_t* cls,const char* text,DWORD style,int x,int y,int width,int height,int id){auto w=CreateWindowExW(0,cls,L"",WS_CHILD|WS_VISIBLE|style,x,y,width,height,p,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SetWindowTextA(w,text);SendMessageW(w,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),TRUE);return w;}
LRESULT CALLBACK Proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){auto* p=reinterpret_cast<Panel*>(GetWindowLongPtrW(w,GWLP_USERDATA));if(msg==WM_NCCREATE){p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);p->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(p));}if(!p)return DefWindowProcW(w,msg,wp,lp);
 if(msg==WM_CREATE){p->heading=Control(w,L"STATIC","Pick up a bottle, then F7",0,12,12,760,24,0);Control(w,L"STATIC","Edit = live preview. Row actions save only that parameter. Group action replaces mesh overrides.",0,12,42,760,24,0);
 for(int i=0;i<std::size(fields);i++){int y=75+i*32;Control(w,L"STATIC",fields[i].label,0,12,y+4,215,24,0);p->edits[i]=Control(w,L"EDIT","",WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,230,y,135,25,100+i);Control(w,L"BUTTON","Save to mesh",BS_PUSHBUTTON|WS_TABSTOP,375,y,115,25,200+i*3);Control(w,L"BUTTON","Apply to group",BS_PUSHBUTTON|WS_TABSTOP,498,y,115,25,201+i*3);Control(w,L"BUTTON","Use group value",BS_PUSHBUTTON|WS_TABSTOP,621,y,130,25,202+i*3);}
 Control(w,L"BUTTON","Reload saved",BS_PUSHBUTTON|WS_TABSTOP,12,567,140,28,3);Control(w,L"BUTTON","Close / resume",BS_PUSHBUTTON|WS_TABSTOP,165,567,140,28,4);p->status=Control(w,L"STATIC","",0,12,612,740,55,0);p->Fill();SetTimer(w,1,50,nullptr);return 0;}
 if(msg==WM_COMMAND){int id=LOWORD(wp),event=HIWORD(wp);if(id>=100&&id<100+std::size(fields)&&event==EN_CHANGE&&!p->filling){p->dirty=true;p->due=GetTickCount64()+150;}if(id>=200&&id<200+3*std::size(fields)&&event==BN_CLICKED)p->Action((id-200)/3,(id-200)%3);if(id==3){try{p->draft=p->saved=LoadTuning(p->root);p->Publish();p->dirty=false;p->Fill();p->Status("Saved settings reloaded.");}catch(const std::exception& e){p->Status(e.what());}}if(id==4)p->Close();return 0;}
 if(msg==WM_TIMER){static bool pressed=false;DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);bool down=pid==GetCurrentProcessId()&&(GetAsyncKeyState(VK_F7)&0x8000);if(down&&!pressed){if(IsWindowVisible(w))p->Close();else p->Open();}pressed=down;if(p->dirty&&GetTickCount64()>=p->due)p->Apply();return 0;}
 if(msg==WM_CLOSE){p->Close();return 0;}return DefWindowProcW(w,msg,wp,lp);
}
}
bool TuningVisible(){return visible.load();}
void TuningTarget(std::string_view mesh){if(visible)return;std::lock_guard lock(targetMutex);targetMesh=mesh;}
bool TuningSmokeTest(const std::filesystem::path& root){
 auto testRoot=std::filesystem::absolute(root)/("DBLTuning-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
 if(!std::filesystem::create_directory(testRoot))return false;
 std::filesystem::copy_file(root/"drinks.json",testRoot/"drinks.json");std::filesystem::copy(root/"profiles",testRoot/"profiles",std::filesystem::copy_options::recursive);
 auto factory=LoadTuning(root,true);factory["meshes"]["NukaColaBottleFull.nif"]["opacity"]=.12;
 {std::ofstream out(testRoot/"defaults.json");out<<factory.dump(2);}
 Panel p;p.root=testRoot;p.base=AppearanceControls(testRoot);p.draft=p.saved=LoadTuning(testRoot,true);int applied=0;p.publish=[&](DrinkMap){applied++;};
 WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"DBLTuningSmoke";RegisterClassW(&wc);
 auto w=CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPED,0,0,780,712,nullptr,nullptr,wc.hInstance,&p);if(!w)return false;
 bool good=p.Select("NukaColaBottleFull.nif");SetWindowTextA(p.edits[1],"0.37");good=good&&p.Apply()&&applied==1;
 auto checked=[&](const char* label){if(!good){char text[512]{};GetWindowTextA(p.status,text,512);throw std::runtime_error(std::string("Tuning smoke ")+label+": "+text);}};checked("preview");
 SetWindowTextA(p.edits[8],"0.8");good=good&&p.Action(8,0)&&p.saved["meshes"][p.mesh]["wet_refraction"].dump()=="0.8";checked("wet row");
 SetWindowTextA(p.edits[3],"0.2");good=good&&p.Apply()&&p.Action(1,0);
 auto saved=LoadTuning(testRoot);good=good&&std::abs(saved["meshes"][p.mesh]["opacity"].get<double>()-.37)<1e-6&&!saved["meshes"][p.mesh].contains("glass_opacity");checked("single-row save");
 SetWindowTextA(p.edits[1],"0.61");good=good&&p.Action(1,1);saved=LoadTuning(testRoot);good=good&&std::abs(saved["groups"]["cola"]["opacity"].get<double>()-.61)<1e-6&&!saved["meshes"][p.mesh].contains("opacity");checked("group save");
 SetWindowTextA(p.edits[1],"0.81");good=good&&p.Action(1,0)&&p.Action(1,2);saved=LoadTuning(testRoot);good=good&&!saved["meshes"][p.mesh].contains("opacity")&&std::abs(p.Values()["opacity"].get<double>()-.61)<1e-6;checked("group inheritance");
 int before=applied;SetWindowTextA(p.edits[1],"invalid");good=good&&!p.Apply()&&applied==before;
 SetWindowTextA(p.edits[1],"0.61");SetWindowTextA(p.edits[13],"0.35");good=good&&p.Action(13,0);
 saved=LoadTuning(testRoot);good=good&&std::abs(saved["meshes"][p.mesh]["shaking_bubbles"].get<double>()-.35)<1e-6;checked("shaking row");
 KillTimer(w,1);DestroyWindow(w);UnregisterClassW(wc.lpszClassName,wc.hInstance);
 std::filesystem::remove_all(testRoot);return good;
}
void StartTuning(const std::filesystem::path& root,std::function<void(DrinkMap)> publish,std::function<bool(bool)> session){std::thread([root,publish,session]{try{Panel p;p.root=root;p.publish=publish;p.session=session;p.base=AppearanceControls(root);p.draft=p.saved=LoadTuning(root);WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"DynamicBottleLiquidsTuning";wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.hbrBackground=HBRUSH(COLOR_BTNFACE+1);if(!RegisterClassW(&wc))return;auto w=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"Dynamic Bottle Liquids - Held bottle tuning (F7)",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,60,40,780,712,nullptr,nullptr,wc.hInstance,&p);if(!w)return;MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0)if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}if(visible)p.Close();}catch(const std::exception& e){visible=false;session(false);REX::ERROR("Tuning window unavailable: {}",e.what());}}).detach();}
}
