#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "../native/json.hpp"
#include "../native/outbox.hpp"
#include "../native/cover_geometry.hpp"
#include "../native/transport_geometry.hpp"
#include "../native/interlude.hpp"
#include "../native/window_mode.hpp"
#include <cassert>
#include <cmath>
#include <future>
#include <iostream>
#include <vector>

static void testJson(){
 const std::string unicode=u8"中文歌词 🎵";
 auto message=JsonParser("{\"type\":\"lyrics\",\"lines\":[{\"text\":\"\\u4e2d\\u6587\\u6b4c\\u8bcd \\ud83c\\udfb5\",\"time\":123.5}],\"valid\":true}").parse();
 assert(message["lines"].array[0]["text"].s()==unicode);
 assert(message["lines"].array[0]["time"].n()==123.5);
 assert(JsonParser(message.dump()).parse()["valid"].b());
 for(auto invalid:{"{", "[1,]", "true false", "01", "1e", "1e999", "\"\\ud800\"", "\"\\udc00\"", "\"line\nfeed\""}){
  bool rejected=false;try{JsonParser(invalid).parse();}catch(...){rejected=true;}assert(rejected);
 }
 auto quoted=Json::quote(std::string("line\n\"\\\t")+unicode);
 assert(JsonParser(quoted).parse().s()==std::string("line\n\"\\\t")+unicode);
 bool deepRejected=false;try{JsonParser(std::string(70,'[')+"0"+std::string(70,']')).parse();}catch(...){deepRejected=true;}assert(deepRejected);
 std::cout<<"PASS: JSON transport, Unicode surrogate pairs, escaping, invalid input and nesting limit\n";
}

static void testOutbox(){
 using namespace std::chrono_literals;
 std::promise<void> entered,release;
 auto gate=release.get_future().share();
 std::vector<Outbox::Packet> sent;
 Outbox q([&](const Outbox::Packet&p){
  if(p.body=="stall"){entered.set_value();gate.wait();}
  sent.push_back(p);
 });
 assert(q.push({1,1,"stall"}));
 assert(entered.get_future().wait_for(3s)==std::future_status::ready);
 assert(!q.drain(1ms));
 for(int i=0;i<5000;++i)assert(q.push({1,1,std::to_string(i),true}));
 assert(q.push({1,1,"seek"}));
 assert(q.push({1,1,"state",true}));
 assert(q.push({1,1,"ack"}));
 assert(q.push({2,1,"next",true}));
 release.set_value();
 assert(q.drain(3s));
 assert(sent.size()==6&&sent[1].body=="4999"&&sent[2].body=="seek"&&sent[3].body=="state");
 assert(sent[4].body=="ack"&&sent[5].session==2);
 q.stop();
 assert(!q.push({2,1,"closed"}));

 std::promise<void> hold,started;
 auto resume=hold.get_future().share();
 std::vector<std::string> received;
 Outbox pressure([&](const Outbox::Packet&p){
  if(p.body=="hold"){started.set_value();resume.wait();}
  received.push_back(p.body);
 });
 assert(pressure.push({2,1,"hold"}));
 started.get_future().wait();
 assert(pressure.push({2,1,"diagnostics",true}));
 for(size_t i=0;i<Outbox::MaxPackets;++i)assert(pressure.push({2,1,"command"}));
 assert(!pressure.push({2,1,"overflow"}));
 pressure.discard();
 assert(!pressure.push({3,1,std::string(Outbox::MaxBytes+1,'x')}));
 assert(pressure.push({3,8,"close"}));
 hold.set_value();
 assert(pressure.drain(3s));
 assert(received.size()==2&&received.back()=="close");
 std::cout<<"PASS: async writes, telemetry coalescing, barriers, capacity, reconnect, shutdown\n";
}

static bool integral(float value){return std::abs(value-std::round(value))<.001f;}

static void testCoverGeometry(){
 int cases=0;
 for(float scale:{1.f,1.25f,1.5f,1.75f,2.f,2.25f})for(int width:{360,460,465,700})for(int height:{110,130,169,170,240})for(int delta:{0,1}){
  int w=int(std::lround(width*scale)),h=int(std::lround(height*scale))+delta;auto g=coverGeometry(w,h,scale);
  assert(integral(g.left*scale));assert(integral(g.top*scale));assert(integral((g.left+g.side)*scale));assert(integral((g.top+g.side)*scale));
  assert(g.radius>=5&&g.radius<=9);assert(g.radius>0&&g.radius<=g.side/2);
  assert(std::abs(g.top*scale-(h-(g.top+g.side)*scale))<.001f);
  assert(g.left>=0&&g.top>=0&&(g.left+g.side)*scale<=w+.001f&&(g.top+g.side)*scale<=h+.001f);++cases;
 }
 auto screenshot=coverGeometry(698,254,1.5f);assert(std::lround(screenshot.top*1.5f)==22);assert(std::lround(screenshot.side*1.5f)==210);
 auto minimum=coverGeometry(360,130,1);
 assert(minimum.side==106&&minimum.left==12&&minimum.top==12&&minimum.radius==5);
 auto large=coverGeometry(520,200,1),tall=coverGeometry(360,240,1);
 assert(large.left==16&&large.side==168&&large.top==16&&large.radius==8);
 assert(tall.left==16&&tall.side==116&&tall.top==62&&tall.gap==16);
 auto maximum=coverGeometry(1350,360,1.5f);
 assert(maximum.left==18&&maximum.top==18&&maximum.side==204&&maximum.radius==9);
 std::cout<<"PASS: "<<cases+5<<" DPI/size cover geometry cases\n";
}

static void testTransportGeometry(){
 int count=0;
 for(float scale:{1.f,1.25f,1.5f,1.75f,2.f,2.25f})
 for(int w:{360,460,546,900})for(int h:{110,130,164,240}){
  int wp=int(std::round(w*scale)),hp=int(std::round(h*scale));
  auto art=coverGeometry(wp,hp,scale);
  auto t=transportGeometry(wp/scale,hp/scale,art.left+art.side+art.gap,scale);
  assert(t.length()>60);assert(t.right+4<t.previous-12);
  assert(t.previous+12<t.play-12&&t.play+12<t.next-12);
  assert(t.next+12<wp/scale&&t.y+12<hp/scale);
  assert(t.hit(t.left,t.y)==ControlHit::Seek);assert(t.hit(t.right,t.y)==ControlHit::Seek);
  assert(t.hit(t.previous,t.y)==ControlHit::Previous);
  assert(t.hit(t.play,t.y)==ControlHit::Play);assert(t.hit(t.next,t.y)==ControlHit::Next);
  assert(t.hit(t.play,t.y-14)==ControlHit::None);
  assert(t.ratio(t.left-100)==0&&t.ratio(t.right+100)==1);
  assert(std::fabs(t.ratio(t.left+t.length()*.7f)-.7f)<.0001f);
  for(float x:{t.left,t.right,t.y,t.previous,t.play,t.next})assert(std::fabs(x*scale-std::round(x*scale))<.002f);
  auto wide=transportGeometry(wp/scale+100,hp/scale,art.left+art.side+art.gap,scale);
  assert(std::fabs((wide.length()-t.length())-100)<1.f/scale+.01f);++count;
 }
 std::cout<<"PASS: "<<count<<" responsive layout and hit-test cases\n";
}

static void testLyricMotion(){
 int samples=0;
 for(double d:{1.,50.,500.,2000.}){float alpha=.4f,lift=0;for(int i=-10;i<=110;i++){
  auto f=floatWord((d+150)*i/100,d);assert(f.alpha>=.4f&&f.alpha<=1&&f.lift>=0&&f.lift<=2);assert(f.alpha+1e-6>=alpha&&f.lift+1e-6>=lift);alpha=f.alpha;lift=f.lift;++samples;
 }}
 for(int curve=0;curve<=LineCurveSpring;curve++){double last=0;for(int i=0;i<=500;i++){double y=lineEase(i/500.,curve);if(curve<LineCurveSpring)assert(y>=last-1e-6&&y>=0&&y<=1);last=y;}}
 assert(lineEase(0,LineCurveSpring)==0&&std::abs(lineEase(1,LineCurveSpring)-1)<1e-6);
 assert(std::abs(lineEase(.5,0)-.8024)<.001);
 assert(longNoteGlow(100,379)==0&&longNoteGlow(-1,1000)==0&&longNoteGlow(0,1000)==0);
 assert(std::abs(longNoteStrength(380)-.30f)<1e-4f&&std::abs(longNoteStrength(650)-.55f)<1e-4f&&longNoteStrength(1000)==1.f);
 assert(longNoteGlow(175,1000)>.6f&&longNoteGlow(175,1000)<.8f&&longNoteGlow(350,1000)==1.f&&longNoteGlow(1000,1000)==1.f);
 assert(longNoteGlow(1250,1000)==.5f&&longNoteGlow(1500,1000)==0);
 // Long-note tail handoff across <4s vocal gap, CJK short tail tiering, and fallback for >=4s or 0 gap.
 assert(longNoteGlow(1000,1000,2000)==1.f);
 assert(longNoteGlow(2000,1000,2000)>.12f&&longNoteGlow(2000,1000,2000)<1.f);
 assert(std::abs(longNoteGlow(3000,1000,2000)-.12f)<1e-4f);
 assert(std::abs(longNoteGlow(3125,1000,2000)-.06f)<1e-4f);
 assert(longNoteGlow(3250,1000,2000)==0.f);
 assert(longNoteGlow(1250,1000,4000)==.5f&&longNoteGlow(1500,1000,4000)==0.f);
 assert(std::abs(longNoteGlow(1050,1000,50)-.9f)<1e-4f);
 for(double gap:{0.,1.,50.,250.}){
  assert(longNoteGlow(1250,1000,gap)==.5f&&longNoteGlow(1500,1000,gap)==0.f);
  assert(longNoteGlowEnd(1000,gap)==1500.);
 }
 assert(std::abs(longNoteGlow(1250,1000,250.1)-longNoteGlow(1250,1000,250.))<.001f);
 const float s500=longNoteStrength(500);
 assert(s500>.35f&&s500<.5f&&std::abs(longNoteGlow(175,500,2000)-s500)<1e-4f);
 assert(std::abs(longNoteGlow(2500,500,2000)-s500*.12f)<1e-4f&&longNoteGlow(2750,500,2000)==0.f);
 assert(longNoteGlowEnd(1000,2000)==3250.&&longNoteGlowEnd(1000,4000)==1500.);
 // Whole-word emphasis bell curve, swell scale, and bell glow.
 assert(emphasisBell(0)==0&&emphasisBell(1)==0&&emphasisBell(.5)>.99);
 assert(emphasisScale(0,2000,true,false,false)==1.f&&emphasisScale(2000,2000,true,false,false)==1.f);
 assert(emphasisScale(1000,999,true,false,false)==1.f);
 const float midEmp=emphasisScale(1000,2000,true,false,false),tailEmp=emphasisScale(1000,2000,true,true,true);
 assert(midEmp>1.03f&&tailEmp>=midEmp&&tailEmp<=1.08f);
 assert(emphasisGlow(0,2000,false)==0.f&&emphasisGlow(1000,2000,false)>.35f&&emphasisGlow(2000,2000,false)==0.f);
 assert(rnpDelay(-1,1,true)==150&&rnpDelay(0,1,true)==200&&rnpDelay(1,1,true)==250);
 assert(rnpDelay(-1,-1,true)==250&&rnpDelay(1,-1,true)==150);assert(rnpDelay(99,1,true)==400&&rnpDelay(-99,1,true)==0&&rnpDelay(2,1,false)==0);
 LineTrack y;y.snap(100);y.target(0,1000,200,500);assert(y.value(1199)==100&&y.value(1200)==100&&y.value(1700)==0);
 assert(y.value(1450)>0&&y.value(1450)<100);float at=y.value(1450);y.target(-100,1450,150,500);assert(y.value(1450)==at&&y.value(1600)==at&&y.value(2100)==-100);
 // Closed-form spring: convergence, velocity inheritance on retarget, and staggered carry.
 LineTrack sp;sp.snap(100);sp.targetSpring(0,1000,0,{.9,90.,15.,.02});
 assert(sp.active(1000)&&sp.duration>0&&sp.duration<=3000);
 double midPos=sp.value(1150),midVel=sp.velocity(1150);
 assert(midPos<100&&midVel<-10.);
 sp.targetSpring(-80,1150,0,{.9,90.,15.,.02});
 assert(std::abs(sp.value(1150)-midPos)<.01&&std::abs(sp.velocity(1150)-midVel)<1e-3);
 assert(!sp.active(1000+sp.duration+200)&&sp.value(1000+sp.duration+200)==-80.f);
 LineTrack carried;carried.snap(0);carried.targetSpring(100,1000,0,{.9,72.,15.,.02});
 float cPos=carried.value(1120);double cVel=carried.velocity(1120);
 carried.targetSpring(200,1120,100,{.9,72.,15.,.02});
 assert(std::abs(carried.value(1120)-cPos)<.01&&std::abs(carried.velocity(1120)-cVel)<1e-3);
 assert(carried.value(1170)>cPos&&!carried.active(1120+carried.duration+200)&&carried.value(1120+carried.duration+200)==200.f);
 // Interlude exit anticipation and alpha fade.
 InterludeAnimation ia;ia.update(true,true,0,0,0,6000);
 assert(ia.exitScale(5250,0,6000)==1.f&&ia.exitAlpha(5250,0,6000)==1.f);
 assert(ia.exitScale(5550,0,6000)>1.f&&ia.exitScale(5950,0,6000)<1.f);
 assert(ia.exitAlpha(5812.5,0,6000)>0.f&&ia.exitAlpha(5812.5,0,6000)<1.f&&ia.exitAlpha(6000,0,6000)==0.f);
 assert(ia.exitScale(900,0,1000)==1.f&&ia.exitAlpha(900,0,1000)==1.f);
 assert(ia.visible(1000,1500,0,2000)&&ia.exitAlpha(2000,0,2000)==0.f&&!ia.visible(1000,3000,0,2000));
 sp.target(sp.to,1200,0,500,0);
 assert(sp.spring&&sp.active(1200));
 LyricClock clock;clock.setRunning(true,1000);assert(clock.now(1125)==125);clock.setRunning(false,1125);assert(clock.now(9999)==125);clock.setRunning(true,9999);assert(clock.now(10124)==250);
 std::cout<<"PASS: "<<samples<<" float samples, 2505 curve samples, spring/tail-handoff/interlude-exit/RNP checks\n";
}

static bool unitWindowTop=false,unitWindowThrough=false;
static LRESULT CALLBACK unitWindowProc(HWND h,UINT m,WPARAM w,LPARAM l){
 if(m==WM_MOUSEACTIVATE)return windowMouseActivate(unitWindowTop,unitWindowThrough);
 return DefWindowProcW(h,m,w,l);
}

static void testWindowMode(){
 WNDCLASSW c{};c.lpfnWndProc=unitWindowProc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"MiniLyrics.WindowModeTest";assert(RegisterClassW(&c));
 HWND h=CreateWindowExW(WS_EX_TOOLWINDOW,c.lpszClassName,L"Isolated regression",WS_POPUP,0,0,100,100,nullptr,nullptr,c.hInstance,nullptr);assert(h);
 // Hidden, independent window: inspect real OS styles, not a mirrored boolean.
 for(int pass=0;pass<3;pass++)for(bool t:{true,false})for(bool p:{false,true}){
  unitWindowTop=t;unitWindowThrough=p;assert(setWindowTopmost(h,unitWindowTop,unitWindowThrough));auto style=GetWindowLongPtrW(h,GWL_EXSTYLE);
  assert(bool(style&WS_EX_TOPMOST)==unitWindowTop);assert(bool(style&WS_EX_NOACTIVATE)==(unitWindowTop||unitWindowThrough));
  assert(SendMessageW(h,WM_MOUSEACTIVATE,0,MAKELPARAM(HTCLIENT,WM_LBUTTONDOWN))==(unitWindowTop||unitWindowThrough?MA_NOACTIVATE:MA_ACTIVATE));
  SetWindowPos(h,nullptr,20,20,120,120,SWP_NOZORDER|SWP_NOACTIVATE);assert(bool(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TOPMOST)==unitWindowTop);
 }
 unitWindowTop=false;unitWindowThrough=false;assert(setWindowTopmost(h,unitWindowTop,unitWindowThrough));
 SetWindowLongPtrW(h,GWL_EXSTYLE,GetWindowLongPtrW(h,GWL_EXSTYLE)|WS_EX_LAYERED|WS_EX_TRANSPARENT);assert(applyWindowActivationMode(h,unitWindowTop,true));
 assert((GetWindowLongPtrW(h,GWL_EXSTYLE)&(WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TRANSPARENT))==(WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TRANSPARENT));
 SetWindowLongPtrW(h,GWL_EXSTYLE,GetWindowLongPtrW(h,GWL_EXSTYLE)&~LONG_PTR(WS_EX_LAYERED|WS_EX_TRANSPARENT));assert(applyWindowActivationMode(h,unitWindowTop,false));assert(!(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_NOACTIVATE));
 assert(!setWindowTopmost(nullptr,true,false));DestroyWindow(h);assert(!setWindowTopmost(h,true,false));
 std::cout<<"PASS: real Win32 topmost/activation flags, repeated toggles, pass-through, resize, mouse activation and invalid handles\n";
}

int main(){
 testJson();
 testOutbox();
 testCoverGeometry();
 testTransportGeometry();
 testLyricMotion();
 testWindowMode();
}
