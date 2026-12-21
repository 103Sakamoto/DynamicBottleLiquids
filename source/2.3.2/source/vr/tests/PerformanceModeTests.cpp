#include "PCH.h"
#include "Performance.h"
#include <iostream>
int main(){try{
 using namespace nuka;
 extensiveLogging=false;
 // Null pointers deliberately catch accidental D3D calls in Basic mode.
 Perf().Initialize(nullptr);Perf().SetDrawInfo(1,0);
 if(Perf().BeginNative(nullptr,2)!=-1)throw std::runtime_error("Basic enabled queries");
 Perf().Mark(nullptr,0,0);Perf().End(nullptr,0,false,false);Perf().Poll(nullptr);Perf().CloseFrame();
 auto basic=Perf().Inspect();if(basic.enabled||basic.cpuTotal.available||basic.gpuTotal.available||!basic.cpu.empty())throw std::runtime_error("Basic UI performed profiling");
 if(ProfileNow()!=std::chrono::steady_clock::time_point{})throw std::runtime_error("Basic read profiling clock");
 if(Perf().Summary().find("Complete frames: 0 / 240")==std::string::npos)throw std::runtime_error("Basic collected frames");
 extensiveLogging=true;perBottleGpuTiming=true;
 Microsoft::WRL::ComPtr<ID3D11Device> device;Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context)))throw std::runtime_error("WARP unavailable");
 Perf().Initialize(device.Get());Perf().SetDrawInfo(2,0);
 Perf().AddCpu(2);Perf().AddNativeCpu(2,3,0,0);Perf().AddNativeCpu(2,1,0,0,true);Perf().AddNativeCpu(3,4);
 auto token=Perf().BeginNative(context.Get(),2);if(token<0)throw std::runtime_error("Extensive did not sample");
 Perf().Mark(context.Get(),token,4);Perf().End(context.Get(),token,false,false);Perf().CloseFrame();context->Flush();
 bool done=false;
 for(int i=0;i<1000;i++){Perf().Poll(context.Get());if(Perf().Summary().find("Complete frames: 1 / 240")!=std::string::npos){done=true;break;}Sleep(1);}
 if(!done)throw std::runtime_error("Extensive query completion missing");
 auto summary=Perf().Summary();
 if(summary.find("1 shared disjoint / 2 timestamps")==std::string::npos)throw std::runtime_error("Unexpected query counters");
 auto report=Perf().Inspect();if(!report.cpuTotal.available||report.cpuTotal.average!=9||report.cpuTotal.p95!=9||!report.gpuTotal.available)throw std::runtime_error("Structured totals double-counted direct draw or lost coverage");
 extensiveLogging=false;report=Perf().Inspect();if(report.cpuTotal.available||report.gpuTotal.available||!report.cpu.empty())throw std::runtime_error("Basic exposed stale measured values as live");
 auto scratch=std::filesystem::temp_directory_path()/("DBL-logging-test-"+std::to_string(GetCurrentProcessId()));
 std::filesystem::create_directories(scratch);auto profileRoot=scratch/"DynamicBottleLiquids";
 SaveLoggingMode(profileRoot,true);
 if(extensiveLogging||!SavedExtensiveLogging(profileRoot)||!LoggingRestartRequired(profileRoot))throw std::runtime_error("Saving Extensive changed active mode or lost restart requirement");
 ConfigureLogging(profileRoot);
 if(!extensiveLogging||LoggingRestartRequired(profileRoot))throw std::runtime_error("Startup did not apply Extensive");
 SaveLoggingMode(profileRoot,false);
 if(!extensiveLogging||SavedExtensiveLogging(profileRoot)||!LoggingRestartRequired(profileRoot))throw std::runtime_error("Saving Basic falsely stopped active profiling before restart");
 ConfigureLogging(profileRoot);
 if(extensiveLogging||LoggingRestartRequired(profileRoot)||Perf().Inspect().enabled)throw std::runtime_error("Basic still profiling after restart");
 std::filesystem::remove(scratch/"DynamicBottleLiquids.ini");std::filesystem::remove(scratch);
 std::cout<<"PASS Basic skips D3D and frames; Extensive completes shared GPU timing and counters\n";
 return 0;
 }catch(const std::exception& e){std::cerr<<e.what();return 1;}}
