// SPDX-License-Identifier: MPL-2.0
#pragma once
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <atomic>
#include <optional>
#include <functional>
namespace rw {
using MiB = uint64_t;
constexpr MiB GiB = 1024;
struct Ram {bool valid=false; MiB total=0,available=0,committed=0,commitLimit=0;};
struct Gpu {bool valid=false; int index=0; MiB total=0,available=0;int temperature=-1,utilization=-1;};
struct Budget {MiB ram=0,vram=0,osFloor=4096,gpuFloor=512,weights=0; bool running=false;};
enum class Status {Ready,Shortage,Impossible,Unknown,Invalid};
struct Decision {Status status=Status::Unknown; MiB ramGap=0,gpuGap=0,weightGap=0; bool ramImpossible=false,gpuImpossible=false,weightImpossible=false,knownGpu=false;};
Decision Evaluate(const Budget&, const Ram&, const Gpu&);
std::optional<MiB> ParseGiB(const std::wstring&);
std::wstring GiBText(MiB);
Ram ReadRam();
struct CpuSample {uint64_t idle=0,kernel=0,user=0;bool valid=false;};
CpuSample ReadCpu();
double CpuPercent(const CpuSample&,const CpuSample&); bool CpuPressure(double); double CpuContribution(const CpuSample&,const CpuSample&,uint64_t); double SampleCpuLoad(const std::atomic_bool&); bool ApprovedHeavyCpu(DWORD,const std::atomic_bool&);
struct DiskTempReading {std::wstring label;int temperature=-999;}; struct GadgetTemperature {std::wstring sensor,label,formatted,raw;}; struct HwTempReport {bool producerVerified=false,recentKey=false,cpuKnown=false,cpuPackage=false;int cpuTemperature=-999,diskMax=-999;unsigned disks=0;std::vector<DiskTempReading> readings;}; bool VerifyHwinfoExecutable(const std::wstring&); HwTempReport ParseGadgetTemperatures(const std::vector<GadgetTemperature>&); HwTempReport ProbeHwinfoGadget(const std::atomic_bool&); struct ThermalZoneReport {unsigned readable=0; int maxTemperature=-999;}; std::optional<int> KelvinToCelsius(double); ThermalZoneReport ProbeThermalZones(const std::atomic_bool&); std::optional<int> ParseNvmeHealthTemperature(const void*,size_t); struct DiskReport {unsigned devices=0,readable=0; int maxTemperature=-999;std::vector<DiskTempReading> readings;}; DiskReport ProbeDiskTemperatures(const std::atomic_bool&); std::optional<int> ParseDiskTemperature(const void*,size_t); struct GpuReport {std::vector<Gpu> devices; std::wstring error;};
GpuReport ParseNvidiaCsv(const std::string&); GpuReport ProbeNvidia(const std::atomic_bool& cancel);
struct App {std::wstring path,sha;};
struct Profile {std::wstring model,engine=L"Strata"; Budget budget; int gpuIndex=0; std::vector<App> approved; uint64_t revision=0;};
bool IsGeneralScene(const Profile&); bool IsProtectedTarget(const Profile&,const App&); MiB DailyMargin(const Ram&); std::wstring BasePath();
std::wstring FileName(const std::wstring&);
bool SafeExecutable(const std::wstring&);
std::optional<App> ApproveIdentity(const std::wstring&);
bool MatchIdentity(const App&);
bool LoadProfile(const std::wstring&, Profile&);
bool SaveProfile(const std::wstring&, Profile&);
struct ActionResult {unsigned exited=0,pending=0,skipped=0,found=0;bool busy=false,cancelled=false;};
enum class CloseResult {Exited,Pending,Skipped};
CloseResult CloseApprovedPid(DWORD pid,const App&,DWORD protectedPid,const std::atomic_bool& cancel,DWORD timeoutMs=5000);
ActionResult ReleaseApproved(const Profile&,DWORD protectedPid,const std::atomic_bool& cancel,const std::function<bool()>& stillNeeded,const std::function<bool(DWORD)>& eligible={});
}
