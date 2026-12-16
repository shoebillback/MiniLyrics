// Background settings, timing, and soft-light rendering.
// GPL-3.0-or-later.
#pragma once
#include <memory>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "soft_light_background.hpp"
inline constexpr int SoftLightBackgroundMode=4,ClassicBackgroundMode=5,BreathingBackgroundMode=6,AutoFlowBackgroundMode=7;
inline soft_light::Motion backgroundMotion(int mode){
 if(mode==AutoFlowBackgroundMode)return soft_light::Motion::Auto;
 if(mode==ClassicBackgroundMode)return soft_light::Motion::Classic;
 return soft_light::Motion::Natural;
}
inline bool fluidMode(int mode){return mode==SoftLightBackgroundMode||mode==ClassicBackgroundMode||mode==AutoFlowBackgroundMode;}
inline int backgroundMode(double mode){
 if(mode==0||mode==SoftLightBackgroundMode||mode==ClassicBackgroundMode||mode==BreathingBackgroundMode)return int(mode);
 return AutoFlowBackgroundMode;
}
inline constexpr char SoftLightBackgroundRevision[]="soft-light-v2";
struct BackgroundSettings {
 int mode=AutoFlowBackgroundMode;bool animated=true;double speed=1;int fps=60;
 bool operator==(const BackgroundSettings&o)const{return mode==o.mode&&animated==o.animated&&speed==o.speed&&fps==o.fps;}
};

inline int backgroundFrameRate(int value){switch(value){case 10:case 15:case 30:case 45:case 60:return value;default:return 60;}}

struct BackgroundClock {
 double elapsed=0,phase=0,anchor=0,speed=1;bool running=false,coverRunning=false;
 double time(double wall)const{return elapsed+((running||coverRunning)?std::max(0.,wall-anchor):0);}
 double position(double wall)const{return phase+(running?std::max(0.,wall-anchor)*speed:0);}
 void update(bool run,double rate,double wall,bool coverRun=false){
  elapsed=time(wall);phase=position(wall);anchor=wall;running=run;coverRunning=coverRun;speed=rate;
 }
};

#include "soft_light_gpu.hpp"
class FluidBackground {
 friend struct NativeTest;
 soft_light::Renderer softLight;
 std::unique_ptr<soft_light::Gpu> softGpu;
 bool softFailed=false,dirty=true,lastSoftLightFade=false;
 int lastFps=0,lastMode=0;
 int64_t lastBucket=-1;
 float viewWidth=360,viewHeight=130;
 public:
 FluidBackground()=default;
 explicit FluidBackground(const soft_light::Renderer&renderer):softLight(renderer){}
 FluidBackground snapshot()const{return FluidBackground(softLight);}
 static constexpr unsigned width=soft_light::outputWidth,height=soft_light::outputHeight;
 std::vector<uint8_t>pixels;
 uint64_t revision=0;
 std::string gpuError;
 struct Gradient {
  soft_light::Color a{},b{};
  float left=0,right=0,tilt=0;
 } gradient;
 const char*backend(int mode)const{
  if(mode==BreathingBackgroundMode)return "d2d-breathing-gradient";
  if(!mode)return "gradient";
  return softGpu?"d2d-soft-light":"soft-light-cpu";
 }
 ID2D1Bitmap* sharedOutput()const{return softGpu?softGpu->output():nullptr;}
 void releaseGpu(){
  softGpu.reset();softFailed=false;gpuError.clear();invalidate();
 }
 bool gpuFailed()const{return softFailed;}
 bool gpuReady()const{return bool(softGpu);}
 void invalidate(){dirty=true;}
 void setSize(float w,float h){
  if(!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0)return;
  if(std::abs(w-viewWidth)>.001f||std::abs(h-viewHeight)>.001f){viewWidth=w;viewHeight=h;invalidate();}
 }
 bool softLightCoverFading(double elapsed)const{return softLight.coverFading(elapsed);}
 void setCover(const std::vector<uint8_t>&p,unsigned w,unsigned h,double elapsed,bool immediate=false,int mode=0,double phase=0){
  setPrepared(soft_light::Renderer::prepareCover(p,w,h),elapsed,immediate,mode,phase);
 }
 void setPrepared(const soft_light::Renderer::Prepared&prepared,double elapsed,bool immediate,int mode,double phase){
  const bool fade=mode!=0&&lastMode==mode;
  softLight.setPrepared(prepared,elapsed,immediate&&!fade,phase,backgroundMotion(mode),mode==BreathingBackgroundMode);
  invalidate();
 }
 bool prepare(const BackgroundSettings&s,double elapsed,double position,ID2D1RenderTarget* target=nullptr){
  if(!fluidMode(s.mode)&&s.mode!=BreathingBackgroundMode)return false;
  const auto bucket=int64_t(std::floor((std::max(0.,elapsed)+.000001)*s.fps/1000));
  if(softGpu&&(!target||!fluidMode(s.mode)))releaseGpu();
  if(target&&fluidMode(s.mode)&&!softGpu&&!softFailed)dirty=true;
  const bool fade=softLight.coverFading(elapsed);
  if(!dirty&&lastMode==s.mode&&lastFps==s.fps&&lastBucket==bucket&&lastSoftLightFade==fade)return false;
  if(s.mode==BreathingBackgroundMode){
   const auto palette=softLight.paletteAt(elapsed);
   const float t=float(position/1000.);
   gradient={palette.colors[0],palette.colors[1],.12f+.10f*std::sin(t*.52f),
             .12f+.10f*std::cos(t*.41f),.76f*std::sin(t*.29f)};
  }else{
   const auto motion=backgroundMotion(s.mode);
   if(target&&!softFailed){
    try{
     if(!softGpu)softGpu=std::make_unique<soft_light::Gpu>(target);
     softGpu->draw(softLight.frame(viewWidth,viewHeight,elapsed,position,motion,s.animated));
     pixels.clear();
    }catch(const std::exception&e){softGpu.reset();softFailed=true;gpuError=e.what();}
   }
   if(!softGpu)softLight.draw(width,height,viewWidth,viewHeight,elapsed,position,pixels,motion,s.animated);
  }
  dirty=false;lastMode=s.mode;lastFps=s.fps;lastBucket=bucket;lastSoftLightFade=fade;++revision;
  return true;
 }
};
