// Read-only lifetime tracking of the CloudMusic instance that launched MiniLyrics.
// GPL-3.0-or-later. A retained process handle prevents PID-reuse false positives.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <vector>
#include <string>
class OwnerProcess {
 HANDLE owner=nullptr;
 static unsigned long long created(HANDLE process){
  FILETIME start{},end{},kernel{},user{};
  if(!GetProcessTimes(process,&start,&end,&kernel,&user))return 0;
  return (static_cast<unsigned long long>(start.dwHighDateTime)<<32)|start.dwLowDateTime;
 }
 public:
 OwnerProcess()=default;
 OwnerProcess(const OwnerProcess&)=delete;
 OwnerProcess&operator=(const OwnerProcess&)=delete;
 ~OwnerProcess(){if(owner)CloseHandle(owner);}
 void capture(){
  if(owner)return;
  HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
  if(snapshot==INVALID_HANDLE_VALUE)return;
  std::vector<PROCESSENTRY32W> entries;PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);
  if(Process32FirstW(snapshot,&entry))do{entries.push_back(entry);}while(Process32NextW(snapshot,&entry));
  CloseHandle(snapshot);
  // Find the outermost CloudMusic ancestor in the snapshot first. Do not open
  // unrelated desktop/system ancestors: their exit or permissions are irrelevant.
  std::vector<DWORD> lineage;DWORD cursor=GetCurrentProcessId(),ownerId=0;
  for(int depth=0;depth<64;++depth){
   const PROCESSENTRY32W* child=nullptr;
   for(const auto& item:entries)if(item.th32ProcessID==cursor){child=&item;break;}
   if(!child||!child->th32ParentProcessID)break;
   DWORD parentId=child->th32ParentProcessID;
   if(parentId==cursor)return;
   for(auto id:lineage)if(id==parentId)return;
   const PROCESSENTRY32W* parent=nullptr;
   for(const auto& item:entries)if(item.th32ProcessID==parentId){parent=&item;break;}
   if(!parent)break;
   lineage.push_back(parentId);
   if(_wcsicmp(parent->szExeFile,L"cloudmusic.exe")==0)ownerId=parentId;
   cursor=parentId;
  }
  if(!ownerId)return;
  auto childCreated=created(GetCurrentProcess());if(!childCreated)return;
  for(auto parentId:lineage){
   HANDLE parent=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,parentId);
   if(!parent)return;
   auto parentCreated=created(parent);
   if(!parentCreated||parentCreated>childCreated){CloseHandle(parent);return;}
   if(parentId==ownerId){
    std::wstring image(1024,L'\0');DWORD length=DWORD(image.size());
    while(!QueryFullProcessImageNameW(parent,0,&image[0],&length)){
     if(GetLastError()!=ERROR_INSUFFICIENT_BUFFER||image.size()>=32768){CloseHandle(parent);return;}
     image.resize(std::min<size_t>(image.size()*2,32768));length=DWORD(image.size());
    }
    image.resize(length);auto separator=image.find_last_of(L"\\/");
    std::wstring name=image.substr(separator==std::wstring::npos?0:separator+1);
    if(_wcsicmp(name.c_str(),L"cloudmusic.exe")!=0){CloseHandle(parent);return;}
    owner=parent;return;
   }
   CloseHandle(parent);childCreated=parentCreated;
  }
  // Identification failure leaves the window alive rather than guessing an exit.
 }
 bool exited()const{return owner&&WaitForSingleObject(owner,0)==WAIT_OBJECT_0;}
 bool monitored()const{return owner!=nullptr;}
 DWORD pid()const{return owner?GetProcessId(owner):0;}
 bool focusMainWindow(HWND excludeWindow=nullptr)const{
  if(!owner)return false;
  const DWORD targetPid=GetProcessId(owner);
  if(!targetPid)return false;
  struct Search {DWORD pid;HWND exclude;HWND best=nullptr;int bestScore=0;} search{targetPid,excludeWindow};
  EnumWindows([](HWND candidate,LPARAM lp)->BOOL{
   auto*s=reinterpret_cast<Search*>(lp);
   if(!candidate||candidate==s->exclude)return TRUE;
   DWORD winPid=0;GetWindowThreadProcessId(candidate,&winPid);
   if(winPid!=s->pid)return TRUE;
   wchar_t cls[64]{};
   GetClassNameW(candidate,cls,int(std::size(cls)));
   const bool orpheus=_wcsicmp(cls,L"OrpheusBrowserHost")==0;
   const LONG_PTR style=GetWindowLongPtrW(candidate,GWL_STYLE);
   const LONG_PTR exStyle=GetWindowLongPtrW(candidate,GWL_EXSTYLE);
   const bool unowned=GetWindow(candidate,GW_OWNER)==nullptr;
   const bool tool=(exStyle&WS_EX_TOOLWINDOW)!=0;
   const bool caption=(style&WS_CAPTION)==WS_CAPTION||(style&WS_OVERLAPPEDWINDOW)==WS_OVERLAPPEDWINDOW;
   if(!orpheus&&(!unowned||tool||!caption))return TRUE;
   int score=(orpheus?100:0)+(unowned&&!tool?20:0)+(caption?10:0)+(IsWindowVisible(candidate)?5:0);
   if(score>s->bestScore){s->bestScore=score;s->best=candidate;}
   return TRUE;
  },reinterpret_cast<LPARAM>(&search));
  if(!search.best)return false;
  AllowSetForegroundWindow(targetPid);
  if(IsIconic(search.best))ShowWindow(search.best,SW_RESTORE);
  else if(!IsWindowVisible(search.best))ShowWindow(search.best,SW_SHOW);
  SetForegroundWindow(search.best);
  BringWindowToTop(search.best);
  return true;
 }
};
