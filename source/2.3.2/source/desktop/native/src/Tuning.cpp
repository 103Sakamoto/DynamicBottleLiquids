#include "PCH.h"
#include "Tuning.h"
#include "AppearanceEditorModel.h"
#include "EditorHotkeys.h"
#include "Performance.h"
#ifndef DBL_NO_UI
#include "TuningWidgets.h"
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace nuka {
namespace {
std::atomic_bool workerStopping=false;
}
#ifndef DBL_NO_UI
#if defined(DBL_UI_MF) || defined(DBL_UI_DMUI)
#define DBL_HOST_PANEL 1
#endif
namespace {
using Json=nlohmann::json;
std::atomic_bool visible=false,overlay=false,refreshEditor=false;
std::mutex gate,targetGate;
struct HeldTarget {
    std::shared_ptr<const DrinkMap> profiles;
    const DrinkProfile* profile=nullptr;
};
HeldTarget heldTarget;
HeldTarget CurrentTarget(){
    std::lock_guard lock(targetGate);
    return heldTarget;
}
AppearanceEditorModel model;std::filesystem::path root;
std::string status="Pick up a supported drink to edit its effects in game.";bool error=false,dirty=false;ULONGLONG due=0;
EditorHotkey editorKey{},overlayKey{VK_F8,true,false,false};HotkeyEdge editorEdge,overlayEdge;
std::string selectedGroup,editGroup;Json groupEdits=Json::object();char newGroup[81]{};int selectedLogging=0;bool savedLogging=false;
PerformanceReport report;ULONGLONG nextReport=0;
struct Field {const char* key;const char* label;int tab;float lo,hi;bool percent=false,color=false;};
constexpr Field fields[]={
 {"liquid_color","Liquid color",0,0,1,false,true},{"liquid_level","Fill level",0,0,1,true},{"opacity","Opacity",0,0,1,true},
 {"bubble_density","Bubble density",0,0,10},{"shaking_bubbles","Shaking bubbles",0,0,1,true},{"surface_foam","Surface foam",0,0,1,true},{"glow_strength","Glow strength",0,0,10},
 {"glass_color","Glass color",1,0,1,false,true},{"glass_thickness","Glass thickness",1,.01f,1},{"glass_opacity","Glass opacity",1,0,.95f,true},{"refraction_strength","Refraction strength",1,0,20},{"reflection_strength","Reflection strength",1,0,10},
 {"wet_absorption","Wet absorption",2,0,1,true},{"wet_smoothness","Wet smoothness",2,0,1,true},{"wet_refraction","Wet refraction",2,0,1,true},{"wet_drying","Wet drying (seconds)",2,.1f,20}};
void Status(std::string s,bool failed=false){status=std::move(s);error=failed;}
template<class F> void Try(F&& fn){try{fn();}catch(const std::exception& e){Status(e.what(),true);}}
void WriteHotkeys(){
 EditorHotkey::Parse(editorKey.Text());EditorHotkey::Parse(overlayKey.Text());
 if(editorKey==overlayKey)throw std::runtime_error("Editor and overlay shortcuts must differ");
 auto temp=UserSettingsRoot(root)/"ui.json.tmp";Json j={{"editor",editorKey.Text()},{"overlay",overlayKey.Text()}};
 {std::ofstream out(temp);out<<j.dump(2);out.flush();if(!out)throw std::runtime_error("Cannot save shortcuts");}
 if(!MoveFileExW(temp.c_str(),(UserSettingsRoot(root)/"ui.json").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot replace ui.json");
 Status("Shortcuts saved. Changes apply immediately.");
}
bool ValueControl(const Field& f,Json& value){
 if(f.color){
  auto text=value.is_string()?value.get<std::string>():std::string("#FFFFFF");unsigned r=255,g=255,b=255;
  std::sscanf(text.c_str(),"#%02x%02x%02x",&r,&g,&b);float rgb[]={r/255.f,g/255.f,b/255.f};
  bool changed=ImGui::ColorEdit3("##value",rgb,ImGuiColorEditFlags_DisplayHex|ImGuiColorEditFlags_PickerHueWheel|ImGuiColorEditFlags_NoAlpha);
  if(changed){char hex[8];std::snprintf(hex,sizeof(hex),"#%02X%02X%02X",int(rgb[0]*255+.5f),int(rgb[1]*255+.5f),int(rgb[2]*255+.5f));value=hex;}return changed;
 }
 float v=value.is_number()?value.get<float>():f.lo;float shown=f.percent?v*100:v;
 bool changed=ImGui::SliderFloat("##value",&shown,f.percent?f.lo*100:f.lo,f.percent?f.hi*100:f.hi,f.percent?"%.0f%%":"%.2f",ImGuiSliderFlags_AlwaysClamp);
 if(changed){if(f.percent)shown=std::clamp(std::round(shown),f.lo*100,f.hi*100);value=f.percent?shown/100:shown;}return changed;
}
void ActionLine(const char* next) {
    ImGui::SameLine();
#ifdef DBL_HOST_PANEL
    const auto buttonWidth = ImGui::CalcTextSize(next).x + 16.f;
#else
    const auto buttonWidth = ImGui::CalcTextSize(next).x + 2 * ImGui::GetStyle().FramePadding.x;
#endif
    if (ImGui::GetContentRegionAvail().x < buttonWidth) ImGui::NewLine();
}
void ParameterWidth(float reserve) {
    const auto available = ImGui::GetContentRegionAvail().x;
#ifdef DBL_UI_DMUI
    ImGui::SetNextItemWidth(std::max(1.f, available));
#else
    ImGui::SetNextItemWidth(std::min(std::max(1.f, available), std::max(140.f, available - reserve)));
#endif
}
void Appearance(int tab){
 if(model.mesh.empty()){ImGui::TextWrapped("Pick up a supported drink, close this editor and open it again.");return;}
 auto values=model.Values();auto group=model.Group();
 for(auto& f:fields)if(f.tab==tab){ImGui::PushID(f.key);ImGui::Separator();ImGui::TextUnformatted(f.label);
  Json value=values.value(f.key,f.color?Json("#FFFFFF"):Json(f.lo));
  ParameterWidth(355);
  if(ValueControl(f,value))Try([&]{model.Edit(f.key,value);if(!dirty)due=GetTickCount64()+120;dirty=true;Status("Live change pending. Save commits only this parameter.");});
#ifndef DBL_UI_DMUI
  ActionLine("Save");
#endif
  if(ImGui::Button("Save"))Try([&]{model.SaveParameter(f.key,0);Status("Parameter saved to this drink.");});
  ActionLine("Save to group");ImGui::BeginDisabled(group.empty());if(ImGui::Button("Save to group"))Try([&]{model.SaveParameter(f.key,1);Status("Parameter saved to group; member overrides for this parameter cleared.");});
  ActionLine("Apply from group");if(ImGui::Button("Apply from group"))Try([&]{model.SaveParameter(f.key,2);Status("Bottle override removed.");});ImGui::EndDisabled();ImGui::PopID();
 }
}
void Groups(){
#ifdef DBL_UI_DMUI
 static std::string pendingRemoval;
 if(!pendingRemoval.empty()){
  ImGui::TextWrapped("Remove %s? Members become ungrouped. Saved bottle overrides remain.",pendingRemoval.c_str());
  if(ImGui::Button("Confirm removal")){Try([&]{model.DeleteGroup(pendingRemoval);selectedGroup.clear();Status("Group removed and saved.");});pendingRemoval.clear();}
  ActionLine("Cancel");if(ImGui::Button("Cancel"))pendingRemoval.clear();
  return;
 }
#endif
 auto groups=model.Document()["groups"];
 if(!groups.contains(selectedGroup))selectedGroup=groups.empty()?"":groups.begin().key();
 ImGui::SetNextItemWidth(220);if(ImGui::BeginCombo("Group",selectedGroup.empty()?"No groups":selectedGroup.c_str())){for(auto it=groups.begin();it!=groups.end();++it)if(ImGui::Selectable(it.key().c_str(),it.key()==selectedGroup))selectedGroup=it.key();ImGui::EndCombo();}
 ImGui::SetNextItemWidth(220);(void)ImGui::InputText("New group name",newGroup,sizeof(newGroup));
 if(ImGui::Button("Add group"))Try([&]{model.CreateGroup(newGroup);selectedGroup=newGroup;newGroup[0]=0;Status("Group created and saved.");});
 ActionLine("Remove group");ImGui::BeginDisabled(selectedGroup.empty());
 if(ImGui::Button("Remove group")){
#ifdef DBL_UI_DMUI
  pendingRemoval=selectedGroup;
#else
  ImGui::OpenPopup("Remove this group?");
#endif
 }
 ImGui::EndDisabled();
#ifndef DBL_UI_DMUI
 if(ImGui::BeginPopupModal("Remove this group?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){ImGui::TextWrapped("Members become ungrouped. Saved bottle overrides remain intact.");if(ImGui::Button("Remove")){Try([&]{model.DeleteGroup(selectedGroup);selectedGroup.clear();Status("Group removed and saved.");});ImGui::CloseCurrentPopup();}ImGui::SameLine();if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();ImGui::EndPopup();}
#endif

 ImGui::Separator();ImGui::Text("Held drink: %s",model.mesh.empty()?"None":model.mesh.c_str());auto current=model.Group();ImGui::Text("Current group: %s",current.empty()?"Ungrouped":current.c_str());
 ImGui::BeginDisabled(model.mesh.empty()||selectedGroup.empty()||selectedGroup==current);if(ImGui::Button("Add held drink to selected group"))Try([&]{model.AssignGroup(selectedGroup);Status("Membership saved; bottle overrides retained.");});ImGui::EndDisabled();ActionLine("Remove held drink from group");ImGui::BeginDisabled(model.mesh.empty()||current.empty());if(ImGui::Button("Remove held drink from group"))Try([&]{model.AssignGroup("");Status("Drink is now ungrouped; saved overrides retained.");});ImGui::EndDisabled();
 if(!selectedGroup.empty()&&groups.contains(selectedGroup)){ImGui::Separator();ImGui::TextUnformatted("Shared appearance (changes save to this group)");if(editGroup!=selectedGroup){editGroup=selectedGroup;groupEdits=Json::object();}auto values=model.GroupValues(selectedGroup);values.update(groupEdits);
  for(auto& f:fields){ImGui::PushID(f.key);ImGui::TextUnformatted(f.label);auto value=values.value(f.key,f.color?Json("#FFFFFF"):Json(f.lo));ParameterWidth(100);if(ValueControl(f,value))groupEdits[f.key]=value;ActionLine("Save");if(ImGui::Button("Save"))Try([&]{model.SaveGroupParameter(selectedGroup,f.key,value);groupEdits.erase(f.key);Status("Group parameter saved. Bottle overrides remain in effect.");});ImGui::PopID();}
 }
}
void Metric(const TimingMetric& m,const char* label){if(m.available)ImGui::Text("%s: %.3f ms avg | %.3f ms P95",label,m.average,m.p95);else ImGui::Text("%s: N/A",label);}
void Table(const char* name, const std::vector<TimingMetric>& rows) {
    if (!ImGui::BeginTable(name, 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH
            | ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("Stage", 0, 3);
    ImGui::TableSetupColumn("Avg ms");
    ImGui::TableSetupColumn("P95 ms");
    ImGui::TableSetupColumn("Coverage");
    ImGui::TableHeadersRow();
    for (const auto& row : rows) {
        ImGui::TableNextRow();
        (void)ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.name.c_str());
        (void)ImGui::TableNextColumn();
        if (row.available) ImGui::Text("%.3f", row.average);
        else ImGui::TextUnformatted("N/A");
        (void)ImGui::TableNextColumn();
        if (row.available) ImGui::Text("%.3f", row.p95);
        else ImGui::TextUnformatted("N/A");
        (void)ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.sampled ? "Sampled frames" : "All frames");
    }
    ImGui::EndTable();
}
void Diagnostics(){
 bool everyFrame=gpuTimingInterval.load()==1;
 if(ImGui::Checkbox("Measure GPU every active frame (higher profiling overhead)",&everyFrame)){gpuTimingInterval=everyFrame?1:16;Perf().Reset();}
 ImGui::Text("GPU interval: 1/%u active frames",gpuTimingInterval.load());
 ImGui::TextWrapped("Totals cover instrumented rendering scopes, not total game frame time or FPS loss. Missing GPU frames are reported below; CPU and GPU times overlap and must not be added.");
 ImGui::Text("CPU service time since startup: UI %.1f ms | worker %.1f ms | query polling %.1f ms",serviceCpuMs[0].load(),serviceCpuMs[1].load(),serviceCpuMs[2].load());
 ImGui::TextWrapped("Service times are cumulative elapsed CPU scopes, separate from per-frame render totals. Worker sleep is excluded. UI host GPU rendering is not included.");
 ImGui::Text("Active logging: %s",extensiveLogging?"Extensive":"Basic");ImGui::SameLine();ImGui::Text("Saved: %s",savedLogging?"Extensive":"Basic");
 if(savedLogging!=extensiveLogging)ImGui::TextColored({1,.7f,.25f,1},"Restart required. Active logging and profiling have NOT changed yet.");
 const char* choices[]={"Basic","Extensive"};ImGui::SetNextItemWidth(180);ImGui::Combo("Logging mode",&selectedLogging,choices,2);ActionLine("Save logging mode");if(ImGui::Button("Save logging mode"))Try([&]{SaveLoggingMode(root,selectedLogging==1);savedLogging=selectedLogging==1;Status(savedLogging!=extensiveLogging?"Saved. Restart Fallout 4 to apply this logging mode.":"Saved. This logging mode is already active.");});
 ImGui::TextWrapped("Basic disables extensive logs, timing queries and performance collection. Startup, errors and limited health messages remain.");
#ifdef DBL_HOST_PANEL
 if (ImGui::Button("Show performance overlay")) overlay = true;
#else
 if (ImGui::Button("Resume gameplay & show overlay")) {
     overlay = true;
     CloseTuningEditor();
 }
#endif
 ActionLine("Reset measurements");ImGui::BeginDisabled(!extensiveLogging);if(ImGui::Button("Reset measurements")){Perf().Reset();nextReport=0;}ImGui::EndDisabled();
 ImGui::Separator();if(!extensiveLogging){ImGui::TextUnformatted("Profiling disabled. CPU/GPU measurements are unavailable in Basic mode.");return;}
 Metric(report.cpuTotal,"DBL CPU total");Metric(report.gpuTotal,"DBL GPU total");if(report.stale)ImGui::TextUnformatted("No recent bottle draw. Showing last measurements.");
 ImGui::Text("Frames: %u / 240 | Detailed GPU: %u / %u | sample interval configurable",report.frames,report.detailedFrames,report.frames);
 if(ImGui::CollapsingHeader("How totals are calculated"))ImGui::TextWrapped("CPU = hook + non-overlapping producer + compose + non-overlapping shield. GPU = capture + producer + compose + shield on complete measured frames. Totals and P95 are calculated per frame; overlapping/child stages are not added twice. These are DBL measurements, not whole-game frame time. CPU and GPU are not summed.");
 if(ImGui::CollapsingHeader("CPU timings",ImGuiTreeNodeFlags_DefaultOpen))Table("cpu",report.cpu);
 if(ImGui::CollapsingHeader("GPU timings",ImGuiTreeNodeFlags_DefaultOpen))Table("gpu",report.gpu);
 if(ImGui::CollapsingHeader("Activity & query health")){ImGui::Text("Skipped: %u | Invalid: %u | Excluded/reset: %u",report.skipped,report.invalid,report.dropped);for(auto& [label,value]:report.activity)ImGui::Text("%s: %u",label.c_str(),value);}
}
void HotkeyControl(const char* label, EditorHotkey& key) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    (void)ImGui::Checkbox("Ctrl", &key.ctrl);
    ImGui::SameLine();
    (void)ImGui::Checkbox("Shift", &key.shift);
    ImGui::SameLine();
    (void)ImGui::Checkbox("Alt", &key.alt);
    ImGui::SameLine();
    constexpr const char* names[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
    int selected = key.key - VK_F1;
    ImGui::SetNextItemWidth(110);
    if (ImGui::Combo("Key", &selected, names, static_cast<int>(std::size(names)))) key.key = VK_F1 + selected;
    ImGui::PopID();
}
void Shortcuts(){
#ifdef DBL_HOST_PANEL
 static EditorHotkey over=overlayKey;
 ImGui::TextWrapped("Open the editor through your framework's settings panel.");
 HotkeyControl("Performance overlay",over);
 if(ImGui::Button("Save shortcut"))Try([&]{auto old=overlayKey;overlayKey=over;try{WriteHotkeys();}catch(...){overlayKey=old;throw;}overlayEdge.previous=true;});
 ActionLine("Restore default");if(ImGui::Button("Restore default"))over={VK_F8,true,false,false};
#else
static EditorHotkey edit=editorKey,over=overlayKey;
HotkeyControl("Appearance editor",edit);HotkeyControl("Performance overlay",over);if(ImGui::Button("Save shortcuts"))Try([&]{if(edit==over)throw std::runtime_error("Shortcuts must differ");auto oldEdit=editorKey,oldOver=overlayKey;editorKey=edit;overlayKey=over;try{WriteHotkeys();}catch(...){editorKey=oldEdit;overlayKey=oldOver;throw;}editorEdge.previous=overlayEdge.previous=true;});ActionLine("Restore defaults");if(ImGui::Button("Restore defaults")){edit={};over={VK_F8,true,false,false};}ImGui::TextWrapped("Function keys F1-F12 support Ctrl, Shift and Alt combinations. Changes take effect when saved. Avoid shortcuts already assigned to other mods.");
#endif
}

void UpdateReport() {
    if (extensiveLogging && GetTickCount64() >= nextReport) {
        report = Perf().Inspect();
        nextReport = GetTickCount64() + 500;
    }
}
} // namespace
bool TuningVisible() { return visible.load(); }
bool TuningOverlayRequested() { return overlay.load(); }

void TuningFocusChanged(bool focused) {
    if (focused) refreshEditor = true;
    visible = focused;
}

void TuningTarget(const DrinkProfile& profile, const std::shared_ptr<DrinkMap>& profiles) {
    if (!TuningUIRegistered() || visible) return;
    std::lock_guard lock(targetGate);
    if (heldTarget.profile != &profile) heldTarget = {profiles, &profile};
}

void ResetTuningTarget() {
    std::lock_guard lock(targetGate);
    heldTarget = {};
}

TuningHotkeyAction PollTuningHotkeys(bool focused) {
    std::lock_guard lock(gate);
    const bool ctrl = GetAsyncKeyState(VK_CONTROL) & 0x8000;
    const bool shift = GetAsyncKeyState(VK_SHIFT) & 0x8000;
    const bool alt = GetAsyncKeyState(VK_MENU) & 0x8000;
    const auto down = [&](const EditorHotkey& key) {
        return key.Matches(focused, GetAsyncKeyState(key.key) & 0x8000, ctrl, shift, alt);
    };
#ifndef DBL_HOST_PANEL
    const bool toggleEditor = editorEdge.Update(down(editorKey));
#endif
    if (overlayEdge.Update(down(overlayKey))) {
        overlay = !overlay.load();
        if (overlay && visible) return TuningHotkeyAction::CloseEditor;
    }
#ifndef DBL_HOST_PANEL
    if (toggleEditor)
        return visible ? TuningHotkeyAction::CloseEditor : TuningHotkeyAction::OpenEditor;
#endif
    return TuningHotkeyAction::None;
}

void DrawTuningEditor() {
    ServiceCpuScope service(0);
    std::lock_guard lock(gate);
#ifdef DBL_HOST_PANEL
    const auto target = CurrentTarget();
    if (target.profile ? !model.Matches(*target.profile) : !model.mesh.empty()) {
        if (dirty) {
            dirty = false;
            Try([&] { model.Publish(); });
        }
        if (target.profile) model.Select(*target.profile);
        else model.mesh.clear();
        groupEdits = Json::object();
        editGroup.clear();
    }
#else
    if (!visible) return;
    if (refreshEditor.exchange(false)) {
        const auto target = CurrentTarget();
        if (target.profile) model.Select(*target.profile);
        else model.mesh.clear();
        savedLogging = SavedExtensiveLogging(root);
        selectedLogging = savedLogging ? 1 : 0;
    }
#endif
    UpdateReport();

    ImGui::Text("Held drink: %s", model.mesh.empty() ? "None detected" : model.mesh.c_str());
    const auto group = model.Group();
    ImGui::Text("Group: %s", group.empty() ? "Ungrouped" : group.c_str());
    static int page = 0;
    constexpr const char* tabs[] = {"Liquid", "Glass & reflections", "Wetness", "Groups", "Diagnostics", "Shortcuts"};
    ImGui::SetNextItemWidth(220);
    ImGui::Combo("DBL page", &page, tabs, static_cast<int>(std::size(tabs)));
    ImGui::Separator();
    if (page < 3) Appearance(page);
    else if (page == 3) Groups();
    else if (page == 4) Diagnostics();
    else Shortcuts();

    ImGui::Separator();
#ifdef DBL_HOST_PANEL
    ImGui::TextWrapped("%s%s", error ? "Error: " : "", status.c_str());
#else
    ImGui::PushStyleColor(ImGuiCol_Text, error ? ImVec4{1, .35f, .35f, 1} : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    ImGui::TextWrapped("%s", status.c_str());
    ImGui::PopStyleColor();
#endif
    if (ImGui::Button("Reload saved")) Try([&] {
        model.Reload();
        dirty = false;
        groupEdits = Json::object();
        editGroup.clear();
        Status("Saved appearance reloaded.");
    });
}

void DrawTuningOverlay() {
    ServiceCpuScope service(0);
    std::lock_guard lock(gate);
    if (!overlay || visible) return;
    UpdateReport();
#ifndef DBL_HOST_PANEL
    ImGui::SetNextWindowPos({16, 16}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(.8f);
    if (ImGui::Begin("DBL Performance", nullptr, ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav
            | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoFocusOnAppearing)) {
#endif
#ifndef DBL_UI_DMUI
        ImGui::TextUnformatted("Dynamic Bottle Liquids");
#endif
        if (extensiveLogging) {
            Metric(report.cpuTotal, "CPU");
            Metric(report.gpuTotal, "GPU");
            if (report.stale) ImGui::TextUnformatted("No recent bottle draw - last measurements");
        } else ImGui::TextUnformatted("Basic - profiling disabled");
        if (savedLogging != extensiveLogging)
            ImGui::Text("Restart required: saved %s", savedLogging ? "Extensive" : "Basic");
#ifdef DBL_HOST_PANEL
        ImGui::Text("%s hide", overlayKey.Text().c_str());
#else
        ImGui::Text("%s hide | %s editor", overlayKey.Text().c_str(), editorKey.Text().c_str());
    }
    ImGui::End();
#endif
}

#else
bool TuningVisible() { return false; }
void TuningTarget(const DrinkProfile&, const std::shared_ptr<DrinkMap>&) {}
void ResetTuningTarget() {}
#endif

void StartTuning(const std::filesystem::path& path, std::function<void(DrinkMap)> publish) {
#ifndef DBL_NO_UI
    root = path;
    model.Initialize(root, std::move(publish));
    savedLogging = SavedExtensiveLogging(root);
    selectedLogging = savedLogging ? 1 : 0;
    Try([&] {
        const auto file = UserSettingsRoot(root) / "ui.json";
        if (!std::filesystem::exists(file)) return;
        std::ifstream in(file);
        const auto settings = Json::parse(in);
        const auto editorBinding = EditorHotkey::Parse(settings.at("editor").get<std::string>());
        const auto overlayBinding = EditorHotkey::Parse(settings.at("overlay").get<std::string>());
        if (editorBinding == overlayBinding) throw std::runtime_error("Duplicate saved shortcuts; using defaults");
        editorKey = editorBinding;
        overlayKey = overlayBinding;
    });
#else
    if (!extensiveLogging) return;
#endif

    std::atexit([] { workerStopping.store(true, std::memory_order_relaxed); });
    std::thread([] {
#ifndef DBL_NO_UI
        bool wasVisible = false;
#endif
        ULONGLONG nextLog = 0;
        while (!workerStopping.load(std::memory_order_relaxed)) {
            {
                ServiceCpuScope service(1);
#ifndef DBL_NO_UI
                TickTuningUI();
                const bool editorOpen = TuningVisible();
                if (wasVisible && !editorOpen) {
                    Perf().Reset();
                    std::lock_guard lock(gate);
                    nextReport = 0;
                }
                wasVisible = editorOpen;
                if (TuningUIRegistered()) {
                    bool shouldPublish = false;
                    AppearanceEditorModel::PublishSnapshot snapshot;
                    {
                        std::lock_guard lock(gate);
                        if (dirty && GetTickCount64() >= due) {
                            dirty = false;
                            snapshot = model.SnapshotForPublish();
                            shouldPublish = true;
                        }
                    }
                    if (shouldPublish && !workerStopping.load(std::memory_order_relaxed)) {
                        try {
                            auto built = AppearanceEditorModel::BuildForPublish(snapshot);
                            if (!workerStopping.load(std::memory_order_relaxed)) {
                                std::lock_guard lock(gate);
                                model.EmitPublished(std::move(built));
                                Status("Live effect updated. Row actions save only that parameter.");
                            }
                        } catch (const std::exception& e) {
                            if (!workerStopping.load(std::memory_order_relaxed)) {
                                std::lock_guard lock(gate);
                                Status(e.what(), true);
                            }
                        }
                    }
                }
#endif
                if (extensiveLogging && !workerStopping.load(std::memory_order_relaxed) && GetTickCount64() >= nextLog) {
                    nextLog = GetTickCount64() + 5000;
                    REX::INFO("Performance diagnostics:\n{}", Perf().Summary());
                }
            }
#ifdef DBL_NO_UI
            for (int i = 0; i < 50 && !workerStopping.load(std::memory_order_relaxed); ++i) Sleep(100);
#else
            Sleep(16);
#endif
        }
    }).detach();
}
#if defined(DBL_ENGINE_FREE) && !defined(DBL_NO_UI) && !defined(DBL_HOST_PANEL)
bool TuningLayoutTest(const std::filesystem::path& path){
 root=path;model.Initialize(path,[](DrinkMap){});model.Select("NukaColaBottleFull.nif");savedLogging=SavedExtensiveLogging(root);
 auto* prior=ImGui::GetCurrentContext();auto* ctx=ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1280,900};io.DeltaTime=1.f/60;unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);bool ok=true;
 for(int page=0;page<6;page++){ImGui::NewFrame();ImGui::SetNextWindowSize({1100,800});ImGui::Begin("Layout test");if(page<3)Appearance(page);else if(page==3)Groups();else if(page==4)Diagnostics();else Shortcuts();ImGui::End();ImGui::Render();ok=ok&&ImGui::GetDrawData()->TotalVtxCount>0;}
 overlay=true;visible=false;
 for(int frame=0;frame<3;frame++){io.AddMousePosEvent(30,30);ImGui::NewFrame();DrawTuningOverlay();ImGui::Render();if(frame==2)ok=ok&&!io.WantCaptureMouse&&!io.WantCaptureKeyboard;}
 overlay=false;
 ImGui::DestroyContext(ctx);ImGui::SetCurrentContext(prior);return ok;
}
#endif
} // namespace nuka

