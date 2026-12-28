// SPDX-License-Identifier: MPL-2.0
// Optional local HWiNFO Gadget reader. No shared-memory SDK, network, provider
// launch, driver requests, registry writes, or access to non-selected sensors.
#include "Core.hpp"
#include <windows.h>
#include <tlhelp32.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <set>
#include <mutex>
#include <memory>
namespace rw {
namespace {
std::wstring Fold(std::wstring s){for(auto& c:s)c=static_cast<wchar_t>(towlower(c));return s;}
std::wstring Trim(std::wstring s){auto first=s.find_first_not_of(L" \t\r\n");if(first==std::wstring::npos)return {};auto last=s.find_last_not_of(L" \t\r\n");return s.substr(first,last-first+1);}
bool Starts(const std::wstring&s,const std::wstring&p){return s.size()>=p.size()&&s.compare(0,p.size(),p)==0;}
std::optional<double> Decimal(std::wstring t){
 t=Trim(t);if(t.empty()||t.size()>12)return {};bool neg=false;size_t i=0;if(t[0]==L'-'||t[0]==L'+'){neg=t[0]==L'-';++i;}
 double v=0.,factor=1.;bool dot=false,digit=false;unsigned frac=0;
 for(;i<t.size();++i){wchar_t c=t[i];if((c==L'.'||c==L',')&&!dot){dot=true;continue;}if(c<L'0'||c>L'9')return {};digit=true;if(dot){if(++frac>3)return {};factor*=10.;v+=double(c-L'0')/factor;}else v=v*10.+double(c-L'0');}
 if(!digit||!std::isfinite(v))return {};return neg?-v:v;
}
std::optional<int> Celsius(const GadgetTemperature& x){
 auto v=Decimal(x.raw);if(!v)return {};std::wstring text=Fold(Trim(x.formatted));
 // Require the vendor-reported unit; never infer temperature merely from a numeric label.
 if(text.empty())return {};wchar_t unit=text.back();if(unit==L'\u2103'||unit==L'\u2109'){unit=unit==L'\u2103'?L'c':L'f';}else{ text.pop_back();text=Trim(text);if(text.empty()||text.back()!=L'\u00b0'||(unit!=L'c'&&unit!=L'f'))return {}; }
 double c=unit==L'f'?(*v-32.)*5./9.:*v;if(c< -40.||c>125.)return {};return static_cast<int>(std::lround(c));
}
bool CpuGroup(const std::wstring& s){return Starts(s,L"cpu [")||Starts(s,L"cpu:")||s==L"cpu";}
bool DiskGroup(const std::wstring& s){return Starts(s,L"s.m.a.r.t.");}
bool PackageLabel(const std::wstring& s){return s==L"cpu package"||s==L"cpu \u5c01\u88c5";} bool DriveLabel(const std::wstring& s){return s==L"drive temperature"||s==L"\u78c1\u76d8\u6e29\u5ea6";} bool RelevantLabel(const std::wstring& s){return PackageLabel(s)||s==L"cpu (tctl/tdie)"||DriveLabel(s);}
struct H {HANDLE v=nullptr;explicit H(HANDLE h=nullptr):v(h){}~H(){if(v&&v!=INVALID_HANDLE_VALUE)CloseHandle(v);}H(const H&)=delete;H& operator=(const H&)=delete;};
std::vector<BYTE> Sid(HANDLE proc){HANDLE t=nullptr;if(!OpenProcessToken(proc,TOKEN_QUERY,&t))return {};H token(t);DWORD n=0;GetTokenInformation(t,TokenUser,nullptr,0,&n);if(!n||n>65536)return {};std::vector<BYTE> b(n);if(!GetTokenInformation(t,TokenUser,b.data(),n,&n))return {};return b;}
bool SameAccount(HANDLE p){auto a=Sid(GetCurrentProcess()),b=Sid(p);return !a.empty()&&!b.empty()&&EqualSid(reinterpret_cast<TOKEN_USER*>(a.data())->User.Sid,reinterpret_cast<TOKEN_USER*>(b.data())->User.Sid);}
bool TrustedProvider(const std::wstring& path){
 DWORD at=GetFileAttributesW(path.c_str());if(at==INVALID_FILE_ATTRIBUTES||(at&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||path.size()<3||path[1]!=L':'||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
 WINTRUST_FILE_INFO file{};file.cbStruct=sizeof(file);file.pcwszFilePath=path.c_str();
 WINTRUST_DATA wd{};wd.cbStruct=sizeof(wd);wd.dwUIChoice=WTD_UI_NONE;wd.fdwRevocationChecks=WTD_REVOKE_NONE;wd.dwUnionChoice=WTD_CHOICE_FILE;wd.pFile=&file;wd.dwStateAction=WTD_STATEACTION_VERIFY;wd.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL|WTD_REVOCATION_CHECK_NONE;GUID policy=WINTRUST_ACTION_GENERIC_VERIFY_V2;
 bool ok=WinVerifyTrust(nullptr,&policy,&wd)==ERROR_SUCCESS;
 if(ok){auto data=WTHelperProvDataFromStateData(wd.hWVTStateData);auto signer=data?WTHelperGetProvSignerFromChain(data,0,FALSE,0):nullptr;auto cert=signer&&signer->csCertChain?signer->pasCertChain[0].pCert:nullptr;wchar_t name[512]{};ok=cert&&CertGetNameStringW(cert,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,nullptr,name,512)>1&&Fold(Trim(name))==L"realix, s.r.o.";}
 wd.dwStateAction=WTD_STATEACTION_CLOSE;WinVerifyTrust(nullptr,&policy,&wd);return ok;
}
struct ProviderCache {std::mutex m;HANDLE process=nullptr;ULONGLONG at=0;~ProviderCache(){if(process)CloseHandle(process);}};
ProviderCache cache;
bool RealProviderRunning(const std::atomic_bool& cancel){
 if(cancel)return false;std::unique_lock<std::mutex> lk(cache.m,std::try_to_lock);if(!lk.owns_lock())return false;
 const auto now=GetTickCount64();if(cache.process&&now-cache.at<60000&&WaitForSingleObject(cache.process,0)==WAIT_TIMEOUT)return true;
 if(cache.process){CloseHandle(cache.process);cache.process=nullptr;}
 DWORD session=0;if(!ProcessIdToSessionId(GetCurrentProcessId(),&session))return false;
 H snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));if(snap.v==INVALID_HANDLE_VALUE)return false;
 PROCESSENTRY32W e{};e.dwSize=sizeof(e);if(!Process32FirstW(snap.v,&e))return false;
 unsigned examined=0;
 do{
  if(cancel)return false;
  if(Fold(e.szExeFile)!=L"hwinfo64.exe")continue;if(++examined>4)break;DWORD s=0;if(!ProcessIdToSessionId(e.th32ProcessID,&s)||s!=session)continue;
  H p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,e.th32ProcessID));if(!p.v||!SameAccount(p.v))continue;
  wchar_t path[32768]{};DWORD n=32768;if(!QueryFullProcessImageNameW(p.v,0,path,&n)||n<3||Fold(FileName(path))!=L"hwinfo64.exe"||!TrustedProvider(path))continue;
  if(WaitForSingleObject(p.v,0)!=WAIT_TIMEOUT)continue;
  cache.process=p.v;p.v=nullptr;cache.at=now;return true;
 }while(Process32NextW(snap.v,&e));
 return false;
}
std::wstring GetString(HKEY key,const std::wstring& name){
 DWORD type=0,n=0;if(RegQueryValueExW(key,name.c_str(),nullptr,&type,nullptr,&n)!=ERROR_SUCCESS||type!=REG_SZ||n<sizeof(wchar_t)||n>2048||n%sizeof(wchar_t))return {};
 std::vector<wchar_t> b(n/sizeof(wchar_t)+1,0);if(RegQueryValueExW(key,name.c_str(),nullptr,&type,reinterpret_cast<BYTE*>(b.data()),&n)!=ERROR_SUCCESS||type!=REG_SZ)return {};b.back()=0;return b.data();
}
uint64_t FiletimeU64(FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;}
bool FreshKey(HKEY key){
 FILETIME last{},now{};if(RegQueryInfoKeyW(key,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&last)!=ERROR_SUCCESS)return false;GetSystemTimeAsFileTime(&now);
 auto a=FiletimeU64(last),b=FiletimeU64(now);return a<=b+50000000ULL&&a+450000000ULL>=b;
}
}
bool VerifyHwinfoExecutable(const std::wstring& path){return Fold(FileName(path))==L"hwinfo64.exe"&&TrustedProvider(path);}
HwTempReport ParseGadgetTemperatures(const std::vector<GadgetTemperature>& values){
 HwTempReport r;std::vector<std::wstring> diskKeys;
 for(const auto& x:values){auto group=Fold(Trim(x.sensor)),label=Fold(Trim(x.label));if(!RelevantLabel(label))continue;auto v=Celsius(x);if(!v)continue;
  if(CpuGroup(group)&&PackageLabel(label)){r.cpuKnown=true;if(!r.cpuPackage){r.cpuTemperature=*v;r.cpuPackage=true;}else r.cpuTemperature=std::max(r.cpuTemperature,*v);}
  else if(CpuGroup(group)&&label==L"cpu (tctl/tdie)"&&!r.cpuPackage){r.cpuKnown=true;r.cpuTemperature=std::max(r.cpuTemperature,*v);}
  else if(DiskGroup(group)&&DriveLabel(label)){auto it=std::find(diskKeys.begin(),diskKeys.end(),group);if(it==diskKeys.end()){if(diskKeys.size()>=16)continue;diskKeys.push_back(group);auto name=Trim(x.sensor);if(name.size()>120)name.resize(120);for(auto& ch:name)if(ch<32||ch==127)ch=L' ';r.readings.push_back({std::move(name),*v});}else{auto i=static_cast<size_t>(it-diskKeys.begin());r.readings[i].temperature=std::max(r.readings[i].temperature,*v);}r.diskMax=std::max(r.diskMax,*v);}
 }
 r.disks=static_cast<unsigned>(r.readings.size());return r;
}
HwTempReport ProbeHwinfoGadget(const std::atomic_bool& cancel){
 HwTempReport result;if(!RealProviderRunning(cancel))return result;result.producerVerified=true;
 HKEY key=nullptr;
 // Only this same-user, explicitly enabled sensor export; never enumerate unrelated registry settings.
 if(RegOpenKeyExW(HKEY_CURRENT_USER,L"SOFTWARE\\HWiNFO64\\VSB",0,KEY_QUERY_VALUE|KEY_WOW64_64KEY,&key)!=ERROR_SUCCESS)return result;
 struct Key {HKEY k;~Key(){RegCloseKey(k);}} close{key};
 if(cancel||!FreshKey(key))return result;
 std::vector<GadgetTemperature> values;
 for(DWORD i=0;i<256&&!cancel;++i){
  wchar_t name[128]{};DWORD count=128;LSTATUS e=RegEnumValueW(key,i,name,&count,nullptr,nullptr,nullptr,nullptr);if(e==ERROR_NO_MORE_ITEMS)break;if(e!=ERROR_SUCCESS)continue;
  std::wstring n(name,count);if(!Starts(n,L"Label")||n.size()<=5||n.size()>10)continue;std::wstring idx=n.substr(5);if(!std::all_of(idx.begin(),idx.end(),[](wchar_t c){return c>=L'0'&&c<=L'9';}))continue;
  auto label=GetString(key,n);if(!RelevantLabel(Fold(Trim(label))))continue;
  GadgetTemperature reading{GetString(key,L"Sensor"+idx),std::move(label),GetString(key,L"Value"+idx),GetString(key,L"ValueRaw"+idx)};
  if(!reading.sensor.empty()&&!reading.formatted.empty()&&!reading.raw.empty())values.push_back(std::move(reading));if(values.size()>=32)break;
 }
 if(cancel||!FreshKey(key))return result;
 auto parsed=ParseGadgetTemperatures(values);parsed.producerVerified=true;parsed.recentKey=true;return parsed;
}
}
