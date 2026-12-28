// SPDX-License-Identifier: MPL-2.0
#include "Core.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <sstream>
#include <iomanip>
#include <memory>
#include <cstring>
#include <array>
#include <cmath>
using namespace rw;
namespace {
constexpr wchar_t ClassName[]=L"ResourceWatcherNative.v1", RescueClass[]=L"ResourceWatcherRescue.v1", TestClass[]=L"ResourceWatcherTest.v1";
enum : UINT {WM_SNAPSHOT=WM_APP+1,WM_RESULT,WM_TRAY,WM_TELEMETRY};
enum {ID_MODEL=101,ID_ENGINE,ID_RAM,ID_VRAM,ID_OS,ID_GPU_FLOOR,ID_WEIGHTS,ID_RUNNING,ID_GPU_INDEX,ID_APPS,ID_ADD,ID_REMOVE,ID_SAVE,ID_CHECK,ID_APPLY,ID_CANCEL,ID_RESCUE,ID_LANG,ID_GPU,ID_EXIT,ID_SHOW,ID_GUARD,ID_HOME,ID_TARGET,ID_TASKMGR,ID_TELEMETRY,ID_OPTIMIZE,ID_GUARD_OPEN,ID_EXTERNAL,ID_DISK_DETAIL};
struct Snapshot{Ram ram;double cpu=-1;ULONGLONG ticks=0;bool low=false;};
struct Result{std::wstring text;std::optional<App> approved;std::optional<Profile> currentProfile,otherProfile;bool reloadControls=false;Gpu gpu;bool setGpu=false;};
struct State {
 HWND w=nullptr;HANDLE stopEvent=nullptr;UINT layoutDpi=96;HFONT font=nullptr,titleFont=nullptr;HWND header=nullptr,stats=nullptr,decision=nullptr,apps=nullptr;
 HWND model=nullptr,engine=nullptr,ram=nullptr,vram=nullptr,os=nullptr,gpuFloor=nullptr,weights=nullptr,running=nullptr,gpuIndex=nullptr;
 HWND add=nullptr,remove=nullptr,save=nullptr,check=nullptr,apply=nullptr,cancelButton=nullptr,rescueButton=nullptr,langButton=nullptr,gpuButton=nullptr;
 std::vector<HWND> labels,staticControls,guardControls,dailyControls;HWND modeButton=nullptr,targetButton=nullptr,taskButton=nullptr,telemetryButton=nullptr,externalButton=nullptr,diskButton=nullptr,overviewNote=nullptr;std::wstring hwinfoPath;std::array<HWND,4> cards{},bars{};Profile profile,dailyProfile,guardProfile;bool guard=false;std::wstring profileFile;bool rescue=false,english=false,allowTray=true,uiTest=false,trayTest=false,testPassed=false;
 DWORD protectedPid=0;std::atomic_bool stop{false},busy{false},cancel{false},visible{true},snapshotPending{false},resultPending{false};
 std::atomic_bool pressureEnabled{false},pressureWorker{false};std::atomic<double> hardReads{-1};std::atomic<ULONGLONG> hardAt{0};std::mutex snapMutex,resultMutex;Snapshot snap;Result result;Gpu lastGpu;ULONGLONG gpuAt=0;
 std::atomic_bool telemetryBusy{false},diskBusy{false},thermalBusy{false},externalBusy{false},externalEnabled{false};std::mutex externalMutex;HwTempReport external;ULONGLONG externalAt=0,externalNext=0;std::mutex thermalMutex;ThermalZoneReport thermal;ULONGLONG thermalAt=0,thermalNext=0;std::mutex diskMutex;DiskReport disk;ULONGLONG diskAt=0,diskNext=0;std::mutex telemetryMutex;Gpu telemetry;ULONGLONG telemetryAt=0,telemetryNext=0;int lowCount=0;bool notified=false;NOTIFYICONDATAW tray{};bool trayAdded=false;
 // Process-lifetime state: detached workers never access deleted UI objects; close signals cancel.
};
State* a=nullptr;UINT taskbarCreated=0;void AddTray();
std::wstring L(const wchar_t*zh,const wchar_t*en){return a&&a->english?en:zh;}
std::wstring Txt(HWND h){int n=GetWindowTextLengthW(h);if(n<0||n>2048)return {};std::wstring s(static_cast<size_t>(n)+1,L'\0');GetWindowTextW(h,s.data(),n+1);s.resize(static_cast<size_t>(n));return s;}
void Set(HWND h,const std::wstring&s){if(h)SetWindowTextW(h,s.c_str());}
std::wstring Number(MiB v){std::wostringstream o;o<<std::fixed<<std::setprecision(2)<<double(v)/1024.;auto s=o.str();while(s.size()>1&&s.back()==L'0')s.pop_back();if(s.back()==L'.')s.pop_back();return s;}
int Scale(int v){return MulDiv(v,int(a->layoutDpi),96);}
HWND Ctrl(const wchar_t*cls,const std::wstring& txt,DWORD style,int id,int x,int y,int w,int h,DWORD ex=0){
 HWND c=CreateWindowExW(ex,cls,txt.c_str(),WS_CHILD|WS_VISIBLE|style,Scale(x),Scale(y),Scale(w),Scale(h),a->w,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
 if(a->font)SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(a->font),TRUE);return c;
}
HWND Label(const std::wstring&txt,int x,int y,int w,int h){auto c=Ctrl(L"STATIC",txt,SS_LEFT,0,x,y,w,h);a->labels.push_back(c);return c;}
HWND Edit(int id,int x,int y,int w,const std::wstring&txt){auto c=Ctrl(L"EDIT",txt,WS_TABSTOP|ES_AUTOHSCROLL,id,x,y,w,27,WS_EX_CLIENTEDGE);SendMessageW(c,EM_SETLIMITTEXT,128,0);return c;}
HWND Button(int id,int x,int y,int w,const std::wstring&txt){return Ctrl(L"BUTTON",txt,WS_TABSTOP|BS_PUSHBUTTON,id,x,y,w,32);}
void StatusText(const std::wstring&txt){Set(a->decision,txt);}
std::wstring Explain(const Decision& d,const Budget& b,const Ram&r,const Gpu&g,bool general=false){
 std::wstring out;
 if(d.status==Status::Ready)out=L(L"当前预算满足，可以尝试加载模型。不是独占或驻留保证。",L"Budget currently fits. This is not an exclusive reservation.");
 else if(d.status==Status::Impossible){
 out=L(L"当前计划超出物理容量。一键释放无法解决，不会关闭其他程序。\r\n",L"Physical capacity is insufficient. No apps will be closed.\r\n");
 if(d.ramImpossible)out+=L(L"RAM 分配 + 系统保底超过物理 RAM。 ",L"RAM target + OS floor exceeds physical RAM. ");
 if(d.gpuImpossible)out+=L(L"显存分配 + 安全余量超过当前 GPU 容量。 ",L"VRAM target + margin exceeds selected GPU. ");
 if(d.weightImpossible)out+=L(L"全驻留权重至少超出 ",L"Full-residency weights exceed capacity by at least ")+GiBText(d.weightGap)+L". ";if(r.valid){MiB ramCap=r.total>b.osFloor?r.total-b.osFloor:0,gpuCap=g.valid&&g.total>b.gpuFloor?g.total-b.gpuFloor:0;out+=L(L"\r\n可规划 RAM 上限 ",L"\r\nPlannable RAM capacity ")+GiBText(ramCap);if(g.valid)out+=L(L"，所选 GPU 上限 ",L", selected GPU capacity ")+GiBText(gpuCap);if(!d.weightImpossible&&g.valid&&d.gpuImpossible&&b.ram<=ramCap){MiB excess=b.vram>gpuCap?b.vram-gpuCap:0;if(excess&&excess<=ramCap-b.ram)out+=L(L"；引擎若支持，可尝试将 ",L"; if engine supports it, move ")+GiBText(excess)+L(L" 从显存改分配到 RAM。",L" from VRAM to RAM.");}if(!d.weightImpossible&&g.valid&&b.vram&&d.ramImpossible&&b.vram<=gpuCap){MiB excess=b.ram>ramCap?b.ram-ramCap:0;if(excess&&excess<=gpuCap-b.vram)out+=L(L"；若引擎支持，可尝试将 ",L"; if engine supports it, move ")+GiBText(excess)+L(L" 从 RAM 改分配到显存。",L" from RAM to VRAM.");}}
 out+=L(L"\r\n速度优先：更小量化或模型；权重已能放下时缩短上下文/减少并发。质量优先：使用引擎明确支持的 RAM/SSD 分层（可能变慢）。不自动改模型。",L"\r\nSpeed: smaller model/quantization; reduce context/concurrency if weights fit. Quality: supported RAM/SSD tiering (may slow). No automatic changes.");
 }else if(d.status==Status::Unknown){
 out=L(L"无法确认完整预算。显存未知或资源读取失败；不会盲目关闭应用。",L"Cannot verify the complete budget. GPU or system data unavailable; no automatic close.");
 if(d.ramGap)out+=L(L" 当前 RAM 缺口 ",L" RAM gap ")+GiBText(d.ramGap)+L"。";
 }else if(d.status==Status::Shortage){
 out=L(L"当前资源竞争造成不足。",L"Current resource contention leaves a shortfall.");
 if(d.ramGap)out+=L(L" RAM 缺 ",L" RAM short ")+GiBText(d.ramGap)+L"。";
 if(d.gpuGap)out+=L(L" 显存缺 ",L" VRAM short ")+GiBText(d.gpuGap)+L"。";
 out+=L(L" 只会处理已批准且仍安全的应用。",L" Only approved, verified apps may be closed.");
 }else out=L(L"预算无效。",L"Invalid budget.");
 if(general&&d.status==Status::Impossible){
   out=L(L"硬件容量不足，关闭其他程序也不能使此预算满足。未关闭任何程序。\r\n可降低游戏画质、纹理分辨率或其他应用的项目规模；降低目标 RAM / VRAM 要求后重新检查。",L"Hardware capacity is insufficient. No app closed. Reduce game quality, texture resolution or project size, then recheck the RAM/VRAM budget.");
 }else if(general&&d.status==Status::Ready)out=L(L"当前预算满足，可以尝试运行目标程序。不保证独占。",L"Budget fits; try running the target. No exclusive guarantee.");
 if(b.running)out+=L(L"\r\n运行中模式：仅核查余量，不重复扣除已加载预算，无法确认实际驻留。",L"\r\nRunning mode: check margins, not verified residency.");
 if(r.commitLimit&&r.committed>=r.commitLimit*9/10)out+=L(L"\r\n系统提交量接近上限，仍有分配失败风险。",L"\r\nCommit is near its limit; allocations may still fail.");
 if(g.valid)out+=L(L"\r\nGPU ",L"\r\nGPU ")+std::to_wstring(g.index)+L": "+GiBText(g.available)+L" / "+GiBText(g.total)+L" "+L(L"可用",L"available");
 return out;
}
bool ReadInputs(Profile& p,bool requireModel=true){
 p=a->profile;if(!a->guard&&!a->rescue)return true;p.model=Txt(a->model);int eng=static_cast<int>(SendMessageW(a->engine,CB_GETCURSEL,0,0));static const wchar_t* engines[]={L"Strata",L"Ollama",L"LM Studio",L"llama.cpp",L"Manual",L"Game",L"Application"};p.engine=eng>=0&&eng<7?engines[eng]:L"Manual";
 auto r=ParseGiB(Txt(a->ram)),v=ParseGiB(Txt(a->vram)),os=ParseGiB(Txt(a->os)),g=ParseGiB(Txt(a->gpuFloor)),w=ParseGiB(Txt(a->weights));
 if(!r||!v||!os||!g||!w||p.model.size()>512||(requireModel&&(p.model.empty()||(!*r&&!*v&&!*w))))return false;
 if(IsGeneralScene(p)){*w=0;if(requireModel&&(p.model.size()<7||p.model[1]!=L':'||p.model[2]!=L'\\'||_wcsicmp(p.model.c_str()+p.model.size()-4,L".exe")!=0))return false;}
 p.budget={*r,*v,*os,*g,*w,SendMessageW(a->running,BM_GETCHECK,0,0)==BST_CHECKED};auto gi=static_cast<int>(SendMessageW(a->gpuIndex,CB_GETCURSEL,0,0));p.gpuIndex=gi>=0?gi:0;return true;
}
void ListApps(){SendMessageW(a->apps,LB_RESETCONTENT,0,0);for(auto&p:a->profile.approved)SendMessageW(a->apps,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(FileName(p.path).c_str()));}
void UpdateButtons(){bool b=a->busy;for(HWND h:{a->modeButton,a->targetButton,a->taskButton,a->telemetryButton})if(h)EnableWindow(h,!b);for(HWND h:{a->add,a->remove,a->save,a->check,a->apply,a->gpuButton,a->rescueButton,a->langButton,a->model,a->engine,a->ram,a->vram,a->os,a->gpuFloor,a->weights,a->gpuIndex,a->running,a->apps})if(h)EnableWindow(h,!b);EnableWindow(a->cancelButton,b);if(a->rescue){for(HWND h:{a->add,a->remove,a->save,a->gpuButton,a->rescueButton,a->model,a->engine,a->ram,a->vram,a->weights,a->gpuIndex,a->gpuFloor,a->running})if(h)EnableWindow(h,FALSE);}}
void SetProfileControls(){Set(a->model,a->profile.model);Set(a->ram,Number(a->profile.budget.ram));Set(a->vram,Number(a->profile.budget.vram));Set(a->os,Number(a->profile.budget.osFloor));Set(a->gpuFloor,Number(a->profile.budget.gpuFloor));Set(a->weights,Number(a->profile.budget.weights));const wchar_t* es[]={L"Strata",L"Ollama",L"LM Studio",L"llama.cpp",L"Manual",L"Game",L"Application"};int i=4;for(int j=0;j<7;j++)if(a->profile.engine==es[j])i=j;SendMessageW(a->engine,CB_SETCURSEL,i,0);SendMessageW(a->running,BM_SETCHECK,a->profile.budget.running?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(a->gpuIndex,CB_SETCURSEL,a->profile.gpuIndex,0);ListApps();}
bool ProfileDir(){auto base=BasePath();if(base.empty())return false;std::wstring path=base+L"\\data";DWORD at=GetFileAttributesW(path.c_str());if(at==INVALID_FILE_ATTRIBUTES){if(!CreateDirectoryW(path.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;at=GetFileAttributesW(path.c_str());}return at!=INVALID_FILE_ATTRIBUTES&&(at&FILE_ATTRIBUTE_DIRECTORY)&&!(at&FILE_ATTRIBUTE_REPARSE_POINT);}
void ResultPost(Result r){if(a->stop)return;{std::lock_guard<std::mutex> l(a->resultMutex);a->result=std::move(r);}a->resultPending=true;PostMessageW(a->w,WM_RESULT,0,0);}
template<class F>void Work(F task){
 if(a->busy.exchange(true))return;a->cancel=false;UpdateButtons();try{std::thread([task]()mutable{try{task();}catch(...){Result r;r.text=L(L"操作失败；未继续执行。",L"Operation failed; no further action.");ResultPost(std::move(r));}}).detach();}catch(...){a->busy=false;UpdateButtons();StatusText(L(L"无法启动工作线程。",L"Could not start worker."));}
}
Gpu ProbeSelected(int index,std::wstring&err){auto q=ProbeNvidia(a->cancel);err=q.error;for(auto&v:q.devices)if(v.index==index)return v;if(err.empty())err=L(L"没有所选 GPU 的数据",L"Selected GPU unavailable");return {};}
void Texts();void ShowMode(bool guard,bool setProfile=true);void TelemetryRequest(bool force=false);
void Check(bool apply){
 Profile p;if(!ReadInputs(p,!a->rescue)){StatusText(L(L"请选择目标并输入有效的 RAM / 显存预算（GiB）。",L"Select the target and enter valid RAM/VRAM budgets (GiB)."));return;}bool rescue=a->rescue,daily=!a->guard&&!rescue;if(!rescue)a->profile=p;DWORD protect=a->protectedPid;
 StatusText(L(L"正在检查资源；不会阻塞界面。",L"Checking resources; the interface remains available."));
 Work([p,apply,protect,rescue,daily]()mutable{
  Result res;if(rescue){if(apply&&p.revision){Profile disk;if(!LoadProfile(a->profileFile,disk)||disk.revision!=p.revision){res.text=L(L"配置已在另一窗口改变。请关闭并重新打开应急入口；没有执行任何关闭。",L"Profile changed elsewhere. Reopen Rescue; no apps were closed.");ResultPost(std::move(res));return;}}p.budget={0,0,p.budget.osFloor,0,0,true};}auto before=ReadRam();if(daily||rescue)p.budget={0,0,DailyMargin(before),0,0,true};Gpu gpu;std::wstring err;if(p.budget.vram&&!a->cancel)gpu=ProbeSelected(p.gpuIndex,err);auto decision=Evaluate(p.budget,before,gpu);double cpuBefore=daily&&decision.status==Status::Ready?SampleCpuLoad(a->cancel):-1.;bool cpuMode=daily&&CpuPressure(cpuBefore);bool general=IsGeneralScene(p);auto describe=[&](const Decision& d,const Ram& r,const Gpu& g){if(!daily)return Explain(d,p.budget,r,g,general);if(d.status==Status::Ready)return cpuMode?L(L"内存余量充足，但 CPU 检测到高负载。仅当已批准的后台应用持续占用较高时才请求正常退出。",L"RAM headroom is sufficient, but CPU load is high. Only approved background apps with verified high CPU usage may close."):L(L"可用内存充足，未检测到持续高 CPU；无需关闭应用或清缓存。",L"RAM headroom is sufficient; no sustained high CPU detected. No apps or caches need closing.");if(d.status==Status::Shortage)return L(L"可用内存偏低，目标保留 ",L"Available RAM is low; headroom target ")+GiBText(p.budget.osFloor)+L(L"。只处理已批准的后台应用。",L". Only approved background apps may close.");return L(L"无法可靠判断内存状态，不关闭任何应用。",L"RAM status cannot be verified. No apps closed.");};res.setGpu=p.budget.vram>0;res.gpu=gpu;
  if(a->cancel){res.text=L(L"已取消，未执行关闭操作。",L"Canceled; no close action performed.");ResultPost(std::move(res));return;}
  bool saved=!apply||rescue||(ProfileDir()&&SaveProfile(a->profileFile,p));if(apply&&!saved){res.text=L(L"配置保存失败或已有较新版本；为安全起见未关闭任何应用。请重新打开。",L"Profile save failed or changed elsewhere. No application closed. Reopen to reload.");ResultPost(std::move(res));return;}if(apply&&!rescue)res.currentProfile=p;
  if(!apply||(!cpuMode&&decision.status!=Status::Shortage)||p.approved.empty()){
    res.text=(rescue?L(L"应急仅检查系统 RAM 余量；原模型配置不变。\r\n",L"Rescue checks RAM margin only; original model profile unchanged.\r\n"):L"")+describe(decision,before,gpu);if(!err.empty()&&!gpu.valid)res.text+=L"\r\n"+err;
    if(apply&&(decision.status==Status::Shortage||cpuMode)&&p.approved.empty())res.text+=L(L"\r\n没有批准的可关闭应用，请先添加（不会自动选择）。",L"\r\nNo approved apps; add an app first.");
    if(!saved)res.text+=L(L"\r\n设置未保存。",L"\r\nProfile was not saved.");ResultPost(std::move(res));return;
  }
  // Recheck before each actual target. For GPU shortage refresh before another
  // close; unsupported/stale status always stops rather than indiscriminately closing.
  Ram latest=before;Gpu last=gpu;bool first=true;auto needed=[&](){
    if(a->cancel)return false;latest=ReadRam();if(!first&&p.budget.vram){std::wstring e;last=ProbeSelected(p.gpuIndex,e);}first=false;
    return Evaluate(p.budget,latest,last).status==Status::Shortage||(cpuMode&&latest.valid);
  };
  std::function<bool(DWORD)> eligible;Budget budget=p.budget;if(cpuMode)eligible=[budget,protect](DWORD pid)->bool {if(pid==protect)return false;auto mem=ReadRam();Gpu empty;auto check=Evaluate(budget,mem,empty);if(check.status==Status::Shortage)return true;return ApprovedHeavyCpu(pid,a->cancel);};auto action=ReleaseApproved(p,protect,a->cancel,needed,eligible);
  auto after=ReadRam();if(p.budget.vram&&!a->cancel){std::wstring e;last=ProbeSelected(p.gpuIndex,e);}auto final=Evaluate(p.budget,after,last);res.gpu=last;
  res.text=(rescue?L(L"应急 RAM 余量结果。\r\n",L"Rescue RAM margin result.\r\n"):L"")+describe(final,after,last)+L"\r\n"+L(L"正常退出 ",L"Exited ")+std::to_wstring(action.exited)+L(L"；等待/未退出 ",L"; pending ")+std::to_wstring(action.pending)+L(L"；跳过 ",L"; skipped ")+std::to_wstring(action.skipped)+L".";
  if(action.busy)res.text+=L(L" 另一次释放已在运行。",L" Another release is running.");
  if(action.cancelled||a->cancel)res.text+=L(L" 已取消其余操作。",L" Remaining actions canceled.");
   if(cpuMode){double cpuAfter=SampleCpuLoad(a->cancel);res.text+=L(L"\r\nCPU 采样：",L"\r\nCPU samples: ")+std::to_wstring(int(cpuBefore))+L"% → "+(cpuAfter>=0?std::to_wstring(int(cpuAfter))+L"%":L"--")+L(L"（系统整体变化，非固定提速）。",L" (system-wide change; no fixed speedup).");if(!action.exited)res.text+=L(L"\r\n没有确认退出的高占用应用；可能已降载、未获批准或受保护。",L"\r\nNo verified high-CPU exit; load may have dropped, or apps were not approved/protected.");}
 if(before.valid&&after.valid)res.text+=L(L"\r\n系统可用内存 ",L"\r\nSystem available RAM ")+GiBText(before.available)+L" → "+GiBText(after.available)+L(L"（系统整体变化）。",L" (system-wide change).");
  if(!saved)res.text+=L(L" 设置未保存。",L" Profile not saved.");ResultPost(std::move(res));
 });
}
void AddApp(){
 if(a->profile.approved.size()>=3){StatusText(L(L"初版最多批准 3 个应用。",L"Preview supports up to three approved apps."));return;}
 wchar_t path[2048]{};OPENFILENAMEW of{};of.lStructSize=sizeof(of);of.hwndOwner=a->w;of.lpstrFile=path;of.nMaxFile=2048;of.lpstrFilter=L"Application (*.exe)\0*.exe\0\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
 if(!GetOpenFileNameW(&of))return;std::wstring selected(path);
 Profile current;if(!ReadInputs(current,false))current=a->profile;if(IsProtectedTarget(current,App{selected,L""})||!SafeExecutable(selected)){StatusText(L(L"该应用属于保护范围或路径不受支持，不会加入名单。",L"Protected or unsupported application; not approved."));return;}
 std::wstring prompt=L(L"允许在当前预设中点击「一键优化／一键保障」时，向此具体应用发送正常关闭请求？\r\n不会强杀；程序若有保存提示，由你处理。\r\n\r\n",L"Allow graceful close of this exact application in this preset on Optimize/Reserve?\r\nNo force kill; you handle save prompts.\r\n\r\n")+selected;
 if(MessageBoxW(a->w,prompt.c_str(),L(L"批准应用",L"Allow closing application").c_str(),MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)!=IDYES)return;
 StatusText(L(L"正在核验所选程序身份…",L"Verifying the selected executable…"));
 Work([selected](){Result r;r.approved=ApproveIdentity(selected);r.text=r.approved?L(L"\u5df2\u6dfb\u52a0\u53ef\u5173\u95ed\u5e94\u7528\uff1b\u8bf7\u70b9\u4fdd\u5b58\u914d\u7f6e\u4ee5\u4fdd\u7559\u3002",L"App added. Save configuration to retain it."):L(L"无法安全确认程序身份，已跳过。",L"Could not verify the executable; skipped.");ResultPost(std::move(r));});
}
void Save(){Profile p;if(!ReadInputs(p,false)){StatusText(L(L"预算格式无效。",L"Invalid budget fields."));return;}a->profile=p;StatusText(L(L"正在保存设置…",L"Saving profile…"));Work([p]()mutable{Result r;bool ok=ProfileDir()&&SaveProfile(a->profileFile,p);if(ok)r.currentProfile=p;r.text=ok?L(L"已保存当前本地预设。日常优化名单也供独立应急入口使用。",L"Local preset saved. Daily approvals are also used by Rescue."):L(L"无法保存，原有文件未更改。",L"Could not save; previous file unchanged.");ResultPost(std::move(r));});}
void Probe(){int i=static_cast<int>(SendMessageW(a->gpuIndex,CB_GETCURSEL,0,0));if(i<0)i=0;StatusText(L(L"正在尝试读取 NVIDIA 显存（只读）…",L"Reading NVIDIA GPU memory (read-only)…"));Work([i](){Result r;r.setGpu=true;std::wstring err;r.gpu=ProbeSelected(i,err);r.text=r.gpu.valid?L(L"显存查询成功。GPU ",L"GPU query successful. Device ")+std::to_wstring(i)+L": "+GiBText(r.gpu.available)+L" / "+GiBText(r.gpu.total)+L(L" 可用。",L" available."):L(L"显存不可用：",L"GPU unavailable: ")+err;ResultPost(std::move(r));});}
void StartRescue(){wchar_t exe[32768]{};DWORD n=GetModuleFileNameW(nullptr,exe,32768);if(!n||n>=32768)return;std::wstring cmd=L"\""+std::wstring(exe)+L"\" --rescue";STARTUPINFOW s{};s.cb=sizeof(s);PROCESS_INFORMATION p{};if(CreateProcessW(exe,cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&s,&p)){CloseHandle(p.hThread);CloseHandle(p.hProcess);}else StatusText(L(L"无法打开应急入口。",L"Could not open rescue."));}
void PressureWorker(){if(a->pressureWorker.exchange(true))return;try{std::thread([](){PDH_HQUERY q=nullptr;PDH_HCOUNTER c=nullptr;if(PdhOpenQueryW(nullptr,0,&q)==ERROR_SUCCESS&&PdhAddEnglishCounterW(q,L"\\Memory\\Page Reads/sec",0,&c)==ERROR_SUCCESS){PdhCollectQueryData(q);while(!a->stop&&a->pressureEnabled){if(WaitForSingleObject(a->stopEvent,5000)==WAIT_OBJECT_0)break;if(!a->pressureEnabled)break;PDH_FMT_COUNTERVALUE v{};if(PdhCollectQueryData(q)==ERROR_SUCCESS&&PdhGetFormattedCounterValue(c,PDH_FMT_DOUBLE,nullptr,&v)==ERROR_SUCCESS&&(v.CStatus==PDH_CSTATUS_VALID_DATA||v.CStatus==PDH_CSTATUS_NEW_DATA)){a->hardReads=v.doubleValue;a->hardAt=GetTickCount64();}else a->hardReads=-1;}}if(q)PdhCloseQuery(q);a->pressureWorker=false;}).detach();}catch(...){a->pressureWorker=false;}} void Sampler(){auto prior=ReadCpu();HANDLE mem=CreateMemoryResourceNotification(LowMemoryResourceNotification);while(!a->stop){auto now=ReadCpu();BOOL low=FALSE;if(mem)QueryMemoryResourceNotification(mem,&low);Snapshot s{ReadRam(),CpuPercent(prior,now),GetTickCount64(),low!=FALSE};prior=now;{std::lock_guard<std::mutex> lock(a->snapMutex);a->snap=s;}if(!a->snapshotPending.exchange(true)&&!PostMessageW(a->w,WM_SNAPSHOT,0,0))a->snapshotPending=false;
 if(WaitForSingleObject(a->stopEvent,a->visible?2000:5000)==WAIT_OBJECT_0)break;}if(mem)CloseHandle(mem);}
void UpdateDashboard(const Snapshot&);
void RefreshSnapshot(){
 a->snapshotPending=false;if(a->resultPending)PostMessageW(a->w,WM_RESULT,0,0);Snapshot s;if(!a->snapMutex.try_lock())return;s=a->snap;a->snapMutex.unlock();std::wostringstream o;
 o<<L(L"CPU ",L"CPU ");if(s.cpu>=0)o<<std::fixed<<std::setprecision(0)<<s.cpu<<L"%  ";else o<<L"--  ";
 if(s.ram.valid)o<<L(L"可用内存 ",L"RAM available ")<<GiBText(s.ram.available)<<L" / "<<GiBText(s.ram.total);else o<<L(L"内存未知",L"RAM unavailable");
 if(s.ram.commitLimit)o<<L"  "<<L(L"提交 ",L"Commit ")<<GiBText(s.ram.committed)<<L"/"<<GiBText(s.ram.commitLimit);if(s.low)o<<L(L"  · 系统内存压力",L"  · Low memory pressure");
 if(a->lastGpu.valid){o<<L"\r\nGPU "<<a->lastGpu.index<<L": "<<GiBText(a->lastGpu.available)<<L"/"<<GiBText(a->lastGpu.total)<<L(L" 可用",L" free");if(GetTickCount64()-a->gpuAt>15000)o<<L(L"（旧读数）",L" (stale)");}else o<<L"\r\n"<<L(L"显存：未查询或不支持（按「检测显存」）",L"GPU: not queried or unsupported (Probe GPU)");
 bool running=a->guard&&SendMessageW(a->running,BM_GETCHECK,0,0)==BST_CHECKED&&!a->uiTest&&!a->rescue;if(running&&!a->pressureEnabled.exchange(true))PressureWorker();else if(!running)a->pressureEnabled=false;if(running&&a->hardReads>=0&&GetTickCount64()-a->hardAt<15000)o<<L(L"  · 系统硬缺页读取/s ",L"  · System page reads/s ")<<std::fixed<<std::setprecision(1)<<a->hardReads.load();else if(running)o<<L(L" · 硬缺页读取：待采样/未知",L" · Page reads: pending/unknown");if(a->visible)Set(a->stats,o.str());UpdateDashboard(s);if(a->visible&&!a->guard&&!a->rescue&&!a->uiTest)TelemetryRequest();
 Profile p;if(a->guard&&!a->busy&&ReadInputs(p,false)&&p.budget.running&&s.ram.valid){
  if(s.low||s.ram.available<p.budget.osFloor){if(++a->lowCount>=3&&!a->notified){a->notified=true;StatusText(L(L"持续内存余量不足。点击「一键保障」安全释放已批准应用。",L"Sustained low RAM. Press Reserve to safely release approved apps."));if(!a->visible&&a->trayAdded){a->tray.uFlags=NIF_INFO;wcscpy_s(a->tray.szInfoTitle,L"ResourceWatcher");wcsncpy_s(a->tray.szInfo,L(L"内存余量不足，点击托盘查看。",L"Low memory margin. Open ResourceWatcher.").c_str(),_TRUNCATE);a->tray.dwInfoFlags=NIIF_WARNING;Shell_NotifyIconW(NIM_MODIFY,&a->tray);}}}
  else{a->lowCount=0;a->notified=false;}
 }
}
void TrayMenu(){POINT p{};GetCursorPos(&p);HMENU m=CreatePopupMenu();AppendMenuW(m,MF_STRING,ID_HOME,L(L"打开监控面板",L"Hardware monitor").c_str());AppendMenuW(m,MF_STRING,ID_OPTIMIZE,L(L"一键优化",L"Optimize").c_str());AppendMenuW(m,MF_STRING,ID_GUARD_OPEN,L(L"资源保障…",L"Resource guard…").c_str());AppendMenuW(m,MF_STRING,ID_RESCUE,L(L"独立应急入口",L"Rescue").c_str());AppendMenuW(m,MF_SEPARATOR,0,nullptr);AppendMenuW(m,MF_STRING,ID_EXIT,L(L"退出",L"Exit").c_str());SetForegroundWindow(a->w);auto c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,a->w,nullptr);DestroyMenu(m);if(c)PostMessageW(a->w,WM_COMMAND,c,0);PostMessageW(a->w,WM_NULL,0,0);}
void ShowPanel(){ShowWindow(a->w,SW_SHOW);ShowWindow(a->w,SW_RESTORE);SetForegroundWindow(a->w);a->visible=true;RefreshSnapshot();}
void Texts(){
 Set(a->w,a->rescue?L(L"ResourceWatcher 0.3.2 · 应急资源保障（预览）",L"ResourceWatcher 0.3.2 · Rescue (preview)"):L(L"ResourceWatcher 0.3.2 · 资源哨兵（预览）",L"ResourceWatcher 0.3.2 · Resource monitor (preview)"));
 Set(a->header,a->rescue?L(L"应急 · RAM 余量保障",L"Rescue · RAM margin"):(a->guard?L(L"资源保障",L"Resource Guard"):L(L"硬件与资源监控",L"Hardware and resources")));const std::wstring ls[]={L(L"模型名称",L"Model"),L(L"引擎",L"Engine"),L(L"RAM 目标 (GiB)",L"RAM target (GiB)"),L(L"VRAM 目标 (GiB)",L"VRAM target (GiB)"),L(L"系统保底 (GiB)",L"OS margin (GiB)"),L(L"显存余量 (GiB)",L"GPU margin (GiB)"),L(L"全驻留权重 (可选 GiB)",L"Resident weights (optional GiB)"),L(L"GPU 编号",L"GPU index"),L(L"\u5141\u8bb8\u5173\u95ed\u7684\u5e94\u7528\uff08\u6700\u591a 3 \u4e2a\uff09",L"Apps allowed to close (max 3)"),L(L"一键保障先预检；硬件容量不足不关闭任何软件。",L"Reserve checks capacity first; impossible plans close nothing.")};
 for(size_t i=0;i<a->labels.size()&&i<10;i++)Set(a->labels[i],ls[i]);
 Set(a->running,L(L"目标正在运行：只检查剩余余量",L"Already running: check margins only"));Set(a->add,L(L"\u6dfb\u52a0\u53ef\u5173\u95ed\u5e94\u7528",L"Add closable app"));Set(a->remove,L(L"移除",L"Remove"));Set(a->save,L(L"保存配置",L"Save"));Set(a->check,L(L"只读检查",L"Check"));Set(a->apply,a->rescue?L(L"应急优化",L"Optimize RAM"):a->guard?L(L"一键保障",L"Reserve"):L(L"一键优化",L"Optimize"));Set(a->cancelButton,L(L"取消",L"Cancel"));Set(a->rescueButton,L(L"应急入口",L"Rescue"));Set(a->langButton,a->english?L"中文":L"EN");Set(a->gpuButton,L(L"检测显存",L"Probe GPU"));
 Set(a->modeButton,a->guard?L(L"返回首页",L"Home"):L(L"资源保障…",L"Resource guard…"));Set(a->telemetryButton,L(L"刷新温度读数",L"Refresh sensors"));Set(a->taskButton,L(L"资源详情",L"Resource details"));Set(a->externalButton,L(L"\u6e29\u5ea6\u6e90\u8bbe\u7f6e...",L"Temperature source..."));Set(a->diskButton,L(L"\u786c\u76d8\u6e29\u5ea6\u8be6\u60c5",L"Disk temperatures"));Set(a->targetButton,L(L"选择",L"Browse"));
 if(!a->guard||a->rescue){Set(a->labels[8],L(L"\u5141\u8bb8\u5173\u95ed\u7684\u5e94\u7528\uff08\u6700\u591a 3 \u4e2a\uff09",L"Apps allowed to close (max 3)"));Set(a->labels[9],L(L"先检查实际资源压力；无需优化时不会关闭软件。",L"Checks actual resource pressure; closes nothing if no optimization is needed."));}
 else{int eng=static_cast<int>(SendMessageW(a->engine,CB_GETCURSEL,0,0));if(eng>=5){Set(a->labels[0],L(L"目标 EXE",L"Target EXE"));Set(a->labels[1],L(L"场景",L"Scene"));}else Set(a->labels[1],L(L"场景/引擎",L"Scene/engine"));}
}
void ShowMode(bool guard,bool setProfile){
 if(a->rescue)guard=true;
 if(setProfile&&guard!=a->guard&&!a->rescue){
  Profile current;if(!ReadInputs(current,false))current=a->profile;
  if(a->guard)a->guardProfile=current;else a->dailyProfile=current;
  a->guard=guard;a->profile=guard?a->guardProfile:a->dailyProfile;
  a->profileFile=BasePath()+(guard?L"\\data\\profile.rw":L"\\data\\daily.rw");
  SetProfileControls();
 }
 a->guard=guard;
 if(!guard)a->pressureEnabled=false;
 for(auto h:a->guardControls)ShowWindow(h,guard&&!a->rescue?SW_SHOW:SW_HIDE);
 for(auto h:a->dailyControls)ShowWindow(h,!guard&&!a->rescue?SW_SHOW:SW_HIDE);
 if(a->modeButton)ShowWindow(a->modeButton,a->rescue?SW_HIDE:SW_SHOW);
 bool general=guard&&(static_cast<int>(SendMessageW(a->engine,CB_GETCURSEL,0,0))>=5);
 if(guard&&!a->rescue){ShowWindow(a->targetButton,general?SW_SHOW:SW_HIDE);ShowWindow(a->weights,general?SW_HIDE:SW_SHOW);ShowWindow(a->labels[6],general?SW_HIDE:SW_SHOW);if(general)Set(a->weights,L"0");}
 Texts();UpdateButtons();
 if(setProfile)StatusText(a->guard?L(L"选择大模型引擎，或选择 Game/App 并指定目标 EXE。资源保障不改变引擎或游戏设置。",L"Select an AI engine or Game/App and choose its target executable. Nothing is changed in the engine or game."):L(L"日常监控无需设置。点击「一键优化」按实际压力处理已批准应用；尚未批准应用时不关闭任何程序。",L"Monitoring needs no setup. Optimize acts only on approved apps under verified pressure. No approval means no apps close."));
}
std::wstring Percent(double x){if(x<0||x>100)return L"--";return std::to_wstring(static_cast<int>(std::lround(x)))+L"%";}
double MemoryPercent(MiB total,MiB free){return total&&free<=total?100.0*double(total-free)/double(total):-1.;}
void DiskTelemetryRequest(bool force){
 if(a->rescue||a->uiTest||a->stop||a->diskBusy||(!force&&GetTickCount64()<a->diskNext))return;
 a->diskBusy=true;a->diskNext=GetTickCount64()+60000;try{std::thread([](){DiskReport d;try{d=ProbeDiskTemperatures(a->stop);}catch(...){} {std::lock_guard<std::mutex> l(a->diskMutex);a->disk=std::move(d);a->diskAt=GetTickCount64();}a->diskBusy=false;if(!a->stop)PostMessageW(a->w,WM_TELEMETRY,0,0);}).detach();}catch(...){a->diskBusy=false;}
}
void ThermalTelemetryRequest(bool force){
 if(a->rescue||a->uiTest||a->stop||a->thermalBusy||(!force&&GetTickCount64()<a->thermalNext))return;
 a->thermalBusy=true;a->thermalNext=GetTickCount64()+15000;
 try{std::thread([](){ThermalZoneReport r;try{r=ProbeThermalZones(a->stop);}catch(...){} {std::lock_guard<std::mutex> l(a->thermalMutex);a->thermal=r;a->thermalAt=GetTickCount64();}a->thermalBusy=false;if(!a->stop)PostMessageW(a->w,WM_TELEMETRY,0,0);}).detach();}catch(...){a->thermalBusy=false;}
}
void ExternalTelemetryRequest(bool force){
 if(a->rescue||a->uiTest||a->stop||!a->externalEnabled||a->externalBusy||(!force&&GetTickCount64()<a->externalNext))return;
 a->externalBusy=true;a->externalNext=GetTickCount64()+5000;
 try{std::thread([](){HwTempReport r;try{r=ProbeHwinfoGadget(a->stop);}catch(...){} {std::lock_guard<std::mutex> l(a->externalMutex);a->external=std::move(r);a->externalAt=GetTickCount64();}a->externalBusy=false;if(!a->stop)PostMessageW(a->w,WM_TELEMETRY,0,0);}).detach();}catch(...){a->externalBusy=false;}
}
void TelemetryRequest(bool force){
 ExternalTelemetryRequest(force);ThermalTelemetryRequest(force);DiskTelemetryRequest(force);
 if(a->rescue||a->uiTest||a->stop||a->busy||a->telemetryBusy||(!force&&GetTickCount64()<a->telemetryNext))return;
 a->telemetryBusy=true;a->telemetryNext=GetTickCount64()+20000;
 try{std::thread([](){Gpu g;try{auto q=ProbeNvidia(a->stop);if(!q.devices.empty())g=q.devices.front();}catch(...){}
 {std::lock_guard<std::mutex> l(a->telemetryMutex);a->telemetry=g;a->telemetryAt=GetTickCount64();}a->telemetryBusy=false;if(!a->stop)PostMessageW(a->w,WM_TELEMETRY,0,0);}).detach();}catch(...){a->telemetryBusy=false;}
}
std::wstring TempText(int c){return c==-999?L"--":std::to_wstring(c)+L"\u00b0C";}
std::wstring ExternalState(const HwTempReport& e,ULONGLONG at){
 if(!a->externalEnabled)return L(L"HWiNFO \u672a\u8fde\u63a5",L"HWiNFO off");
 if(!at||GetTickCount64()-at>=15000)return L(L"HWiNFO \u7b49\u5f85\u6570\u636e",L"HWiNFO waiting");
 if(!e.producerVerified)return L(L"HWiNFO \u672a\u8fd0\u884c\u6216\u672a\u9a8c\u8bc1",L"HWiNFO not running/verified");
 if(!e.recentKey)return L(L"Gadget \u5c1a\u672a\u8bbe\u7f6e/\u6570\u636e\u8fc7\u671f",L"Gadget not set/stale");
 if(!e.cpuKnown&&!e.disks)return L(L"Gadget \u672a\u9009\u6e29\u5ea6\u9879",L"Gadget no supported temperature");
 return L(L"HWiNFO \u5df2\u8fde\u63a5",L"HWiNFO connected");
}
std::wstring DiskDetails(const DiskReport& d,bool dFresh,const HwTempReport& e,bool eFresh){
 std::wstring out=L(L"\u786c\u76d8\u6e29\u5ea6\uff08\u5f53\u524d\u5feb\u7167\uff09\r\n",L"Disk temperatures (current snapshot)\r\n");
 if(eFresh&&!e.readings.empty()){out+=L(L"HWiNFO \u62a5\u544a\uff1a\r\n",L"HWiNFO reported:\r\n");unsigned n=0;for(const auto& row:e.readings){out+=std::to_wstring(++n)+L". "+row.label+L"   "+TempText(row.temperature)+L"\r\n";}}
 if(dFresh&&!d.readings.empty()){out+=L(L"Windows \u539f\u751f\u679a\u4e3e\uff08\u5e8f\u53f7\u4e0d\u7b49\u540c\u4e8e\u76d8\u7b26\uff09\uff1a\r\n",L"Windows native enumeration (not drive letters):\r\n");for(const auto& row:d.readings)out+=L(L"\u8bbe\u5907 ",L"Device ")+row.label+L"   "+TempText(row.temperature)+L"\r\n";}
 if((!eFresh||e.readings.empty())&&(!dFresh||d.readings.empty()))out+=L(L"\u5c1a\u672a\u83b7\u5f97\u6e29\u5ea6\uff0c\u7a0d\u540e\u518d\u70b9\u67e5\u770b\u3002",L"No readings yet. Try again shortly.");
 else out+=L(L"-- \u4ee3\u8868\u4e0d\u652f\u6301\u6216\u672a\u53d6\u5230\uff0c\u4e24\u79cd\u6765\u6e90\u53ef\u80fd\u5305\u542b\u540c\u4e00\u786c\u76d8\u3002",L"-- means unavailable; sources may list the same disk.");
 return out;
}
void ShowDiskDetails(){DiskReport d;HwTempReport e;ULONGLONG da=0,ea=0;{std::unique_lock<std::mutex> lock(a->diskMutex,std::try_to_lock);if(lock.owns_lock()){d=a->disk;da=a->diskAt;}}if(a->externalEnabled){std::unique_lock<std::mutex> lock(a->externalMutex,std::try_to_lock);if(lock.owns_lock()){e=a->external;ea=a->externalAt;}}
 StatusText(DiskDetails(d,da&&GetTickCount64()-da<120000,e,a->externalEnabled&&e.producerVerified&&e.recentKey&&ea&&GetTickCount64()-ea<15000));DiskTelemetryRequest(false);ExternalTelemetryRequest(false);
}
void StartSelectedHwinfo(){
 if(a->busy||a->uiTest)return;
 wchar_t path[2048]{};if(a->hwinfoPath.size()<2048)wcsncpy_s(path,a->hwinfoPath.c_str(),_TRUNCATE);OPENFILENAMEW of{};of.lStructSize=sizeof(of);of.hwndOwner=a->w;of.lpstrFile=path;of.nMaxFile=2048;of.lpstrFilter=L"HWiNFO64.exe\0HWiNFO64.exe\0\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
 if(a->hwinfoPath.empty()&&!GetOpenFileNameW(&of))return;
 auto selected=std::wstring(path);
 if(MessageBoxW(a->w,(L(L"\u53ea\u5728\u7b7e\u540d\u9a8c\u8bc1\u540e\u542f\u52a8 HWiNFO\uff0c\u53ef\u80fd\u51fa\u73b0 Windows \u6743\u9650\u63d0\u793a\uff1b\u4e0d\u8bbe\u7f6e\u5f00\u673a\u542f\u52a8\u3002\r\n",L"Start HWiNFO only after signature verification; Windows may request elevation. No startup change.\r\n")+selected).c_str(),L(L"\u542f\u52a8 HWiNFO",L"Start HWiNFO").c_str(),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;
 a->hwinfoPath=selected;a->externalEnabled=true;StatusText(L(L"\u6b63\u5728\u9a8c\u8bc1 HWiNFO \u7b7e\u540d...",L"Verifying HWiNFO signature..."));
 Work([selected](){Result result;if(!VerifyHwinfoExecutable(selected)){result.text=L(L"\u65e0\u6cd5\u9a8c\u8bc1 REALiX \u5b98\u65b9\u7b7e\u540d\uff0c\u672a\u542f\u52a8\u3002",L"Official REALiX signature could not be verified. Not launched.");}else if(ProbeHwinfoGadget(a->stop).producerVerified){result.text=L(L"HWiNFO \u5df2\u5728\u8fd0\u884c\uff0c\u7b49\u5f85\u6e29\u5ea6\u6570\u636e\u3002",L"HWiNFO already running; waiting for data.");}else if(a->cancel||a->stop){result.text=L(L"\u5df2\u53d6\u6d88\uff0c\u672a\u542f\u52a8 HWiNFO\u3002",L"Canceled. HWiNFO was not started.");}else{auto dir=selected.substr(0,selected.find_last_of(L"\\/"));auto h=ShellExecuteW(a->w,L"open",selected.c_str(),nullptr,dir.c_str(),SW_SHOWNORMAL);result.text=reinterpret_cast<INT_PTR>(h)>32?L(L"\u5df2\u53d1\u9001\u542f\u52a8\u8bf7\u6c42\uff0c\u8bf7\u5728 HWiNFO \u542f\u7528 Gadget \u62a5\u544a\u3002",L"Launch requested. Enable Gadget reporting in HWiNFO."):L(L"\u542f\u52a8\u672a\u5b8c\u6210\u3002",L"Launch not completed.");}ResultPost(std::move(result));});
}
void SourceMenu(){if(a->busy||a->uiTest)return;HMENU m=CreatePopupMenu();if(!m)return;AppendMenuW(m,MF_STRING,1,L(L"\u8fde\u63a5\u6b63\u5728\u8fd0\u884c\u7684 HWiNFO",L"Connect running HWiNFO").c_str());AppendMenuW(m,MF_STRING,2,(a->hwinfoPath.empty()?L(L"\u9009\u62e9\u5e76\u542f\u52a8\u5b98\u65b9 HWiNFO...",L"Select and start official HWiNFO..."):L(L"\u542f\u52a8\u5df2\u9009\u5b9a HWiNFO",L"Start selected HWiNFO")).c_str());if(!a->hwinfoPath.empty())AppendMenuW(m,MF_STRING,3,L(L"\u91cd\u65b0\u9009\u62e9\u8def\u5f84...",L"Choose another path...").c_str());AppendMenuW(m,MF_STRING,4,L(L"\u65ad\u5f00\u5916\u90e8\u6e29\u5ea6",L"Disconnect external temperatures").c_str());RECT rc{};GetWindowRect(a->externalButton,&rc);auto id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_TOPALIGN,rc.left,rc.bottom,0,a->w,nullptr);DestroyMenu(m);
 if(id==1){a->externalEnabled=true;StatusText(L(L"\u6b63\u5728\u67e5\u627e\u5b98\u65b9 HWiNFO \u9009\u5b9a\u7684 Gadget \u6e29\u5ea6\u9879...",L"Looking for signed HWiNFO and selected Gadget temperatures..."));ExternalTelemetryRequest(true);}
 else if(id==2||id==3){if(id==3)a->hwinfoPath.clear();StartSelectedHwinfo();}
 else if(id==4){a->externalEnabled=false;StatusText(L(L"\u5df2\u65ad\u5f00\uff0c\u539f\u751f\u76d1\u63a7\u7ee7\u7eed\u3002",L"External readings disconnected; native monitoring continues."));}
 RefreshSnapshot();
}
void UpdateDashboard(const Snapshot& s){
 if(a->rescue)return;
 Gpu g;ULONGLONG at=0;if(a->telemetryMutex.try_lock()){g=a->telemetry;at=a->telemetryAt;a->telemetryMutex.unlock();}
 DiskReport disk;ULONGLONG diskAt=0;{std::unique_lock<std::mutex> lock(a->diskMutex,std::try_to_lock);if(lock.owns_lock()){disk=a->disk;diskAt=a->diskAt;}}bool diskKnown=disk.readable&&diskAt&&GetTickCount64()-diskAt<120000;std::wstring diskTemp=diskKnown?std::to_wstring(disk.maxTemperature)+L"°C":L"--";
 ThermalZoneReport thermal;ULONGLONG thermalAt=0;if(a->thermalMutex.try_lock()){thermal=a->thermal;thermalAt=a->thermalAt;a->thermalMutex.unlock();}bool thermalKnown=thermal.readable&&thermalAt&&GetTickCount64()-thermalAt<45000;std::wstring zone=thermalKnown?std::to_wstring(thermal.maxTemperature)+L"°C":L"--";
 HwTempReport ext;ULONGLONG extAt=0;if(a->externalEnabled){std::unique_lock<std::mutex> lock(a->externalMutex,std::try_to_lock);if(lock.owns_lock()){ext=a->external;extAt=a->externalAt;}}bool extFresh=a->externalEnabled&&ext.producerVerified&&ext.recentKey&&extAt&&GetTickCount64()-extAt<15000;bool extCpu=extFresh&&ext.cpuKnown;bool extDisk=extFresh&&ext.disks>0;std::wstring sourceTemp=extCpu?std::to_wstring(ext.cpuTemperature)+L"°C":L"--";bool extPartial=extDisk&&disk.devices>0&&ext.disks<disk.devices;std::wstring diskShown=extDisk?std::to_wstring(ext.diskMax)+L"°C":diskTemp;
 bool stale=!at||GetTickCount64()-at>45000;bool known=g.valid&&!stale;double ram=s.ram.valid?MemoryPercent(s.ram.total,s.ram.available):-1.,vram=known?MemoryPercent(g.total,g.available):-1.,gpu=known&&g.utilization>=0?g.utilization:-1.;
 std::wstring temp=known&&g.temperature>=0?std::to_wstring(g.temperature)+L"°C":L"--";
 std::wstring cpu=L"CPU "+Percent(s.cpu)+L"  |  "+(extCpu?(ext.cpuPackage?L(L"封装 ",L"Package "):L" Tctl/Tdie ")+sourceTemp+L" (HWiNFO)":L(L"封装温度 --",L"Package temp --"));
 std::wstring mem=L(L"内存 ",L"RAM ")+Percent(ram);
 if(s.ram.valid&&s.ram.available<=s.ram.total)mem+=L"  ("+GiBText(s.ram.total-s.ram.available)+L" / "+GiBText(s.ram.total)+L")";
 std::wstring gpuLabel=L"GPU "+Percent(gpu)+L"  |  "+L(L"温度 ",L"Temp ")+temp;
 std::wstring vramLabel=L(L"显存 ",L"VRAM ")+Percent(vram);
 if(known)vramLabel+=L"  ("+GiBText(g.total-g.available)+L" / "+GiBText(g.total)+L")";
 if(!a->guard&&a->visible){
  double values[]={s.cpu,ram,gpu,vram};std::wstring names[]={cpu,mem,gpuLabel,vramLabel};
  for(int i=0;i<4;i++){if(a->cards[i])Set(a->cards[i],names[i]);if(a->bars[i]){ShowWindow(a->bars[i],values[i]>=0?SW_SHOW:SW_HIDE);if(values[i]>=0)SendMessageW(a->bars[i],PBM_SETPOS,static_cast<WPARAM>(std::lround(values[i])),0);}}
  Set(a->stats,s.low?L(L"系统内存压力偏高 · 先检查，再安全优化",L"System memory pressure · check before optimizing"):L(L"实时系统快照 · 可用内存 ",L"Live system snapshot · available RAM ")+(s.ram.valid?GiBText(s.ram.available):L"--"));
  std::wstring note=L(L"ACPI 热区（非 CPU 封装）",L"ACPI zone (not CPU package) ")+zone+L(L"  |  磁盘最高 ",L"  |  Disk max ")+diskShown;
  if(extDisk)note+=L" ("+std::to_wstring(ext.disks)+L(L" 块，HWiNFO 最近报告）",L" drives, HWiNFO reported)");else note+=diskKnown?L" ("+std::to_wstring(disk.readable)+L"/"+std::to_wstring(disk.devices)+L")":a->diskBusy?L(L"（读取中）",L" (reading)"):L(L"（未获取）",L" (unavailable)");
  if(extPartial&&diskKnown)note+=L" | "+L(L"\u539f\u751f ",L"Native ")+diskTemp+L" ("+std::to_wstring(disk.readable)+L"/"+std::to_wstring(disk.devices)+L")";note+=L"  |  "+ExternalState(ext,extAt);Set(a->overviewNote,note);Set(a->externalButton,!a->externalEnabled?L(L"\u6e29\u5ea6\u6e90\u8bbe\u7f6e...",L"Temperature source..."):extFresh&&(ext.cpuKnown||ext.disks)?L(L"\u6e29\u5ea6\u6e90\uff1a\u5df2\u8fde\u63a5...",L"Source: connected..."):extAt&&!ext.producerVerified?L(L"\u6e29\u5ea6\u6e90\uff1a\u672a\u8fd0\u884c...",L"Source: unavailable..."):L(L"\u6e29\u5ea6\u6e90\uff1a\u7b49\u5f85\u6570\u636e...",L"Source: waiting..."));
 }
 if(a->trayAdded){
  std::wstring t=L"CPU "+Percent(s.cpu)+L" ("+(extCpu?(ext.cpuPackage?L(L"封装 ",L"package "):L"Tctl/Tdie ")+sourceTemp+L" HWiNFO":L(L"封装 --",L"package --"))+L")\n"+L(L"内存 ",L"RAM ")+Percent(ram)+L"\nGPU "+Percent(gpu)+L" ("+temp+L") · "+L(L"显存 ",L"VRAM ")+Percent(vram);
  t+=L"\n"+L(L"热区 ",L"ACPI zone ")+zone+L" · "+L(L"磁盘最高 ",L"Disk max ")+diskShown+(extDisk?L" HWiNFO "+std::to_wstring(ext.disks)+(disk.devices?L"/"+std::to_wstring(disk.devices):L""):diskKnown?L" "+std::to_wstring(disk.readable)+L"/"+std::to_wstring(disk.devices):L"");if(!known)t+=L(L" · 显卡待更新",L" · GPU pending");
  wcsncpy_s(a->tray.szTip,t.c_str(),_TRUNCATE);a->tray.uFlags=NIF_TIP;Shell_NotifyIconW(NIM_MODIFY,&a->tray);
 }
}
void BuildControls(){
 a->font=CreateFontW(-Scale(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");a->titleFont=CreateFontW(-Scale(24),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 a->header=Ctrl(L"STATIC",L"",SS_LEFT,0,18,14,500,35);SendMessageW(a->header,WM_SETFONT,reinterpret_cast<WPARAM>(a->titleFont),TRUE);a->langButton=Button(ID_LANG,628,14,74,L"EN");
 a->stats=Ctrl(L"STATIC",L"…",SS_LEFT,0,20,54,682,48);a->modeButton=Button(ID_GUARD,502,14,118,L"");
 Label(L"",20,110,110,23);a->model=Edit(ID_MODEL,132,106,260,L"");SendMessageW(a->model,EM_SETLIMITTEXT,512,0);a->targetButton=Button(ID_TARGET,400,103,57,L"…");Label(L"",468,110,65,23);a->engine=Ctrl(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,ID_ENGINE,535,106,166,160);for(auto s:{L"Strata",L"Ollama",L"LM Studio",L"llama.cpp",L"Manual AI",L"Game / 游戏",L"App / 应用"})SendMessageW(a->engine,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
 Label(L"",20,149,182,25);a->ram=Edit(ID_RAM,202,145,105,L"0");Label(L"",370,149,185,25);a->vram=Edit(ID_VRAM,557,145,145,L"0");
 Label(L"",20,188,182,25);a->os=Edit(ID_OS,202,184,105,L"4");Label(L"",370,188,185,25);a->gpuFloor=Edit(ID_GPU_FLOOR,557,184,145,L"0.5");
 Label(L"",20,226,182,25);a->weights=Edit(ID_WEIGHTS,202,222,105,L"0");Label(L"",370,226,100,25);a->gpuIndex=Ctrl(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,ID_GPU_INDEX,478,222,70,230);for(int i=0;i<32;i++){auto s=std::to_wstring(i);SendMessageW(a->gpuIndex,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));}a->gpuButton=Button(ID_GPU,557,220,145,L"");
 a->running=Ctrl(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,ID_RUNNING,20,260,680,30);
 Label(L"",20,304,700,24);a->apps=Ctrl(L"LISTBOX",L"",WS_TABSTOP|LBS_NOTIFY|WS_VSCROLL,ID_APPS,20,332,492,78,WS_EX_CLIENTEDGE);a->add=Button(ID_ADD,525,332,177,L"");a->remove=Button(ID_REMOVE,525,372,177,L"");
 Label(L"",20,418,700,24);
 a->check=Button(ID_CHECK,20,451,126,L"");a->apply=Button(ID_APPLY,155,451,148,L"");SendMessageW(a->apply,BM_SETSTYLE,BS_DEFPUSHBUTTON,TRUE);a->save=Button(ID_SAVE,312,451,120,L"");a->cancelButton=Button(ID_CANCEL,441,451,100,L"");a->rescueButton=Button(ID_RESCUE,550,451,152,L"");
 a->decision=Ctrl(L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP,0,20,495,682,118,WS_EX_CLIENTEDGE);
 a->guardControls={a->model,a->engine,a->ram,a->vram,a->os,a->gpuFloor,a->weights,a->gpuIndex,a->gpuButton,a->running,a->targetButton};for(size_t i=0;i<8&&i<a->labels.size();++i)a->guardControls.push_back(a->labels[i]);
 if(!a->rescue){for(int i=0;i<4;i++){int x=20+(i%2)*350,y=107+(i/2)*67;a->cards[i]=Ctrl(L"STATIC",L"…",SS_LEFT,0,x,y,332,28);a->bars[i]=Ctrl(PROGRESS_CLASSW,L"",PBS_SMOOTH,0,x,y+28,332,13);SendMessageW(a->bars[i],PBM_SETRANGE32,0,100);a->dailyControls.push_back(a->cards[i]);a->dailyControls.push_back(a->bars[i]);}a->overviewNote=Ctrl(L"STATIC",L"",SS_LEFT,0,20,246,682,26);a->telemetryButton=Button(ID_TELEMETRY,20,270,148,L"");a->taskButton=Button(ID_TASKMGR,180,270,148,L"");a->externalButton=Button(ID_EXTERNAL,340,270,180,L"");a->diskButton=Button(ID_DISK_DETAIL,532,270,170,L"");a->dailyControls.push_back(a->diskButton);a->dailyControls.push_back(a->telemetryButton);a->dailyControls.push_back(a->taskButton);a->dailyControls.push_back(a->externalButton);a->dailyControls.push_back(a->overviewNote);}
 Texts();SetProfileControls();ShowMode(a->guard,false);UpdateButtons();if(a->rescue)EnableWindow(a->rescueButton,FALSE);
 StatusText(L(L"日常监控无需配置；资源保障在独立入口。",L"Daily monitoring needs no setup. Resource Guard is a separate option."));
}

// Test-only rendering reads our own synthetic window, never the desktop bitmap.
bool SaveOwnBitmap(const std::wstring& path){
 RECT r{};if(!GetClientRect(a->w,&r)||r.right<1||r.bottom<1)return false;HDC dc=GetDC(a->w);if(!dc)return false;HDC mem=CreateCompatibleDC(dc);HBITMAP bm=CreateCompatibleBitmap(dc,r.right,r.bottom);auto old=SelectObject(mem,bm);FillRect(mem,&r,reinterpret_cast<HBRUSH>(COLOR_WINDOW+1));SendMessageW(a->w,WM_PRINT,reinterpret_cast<WPARAM>(mem),PRF_CLIENT|PRF_CHILDREN|PRF_ERASEBKGND);SelectObject(mem,old);
 BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=r.right;bi.bmiHeader.biHeight=-r.bottom;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;DWORD size=DWORD(r.right*r.bottom*4);std::vector<BYTE> bytes(size);
 bool ok=GetDIBits(mem,bm,0,static_cast<UINT>(r.bottom),bytes.data(),&bi,DIB_RGB_COLORS)!=0;DeleteObject(bm);DeleteDC(mem);ReleaseDC(a->w,dc);if(!ok)return false;
 HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(f==INVALID_HANDLE_VALUE)return false;BITMAPFILEHEADER fh{};fh.bfType=0x4D42;fh.bfOffBits=sizeof(fh)+sizeof(BITMAPINFOHEADER);fh.bfSize=fh.bfOffBits+size;DWORD n=0;ok=WriteFile(f,&fh,sizeof(fh),&n,nullptr)&&n==sizeof(fh)&&WriteFile(f,&bi.bmiHeader,sizeof(BITMAPINFOHEADER),&n,nullptr)&&n==sizeof(BITMAPINFOHEADER)&&WriteFile(f,bytes.data(),size,&n,nullptr)&&n==size;CloseHandle(f);return ok;
}
static uint64_t FtUI(const FILETIME& f){return (uint64_t(f.dwHighDateTime)<<32)|f.dwLowDateTime;}
void TestTick(){
 static int phase=0;static ULONGLONG start=GetTickCount64(),phaseTime=0,last=0,maxGap=0;static int heartbeats=0;static uint64_t cpuBegin=0;static bool ok=true;static std::string report;
 auto now=GetTickCount64();if(now-start>45000){report+="FAIL UI test deadline\n";ok=false;phase=4;}
 if(phase==0){
  if(!a->rescue){a->trayAdded=true;SendMessageW(a->w,WM_CLOSE,0,0);if(IsWindow(a->w)&&!IsWindowVisible(a->w)&&!a->stop){report+="PASS close hides to tray without exit\n";}else{report+="FAIL close should hide to tray\n";ok=false;}a->trayAdded=false;ShowWindow(a->w,SW_SHOWNOACTIVATE);a->visible=true;if(a->guard||IsWindowVisible(a->model)||!IsWindowVisible(a->cards[0])){report+="FAIL dashboard default\n";ok=false;}else report+="PASS dashboard default, advanced controls hidden\n";{std::lock_guard<std::mutex> l(a->telemetryMutex);a->telemetry={true,0,8192,4096,57,38};a->telemetryAt=GetTickCount64();}{std::lock_guard<std::mutex> l(a->diskMutex);a->disk={2,2,42,{{L"1",37},{L"2",42}}};a->diskAt=GetTickCount64();}{std::lock_guard<std::mutex> l(a->thermalMutex);a->thermal={1,61};a->thermalAt=GetTickCount64();}UpdateDashboard(Snapshot{Ram{true,32768,12288,21000,48000},35.,GetTickCount64(),false});if(Txt(a->cards[0]).find(L"封装温度 --")==std::wstring::npos||Txt(a->overviewNote).find(L"非 CPU 封装")==std::wstring::npos||Txt(a->overviewNote).find(L"61°C")==std::wstring::npos){report+="FAIL thermal zone not distinct from CPU package\n";ok=false;}else report+="PASS thermal zone separate from unknown CPU package\n";a->externalEnabled=true;{std::lock_guard<std::mutex> l(a->externalMutex);a->external={true,true,true,true,72,43,2,{{L"S.M.A.R.T.: Synthetic A",35},{L"S.M.A.R.T.: Synthetic B",43}}};a->externalAt=GetTickCount64();}UpdateDashboard(Snapshot{Ram{true,32768,12288,21000,48000},35.,GetTickCount64(),false});if(Txt(a->cards[0]).find(L"72°C")==std::wstring::npos||Txt(a->overviewNote).find(L"HWiNFO") == std::wstring::npos){report+="FAIL external source attribution\n";ok=false;}else report+="PASS external CPU and disk source attribution\n";ShowDiskDetails();auto details=Txt(a->decision);if(details.find(L"Synthetic A")==std::wstring::npos||details.find(L"Synthetic B")==std::wstring::npos||details.find(L"35\u00b0C")==std::wstring::npos||details.find(L"43\u00b0C")==std::wstring::npos){report+="FAIL per-disk details\n";ok=false;}else report+="PASS individual disk temperature details\n";if(!SaveOwnBitmap(BasePath()+L"\\dashboard-test-zh.bmp")){report+="FAIL dashboard render\n";ok=false;}a->externalEnabled=false;ShowMode(true);if(!a->guard||!IsWindowVisible(a->model)||IsWindowVisible(a->cards[0])){report+="FAIL resource guard switch\n";ok=false;}else report+="PASS resource guard switch\n";SendMessageW(a->engine,CB_SETCURSEL,5,0);ShowMode(true,false);if(IsWindowVisible(a->weights)||!IsWindowVisible(a->targetButton)){report+="FAIL game scene controls\n";ok=false;}else report+="PASS game scene controls\n";Set(a->model,L"C:\\Synthetic\\mygame.exe");Set(a->ram,L"8");Profile generic;if(!ReadInputs(generic,true)||!IsGeneralScene(generic)||generic.budget.weights!=0){report+="FAIL game target budget\n";ok=false;}else report+="PASS game target budget\n";ShowMode(false);if(a->profile.engine!=L"Daily"||a->profile.model!=L"Daily"){report+="FAIL independent daily preset\n";ok=false;}else report+="PASS independent daily preset\n";ShowMode(true);SendMessageW(a->engine,CB_SETCURSEL,0,0);ShowMode(true,false);}
  Set(a->model,L"Synthetic 35B");Set(a->ram,L"65536");Set(a->vram,L"0");Set(a->weights,L"0");Set(a->os,L"4");Check(false);phase=1;return;
 }
 if(phase==1&&!a->busy){
  if(a->rescue){if(Txt(a->decision).find(L"应急仅检查系统 RAM 余量")==std::wstring::npos||a->lastGpu.valid){report+="FAIL independent RAM rescue entry\n";ok=false;}else report+="PASS independent RAM rescue entry, no GPU query\n";}else if(Txt(a->decision).find(L"超出物理容量")==std::wstring::npos){report+="FAIL actual read-only impossible decision\n";ok=false;}else report+="PASS actual read-only impossible decision\n";
  Set(a->ram,L"12");Set(a->vram,L"6");Set(a->weights,L"22");Set(a->os,L"4");
  StatusText(L"测试：后台工作中…");phase=2;phaseTime=now;last=now;
  Work([](){auto until=GetTickCount64()+1800;while(!a->cancel&&GetTickCount64()<until)Sleep(25);Result r;r.text=a->cancel?L"SYNTHETIC CANCELED":L"SYNTHETIC FINISHED";ResultPost(std::move(r));});return;
 }
 if(phase==2){
  maxGap=std::max(maxGap,now-last);last=now;++heartbeats;if(now-phaseTime>=1000&&a->busy&&!a->cancel)SendMessageW(a->w,WM_COMMAND,ID_CANCEL,0);
  if(!a->busy){
   if(heartbeats<10||maxGap>500||Txt(a->decision)!=L"SYNTHETIC CANCELED"){report+="FAIL responsive cancel while worker delayed\n";ok=false;}else report+="PASS responsive cancel while worker delayed\n";
   report+="UI heartbeat max gap ms: "+std::to_string(maxGap)+"\n";
   Set(a->stats,L"CPU 35%  可用内存 12.0 / 32.0 GiB  提交 21.0 / 48.0 GiB\r\nGPU 0: 7.5 / 8.0 GiB 可用");
   StatusText(L"当前资源竞争造成不足。RAM 缺 4.0 GiB。只会处理已批准且仍安全的应用。");
   auto prefix=BasePath()+(a->rescue?L"\\rescue-test":L"\\ui-test");bool a1=SaveOwnBitmap(prefix+L"-zh.bmp");
   a->english=true;Texts();Set(a->stats,L"CPU 35%  RAM available 12.0 / 32.0 GiB\r\nGPU 0: 7.5 / 8.0 GiB free");StatusText(L"Current resource contention leaves a shortfall. RAM short 4.0 GiB. Only approved apps may be closed.");
   bool a2=SaveOwnBitmap(prefix+L"-en.bmp");if(!a1||!a2){report+="FAIL synthetic render\n";ok=false;}else report+="PASS synthetic bilingual render\n";
   a->visible=false;ShowWindow(a->w,SW_HIDE);FILETIME c{},e{},k{},u{};GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);cpuBegin=FtUI(k)+FtUI(u);phase=3;phaseTime=GetTickCount64();KillTimer(a->w,99);SetTimer(a->w,99,1000,nullptr);
  }return;
 }
 if(phase==3&&now-phaseTime>=15000){
  PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m));FILETIME c{},e{},k{},u{};GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);double cpu=100.*double(FtUI(k)+FtUI(u)-cpuBegin)/(double(now-phaseTime)*10000.);
  report+="Idle working MiB: "+std::to_string(double(m.WorkingSetSize)/1048576.)+"; private MiB: "+std::to_string(double(m.PrivateUsage)/1048576.)+"; CPU one logical core %: "+std::to_string(cpu)+"\n";
  if(m.WorkingSetSize>25*1048576ULL||m.PrivateUsage>15*1048576ULL||cpu>0.15){report+="NOTE idle budget not met in this short test\n";}else report+="PASS short idle resource targets\n";phase=4;
 }
 if(phase==4){HANDLE f=CreateFileW((BasePath()+(a->rescue?L"\\rescue-test.txt":L"\\ui-test.txt")).c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(f!=INVALID_HANDLE_VALUE){DWORD n=0;WriteFile(f,report.data(),static_cast<DWORD>(report.size()),&n,nullptr);CloseHandle(f);}a->testPassed=ok;KillTimer(a->w,99);DestroyWindow(a->w);}
}

LRESULT CALLBACK WndProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 if(taskbarCreated&&msg==taskbarCreated&&!a->rescue&&!a->uiTest){a->trayAdded=false;AddTray();if(!a->trayAdded&&!a->visible)ShowPanel();return 0;}
 switch(msg){
 case WM_CREATE:a->w=w;BuildControls();return 0;case WM_CTLCOLORSTATIC:{HDC dc=reinterpret_cast<HDC>(wp);SetBkMode(dc,TRANSPARENT);return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));}
 case WM_ACTIVATE:if(LOWORD(wp)!=WA_INACTIVE&&lp){DWORD p=0;GetWindowThreadProcessId(reinterpret_cast<HWND>(lp),&p);if(p&&p!=GetCurrentProcessId())a->protectedPid=p;}break;
 case WM_COMMAND:switch(LOWORD(wp)){
 case ID_GUARD:if(!a->busy&&!a->rescue){ShowMode(!a->guard);ShowPanel();}return 0;
 case ID_HOME:if(!a->busy&&!a->rescue)ShowMode(false);ShowPanel();return 0;
 case ID_GUARD_OPEN:if(!a->busy&&!a->rescue)ShowMode(true);ShowPanel();return 0;
 case ID_OPTIMIZE:if(!a->busy&&!a->rescue){ShowMode(false);ShowPanel();Check(true);}return 0;
 case ID_TARGET:if(!a->busy&&a->guard){wchar_t path[2048]{};OPENFILENAMEW of{};of.lStructSize=sizeof(of);of.hwndOwner=a->w;of.lpstrFile=path;of.nMaxFile=2048;of.lpstrFilter=L"Application (*.exe)\0*.exe\0\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;if(GetOpenFileNameW(&of)&&wcslen(path)<=512)Set(a->model,path);}return 0;
 case ID_ENGINE:if(HIWORD(wp)==CBN_SELCHANGE&&a->guard)ShowMode(true,false);return 0;
 case ID_EXTERNAL:if(!a->rescue&&!a->guard)SourceMenu();return 0;
 case ID_DISK_DETAIL:if(!a->rescue&&!a->guard)ShowDiskDetails();return 0;
 case ID_TELEMETRY:TelemetryRequest(true);return 0;
 case ID_TASKMGR:{wchar_t sys[MAX_PATH]{};if(GetSystemDirectoryW(sys,MAX_PATH)){std::wstring exe=std::wstring(sys)+L"\\taskmgr.exe";ShellExecuteW(a->w,L"open",exe.c_str(),nullptr,sys,SW_SHOWNORMAL);}return 0;}
 case ID_ADD:if(!a->busy)AddApp();return 0;
 case ID_APPS:if(HIWORD(wp)==LBN_SELCHANGE&&!a->busy){int i=static_cast<int>(SendMessageW(a->apps,LB_GETCURSEL,0,0));if(i>=0&&static_cast<size_t>(i)<a->profile.approved.size())StatusText(L(L"已批准的精确路径（本地显示）：\r\n",L"Approved exact executable (local display):\r\n")+a->profile.approved[static_cast<size_t>(i)].path);}return 0;case ID_REMOVE:if(!a->busy){int i=static_cast<int>(SendMessageW(a->apps,LB_GETCURSEL,0,0));if(i>=0&&static_cast<size_t>(i)<a->profile.approved.size()){a->profile.approved.erase(a->profile.approved.begin()+i);ListApps();StatusText(L(L"\u5df2\u4ece\u5f53\u524d\u5217\u8868\u79fb\u9664\uff1b\u8bf7\u70b9\u4fdd\u5b58\u914d\u7f6e\uff0c\u4fdd\u5b58\u6210\u529f\u524d\u6551\u63f4\u7a97\u53e3\u4ecd\u4f7f\u7528\u65e7\u540d\u5355\u3002",L"Removed from this list. Save configuration to persist; Rescue still uses the previous saved list until saving succeeds."));}}return 0;
 case ID_SAVE:if(!a->busy)Save();return 0;
 case ID_CHECK:if(!a->busy)Check(false);return 0;
 case ID_APPLY:if(!a->busy){if(!a->visible)ShowPanel();Check(true);}return 0;
 case ID_CANCEL:a->cancel=true;StatusText(L(L"正在取消余下操作；已发送的关闭请求无法撤回。",L"Canceling remaining actions; sent close requests cannot be undone."));return 0;
 case ID_RESCUE:if(!a->busy&&!a->rescue)StartRescue();return 0;
 case ID_LANG:if(!a->busy){a->english=!a->english;Texts();RefreshSnapshot();}return 0;
 case ID_GPU:if(!a->busy)Probe();return 0;
 case ID_EXIT:DestroyWindow(w);return 0;
 case ID_SHOW:ShowPanel();return 0;
 }break;
 case WM_TIMER:if(a->uiTest&&wp==99){TestTick();return 0;}break;case WM_SNAPSHOT:RefreshSnapshot();return 0;
 case WM_RESULT:{if(!a->resultPending.exchange(false))return 0;Result r;{std::lock_guard<std::mutex> lock(a->resultMutex);r=std::move(a->result);}if(r.otherProfile)a->guardProfile=*r.otherProfile;if(r.currentProfile){a->profile=*r.currentProfile;if(r.reloadControls){SetProfileControls();ShowMode(a->guard,false);}}if(r.approved&&!a->cancel){bool dup=false;for(auto&v:a->profile.approved)if(_wcsicmp(v.path.c_str(),r.approved->path.c_str())==0)dup=true;if(!dup&&a->profile.approved.size()<3){a->profile.approved.push_back(*r.approved);ListApps();}else r.text=L(L"此应用已批准或名单已满。",L"Already approved or list full.");}if(r.setGpu){a->lastGpu=r.gpu;a->gpuAt=GetTickCount64();}StatusText(r.text);a->busy=false;UpdateButtons();if(a->rescue)EnableWindow(a->rescueButton,FALSE);RefreshSnapshot();return 0;}
 case WM_TELEMETRY:{bool valid=false;{std::lock_guard<std::mutex> l(a->telemetryMutex);valid=a->telemetry.valid;}if(!valid&&!a->telemetryBusy&&a->telemetryAt)a->telemetryNext=GetTickCount64()+120000;RefreshSnapshot();return 0;}
 case WM_TRAY:if(lp==WM_MOUSEMOVE){TelemetryRequest();return 0;}if(lp==WM_LBUTTONUP||lp==WM_LBUTTONDBLCLK||lp==NIN_BALLOONUSERCLICK){if(!a->busy&&!a->rescue)ShowMode(false);ShowPanel();}else if(lp==WM_RBUTTONUP)TrayMenu();return 0;
 case WM_SIZE:if(wp==SIZE_MINIMIZED){a->visible=false;if(a->trayAdded)ShowWindow(w,SW_HIDE);}else if(IsWindowVisible(w))a->visible=true;break;
 case WM_CLOSE:if(a->trayAdded&&!a->rescue){a->visible=false;ShowWindow(w,SW_HIDE);return 0;}DestroyWindow(w);return 0;
 case WM_DESTROY:a->stop=true;a->cancel=true;if(a->stopEvent)SetEvent(a->stopEvent);if(a->trayAdded)Shell_NotifyIconW(NIM_DELETE,&a->tray);if(a->font)DeleteObject(a->font);if(a->titleFont)DeleteObject(a->titleFont);PostQuitMessage(0);return 0;
 }
 return DefWindowProcW(w,msg,wp,lp);
}
void AddTray(){if(a->rescue||(a->uiTest&&!a->trayTest))return;a->tray.cbSize=sizeof(a->tray);a->tray.hWnd=a->w;a->tray.uID=1;a->tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;a->tray.uCallbackMessage=WM_TRAY;a->tray.hIcon=static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));if(!a->tray.hIcon)a->tray.hIcon=LoadIconW(nullptr,IDI_INFORMATION);wcscpy_s(a->tray.szTip,a->trayTest?L"ResourceWatcher self-test (temporary)":L"ResourceWatcher · 资源哨兵");a->trayAdded=Shell_NotifyIconW(NIM_ADD,&a->tray)!=FALSE;}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR args,int show){
 bool trayTest=wcscmp(args,L"--tray-test")==0;bool test=trayTest||wcscmp(args,L"--ui-test")==0||wcscmp(args,L"--rescue-ui-test")==0;bool rescue=wcscmp(args,L"--rescue")==0||wcscmp(args,L"--rescue-ui-test")==0;HANDLE instance=CreateMutexW(nullptr,FALSE,test?L"Local\\ResourceWatcher.UiTest.v1":rescue?L"Local\\ResourceWatcher.Rescue.v1":L"Local\\ResourceWatcher.Main.v1");if(!instance)return 1;if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(instance);if(!test){auto w=FindWindowW(rescue?RescueClass:ClassName,nullptr);if(w)ShowWindow(w,SW_RESTORE);}return test?4:0;}
 // Low-footprint native shell. No provider or process enumeration on startup.
 a=new State;a->stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!a->stopEvent){CloseHandle(instance);return 2;}a->rescue=rescue;a->uiTest=test;a->trayTest=trayTest;a->guard=rescue;a->dailyProfile.model=L"Daily";a->dailyProfile.engine=L"Daily";a->profile=a->dailyProfile;a->profileFile=BasePath()+L"\\data\\daily.rw";
 SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_STANDARD_CLASSES|ICC_PROGRESS_CLASS};InitCommonControlsEx(&ic);
 WNDCLASSEXW c{};c.cbSize=sizeof(c);c.lpfnWndProc=WndProc;c.hInstance=h;c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(h,MAKEINTRESOURCEW(101));if(!c.hIcon)c.hIcon=LoadIconW(nullptr,IDI_INFORMATION);c.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);c.lpszClassName=test?TestClass:rescue?RescueClass:ClassName;
 if(!RegisterClassExW(&c)){CloseHandle(instance);return 2;}
 UINT dpi=GetDpiForSystem();MONITORINFO mi{};mi.cbSize=sizeof(mi);POINT zero{0,0};if(GetMonitorInfoW(MonitorFromPoint(zero,MONITOR_DEFAULTTOPRIMARY),&mi)){int w=mi.rcWork.right-mi.rcWork.left,workHeight=mi.rcWork.bottom-mi.rcWork.top;a->layoutDpi=static_cast<UINT>(std::max(80,std::min({int(dpi),w*96/760,workHeight*96/680})));}else a->layoutDpi=dpi;RECT r{0,0,MulDiv(722,int(a->layoutDpi),96),MulDiv(630,int(a->layoutDpi),96)};AdjustWindowRectExForDpi(&r,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,0,dpi);
 HWND w=CreateWindowExW(test?WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE:0,test?TestClass:rescue?RescueClass:ClassName,L"ResourceWatcher",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,test?-30000:CW_USEDEFAULT,test?-30000:CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,nullptr,nullptr,h,nullptr);if(!w){CloseHandle(instance);return 3;}
 taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");AddTray();if(trayTest){ShowWindow(w,SW_SHOWNOACTIVATE);bool registered=a->trayAdded;SendMessageW(w,WM_CLOSE,0,0);bool hidden=IsWindow(w)&&!IsWindowVisible(w)&&!a->stop;bool modified=false;if(registered&&hidden){a->tray.uFlags=NIF_TIP;wcscpy_s(a->tray.szTip,L"ResourceWatcher self-test: CPU 25% / RAM 50%");modified=Shell_NotifyIconW(NIM_MODIFY,&a->tray)!=FALSE;}if(IsWindow(w))DestroyWindow(w);CloseHandle(instance);return registered&&hidden&&modified?0:4;}
 ShowWindow(w,test?SW_SHOWNOACTIVATE:show==SW_HIDE?SW_HIDE:SW_SHOWNORMAL);a->visible=show!=SW_HIDE;UpdateWindow(w);if(test){SetTimer(w,99,50,nullptr);}else{StatusText(L(L"正在读取本地配置…",L"Loading local profile…"));Work([](){Result r;Profile p;DWORD at=GetFileAttributesW((BasePath()+L"\\data").c_str());if(at!=INVALID_FILE_ATTRIBUTES&&!(at&FILE_ATTRIBUTE_REPARSE_POINT)&&!a->rescue){Profile guard;if(LoadProfile(BasePath()+L"\\data\\profile.rw",guard)&&guard.engine!=L"Daily")r.otherProfile=guard;}if(at!=INVALID_FILE_ATTRIBUTES&&!(at&FILE_ATTRIBUTE_REPARSE_POINT)&&LoadProfile(a->profileFile,p)&&p.engine==L"Daily"){r.currentProfile=p;r.reloadControls=true;r.text=L(L"已加载日常优化许可名单，按需执行一键优化。",L"Daily approval preset loaded. Optimize when needed.");}else r.text=L(L"监控已就绪。没有可验证许可时，不会关闭任何应用。",L"Monitoring is ready. No unverified application is closed.");ResultPost(std::move(r));});}try{std::thread(Sampler).detach();}catch(...){StatusText(L(L"采样线程启动失败。",L"Could not start sampler."));}
 MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){if(!IsDialogMessageW(w,&m)){TranslateMessage(&m);DispatchMessageW(&m);}}
 CloseHandle(instance);return test&&!a->testPassed?4:0;
}
