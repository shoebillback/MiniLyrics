// Offscreen production HWND and real timers. No socket or player required.
#include "../native/Host.cpp"
#include <psapi.h>
#include <powrprof.h>
#include <iostream>
struct NativeTest {
 static double cpu(){
  FILETIME create,exit,kernel,user;
  if(!GetProcessTimes(GetCurrentProcess(),&create,&exit,&kernel,&user))throw std::runtime_error("process times");
  auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
  return (ticks(kernel)+ticks(user))/10000.;
 }
 static void run(int seconds,bool accelerated,int fixedMode){
  App a;
  a.top=false;a.demo=true;
  check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,a.factory.put()));
  check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(a.textFactory.put())));
  a.makeFormat(a.mainFormat,21,DWRITE_FONT_WEIGHT_SEMI_BOLD);
  a.makeFormat(a.secondaryFormat,16,DWRITE_FONT_WEIGHT_NORMAL);
  a.makeFormat(a.metaFormat,11.5,DWRITE_FONT_WEIGHT_NORMAL);
  a.mainRowHeight=a.layout(L"Ag",a.mainFormat.get()).height;
  a.frameTimer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
  if(!a.frameTimer)throw std::runtime_error("timer");
  WNDCLASSW cls{};cls.lpfnWndProc=App::procedure;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"MiniLyrics.Soak";RegisterClassW(&cls);
  a.hwnd=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,cls.lpszClassName,L"Soak",WS_POPUP,-30000,-30000,360,130,nullptr,nullptr,cls.hInstance,&a);
  if(!a.hwnd)throw std::runtime_error("window");
  a.geometry();a.renderVisible=true;a.title=L"Example";a.songId="a";a.rebuildMeta();
  for(int i=0;i<400;++i){Line l;l.time=i*5000.;l.duration=5000;l.text=L"Example "+std::to_wstring(i);l.translation=L"Translation";a.lines.push_back(l);}
  a.rebuildNextVocalTimes();a.updatePlaceholders();
  ShowWindow(a.hwnd,SW_SHOWNOACTIVATE);
  Json clock=Json::obj();clock["type"]="clock";clock["songId"]="a";clock["valid"]=true;clock["duration"]=2000000;
  constexpr int modes[]={0,0,4,5,6,7};
  constexpr int cycle=10*std::size(modes);
  std::cout<<"second,mode,playing,backend,frames,cpuMs,privateBytes,handles,gdi,ac,batteryPercent,dischargeMw"<<std::endl;
  if(accelerated){
   a.testWall=true;a.freezePlayback=true;
   // This deliberately skips intermediate frames. Only compare resource retention.
  }
  for(int sec=0;sec<seconds;++sec){
   if(accelerated)a.testWallMs=sec*1000.;
   int phase=(sec%cycle)/10;
   int mode=fixedMode<0?modes[phase]:fixedMode;
   if(sec%10==0){
    Json cfg=Json::obj();cfg["mode"]=mode;cfg["animated"]=true;cfg["fps"]=60;
    if(a.readBackground(cfg))a.update();
   }
   auto frames=a.renderCalls;double before=cpu(),start=nowMs();
   for(int n=0;n<(accelerated?1:4);++n){
    clock["playing"]=phase!=0;
    clock["position"]=double((sec/cycle)*(cycle-10)*1000+(phase?((sec%cycle)-10)*1000+n*250:0));
    if(accelerated)clock["position"]=std::fmod(clock["position"].n(),2000000.);
    a.receive(clock);
    if(accelerated){
     a.update();UpdateWindow(a.hwnd);
     a.warmLyricLayouts();
     MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
     if(a.error.size())throw std::runtime_error(a.error);
     continue;
    }
    const auto until=start+250*(n+1);
    for(;;){
     double left=until-nowMs();if(left<=0)break;
     DWORD event=MsgWaitForMultipleObjects(1,&a.frameTimer,FALSE,DWORD(std::ceil(left)),QS_ALLINPUT);
     if(event==WAIT_FAILED)throw std::runtime_error("wait");
     if(event==WAIT_OBJECT_0){a.frameArmed=false;a.update();}
     MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
    }
   }
   if(!a.error.empty())throw std::runtime_error(a.error);
   if(accelerated&&sec%10!=9&&sec+1!=seconds)continue;
   PROCESS_MEMORY_COUNTERS_EX mem{};DWORD handles=0;
   GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&mem,sizeof(mem));
   GetProcessHandleCount(GetCurrentProcess(),&handles);
   SYSTEM_POWER_STATUS power{};GetSystemPowerStatus(&power);
   SYSTEM_BATTERY_STATE battery{};
   auto status=CallNtPowerInformation(SystemBatteryState,nullptr,0,&battery,sizeof(battery));
   int mw=status==0&&battery.Discharging&&battery.Rate!=0xffffffff?std::abs(int(battery.Rate)):-1;
   std::cout<<sec<<","<<mode<<","<<(phase!=0)<<","<<a.fluid.backend(mode)<<","<<(a.renderCalls-frames)<<","<<cpu()-before<<","<<mem.PrivateUsage<<","<<handles<<","<<GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)<<","<<int(power.ACLineStatus)<<","<<int(power.BatteryLifePercent)<<","<<mw<<std::endl;
  }
  DestroyWindow(a.hwnd);CloseHandle(a.frameTimer);a.frameTimer=nullptr;
 }
};
int main(int argc,char**argv){
 if(env(L"MINILYRICS_SETTINGS").empty())return 2;
 try{NativeTest::run(argc>1?std::clamp(atoi(argv[1]),1,86400):120,argc>2&&std::string(argv[2])=="fast",argc>3?std::atoi(argv[3]):-1);}
 catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}
}
