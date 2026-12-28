// SPDX-License-Identifier: MPL-2.0
#include "Core.hpp"
#include <psapi.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <functional>
#include <thread>
#include <setupapi.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <nvme.h>
#include <pdh.h>
#include <pdhmsg.h>
namespace rw {
struct Handle {HANDLE h=nullptr;explicit Handle(HANDLE v=nullptr):h(v){}~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;bool ok()const{return h&&h!=INVALID_HANDLE_VALUE;}};
static uint64_t Ft(const FILETIME& f){return (uint64_t(f.dwHighDateTime)<<32)|f.dwLowDateTime;}
static MiB Sub(MiB a,MiB b){return a>b?a-b:0;}
static bool Fits(MiB a,MiB b,MiB c){return a<=c&&b<=c-a;}
static MiB Sum(MiB a,MiB b){return a>UINT64_MAX-b?UINT64_MAX:a+b;}
Decision Evaluate(const Budget& b,const Ram& r,const Gpu& g){
 Decision d;d.knownGpu=g.valid; if(b.ram>65536*GiB||b.vram>65536*GiB||b.osFloor>65536*GiB||b.gpuFloor>65536*GiB||b.weights>65536*GiB){d.status=Status::Invalid;return d;}
 if(!r.valid||!r.total||r.available>r.total||(g.valid&&(!g.total||g.available>g.total))){d.status=Status::Unknown;return d;}
 bool usesGpu=b.vram>0;d.ramImpossible=!Fits(b.ram,b.osFloor,r.total);d.gpuImpossible=usesGpu&&g.valid&&!Fits(b.vram,b.gpuFloor,g.total);
 if(b.weights>0&&(!usesGpu||g.valid)){const auto cap=Sum(Sub(r.total,b.osFloor),usesGpu?Sub(g.total,b.gpuFloor):0);d.weightGap=Sub(b.weights,cap);d.weightImpossible=d.weightGap>0;}
 d.ramGap=Sub(Sum(b.running?0:b.ram,b.osFloor),r.available);
 d.gpuGap=usesGpu&&g.valid?Sub(Sum(b.running?0:b.vram,b.gpuFloor),g.available):0;
 if(d.ramImpossible||d.gpuImpossible||d.weightImpossible){d.status=Status::Impossible;}
 else if(usesGpu&&!g.valid){d.status=Status::Unknown;}
 else if(d.ramGap||d.gpuGap){d.status=Status::Shortage;}
 else d.status=Status::Ready;return d;
}
std::optional<MiB> ParseGiB(const std::wstring& s){if(s.empty()||s.size()>12)return {};bool dot=false,digit=false;for(auto c:s){if(c==L'.'&&!dot){dot=true;continue;}if(c<L'0'||c>L'9')return {};digit=true;}if(!digit)return {};wchar_t* e=nullptr;double n=wcstod(s.c_str(),&e);if(!e||*e||!std::isfinite(n)||n<0||n>65536)return {};return static_cast<MiB>(std::llround(n*1024.0));}
std::wstring GiBText(MiB m){std::wostringstream o;o<<std::fixed<<std::setprecision(1)<<double(m)/1024.0<<L" GiB";return o.str();}
Ram ReadRam(){MEMORYSTATUSEX m{};m.dwLength=sizeof(m);PERFORMANCE_INFORMATION p{};p.cb=sizeof(p);if(!GlobalMemoryStatusEx(&m))return {};Ram r{true,m.ullTotalPhys/1048576,m.ullAvailPhys/1048576,0,0};if(GetPerformanceInfo(&p,sizeof(p))){r.committed=uint64_t(p.CommitTotal)*p.PageSize/1048576;r.commitLimit=uint64_t(p.CommitLimit)*p.PageSize/1048576;}return r;}
CpuSample ReadCpu(){if(GetActiveProcessorGroupCount()>1)return {};FILETIME i{},k{},u{};if(!GetSystemTimes(&i,&k,&u))return {};return {Ft(i),Ft(k),Ft(u),true};}
double CpuPercent(const CpuSample&a,const CpuSample&b){if(!a.valid||!b.valid||b.idle<a.idle||b.kernel<a.kernel||b.user<a.user)return -1.;auto i=b.idle-a.idle,k=b.kernel-a.kernel,u=b.user-a.user,t=k+u;if(!t||i>t)return -1.;return 100.*double(t-i)/double(t);}
bool CpuPressure(double value){return value>=90.&&value<=100.;}
double CpuContribution(const CpuSample& a,const CpuSample& b,uint64_t processTicks){if(!a.valid||!b.valid||b.kernel<a.kernel||b.user<a.user)return -1.;uint64_t total=(b.kernel-a.kernel)+(b.user-a.user);return total&&processTicks<=total?100.*double(processTicks)/double(total):-1.;}
static bool WaitSample(const std::atomic_bool& cancel){for(int i=0;i<14;i++){if(cancel)return false;Sleep(50);}return !cancel;}
double SampleCpuLoad(const std::atomic_bool& cancel){auto start=ReadCpu();if(!WaitSample(cancel))return -1.;return CpuPercent(start,ReadCpu());}
static std::wstring Lower(std::wstring x){for(auto& c:x)c=static_cast<wchar_t>(towlower(c));return x;}
std::wstring FileName(const std::wstring& s){auto n=s.find_last_of(L"\\/");return n==std::wstring::npos?s:s.substr(n+1);}
std::wstring BasePath(){std::vector<wchar_t> p(32768);DWORD n=GetModuleFileNameW(nullptr,p.data(),static_cast<DWORD>(p.size()));if(!n||n>=p.size())return L"";std::wstring v(p.data(),n);return v.substr(0,v.find_last_of(L'\\'));}
static bool Prefix(const std::wstring&a,const std::wstring&b){return a.size()>=b.size()&&a.compare(0,b.size(),b)==0;}
bool SafeExecutable(const std::wstring& path){
 if(path.size()<7||path.size()>1000||path[1]!=L':'||path[2]!=L'\\'||path.find_first_of(L"\r\n")!=std::wstring::npos||path.find(L':',2)!=std::wstring::npos||path.find(L"..")!=std::wstring::npos)return false;
 std::wstring s=Lower(path),name=Lower(FileName(path));
 if(name.size()<5||name.substr(name.size()-4)!=L".exe")return false;
 wchar_t w[MAX_PATH]{};if(!GetWindowsDirectoryW(w,MAX_PATH))return false;
 if(Prefix(s,Lower(w)+L"\\")||Prefix(s,Lower(BasePath())+L"\\"))return false;
 if(GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
 // Conservative blocks: AI engines, shell/security/driver, communication, network,
 // downloads/sync/browsers/editors, generic runtimes and unknown console hosts.
 static const wchar_t* denied[]={L"system",L"svchost",L"lsass",L"csrss",L"winlogon",L"services",L"explorer",L"taskmgr",L"dwm",L"wininit",L"smss",L"msmpeng",L"security",L"defender",L"antivirus",L"avast",L"avg",L"360",L"sangfor",L"norton",L"huorong",L"driver",L"nvidia",L"amd",L"intel",L"realtek",L"resourcewatcher",L"strata",L"ollama",L"lm studio",L"lmstudio",L"llama",L"llm",L"python",L"node",L"java",L"powershell",L"cmd",L"windowsterminal",L"conhost",L"chrome",L"msedge",L"firefox",L"centbrowser",L"opera",L"brave",L"vivaldi",L"browser",L"onedrive",L"dropbox",L"baidu",L"cloud",L"vpn",L"windscribe",L"privado",L"tailscale",L"warp",L"thunder",L"idman",L"xdm",L"download",L"wechat",L"weixin",L"teams",L"slack",L"outlook",L"word",L"excel",L"powerpnt",L"notepad",L"code.exe",L"devenv",L"idea",L"chatgpt",L"codex",L"obs",L"audiodg",L"magnify",L"narrator",L"nvda",L"ctfmon"};
 for(auto n:denied)if(name.find(n)!=std::wstring::npos)return false;
 return true;
}
static std::optional<std::wstring> Canonical(const std::wstring& path){
 Handle f(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));if(!f.ok())return {};
 BY_HANDLE_FILE_INFORMATION info{};if(!GetFileInformationByHandle(f.h,&info)||(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return {};
 std::vector<wchar_t> buf(32768);DWORD n=GetFinalPathNameByHandleW(f.h,buf.data(),static_cast<DWORD>(buf.size()),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);if(!n||n>=buf.size())return {};
 std::wstring s(buf.data(),n);if(Prefix(s,L"\\\\?\\"))s=s.substr(4);if(!SafeExecutable(s))return {};return s;
}
static std::optional<std::wstring> ShaFile(const std::wstring& path){
 Handle f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));if(!f.ok())return {};
 LARGE_INTEGER sz{};BY_HANDLE_FILE_INFORMATION fi{};if(!GetFileInformationByHandle(f.h,&fi)||(fi.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||!GetFileSizeEx(f.h,&sz)||sz.QuadPart<=0||sz.QuadPart>134217728)return {};
 BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE h=nullptr;DWORD len=0,got=0;std::optional<std::wstring> result;
 if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return {};
 if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&len),sizeof(len),&got,0)>=0&&len>0&&len<1048576){
 std::vector<BYTE> obj(len),buf(65536);std::array<BYTE,32> hash{};if(BCryptCreateHash(alg,&h,obj.data(),len,nullptr,0,0)>=0){
 bool ok=true;DWORD n=0;while(true){if(!ReadFile(f.h,buf.data(),static_cast<DWORD>(buf.size()),&n,nullptr)){ok=false;break;}if(!n)break;if(BCryptHashData(h,buf.data(),n,0)<0){ok=false;break;}}
 if(ok&&BCryptFinishHash(h,hash.data(),static_cast<ULONG>(hash.size()),0)>=0){std::wostringstream o;o<<std::hex<<std::setfill(L'0');for(auto b:hash)o<<std::setw(2)<<unsigned(b);result=o.str();}
 BCryptDestroyHash(h);}
 }BCryptCloseAlgorithmProvider(alg,0);return result;
}
std::optional<App> ApproveIdentity(const std::wstring& path){auto c=Canonical(path);if(!c)return {};auto sha=ShaFile(*c);if(!sha)return {};return App{*c,*sha};}
bool MatchIdentity(const App& a){auto now=ApproveIdentity(a.path);return now&&Lower(now->path)==Lower(a.path)&&now->sha==a.sha;}
static bool SameUser(DWORD pid,HANDLE proc){
 DWORD a=0,b=0;if(!ProcessIdToSessionId(pid,&a)||!ProcessIdToSessionId(GetCurrentProcessId(),&b)||a!=b||a==0)return false;
 HANDLE ht=nullptr,st=nullptr;if(!OpenProcessToken(proc,TOKEN_QUERY,&ht))return false;Handle target(ht);if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&st))return false;Handle self(st);
 TOKEN_ELEVATION e{};DWORD n=0;if(!GetTokenInformation(target.h,TokenElevation,&e,sizeof(e),&n)||e.TokenIsElevated)return false;
 auto sid=[](HANDLE h){DWORD l=0;GetTokenInformation(h,TokenUser,nullptr,0,&l);std::vector<BYTE> v;if(l<=0||l>65536)return v;v.resize(l);if(!GetTokenInformation(h,TokenUser,v.data(),l,&l))v.clear();return v;};
 auto x=sid(target.h),y=sid(self.h);if(x.empty()||y.empty())return false;return EqualSid(reinterpret_cast<TOKEN_USER*>(x.data())->User.Sid,reinterpret_cast<TOKEN_USER*>(y.data())->User.Sid)!=FALSE;
}
bool ApprovedHeavyCpu(DWORD pid,const std::atomic_bool& cancel){
 if(cancel||!pid||pid==GetCurrentProcessId())return false;
 Handle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid));if(!proc.ok()||!SameUser(pid,proc.h)||WaitForSingleObject(proc.h,0)!=WAIT_TIMEOUT)return false;
 FILETIME c{},ex{},k{},u{};auto a=ReadCpu();if(!GetProcessTimes(proc.h,&c,&ex,&k,&u))return false;uint64_t t0=Ft(k)+Ft(u),born=Ft(c);
 if(!WaitSample(cancel)||!GetProcessTimes(proc.h,&c,&ex,&k,&u)||Ft(c)!=born||WaitForSingleObject(proc.h,0)!=WAIT_TIMEOUT)return false;
 auto b=ReadCpu();uint64_t t1=Ft(k)+Ft(u);if(t1<t0)return false;
 return CpuPressure(CpuPercent(a,b))&&CpuContribution(a,b,t1-t0)>=5.;
}
static DWORD ForegroundPid(){DWORD pid=0;auto w=GetForegroundWindow();if(w)GetWindowThreadProcessId(w,&pid);return pid;}
struct FindWindowData{DWORD pid=0;HWND hwnd=nullptr;};
static BOOL CALLBACK FindMain(HWND h,LPARAM l){auto& d=*reinterpret_cast<FindWindowData*>(l);DWORD p=0;GetWindowThreadProcessId(h,&p);if(p==d.pid&&IsWindowVisible(h)&&IsWindowEnabled(h)&&!GetWindow(h,GW_OWNER)){d.hwnd=h;return FALSE;}return TRUE;}
CloseResult CloseApprovedPid(DWORD pid,const App& a,DWORD protectedPid,const std::atomic_bool& cancel,DWORD timeoutMs){
 if(cancel||!pid||pid==GetCurrentProcessId()||pid==protectedPid||pid==ForegroundPid()||!SafeExecutable(a.path))return CloseResult::Skipped;
 Handle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid));if(!proc.ok()||WaitForSingleObject(proc.h,0)!=WAIT_TIMEOUT||!SameUser(pid,proc.h))return CloseResult::Skipped;
 FILETIME start{},exit{},kernel{},user{};if(!GetProcessTimes(proc.h,&start,&exit,&kernel,&user))return CloseResult::Skipped;
 std::vector<wchar_t> p(32768);DWORD n=static_cast<DWORD>(p.size());if(!QueryFullProcessImageNameW(proc.h,0,p.data(),&n))return CloseResult::Skipped;
 auto canonical=Canonical(std::wstring(p.data(),n));if(!canonical||Lower(*canonical)!=Lower(a.path)||!MatchIdentity(a))return CloseResult::Skipped;WIN32_FILE_ATTRIBUTE_DATA fileInfo{};if(!GetFileAttributesExW(a.path.c_str(),GetFileExInfoStandard,&fileInfo)||Ft(fileInfo.ftLastWriteTime)>Ft(start))return CloseResult::Skipped;
 FindWindowData win{pid,nullptr};EnumWindows(FindMain,reinterpret_cast<LPARAM>(&win));DWORD owner=0;FILETIME start2{};
 if(!win.hwnd||!IsWindow(win.hwnd)||!IsWindowEnabled(win.hwnd)||cancel||pid==ForegroundPid()||pid==protectedPid||WaitForSingleObject(proc.h,0)!=WAIT_TIMEOUT||!GetProcessTimes(proc.h,&start2,&exit,&kernel,&user)||Ft(start)!=Ft(start2)||!GetWindowThreadProcessId(win.hwnd,&owner)||owner!=pid)return CloseResult::Skipped;
 if(!PostMessageW(win.hwnd,WM_CLOSE,0,0))return CloseResult::Skipped;
 ULONGLONG until=GetTickCount64()+timeoutMs;do{if(WaitForSingleObject(proc.h,100)==WAIT_OBJECT_0)return CloseResult::Exited;if(cancel)break;}while(GetTickCount64()<until);
 return CloseResult::Pending;
}
bool IsGeneralScene(const Profile& p){return p.engine==L"Game"||p.engine==L"Application";}
bool IsProtectedTarget(const Profile& p,const App& app){return IsGeneralScene(p)&&!p.model.empty()&&Lower(FileName(p.model))==Lower(FileName(app.path));}
MiB DailyMargin(const Ram& r){return r.valid?std::min<MiB>(4096,std::min<MiB>(r.total/4,std::max<MiB>(1024,r.total/10))):1024;}
ActionResult ReleaseApproved(const Profile& profile,DWORD protectedPid,const std::atomic_bool& cancel,const std::function<bool()>& stillNeeded,const std::function<bool(DWORD)>& eligible){
 ActionResult r;Handle mutex(CreateMutexW(nullptr,FALSE,L"Local\\ResourceWatcher.SafeAction.v1"));if(!mutex.ok()){r.busy=true;return r;}DWORD m=WaitForSingleObject(mutex.h,0);if(m!=WAIT_OBJECT_0&&m!=WAIT_ABANDONED){r.busy=true;return r;}
 struct Release{HANDLE h;~Release(){ReleaseMutex(h);}} lock{mutex.h};
 if(cancel||profile.approved.empty()||!stillNeeded())return r;
 Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));if(!snap.ok())return r;PROCESSENTRY32W e{};e.dwSize=sizeof(e);
 if(Process32FirstW(snap.h,&e)){do{
  if(cancel){r.cancelled=true;break;}if(r.found>=5)break;
  // No broad matching action: name filter only, exact path/hash/session rechecked below.
  for(const auto& app:profile.approved)if(!IsProtectedTarget(profile,app)&&Lower(e.szExeFile)==Lower(FileName(app.path))){if(!stillNeeded())return r;++r.found;if(eligible&&!eligible(e.th32ProcessID)){++r.skipped;break;}auto s=CloseApprovedPid(e.th32ProcessID,app,protectedPid,cancel);if(s==CloseResult::Exited)++r.exited;else if(s==CloseResult::Pending)++r.pending;else ++r.skipped;break;}
 }while(Process32NextW(snap.h,&e));}return r;
}
static bool ValidText(const std::wstring& s,size_t max){return s.size()<=max&&s.find_first_of(L"\r\n") ==std::wstring::npos&&s.find(L'\0')==std::wstring::npos;}
static bool ValidHash(const std::wstring&s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](wchar_t c){return (c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f');});}
static std::optional<uint64_t> UInt(const std::wstring&s){if(s.empty()||s.size()>12||!std::all_of(s.begin(),s.end(),[](wchar_t c){return c>=L'0'&&c<=L'9';}))return {};try{return std::stoull(s);}catch(...){return {};}}
bool SaveProfile(const std::wstring& file,Profile&p){Handle mutex(CreateMutexW(nullptr,FALSE,L"Local\\ResourceWatcher.Profile.v1"));if(!mutex.ok())return false;DWORD wait=WaitForSingleObject(mutex.h,0);if(wait!=WAIT_OBJECT_0&&wait!=WAIT_ABANDONED)return false;struct Release{HANDLE h;~Release(){ReleaseMutex(h);}} lock{mutex.h};Profile old;bool exists=GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES;if(exists&&(!LoadProfile(file,old)||old.revision!=p.revision)||!exists&&p.revision!=0||p.revision>=999999999999ULL)return false;uint64_t next=p.revision+1;
 if(!ValidText(p.model,512)||!ValidText(p.engine,32)||p.approved.size()>3||p.gpuIndex<0||p.gpuIndex>31)return false;
 for(auto&a:p.approved)if(!SafeExecutable(a.path)||!ValidHash(a.sha))return false;
 std::wostringstream o;o<<L"RWPROFILE2\n"<<next<<L"\n"<<p.model<<L"\n"<<p.engine<<L"\n"<<p.budget.ram<<L"\n"<<p.budget.vram<<L"\n"<<p.budget.osFloor<<L"\n"<<p.budget.gpuFloor<<L"\n"<<p.budget.weights<<L"\n"<<(p.budget.running?1:0)<<L"\n"<<p.gpuIndex<<L"\n"<<p.approved.size()<<L"\n";for(auto&a:p.approved)o<<a.path<<L"\n"<<a.sha<<L"\n";
 std::wstring data=o.str(),tmp=file+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";DATA_BLOB raw{static_cast<DWORD>(data.size()*sizeof(wchar_t)),reinterpret_cast<BYTE*>(data.data())},sealed{};if(!CryptProtectData(&raw,L"ResourceWatcher local profile",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&sealed))return false;HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE){LocalFree(sealed.pbData);return false;}DWORD n=0,len=sealed.cbData;bool ok=WriteFile(h,sealed.pbData,len,&n,nullptr)&&n==len&&FlushFileBuffers(h);CloseHandle(h);LocalFree(sealed.pbData);if(ok)ok=MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;if(!ok)DeleteFileW(tmp.c_str());else p.revision=next;return ok;
}
bool LoadProfile(const std::wstring& file,Profile& p){
 Handle h(CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));if(!h.ok())return false;BY_HANDLE_FILE_INFORMATION fi{};LARGE_INTEGER size{};if(!GetFileInformationByHandle(h.h,&fi)||(fi.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(h.h,&size)||size.QuadPart<=0||size.QuadPart>16384)return false;
 std::vector<BYTE> enc(static_cast<size_t>(size.QuadPart));DWORD n=0;if(!ReadFile(h.h,enc.data(),static_cast<DWORD>(size.QuadPart),&n,nullptr)||n!=size.QuadPart)return false;DATA_BLOB input{n,enc.data()},out{};if(!CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return false;if(!out.cbData||out.cbData>8192||out.cbData%2){LocalFree(out.pbData);return false;}std::wstring raw(reinterpret_cast<wchar_t*>(out.pbData),out.cbData/2);LocalFree(out.pbData);
 std::wistringstream in(raw);auto line=[&](){std::wstring t;std::getline(in,t);return t;};if(line()!=L"RWPROFILE2")return false;Profile c;auto rev=UInt(line());if(!rev||!*rev)return false;c.revision=*rev;c.model=line();c.engine=line();if(!ValidText(c.model,512)||!ValidText(c.engine,32))return false;
 auto ram=UInt(line()),vram=UInt(line()),os=UInt(line()),gpu=UInt(line()),weights=UInt(line()),running=UInt(line()),idx=UInt(line()),count=UInt(line());if(!ram||!vram||!os||!gpu||!weights||!running||!idx||!count||*count>3||*idx>31||*running>1||*ram>65536*GiB||*vram>65536*GiB||*os>65536*GiB||*gpu>65536*GiB||*weights>65536*GiB)return false;
 c.budget={*ram,*vram,*os,*gpu,*weights,*running==1};c.gpuIndex=static_cast<int>(*idx);
 for(uint64_t i=0;i<*count;i++){App a{line(),line()};if(!SafeExecutable(a.path)||!ValidHash(a.sha))return false;c.approved.push_back(a);}std::wstring extra;if(std::getline(in,extra))return false;p=c;return true;
}
static bool NvidiaMetadata(const std::wstring& path){DWORD ignored=0;DWORD sz=GetFileVersionInfoSizeW(path.c_str(),&ignored);if(!sz||sz>1048576)return false;std::vector<BYTE> buf(sz);if(!GetFileVersionInfoW(path.c_str(),0,sz,buf.data()))return false;struct Lang{WORD lang,code;};Lang* pairs=nullptr;UINT size=0;if(!VerQueryValueW(buf.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&pairs),&size)||!pairs||size<sizeof(Lang))return false;for(UINT i=0;i<size/sizeof(Lang)&&i<16;i++){wchar_t key[96]{};wchar_t* v=nullptr;UINT n=0;swprintf_s(key,L"\\StringFileInfo\\%04x%04x\\CompanyName",pairs[i].lang,pairs[i].code);bool good=VerQueryValueW(buf.data(),key,reinterpret_cast<void**>(&v),&n)&&v&&Lower(v).find(L"nvidia")!=std::wstring::npos;swprintf_s(key,L"\\StringFileInfo\\%04x%04x\\ProductName",pairs[i].lang,pairs[i].code);if(good&&VerQueryValueW(buf.data(),key,reinterpret_cast<void**>(&v),&n)&&v&&Lower(v).find(L"nvidia-smi")!=std::wstring::npos)return true;}return false;} static bool TrustedNvidia(const std::wstring& path){DWORD at=GetFileAttributesW(path.c_str());if(at==INVALID_FILE_ATTRIBUTES||(at&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
 WINTRUST_FILE_INFO file{};file.cbStruct=sizeof(file);file.pcwszFilePath=path.c_str();WINTRUST_DATA wd{};wd.cbStruct=sizeof(wd);wd.dwUIChoice=WTD_UI_NONE;wd.fdwRevocationChecks=WTD_REVOKE_NONE;wd.dwUnionChoice=WTD_CHOICE_FILE;wd.pFile=&file;wd.dwStateAction=WTD_STATEACTION_VERIFY;wd.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL|WTD_REVOCATION_CHECK_NONE;GUID policy=WINTRUST_ACTION_GENERIC_VERIFY_V2;
 bool ok=WinVerifyTrust(nullptr,&policy,&wd)==ERROR_SUCCESS;
 if(ok){auto d=WTHelperProvDataFromStateData(wd.hWVTStateData);auto signer=d?WTHelperGetProvSignerFromChain(d,0,FALSE,0):nullptr;auto c=signer&&signer->csCertChain?signer->pasCertChain[0].pCert:nullptr;wchar_t name[512]{};if(!c||!CertGetNameStringW(c,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,nullptr,name,512))ok=false;else{auto signerName=Lower(name);ok=(signerName.find(L"nvidia")!=std::wstring::npos||signerName==L"microsoft windows hardware compatibility publisher")&&NvidiaMetadata(path);}}
 wd.dwStateAction=WTD_STATEACTION_CLOSE;WinVerifyTrust(nullptr,&policy,&wd);return ok;
}
GpuReport ProbeNvidia(const std::atomic_bool& cancel){
 GpuReport report;wchar_t sys[MAX_PATH]{};if(!GetSystemDirectoryW(sys,MAX_PATH)){report.error=L"NVIDIA 不可用";return report;}std::wstring exe=std::wstring(sys)+L"\\nvidia-smi.exe";
 if(GetFileAttributesW(exe.c_str())==INVALID_FILE_ATTRIBUTES||!TrustedNvidia(exe)){report.error=L"未找到签名有效的 NVIDIA 查询工具";return report;}
 if(cancel)return report;SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE rd=nullptr,wr=nullptr;
 if(!CreatePipe(&rd,&wr,&sa,0)){report.error=L"显存查询失败";return report;}Handle read(rd),write(wr);SetHandleInformation(read.h,HANDLE_FLAG_INHERIT,0);
 Handle nul(CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
 STARTUPINFOW si{};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;si.hStdOutput=write.h;si.hStdError=write.h;si.hStdInput=nul.h;PROCESS_INFORMATION pi{};
 std::wstring cmd=L"\""+exe+L"\" --query-gpu=index,memory.total,memory.free,temperature.gpu,utilization.gpu --format=csv,noheader,nounits";
 Handle job(CreateJobObjectW(nullptr,nullptr));JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;if(!job.ok()||!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){report.error=L"查询隔离失败";return report;}if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED,nullptr,sys,&si,&pi)){report.error=L"显存查询未启动";return report;}Handle process(pi.hProcess),thread(pi.hThread);if(!AssignProcessToJobObject(job.h,process.h)){TerminateProcess(process.h,1);report.error=L"查询隔离失败";return report;}if(ResumeThread(thread.h)==DWORD(-1)){report.error=L"显存查询未启动";return report;}CloseHandle(write.h);write.h=nullptr;
 std::string data;ULONGLONG until=GetTickCount64()+3500;bool timed=false;for(;;){
  DWORD available=0;if(PeekNamedPipe(read.h,nullptr,0,nullptr,&available,nullptr)&&available){char buf[512];DWORD n=0;if(ReadFile(read.h,buf,std::min<DWORD>(available,sizeof(buf)),&n,nullptr))data.append(buf,n);}
  if(data.size()>16384||cancel||GetTickCount64()>until){timed=true;TerminateProcess(process.h,1);WaitForSingleObject(process.h,500);break;}
  if(WaitForSingleObject(process.h,25)==WAIT_OBJECT_0){while(PeekNamedPipe(read.h,nullptr,0,nullptr,&available,nullptr)&&available&&data.size()<16384){char b[512];DWORD n=0;if(!ReadFile(read.h,b,std::min<DWORD>(available,sizeof(b)),&n,nullptr))break;data.append(b,n);}break;}
 }
 DWORD code=1;GetExitCodeProcess(process.h,&code);if(timed||code!=0||data.size()>16384){report.error=L"显存查询超时或设备不支持";return report;}
 return ParseNvidiaCsv(data);
}
// Only device metadata temperature IOCTL; no sector reads, drive contents or SMART write.
// ACPI thermal zones are physical platform regions, not verified CPU die sensors.
std::optional<int> KelvinToCelsius(double k){if(!std::isfinite(k)||k<233.15||k>398.15)return {};return static_cast<int>(std::lround(k-273.15));}
ThermalZoneReport ProbeThermalZones(const std::atomic_bool& cancel){
 ThermalZoneReport r;if(cancel)return r;PDH_HQUERY q=nullptr;PDH_HCOUNTER counter=nullptr;
 if(PdhOpenQueryW(nullptr,0,&q)!=ERROR_SUCCESS)return r;
 struct CloseQuery{PDH_HQUERY q;~CloseQuery(){PdhCloseQuery(q);}} close{q};
 if(PdhAddEnglishCounterW(q,L"\\Thermal Zone Information(*)\\Temperature",0,&counter)!=ERROR_SUCCESS||cancel||PdhCollectQueryData(q)!=ERROR_SUCCESS)return r;
 DWORD bytes=0,count=0;if(PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&bytes,&count,nullptr)!=PDH_MORE_DATA||bytes<sizeof(PDH_FMT_COUNTERVALUE_ITEM_W)||bytes>65536||cancel)return r;
 std::vector<BYTE> buffer(bytes);auto entries=reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
 if(PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&bytes,&count,entries)!=ERROR_SUCCESS||count>64||size_t(count)>buffer.size()/sizeof(*entries))return r;
 for(DWORD i=0;i<count&&!cancel;++i){const auto &v=entries[i].FmtValue;if(v.CStatus!=PDH_CSTATUS_VALID_DATA&&v.CStatus!=PDH_CSTATUS_NEW_DATA)continue;auto t=KelvinToCelsius(v.doubleValue);if(t){++r.readable;r.maxTemperature=std::max(r.maxTemperature,*t);r.readings.back().temperature=*t;}}
 return r;
}
std::optional<int> ParseNvmeHealthTemperature(const void* buf,size_t bytes){
 if(!buf||bytes<sizeof(STORAGE_PROTOCOL_DATA_DESCRIPTOR))return {};
 const auto* d=static_cast<const STORAGE_PROTOCOL_DATA_DESCRIPTOR*>(buf);const auto& p=d->ProtocolSpecificData;
 if(d->Version!=sizeof(STORAGE_PROTOCOL_DATA_DESCRIPTOR)||d->Size!=sizeof(STORAGE_PROTOCOL_DATA_DESCRIPTOR)||p.ProtocolType!=ProtocolTypeNvme||p.DataType!=NVMeDataTypeLogPage||p.ProtocolDataOffset<sizeof(p)||p.ProtocolDataLength<sizeof(NVME_HEALTH_INFO_LOG))return {};
 const size_t base=FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR,ProtocolSpecificData);if(base>bytes||p.ProtocolDataOffset>bytes-base||p.ProtocolDataLength>bytes-base-p.ProtocolDataOffset)return {};
 const auto* log=reinterpret_cast<const NVME_HEALTH_INFO_LOG*>(static_cast<const BYTE*>(buf)+base+p.ProtocolDataOffset);
 return KelvinToCelsius((unsigned(log->Temperature[1])<<8)|log->Temperature[0]);
}
static bool ReadStorageMetadata(HANDLE disk,void* in,DWORD inSize,void* out,DWORD outSize,DWORD& returned,const std::atomic_bool& cancel){
 if(cancel)return false;Handle event(CreateEventW(nullptr,TRUE,FALSE,nullptr));if(!event.ok())return false;
 OVERLAPPED ov{};ov.hEvent=event.h;returned=0;
 BOOL ok=DeviceIoControl(disk,IOCTL_STORAGE_QUERY_PROPERTY,in,inSize,out,outSize,&returned,&ov);
 if(!ok&&GetLastError()==ERROR_IO_PENDING){DWORD w=WaitForSingleObject(event.h,700);if(w==WAIT_OBJECT_0)ok=GetOverlappedResult(disk,&ov,&returned,FALSE);else{CancelIoEx(disk,&ov);GetOverlappedResult(disk,&ov,&returned,TRUE);return false;}}
 return ok&&returned<=outSize&&!cancel;
}
static std::optional<int> ProbeNvmeTemperature(HANDLE disk,const std::atomic_bool& cancel){
 // Only the standard NVMe health metadata request: no raw sectors, feature changes, or pass-through commands.
 alignas(STORAGE_PROTOCOL_DATA_DESCRIPTOR) std::array<BYTE,offsetof(STORAGE_PROPERTY_QUERY,AdditionalParameters)+sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA)+sizeof(NVME_HEALTH_INFO_LOG)> data{};
 auto q=reinterpret_cast<STORAGE_PROPERTY_QUERY*>(data.data());q->PropertyId=StorageDeviceProtocolSpecificProperty;q->QueryType=PropertyStandardQuery;
 auto p=reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(q->AdditionalParameters);p->ProtocolType=ProtocolTypeNvme;p->DataType=NVMeDataTypeLogPage;p->ProtocolDataRequestValue=NVME_LOG_PAGE_HEALTH_INFO;p->ProtocolDataOffset=sizeof(*p);p->ProtocolDataLength=sizeof(NVME_HEALTH_INFO_LOG);DWORD returned=0;
 if(!ReadStorageMetadata(disk,data.data(),static_cast<DWORD>(data.size()),data.data(),static_cast<DWORD>(data.size()),returned,cancel))return {};
 return ParseNvmeHealthTemperature(data.data(),returned);
}
std::optional<int> ParseDiskTemperature(const void* buf,size_t bytes){
 if(!buf||bytes<FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR,TemperatureInfo))return {};
 const auto* d=static_cast<const STORAGE_TEMPERATURE_DATA_DESCRIPTOR*>(buf);
 const size_t offset=FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR,TemperatureInfo);
 if(d->Size<offset||d->Size>bytes||d->InfoCount==0||d->InfoCount>32||size_t(d->InfoCount)>(d->Size-offset)/sizeof(STORAGE_TEMPERATURE_INFO))return {};
 std::optional<int> max;
 for(USHORT n=0;n<d->InfoCount;++n){int t=d->TemperatureInfo[n].Temperature;if(t>=-40&&t<=125&&(!max||t>*max))max=t;}
 return max;
}
DiskReport ProbeDiskTemperatures(const std::atomic_bool& cancel){
 DiskReport r;const GUID diskInterface={0x53f56307,0xb6bf,0x11d0,{0x94,0xf2,0x00,0xa0,0xc9,0x1e,0xfb,0x8b}};
 HDEVINFO devices=SetupDiGetClassDevsW(&diskInterface,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
 if(devices==INVALID_HANDLE_VALUE)return r;
 struct CloseDevices{HDEVINFO d;~CloseDevices(){SetupDiDestroyDeviceInfoList(d);}} close{devices};
 for(DWORD index=0;index<16&&!cancel;++index){
  SP_DEVICE_INTERFACE_DATA info{};info.cbSize=sizeof(info);if(!SetupDiEnumDeviceInterfaces(devices,nullptr,&diskInterface,index,&info))break;
  ++r.devices;r.readings.push_back({std::to_wstring(index+1),-999});DWORD len=0;SetupDiGetDeviceInterfaceDetailW(devices,&info,nullptr,0,&len,nullptr);if(len<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||len>32768)continue;
  std::vector<BYTE> detailBuf(len);auto detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detailBuf.data());detail->cbSize=sizeof(*detail);
  if(!SetupDiGetDeviceInterfaceDetailW(devices,&info,detail,len,nullptr,nullptr))continue;
  // Zero requested data-access rights, metadata only. The worker is isolated
  // from the UI; a stuck device cannot stall the sampler or safety actions.
  Handle disk(CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr));
  if(!disk.ok())continue;
  STORAGE_PROPERTY_QUERY q{};q.PropertyId=StorageDeviceTemperatureProperty;q.QueryType=PropertyStandardQuery;
  alignas(STORAGE_TEMPERATURE_DATA_DESCRIPTOR) std::array<BYTE,4096> output{};DWORD returned=0;
  std::optional<int> t;if(ReadStorageMetadata(disk.h,&q,sizeof(q),output.data(),static_cast<DWORD>(output.size()),returned,cancel))t=ParseDiskTemperature(output.data(),returned);
  if(!t&&!cancel)t=ProbeNvmeTemperature(disk.h,cancel);
  if(t){++r.readable;r.maxTemperature=std::max(r.maxTemperature,*t);r.readings.back().temperature=*t;}
 }
 return r;
}
GpuReport ParseNvidiaCsv(const std::string& data){
 GpuReport report;std::istringstream in(data);std::string line;
 auto integer=[](std::string s)->std::optional<uint64_t>{auto first=s.find_first_not_of(" \t\r");if(first==std::string::npos)return {};auto last=s.find_last_not_of(" \t\r");s=s.substr(first,last-first+1);if(s.empty()||s.size()>12||!std::all_of(s.begin(),s.end(),[](char x){return x>='0'&&x<='9';}))return {};try{return std::stoull(s);}catch(...){return {};}};
 while(std::getline(in,line)&&report.devices.size()<32){std::vector<std::string> fields;std::istringstream row(line);std::string part;while(std::getline(row,part,',')&&fields.size()<6)fields.push_back(part);if(fields.size()!=5)continue;auto i=integer(fields[0]),t=integer(fields[1]),f=integer(fields[2]),temp=integer(fields[3]),util=integer(fields[4]);if(!i||*i>=32||!t||!*t||!f||*f>*t)continue;Gpu gpu{true,static_cast<int>(*i),*t,*f};if(temp&&*temp<=150)gpu.temperature=static_cast<int>(*temp);if(util&&*util<=100)gpu.utilization=static_cast<int>(*util);report.devices.push_back(gpu);} if(report.devices.empty())report.error=L"没有可用的 NVIDIA 显存数据";return report;
}
}
