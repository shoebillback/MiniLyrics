// Reproducible CPU and layout memory samples. Run with tests/native.ps1 -Focus profile.
// No player, sockets, settings, or visible windows. This is not a power meter.
#include "../native/Host.cpp"
#include <psapi.h>
#include <iostream>
struct NativeTest {
 static size_t privateBytes(){
  PROCESS_MEMORY_COUNTERS_EX info{};
  if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info)))
   throw std::runtime_error("GetProcessMemoryInfo");
  return info.PrivateUsage;
 }
 static void layouts(){
  App a;
  check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(a.textFactory.put())));
  a.makeFormat(a.mainFormat,CurrentFontSize,DWRITE_FONT_WEIGHT_SEMI_BOLD);
  a.makeFormat(a.secondaryFormat,TranslationFontSize,DWRITE_FONT_WEIGHT_NORMAL);
  a.mainRowHeight=a.layout(L"Ag",a.mainFormat.get()).height;
  a.hwnd=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,360,130,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  if(!a.hwnd)throw std::runtime_error("hidden window");
  for(int i=0;i<400;++i){
   Line l;l.time=3000.*i;l.duration=3000;l.translation=L"Translation "+std::to_wstring(i);
   for(int w=0;w<12;++w){
    std::wstring text(1,wchar_t(0x4e00+(i+w)%512));
    l.text+=text;l.words.push_back({text,l.time+w*250,250});
   }
   a.lines.push_back(std::move(l));
  }
  a.renderVisible=true;a.focusIndex=0;
  const auto before=privateBytes();
  a.scheduleLayoutWarmup();
  for(int i=0;i<500;++i){
   const auto old=a.nextLayoutToWarm;
   a.warmLyricLayouts();
   if(old==a.nextLayoutToWarm)break;
  }
  auto warmed=privateBytes();
  auto count=[&]{return std::count_if(a.lyricLayouts.begin(),a.lyricLayouts.end(),[](auto&p){return bool(p);});};
  std::cout<<"warmLayouts="<<count()<<" warmPrivateDelta="<<double(warmed)-before;
  for(size_t i=0;i<a.lines.size();++i)a.cachedLayout(i);
  auto end=privateBytes();
  std::cout<<" finalLayouts="<<count()<<" finalPrivateDelta="<<double(end)-before<<"\n";
  DestroyWindow(a.hwnd);
 }
 static void background(){
  for(int mode:{4,5,7})for(bool transition:{false,true}){
   soft_light::Renderer renderer;
   std::vector<uint8_t> pixels;
   uint64_t hash=0;
   std::array<double,7> samples{};
   for(int pass=-1;pass<7;++pass){
    double start=nowMs();
    for(int j=0;j<300;++j){
     if(transition&&j%40==0)renderer.setCover({},0,0,17*j,false,17*j,backgroundMotion(mode));
     renderer.draw(FluidBackground::width,FluidBackground::height,360+j%11,130+j%5,17*j,17*j,pixels,backgroundMotion(mode));
     if(pass<0)for(auto b:pixels)hash=hash*31+b;
    }
    if(pass>=0)samples[pass]=nowMs()-start;
   }
   std::sort(samples.begin(),samples.end());
   std::cout<<"mode="<<mode<<" transition="<<transition<<" softLight300FramesMedianMs="<<samples[3]<<" hash="<<hash<<"\n";
  }
 }
};
int main(){NativeTest::layouts();NativeTest::background();}
