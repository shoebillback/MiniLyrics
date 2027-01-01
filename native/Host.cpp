// MiniLyrics native Win32 / Direct2D / DirectWrite host.
// Copyright (C) 2026 shoebillback. GPL-3.0-or-later.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include "bridge.hpp"
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <winhttp.h>
#include <shlobj.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <chrono>
#include <condition_variable>
#include <unordered_map>
#include <optional>
#include <limits>
#include <cwctype>
#include "cover_geometry.hpp"
#include "transport_geometry.hpp"
#include "lyric_motion.hpp"
#include "line_motion.hpp"
#include "window_mode.hpp"
#include <d3d11.h>
#include "background.hpp"
#include "interlude.hpp"
#include "modal_frames.hpp"
#include "owner_process.hpp"

static constexpr float CurrentFontSize=21,ContextFontSize=16,TranslationFontSize=16,GroupGap=7,TranslationGap=6.3f;
static double nowMs(){static auto origin=std::chrono::steady_clock::now();return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-origin).count();}
static double clamp(double x,double lo,double hi){return std::max(lo,std::min(hi,std::isfinite(x)?x:lo));}
static std::wstring widen(const std::string&s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);if(n<=0)return {};std::wstring out(n,0);MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),&out[0],n);return out;}
static std::string narrow(const std::wstring&s){if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);std::string out(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),&out[0],n,nullptr,nullptr);return out;}
static std::wstring env(const wchar_t*name){DWORD n=GetEnvironmentVariableW(name,nullptr,0);if(!n)return {};std::wstring out(n,0);GetEnvironmentVariableW(name,&out[0],n);out.resize(n-1);return out;}
struct GraphicsFailure:std::runtime_error {
 HRESULT code;
 explicit GraphicsFailure(HRESULT hr):std::runtime_error("Windows graphics initialization failed ("+std::to_string(uint32_t(hr))+")"),code(hr){}
};
static void check(HRESULT hr){if(FAILED(hr))throw GraphicsFailure(hr);}
#include "window_target.hpp"
#include "lyric_model.hpp"
#include "cover_loader.hpp"
#include "graphics.hpp"
#include "frame_scheduler.hpp"
#include "playback_state.hpp"
class App : private PlaybackState, private FrameScheduler {
 SyncSession sync;
 friend struct NativeTest;
 float currentFontSize=::CurrentFontSize,contextFontSize=::ContextFontSize,translationFontSize=::TranslationFontSize;
 static constexpr UINT Incoming=WM_APP+1,CoverReady=WM_APP+2,FrameReady=WM_APP+3,BridgeDisconnected=WM_APP+4;
 HWND hwnd=nullptr;std::unique_ptr<Bridge> bridge;
 ModalFrames modalFrames;OwnerProcess ownerProcess;bool systemMoving=false,connectionStale=false;
 std::shared_ptr<CoverQueue> coverQueue;std::thread coverWorker;
 Com<ID2D1Factory> factory;Com<IDWriteFactory> textFactory;Com<IWICImagingFactory> imaging;
 WindowTarget target;Graphics graphics;Com<ID2D1RoundedRectangleGeometry> coverClip;
 static constexpr unsigned MaxTargetLossRetries=3;
 unsigned targetLossRetries=0,recoveryAttempts=0;
 static constexpr UINT_PTR RecoveryTimer=6;
 bool recoveryPending=false;
 bool needsRecovery()const{
  if(!target)return recoveryPending||recoveryAttempts!=0;
  return target.flip()?fluidMode(background.mode)&&fluid.gpuFailed():target.retryable();
 }
 void refreshRecoveryBudget(){
  if(!needsRecovery())return;
  recoveryAttempts=0;
  scheduleRecovery();
 }
 void scheduleRecovery(){
  static constexpr UINT delays[]={250,1000,4000};
  if(!recoveryPending&&renderVisible&&hwnd&&recoveryAttempts<std::size(delays))
   recoveryPending=SetTimer(hwnd,RecoveryTimer,delays[recoveryAttempts],nullptr)!=0;
 }
 void recoverGraphics(){
  KillTimer(hwnd,RecoveryTimer);
  if(!recoveryPending)return;
  const bool retry=renderVisible&&!closing&&needsRecovery();
  recoveryPending=false;
  if(!retry)return;
  ++recoveryAttempts;
  if(target.flip()){graphics.clearBackground();fluid.releaseGpu();}
  else discardTarget();
  InvalidateRect(hwnd,nullptr,FALSE);
 }
 Com<IDWriteTextFormat> mainFormat,secondaryFormat,metaFormat;
 bool showTime=false;float timeInkBottom=0;
 Layout elapsedLayout,durationLayout;
 long long elapsedSecond=-1,durationSecond=-1;
 Layout metaLayout,placeholder;int preludePreview=-1;std::map<int,LyricGroup>groups;InterludeAnimation preludeDots;LyricFlight flight;float secondaryRowHeight=0;
 std::vector<std::shared_ptr<LyricLayout>> lyricLayouts;
 // Keep a small moving window of expensive DirectWrite layouts. Groups
 // retain their own references during fast seeks. Scalar heights survive eviction.
 static constexpr size_t WarmCount=48,CacheSlots=96;
 size_t nextLayoutToWarm=0,warmEnd=0;
 std::array<size_t,CacheSlots> layoutOwners{}; // index + 1, zero denotes empty
 std::vector<std::pair<float,float>> measuredHeights;
 void resetLayoutCache(){
  lyricLayouts.clear();measuredHeights.clear();layoutOwners.fill(0);
  nextLayoutToWarm=warmEnd=0;
 }
 static constexpr UINT_PTR LayoutWarmupTimer=5;
 LyricClock indicatorMotion;double lastIndicatorTime=0;
 LyricClock motion;LineTrack hoverTrack{};bool transitionActive=false,snapRow=false,testWall=false,layoutDirty=true,stagger=true;double testWallMs=0;int focusIndex=-999,lineCurve=0,wordMode=0,browseIndex=-1,wheelRemainder=0;double browseUntil=0;bool returnFromBrowse=false,manualTransition=false,manualLayoutPending=false;float viewportTop=32,viewportBottom=98,layoutAnchor=44,mainRowHeight=28;uint64_t groupSerial=0,layoutSerial=0,layoutChanges=0;
 static constexpr float ToolbarSlotStep=22.f,ToolbarLeftInset=117.f,MetaHoverRightMargin=122.f;
 Com<ID2D1PathGeometry> playGeometry,heartGeometry;
 std::vector<Line> lines;std::vector<double> nextVocalTimes;
 CoverData cover;BackgroundSettings background;BackgroundClock backgroundClock;FluidBackground fluid;
 D2D1_COLOR_F bgA=cover.gradient.a,bgB=cover.gradient.b;
 D2D1_RECT_F artBounds{};float artRadius=WindowRadius-CoverInset;TransportGeometry transport{};
 std::wstring settingsPath,capturePath,title=L"MiniLyrics",artist,coverUrl;std::string songId,error,lyricMode="waiting";
 double received=0,revision=0,rowSince=-1000,coverSince=-1000;
 double savedX=80,savedY=80,savedWidth=360,savedHeight=130;float dpi=96,width=360,height=130,artSize=96,textX=124;
 bool positionInPixels=false;
 SIZE geometryPixels{};float geometryDpi=0;
 RECT normalWindowRect{};float normalWindowScale=1.f;bool hasNormalRect=false;
 bool untimed=false,through=false,top=true,translation=true,hover=false,dragProgress=false,resizing=false,closing=false,hardware=false,liked=false,likeAvailable=false;
 bool demo=false,renderVisible=false;int fps=60,index=-999;uint64_t renderCalls=0,lineBuildCalls=0,coverEpoch=0;double dragRatio=0;
 POINT resizeStart{};SIZE resizeSize{};
 double animationWall()const{return testWall?testWallMs:nowMs();}
 double motionNow()const{return motion.now(animationWall());}
 double indicatorNow()const{return indicatorMotion.now(animationWall());}
 void stopBrowsing(bool animateReturn=false){browseIndex=-1;wheelRemainder=0;browseUntil=0;returnFromBrowse=true;manualTransition=manualLayoutPending=animateReturn;KillTimer(hwnd,4);layoutDirty=true;}
 float scale()const{return dpi/96.f;}
 void updateLyricViewport(){
  viewportTop=32;
  viewportBottom=transport.y-14;
  if(showTime)viewportBottom=std::min(viewportBottom,height-timeInset()-18.f);
  layoutDirty=true;
 }
 float timeInset()const{return 12.f+std::clamp((height-MinWindowHeight)*.1f,0.f,10.f);}
 float lyricAnchor()const{return height/2+4+std::clamp((height-MinWindowHeight)*.15f,0.f,11.f)-(mainRowHeight*(1+contextFontSize/currentFontSize)+11)/2;}
 enum class LyricView {Waiting,StaticPreview,Prelude,Rows};
 bool staticPreview()const{return untimed||(!valid&&!hasClock);}
 LyricView lyricView()const{if(lines.empty())return LyricView::Waiting;if(browseIndex>=0)return LyricView::Rows;if(staticPreview())return LyricView::StaticPreview;return index<0?LyricView::Prelude:LyricView::Rows;}
 float rowAnchor()const{return lyricAnchor()+(lyricView()==LyricView::Prelude?mainRowHeight+GroupGap:0);}
 bool emptyGroup(const LyricGroup&g)const{return g.content->model.text.empty()&&g.content->model.words.empty()&&!g.translated;}
 bool isInterlude(const Line&line)const{return line.isInterlude||(line.text.empty()&&line.words.empty()&&line.translation.empty());}
 bool isInterlude(const LyricGroup&g)const{return isInterlude(g.content->model);}
 std::pair<int,int> browseBounds()const{int first=0,last=int(lines.size())-1;while(first<=last&&isInterlude(lines[first]))++first;while(last>=first&&isInterlude(lines[last]))--last;return first<=last?std::make_pair(first,last):std::make_pair(-1,-1);}
 int browseNeighbor(int at,int direction)const{auto bounds=browseBounds();if(bounds.first<0)return -1;int next=at+direction;next=direction>0?std::max(next,bounds.first):std::min(next,bounds.second);return next>=bounds.first&&next<=bounds.second?next:-1;}
 int browseFocus(int at)const{auto bounds=browseBounds();return bounds.first<0?-1:std::max(bounds.first,std::min(bounds.second,at));}
 int browseStep(int at,int steps)const{
  auto bounds=browseBounds();if(bounds.first<0)return -1;int direction=steps>0?-1:1,count=std::abs(steps);if(!count)return browseFocus(at);
  if(at<bounds.first||at>bounds.second){at=std::max(bounds.first,std::min(bounds.second,at));--count;}
  return std::max(bounds.first,std::min(bounds.second,at+direction*count));
 }
 int groupIdFor(const LyricGroup&g)const{for(const auto&item:groups)if(&item.second==&g)return item.first;return -1;}
 bool showInterlude(const LyricGroup&g)const{return valid&&!untimed&&g.active&&isInterlude(g);}
 bool indicatorVisible(const LyricGroup&g,int id,double time)const{return valid&&!untimed&&isInterlude(g)&&g.dots.visible(indicatorNow(),time,g.content->model.time,interludeDuration(g.content->model,id));}
 bool indicatorVisible(const LyricGroup&g)const{return indicatorVisible(g,groupIdFor(g),current()+offset);}
 bool groupVisible(const LyricGroup&g,double now,int id,double time)const{if(g.opacity<=.001f)return false;if(emptyGroup(g)&&!indicatorVisible(g,id,time)&&!g.middleInterlude)return false;float y=g.y.value(now);return y+g.renderedHeight(g.zoom.value(now))>=viewportTop&&y<=viewportBottom;}
 bool groupVisible(const LyricGroup&g,double now)const{return groupVisible(g,now,groupIdFor(g),current()+offset);}
 void updateIndicators(){
  const bool playingTimedLyrics=playing&&valid&&!untimed;
  const bool seeking=!flight.rows.empty();
  const double wall=animationWall(),time=current()+offset;
  // A paused seek still animates the indicator's exit without advancing playback.
  indicatorMotion.setRunning(playingTimedLyrics||seeking,wall);
  const double now=indicatorMotion.now(wall);
  auto updateIndicator=[&](InterludeAnimation&dots,bool selected,double start,double duration){
   const double dotTime=seeking&&!selected?lastIndicatorTime:time;
   dots.update(selected,playingTimedLyrics,now,dotTime,start,duration);
   if(!playingTimedLyrics){
    if(selected)dots.opacity.snap(1);
    else if(!seeking)dots.opacity.snap(0);
   }
  };
  updateIndicator(preludeDots,valid&&lyricView()==LyricView::Prelude,0,lines.empty()?0:lines.front().time);
  for(auto&item:groups){auto&g=item.second;const auto&line=g.content->model;updateIndicator(g.dots,showInterlude(g),line.time,interludeDuration(line,item.first));}
  lastIndicatorTime=time;
 }
 double interludeDuration(const Line&line,int id)const{if(line.duration>0)return line.duration;if(id>=0&&id+1<int(lines.size()))return std::max(0.,lines[id+1].time-line.time);return std::max(0.,duration-line.time);}
 static constexpr double StaggerLeadMs=200.;
 int focusRow(double time,int actual)const{
  if(actual<0)return std::max(0,preludePreview);
  return playing&&valid&&stagger?rowAt(time+StaggerLeadMs):actual;
 }
 int rowAt(double time)const {int lo=0,hi=int(lines.size())-1,result=-1;while(lo<=hi){int mid=(lo+hi)/2;if(lines[mid].time<=time){result=mid;lo=mid+1;}else hi=mid-1;}return result;}
 Layout layout(const std::wstring&text,IDWriteTextFormat*format,float maxWidth=50000){Layout l;if(text.empty())return l;check(textFactory->CreateTextLayout(text.c_str(),UINT32(text.size()),format,maxWidth,64,l.value.put()));DWRITE_TEXT_METRICS metrics{};check(l.value->GetMetrics(&metrics));l.width=metrics.widthIncludingTrailingWhitespace;l.height=metrics.height;return l;}
 void makeFormat(Com<IDWriteTextFormat>&format,float size,DWRITE_FONT_WEIGHT weight){check(textFactory->CreateTextFormat(L"Segoe UI",nullptr,weight,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"zh-cn",format.put()));format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);}
 static float fontSizeFor(double value){return float(std::round(clamp(value,14,36)));}
 static float subtitleSizeFor(float size){return ::TranslationFontSize*size/::CurrentFontSize;}
 void applyFontSizes(float size){
  currentFontSize=size;
  contextFontSize=::ContextFontSize*size/::CurrentFontSize;
  translationFontSize=subtitleSizeFor(size);
 }
 void setLyricFontSize(double value){
  const float size=fontSizeFor(value);if(size==currentFontSize)return;
  Com<IDWriteTextFormat> nextMain,nextSecondary;
  makeFormat(nextMain,size,DWRITE_FONT_WEIGHT_SEMI_BOLD);makeFormat(nextSecondary,subtitleSizeFor(size),DWRITE_FONT_WEIGHT_NORMAL);
  mainFormat=std::move(nextMain);secondaryFormat=std::move(nextSecondary);
  applyFontSizes(size);
  mainRowHeight=layout(L"Ag",mainFormat.get()).height;secondaryRowHeight=0;
  flight=LyricFlight();groups.clear();focusIndex=-999;transitionActive=false;layoutDirty=true;snapRow=true;
  resetLayoutCache();graphics.clearRowTextures();
  placeholder=Layout();updatePlaceholders();save();update();
 }
 void rebuildMeta(){
  if(!metaFormat&&textFactory)makeFormat(metaFormat,11.5,DWRITE_FONT_WEIGHT_NORMAL);
  metaLayout=layout(title+(artist.empty()?L"":L"  ·  "+artist),metaFormat.get());
 }
 float hoverTarget()const{return (hover&&!through)?1.f:0.f;}
 void syncHoverTransition(bool snap=false){
  const float target=hoverTarget();
  if(snap||!renderVisible)hoverTrack.snap(target);
  else hoverTrack.target(target,animationWall(),0,155,2);
 }
 float metaRightFor(float hoverMix)const{if(through&&unlockButton)return width-34.f;return std::max(textX+20.f,mixf(width-12.f,width-MetaHoverRightMargin,hoverMix*(2.f-hoverMix)));}
 int toolbarHit(float x,float y)const{
  if(y<0.f||y>=32.f||x<width-ToolbarLeftInset||x>=width-7.f)return -1;
  return std::min(4,int(std::floor((x-(width-ToolbarLeftInset))/ToolbarSlotStep)));
 }
 void ensureHeartGeometry(){
  if(heartGeometry||!factory)return;
  Com<ID2D1PathGeometry> geo;Com<ID2D1GeometrySink> sink;
  if(FAILED(factory->CreatePathGeometry(geo.put()))||FAILED(geo->Open(sink.put())))return;
  sink->BeginFigure(D2D1::Point2F(0.f,4.5f),D2D1_FIGURE_BEGIN_FILLED);
  sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(-4.8f,1.4f),D2D1::Point2F(-5.8f,-2.2f),D2D1::Point2F(-2.9f,-4.1f)));
  sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(-1.4f,-5.1f),D2D1::Point2F(-0.3f,-4.2f),D2D1::Point2F(0.f,-2.5f)));
  sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(0.3f,-4.2f),D2D1::Point2F(1.4f,-5.1f),D2D1::Point2F(2.9f,-4.1f)));
  sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(5.8f,-2.2f),D2D1::Point2F(4.8f,1.4f),D2D1::Point2F(0.f,4.5f)));
  sink->EndFigure(D2D1_FIGURE_END_CLOSED);
  if(SUCCEEDED(sink->Close()))heartGeometry=std::move(geo);
 }
 const std::shared_ptr<LyricLayout>& cachedLayout(size_t at);
 bool warmupArmed=false;
 void updateWarmupRange();
 void syncWarmupTimer();
 void warmLyricLayouts();
 LyricGroup& group(int at);
 float groupScale(int at,int focus);
 int layoutDistance(int at,int focus,int limit)const;
 float positionFor(int at,int focus,float anchorY);
 void roles(bool captureRelease=true);
 void beginFlight(int desired,int playbackIndex);
 void applyFlight(double now);
 void seekTo(double target);
 void reflow(int desired,bool animate,bool captureRelease=true);
 void updatePlaceholders();
 void recordNormalBounds(){if(!hwnd||IsIconic(hwnd))return;RECT r{};if(GetWindowRect(hwnd,&r)&&r.right>r.left&&r.bottom>r.top){normalWindowRect=r;normalWindowScale=scale();hasNormalRect=true;}}
 UINT coverDisplayPixels()const{return std::max(1u,UINT(std::lround(artSize*scale())));}
 bool geometry(){
  RECT rect{};GetClientRect(hwnd,&rect);
  if(geometryPixels.cx==rect.right&&geometryPixels.cy==rect.bottom&&geometryDpi==dpi)return false;
  // Record this before SetWindowRgn, which sends nested window-position messages.
  geometryPixels={rect.right,rect.bottom};geometryDpi=dpi;flight=LyricFlight();recordNormalBounds();
  width=std::max(1.f,float(rect.right)/scale());height=std::max(1.f,float(rect.bottom)/scale());
  auto art=coverGeometry(rect.right,rect.bottom,scale());artSize=art.side;artRadius=art.radius;
  artBounds=D2D1::RectF(art.left,art.top,art.left+art.side,art.top+art.side);textX=artBounds.right+art.gap;transport=transportGeometry(width,height,textX,scale());
  updateLyricViewport();
  check(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(artBounds,artRadius,artRadius),coverClip.put()));
  HRGN region=CreateRoundRectRgn(0,0,rect.right+1,rect.bottom+1,int(2*WindowRadius*scale()),int(2*WindowRadius*scale()));if(!SetWindowRgn(hwnd,region,FALSE))DeleteObject(region);
  graphics.resize(width,height);
  if(graphics.target&&!cover.pixels.empty()&&!resizing&&graphics.coverTargetSide!=coverDisplayPixels()){
   try{graphics.updateCover(cover,coverDisplayPixels());}catch(...){graphics.clear();}
  }
  return true;
 }
 void discardTarget(){fluid.releaseGpu();graphics.clear();target.reset();}
 void ensureTarget(){
  RECT rect{};GetClientRect(hwnd,&rect);auto size=D2D1::SizeU(std::max(1L,rect.right),std::max(1L,rect.bottom));
  // Resize discards the back buffer. Pair it with a full draw in the same paint.
  if(target){auto old=target->GetPixelSize();if((old.width!=size.width||old.height!=size.height)&&!target.resize(size)){discardTarget();}}
  if(!target){
   hardware=target.create(factory.get(),hwnd,size,dpi);
   target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  }if(!graphics.target)graphics.init(target.get(),bgA,bgB,cover,width,height,coverDisplayPixels());
 }
 void text(Graphics&g,const Layout&l,float x,float y,D2D1_COLOR_F color,float alpha=1);
 float rowWidth(const LyricGroup&g)const;
 bool canScroll(int id)const;
 float timedHorizontalPhase(const LyricGroup&g,double time,int id)const;
 float horizontalPhaseAtZoom(const LyricGroup&g,double time,int id,float zoom)const;
 float horizontalPhase(const LyricGroup&g,double time,int id)const;
 void drawInterludeAt(Graphics&g,const InterludeAnimation&animation,float x,float y,double time,double start,double duration,double now,float opacity=1);
 static bool hasVocalChar(const std::wstring&text);
 void rebuildNextVocalTimes();
 double longNoteTailGap(int lineId,const Glyph&word)const;
 float wordEmphasisScale(const LyricGroup&row,size_t wordIdx,double time,double now)const;
 float wordGlowIntensity(const LyricGroup&row,int lineId,size_t wordIdx,double time,double now)const;
 bool hasLongNoteGlow(const LyricGroup&row,int id,double time,double now)const;
 bool hasLongNoteGlow(const LyricGroup&row,int id,double time)const;
 FloatWord wordMotion(const LyricGroup&row,size_t index,double time,double now)const;
 struct WordPlacement {float x,y,scale,alpha;};
 float scrollReference(const LyricGroup&row,float measured,float zoom)const;
 float scrollOffset(const LyricGroup&row,int id,double time,float zoom,bool subtitle=false)const;
 WordPlacement wordPlacement(const LyricGroup&row,size_t i,double time,double now,float left,float y,float zoom)const;
 float glowClipLeft()const;
 bool glowMayBeVisible(const Glyph&word,const WordPlacement&p)const;
 void drawGroupAt(Graphics&g,const LyricGroup&r,int id,double time,double now,bool glowOnly=false);
 void drawGroup(Graphics&g,const LyricGroup&r,int id,double time);
 bool backgroundPlaying()const;
 bool backgroundAnimating()const;
 bool backgroundCoverFading(double wall)const;
 Json backgroundState()const;
 bool readBackground(const Json&m);
 void prepareBackground(ID2D1RenderTarget* live);
 void drawBackground(Graphics&g,const D2D1_ROUNDED_RECT&card);
 void drawLyricGlowsAt(Graphics&g,double time,double now);
 void drawLyricsAt(Graphics&g,double time,double now);
 void drawLyrics(Graphics&g,double time);
 void drawMeta(Graphics&g,float hoverMix)const;
 void draw(Graphics&g);
 void stopFrames();
 void setRenderVisible(bool visible);
 struct FrameTiming {double wall;bool flowing,fading;};
 FrameTiming frameTiming()const{
  const double wall=animationWall();
  return {wall,backgroundAnimating(),backgroundCoverFading(wall)};
 }
 void schedule(FrameTiming timing);
 void schedule(){schedule(frameTiming());}
 enum Dirty : unsigned {Controls=1,Deadline=2,Scene=4,Settings=8};
 unsigned dirty=0;
 void invalidate(unsigned changes);
 void update();
 void updateScene();
 void finishDraw(HRESULT hr){
  if(SUCCEEDED(hr)){
   targetLossRetries=0;
   if(error=="render-target-failed")error.clear();
   if(needsRecovery())scheduleRecovery();
   else{
    if(recoveryPending)KillTimer(hwnd,RecoveryTimer);
    recoveryPending=false;recoveryAttempts=0;
   }
   return;
  }
  if(hr!=static_cast<HRESULT>(D2DERR_RECREATE_TARGET)){error="draw-failed";return;}
  discardTarget();
  if(renderVisible&&targetLossRetries<MaxTargetLossRetries){++targetLossRetries;InvalidateRect(hwnd,nullptr,FALSE);}
 }
 void paint(){
  PAINTSTRUCT ps{};BeginPaint(hwnd,&ps);HRESULT hr=S_OK;bool drew=false;
  if(renderVisible)try{
   ensureTarget();
   prepareBackground(target.get());
   ++renderCalls;
   const auto startTick=graphics.textTick;
   target->BeginDraw();
   draw(graphics);
   hr=target.finish();
   graphics.trimColdRows(startTick,width,height,dpi);
   drew=true;
  }
  catch(...){discardTarget();error="render-target-failed";scheduleRecovery();}
  EndPaint(hwnd,&ps);
  if(drew)finishDraw(hr);
 }
 void capture(){
  if(capturePath.empty())return;try{
   Com<IWICBitmap> bitmap;check(imaging->CreateBitmap(UINT(width*scale()),UINT(height*scale()),GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,bitmap.put()));
   Com<ID2D1RenderTarget> offscreen;check(factory->CreateWicBitmapRenderTarget(bitmap.get(),D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),dpi,dpi),offscreen.put()));
   Graphics g;g.init(offscreen.get(),bgA,bgB,cover,width,height,coverDisplayPixels());offscreen->BeginDraw();draw(g);check(offscreen->EndDraw());
   Com<IWICStream> stream;check(imaging->CreateStream(stream.put()));check(stream->InitializeFromFilename(capturePath.c_str(),GENERIC_WRITE));Com<IWICBitmapEncoder> encoder;check(imaging->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.put()));check(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache));
   Com<IWICBitmapFrameEncode> frame;check(encoder->CreateNewFrame(frame.put(),nullptr));check(frame->Initialize(nullptr));check(frame->SetSize(UINT(width*scale()),UINT(height*scale())));WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;check(frame->SetPixelFormat(&format));Com<IWICFormatConverter> converter;check(imaging->CreateFormatConverter(converter.put()));check(converter->Initialize(bitmap.get(),format,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));check(frame->WriteSource(converter.get(),nullptr));check(frame->Commit());check(encoder->Commit());
  }catch(...){error="capture-failed";}
 }
 Json state(const std::string&type,bool accepted=true);
 Json diagnostics(const std::string&type,bool accepted=true);
 void report(const std::string&type,bool accepted=true,bool detailed=false);
 void command(const std::string&action,double pos=0);
 void focusMainWindow(){if(!ownerProcess.focusMainWindow(hwnd))command("focusMain");}
 void finishSeek(){seekRequest=0;KillTimer(hwnd,3);}
 void cancelSeek(){cancelWheelSeek();finishSeek();}
 void requestSeek(double target){
  cancelWheelSeek();
  if(!bridge)return;
  pendingTarget=target;seekRequest=++seekSerial;
  SetTimer(hwnd,3,3500,nullptr);
  command("seek",target);
 }
 void stopCoverWorker(){
  if(coverQueue){
   {std::lock_guard<std::mutex> lock(coverQueue->mutex);coverQueue->stop=true;}
   coverQueue->changed.notify_one();
  }
  if(coverWorker.joinable())coverWorker.join();
  coverQueue.reset();
 }
 void startCoverWorker(){
  stopCoverWorker();
  coverQueue=std::make_shared<CoverQueue>();auto queue=coverQueue;HWND window=hwnd;
  coverWorker=std::thread([queue,window]{
   CoverDownloader downloader;
   for(;;){std::wstring url;uint64_t epoch;UINT side;
    {std::unique_lock<std::mutex> lock(queue->mutex);queue->changed.wait(lock,[&]{return queue->stop||queue->pending;});if(queue->stop)return;side=queue->side;url=queue->url;epoch=queue->epoch;queue->pending=false;}
    std::unique_ptr<CoverData> result;bool superseded=false;
    for(int attempt=0;attempt<3;attempt++){
     result=downloader.fetch(url,epoch,queue.get());
     std::unique_lock<std::mutex> lock(queue->mutex);
     if(queue->stop)return;if(queue->epoch!=epoch||result->status==CoverStatus::Cancelled){superseded=true;break;}
     if(result->status!=CoverStatus::TransientError||attempt==2)break;
     // Retry only transient failures, waking immediately when a new cover or shutdown arrives.
     queue->changed.wait_for(lock,std::chrono::milliseconds(attempt==0?1000:3000),[&]{return queue->stop||queue->epoch!=epoch;});
     if(queue->stop)return;if(queue->epoch!=epoch){superseded=true;break;}
    }
    if(superseded||queue->cancelled(epoch))continue;
    try{result->prepare(side);}
    catch(const std::exception&){result->status=CoverStatus::TransientError;result->pixels.clear();result->palette.reset();}
    std::lock_guard<std::mutex> lock(queue->mutex);
    if(queue->stop)return;
    if(queue->epoch==epoch&&PostMessageW(window,CoverReady,0,0))queue->ready=std::move(result);
   }
  });
 }
 void loadCover(const std::wstring&url){coverUrl=url;uint64_t epoch=++coverEpoch;if(!coverQueue)return;
  {std::lock_guard<std::mutex> lock(coverQueue->mutex);coverQueue->side=coverDisplayPixels();coverQueue->url=url;coverQueue->epoch=epoch;coverQueue->pending=true;coverQueue->ready.reset();}coverQueue->changed.notify_one();
 }
 void onCover(std::unique_ptr<CoverData> data){
  if(data->epoch!=coverEpoch||closing)return;
  if(data->status==CoverStatus::TransientError)coverUrl.clear();
  if(!data->palette)data->prepare(coverDisplayPixels());
  cover=std::move(*data);
  const double coverWall=animationWall();
  fluid.setPrepared(*cover.palette,backgroundClock.time(coverWall),
                 !backgroundPlaying(),background.mode,backgroundClock.position(coverWall));
  coverSince=cover.pixels.empty()?-1000:nowMs();
  bgA=cover.gradient.a;bgB=cover.gradient.b;
  if(graphics.target){try{graphics.updateCover(cover,coverDisplayPixels());graphics.updateGradient(bgA,bgB,width,height);}catch(...){graphics.clear();}}update();
 }
 void freezeConnection();
 void receive(const Json&m);
 void applySnapshot(const Json& snapshot);
 void applyMessage(const Json&m);
 void setTop(bool value){if(setWindowTopmost(hwnd,value,through))top=value;else error="topmost-change-failed";}
 bool syncHover(){
  POINT cursor{};RECT client{};const bool previous=hover;
  hover=!through&&GetCursorPos(&cursor)&&ScreenToClient(hwnd,&cursor)&&GetClientRect(hwnd,&client)&&PtInRect(&client,cursor);
  TRACKMOUSEEVENT tracking{sizeof(tracking),hover?TME_LEAVE:TME_CANCEL|TME_LEAVE,hwnd,0};
  TrackMouseEvent(&tracking);
  return previous!=hover;
 }
 int opacity=100,opacityWheel=0;
 bool opacityEnabled=false;
 HWND hintWindow=nullptr,unlockButton=nullptr;
 bool unlockHot=false,fadingOut=false;
 int quietTool=-1,pendingTool=-1,hintTool=-1,seekWheel=0;
 double pendingTarget=0,hintRatio=-1,fadeStart=0,wheelTarget=-1,wheelOrigin=0;
 std::wstring hintLabel,hintValue;
 static constexpr UINT_PTR HintTimer=301,FadeTimer=302,ToolTimer=303,WheelSeekTimer=304;
 static LRESULT CALLBACK popupProc(HWND,UINT,WPARAM,LPARAM);
 HWND createPopup(bool button);
 void paintPopup(HWND,HDC,bool);
 void positionPopup(HWND,int,int,int,int,int);
 void syncUnlock();
 void dismissHint();
 void showHint(std::wstring,std::wstring,double,int hold=1100,int slot=-1);
 void trackTool(int);
 void popupTimer(UINT_PTR);
 void cancelWheelSeek(){KillTimer(hwnd,WheelSeekTimer);wheelTarget=-1;seekWheel=0;}
 void applyOpacity(int percent){
  if(!hwnd)return;
  const auto old=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
  auto style=old&~LONG_PTR(WS_EX_TRANSPARENT|WS_EX_LAYERED);
  if(through)style|=WS_EX_TRANSPARENT;
  if(through||percent<100)style|=WS_EX_LAYERED;
  if(style!=old)SetWindowLongPtrW(hwnd,GWL_EXSTYLE,style);
  if((style&WS_EX_LAYERED)&&!SetLayeredWindowAttributes(hwnd,0,BYTE((percent*255+50)/100),LWA_ALPHA))error="opacity-failed";
 }
 void refreshOpacity(){applyOpacity(opacityEnabled?opacity:100);}
 void setThrough(bool value){
  bool entering=value&&!through;
  const bool enable=entering&&!opacityEnabled;
  through=value;
  if(enable)opacityEnabled=true;
  refreshOpacity();
  if(enable){save();report("window-state");}
  if(!applyWindowActivationMode(hwnd,top,through))error="activation-mode-failed";
  syncHover();trackTool(-1);syncUnlock();
  dismissHint();
  if(entering&&!unlockButton)showHint(L"已穿透 · 在插件设置中退出",L"",-1,2500);
  if(!through)quietTool=4; // The unlock button sits over the close slot.
 }
 void constrain(){RECT rect{};GetWindowRect(hwnd,&rect);if(!MonitorFromRect(&rect,MONITOR_DEFAULTTONULL))SetWindowPos(hwnd,nullptr,int(80*scale()),int(80*scale()),0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);}
 std::string savedPayload;
 std::wstring savedPath;
 void save(){invalidate(Settings);}
 void persistSettings(){
  if(!hwnd)return;
  recordNormalBounds();
  RECT rect{};float rectScale=scale();
  if(!IsIconic(hwnd)){if(!GetWindowRect(hwnd,&rect))return;}
  else if(hasNormalRect){rect=normalWindowRect;rectScale=normalWindowScale;}
  else{float s=positionInPixels?1.f:rectScale;rect={int(std::lround(savedX*s)),int(std::lround(savedY*s)),0,0};rect.right=rect.left+int(std::lround(savedWidth*rectScale));rect.bottom=rect.top+int(std::lround(savedHeight*rectScale));}
   Json j=Json::obj();j["X"]=int(rect.left);j["Y"]=int(rect.top);j["PositionInPixels"]=true;j["Width"]=(rect.right-rect.left)/rectScale;j["Height"]=(rect.bottom-rect.top)/rectScale;j["ShowTime"]=showTime;j["Opacity"]=opacity;j["OpacityEnabled"]=opacityEnabled;j["Top"]=top;j["Translation"]=translation;j["Fps"]=fps;j["FontSize"]=currentFontSize;j["Background"]=backgroundState();j["BackgroundRenderer"]=SoftLightBackgroundRevision;
  try{
   auto path=std::filesystem::path(settingsPath);std::filesystem::create_directories(path.parent_path());
   auto tmp=path;tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId());
   const std::string payload=j.dump();
   if(payload==savedPayload&&savedPath==settingsPath&&std::filesystem::exists(path)){
    std::ifstream currentFile(path,std::ios::binary);
    std::string existing(payload.size(),' ');
    if(currentFile.read(existing.data(),existing.size())&&existing==payload&&currentFile.peek()==EOF)return;
   }
   bool wrote=false;
   {std::ofstream file(tmp,std::ios::binary|std::ios::trunc);if(file){file.write(payload.data(),std::streamsize(payload.size()));wrote=bool(file.flush());}}
   if(!wrote||!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)){
    std::error_code ec;std::filesystem::remove(tmp,ec);
    // A failed atomic replacement must leave the previous configuration intact.
    return;
   }
   savedPayload=payload;savedPath=settingsPath;
  }catch(...){}
 }
 void finishMenu(int choice);
 void menu(POINT point);
 LRESULT message(UINT msg,WPARAM wp,LPARAM lp);
 static LRESULT CALLBACK procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp){App*app=reinterpret_cast<App*>(GetWindowLongPtrW(window,GWLP_USERDATA));if(msg==WM_NCCREATE){app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);app->hwnd=window;SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));}if(app){try{return app->message(msg,wp,lp);}catch(...){app->error="window-message-failed";}}return DefWindowProcW(window,msg,wp,lp);}
 public:
 ~App(){stopCoverWorker();}
 App():settingsPath(env(L"MINILYRICS_SETTINGS")){if(settingsPath.empty())settingsPath=env(L"LOCALAPPDATA")+L"\\MiniLyrics\\settings.json";
   try{std::ifstream f(std::filesystem::path(settingsPath),std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(f)),{});if(bytes.size()>65536)throw std::runtime_error("settings size");auto settings=JsonParser(bytes).parse();savedX=settings["X"].n(80);savedY=settings["Y"].n(80);positionInPixels=settings["PositionInPixels"].b();savedWidth=clamp(settings["Width"].n(360),360,900);savedHeight=clamp(settings["Height"].n(130),MinWindowHeight,240);showTime=settings["ShowTime"].b();opacity=int(clamp(settings["Opacity"].n(100),10,100));opacityEnabled=settings["OpacityEnabled"].b();top=settings["Top"].b(true);translation=settings["Translation"].b(true);fps=settings["Fps"].n(60)==60?60:30;
    readBackground(settings["Background"]);
    const double oldMode=settings["Background"]["mode"].n(-1);
    const auto revision=settings["BackgroundRenderer"].s();
    if(revision=="soft-light-v1"){
     if(fluidMode(background.mode))background.mode=AutoFlowBackgroundMode;
    }else if(revision!=SoftLightBackgroundRevision&&!(revision.empty()&&oldMode==0)&&!(oldMode>=1&&oldMode<=3)){
     background.mode=AutoFlowBackgroundMode;background.animated=true;
    }
    applyFontSizes(fontSizeFor(settings["FontSize"].n(::CurrentFontSize)));}catch(...){}
 }
 int run(HINSTANCE instance,int port,const std::string&token,const std::wstring&captureFile,bool demoMode){
  capturePath=captureFile;demo=demoMode;if(!demo)ownerProcess.capture();check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.put()));check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(textFactory.put())));check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(imaging.put())));
  makeFormat(mainFormat,currentFontSize,DWRITE_FONT_WEIGHT_SEMI_BOLD);makeFormat(secondaryFormat,translationFontSize,DWRITE_FONT_WEIGHT_NORMAL);makeFormat(metaFormat,11.5,DWRITE_FONT_WEIGHT_NORMAL);mainRowHeight=layout(L"Ag",mainFormat.get()).height;rebuildMeta();updatePlaceholders();
  check(factory->CreatePathGeometry(playGeometry.put()));Com<ID2D1GeometrySink> sink;check(playGeometry->Open(sink.put()));sink->BeginFigure(D2D1::Point2F(-5,-7),D2D1_FIGURE_BEGIN_FILLED);sink->AddLine(D2D1::Point2F(-5,7));sink->AddLine(D2D1::Point2F(6,0));sink->EndFigure(D2D1_FIGURE_END_CLOSED);check(sink->Close());
  ensureHeartGeometry();
  frameTimer=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_MODIFY_STATE|SYNCHRONIZE);if(!frameTimer)frameTimer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
  WNDCLASSEXW cls{};cls.cbSize=sizeof(cls);cls.style=CS_DBLCLKS;cls.lpfnWndProc=procedure;cls.hInstance=instance;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.lpszClassName=L"MiniLyrics.Direct2D";RegisterClassExW(&cls);
  auto getSystemDpi=reinterpret_cast<UINT(WINAPI*)()>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForSystem")));if(getSystemDpi)dpi=float(getSystemDpi());
  float positionScale=positionInPixels?1.f:scale();
  hwnd=CreateWindowExW(WS_EX_TOOLWINDOW|(top?WS_EX_TOPMOST|WS_EX_NOACTIVATE:0),cls.lpszClassName,L"MiniLyrics",WS_POPUP,int(std::round(savedX*positionScale)),int(std::round(savedY*positionScale)),int(std::round(savedWidth*scale())),int(std::round(savedHeight*scale())),nullptr,nullptr,instance,this);if(!hwnd)throw std::runtime_error("window creation failed");
  // WM_CREATE has the actual monitor DPI. Correct the initial physical size
  // before showing, keeping saved dimensions in DIP and screen positions in px.
  SetWindowPos(hwnd,nullptr,0,0,int(std::round(savedWidth*scale())),int(std::round(savedHeight*scale())),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
  refreshOpacity();geometry();startCoverWorker();received=nowMs();SetTimer(hwnd,2,5000,nullptr);
  if(!demo)bridge=std::make_unique<Bridge>(port,token,[window=hwnd](Json message){auto data=std::make_unique<Json>(std::move(message));if(PostMessageW(window,Incoming,0,reinterpret_cast<LPARAM>(data.get())))data.release();},[window=hwnd]{PostMessageW(window,BridgeDisconnected,0,0);});
  ShowWindow(hwnd,SW_SHOWNOACTIVATE);constrain();update();
  if(demo){title=L"晚风来信";artist=L"示例音乐";songId="demo";Line l;l.text=L"让晚风轻轻捎去消息";l.translation=L"Let the evening carry your words";l.duration=6000;lines.push_back(std::move(l));position=1700;anchor=nowMs();duration=16000;valid=true;playing=capturePath.empty();rebuildMeta();updatePlaceholders();layoutDirty=true;update();if(!capturePath.empty()){capture();DestroyWindow(hwnd);}}
  MSG message{};bool quit=false;while(!quit){
   DWORD count=frameTimer?1:0;DWORD ready=MsgWaitForMultipleObjectsEx(count,frameTimer?&frameTimer:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
   if(ready==WAIT_FAILED)break;if(frameTimer&&ready==WAIT_OBJECT_0){frameArmed=false;update();}
   while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){if(message.message==WM_QUIT){quit=true;break;}TranslateMessage(&message);DispatchMessageW(&message);}
  }
  modalFrames.stop();if(frameTimer){CancelWaitableTimer(frameTimer);CloseHandle(frameTimer);frameTimer=nullptr;}bridge.reset();
  // The receive worker has joined. Discard messages posted during teardown.
  MSG pending{};
  while(PeekMessageW(&pending,nullptr,Incoming,Incoming,PM_REMOVE)){
   if(pending.message==WM_QUIT)break;
   if(pending.message==Incoming&&pending.hwnd==hwnd)delete reinterpret_cast<Json*>(pending.lParam);
  }
  discardTarget();return 0;
 }
};

#include "lyric_layout.hpp"
#include "lyric_renderer.hpp"
#include "scene_renderer.hpp"
#include "frame_update.hpp"
#include "host_protocol.hpp"
#include "host_messages.hpp"
#include "overlays.hpp"
#include "window_input.hpp"

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int){
 auto awareness=reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext")));if(awareness)awareness(reinterpret_cast<HANDLE>(-4));else SetProcessDPIAware();
 HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);WSADATA wsa{};if(WSAStartup(MAKEWORD(2,2),&wsa)!=0)return 2;
 int result=1;try{int argc=0;LPWSTR*argv=CommandLineToArgvW(GetCommandLineW(),&argc);int port=0;std::string token;std::wstring capture;bool demo=false;for(int i=1;i<argc;i++){std::wstring arg=argv[i];if(arg==L"--demo")demo=true;else if(i+1<argc&&arg==L"--port")port=_wtoi(argv[++i]);else if(i+1<argc&&arg==L"--token")token=narrow(argv[++i]);else if(i+1<argc&&arg==L"--capture")capture=argv[++i];}LocalFree(argv);if(!demo&&(port<1024||port>65535||token.size()<32))result=2;else{App app;result=app.run(instance,port,token,capture,demo);}}
 catch(const std::exception&error){try{std::ofstream f(std::filesystem::path(env(L"TEMP")+L"\\MiniLyrics-error.log"),std::ios::binary);f<<error.what();}catch(...){}result=1;}
 WSACleanup();if(SUCCEEDED(com))CoUninitialize();return result;
}
