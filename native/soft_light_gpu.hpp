// MiniLyrics. GPL-3.0-or-later.
#pragma once
#include <d2d1effectauthor.h>
#include "soft_light_background.hpp"
#include "com.hpp"
#include <d2d1_1.h>
#include <d3dcompiler.h>
#include <stdexcept>
#include <string>
#include <cstring>
#include <vector>

namespace soft_light {
inline void ensure(HRESULT hr,const char*step){
 if(FAILED(hr))throw std::runtime_error(std::string("Soft light ")+step+" HRESULT "+std::to_string(uint32_t(hr)));
}
inline constexpr GUID effectId={0xcde01a60,0x8831,0x4f34,{0xbe,0x03,0x28,0xe0,0xd4,0x98,0x44,0x73}};
inline constexpr GUID shaderId={0x9b7c631a,0x53ec,0x4874,{0xad,0x9a,0xe1,0x45,0x91,0xee,0x61,0xd3}};
static_assert(sizeof(Frame)==11*16);
inline constexpr char shader[]=R"(
struct Spot {float4 lightX;float4 yQ;};
cbuffer Params : register(b0) {Spot spots[4];float4 baseAspect;float4 sizeWarp;float2 transitionParams;float exposureK;float autoFlow;};
float4 main(float4 pos:SV_POSITION):SV_TARGET {
 float2 uv=pos.xy/sizeWarp.xy;
 float2 source=uv;
 float u=2*uv.x-1;
 uv.y+=(1-u*u)*(sizeWarp.z+3*u*sizeWarp.w);
 uv.x*=baseAspect.w;
 [branch] if(autoFlow>0){
  float x=source.x,y=source.y,t=transitionParams.y;
  float dx=.14*sin(4.1*y+.36*t)+.105*sin(5.6*x-2.5*y-.27*t);
  float dy=.12*sin(6.4*x+2.3*dx-.32*t)+.065*cos(6*y+3*x+.29*t);
  uv+=float2(dx+.087*sin(4*dy+3*y+.22*t),dy);
 }
 [branch] if(transitionParams.x>0){
  float x=source.x,y=source.y,t=transitionParams.y;
  float dx=.13*sin(5*y+.58*t)+.07*sin(6*x-3*y-.39*t);
  float dy=.095*sin(6.8*x+3*dx-.51*t)+.046*cos(8*y+4*x+.33*t);
  uv+=transitionParams.x*float2(dx+.075*sin(6*dy+3*y+.49*t),dy);
 }
 float3 color=baseAspect.xyz;
 [unroll] for(int i=0;i<4;i++){
  Spot s=spots[i];
  float2 d=uv-float2(s.lightX.w,s.yQ.x);
  float r=dot(s.yQ.yzw,d.xxy*d.xyy);
  float f=max(0,1-.28*r);
  f*=f;
  color+=s.lightX.rgb*(f*f);
 }
 float light=dot(color,float3(.2126,.7152,.0722));
 float peak=max(color.r,max(color.g,color.b));
 float gain;
 [branch] if(exposureK>0){
  gain=min(.155/(light+exposureK),1/peak);
 }else{
  float excess=max(0,light-.095);
  gain=min(1/max(1,peak),(.095+.060*excess/(.060+excess))/max(light,.00001));
 }
 float3 c=saturate(color*gain);
 float3 rgb=(c<=.0031308)?12.92*c:1.055*pow(c,1./2.4)-.055;
 static const float matrix4[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
 float noise=(matrix4[(uint(pos.y)%4)*4+uint(pos.x)%4]+.5)/16;
 return float4(floor(rgb*255+noise)/255,1);
}
)";

class Effect final:public ID2D1EffectImpl,public ID2D1DrawTransform {
 LONG refs=1;
 Com<ID2D1DrawInfo> info;
 Frame frame{};
 public:
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void**p)override{
  if(!p)return E_POINTER;
  if(id==__uuidof(IUnknown)||id==__uuidof(ID2D1EffectImpl))*p=static_cast<ID2D1EffectImpl*>(this);
  else if(id==__uuidof(ID2D1DrawTransform)||id==__uuidof(ID2D1Transform)||id==__uuidof(ID2D1TransformNode))*p=static_cast<ID2D1DrawTransform*>(this);
  else{*p=nullptr;return E_NOINTERFACE;}
  AddRef();return S_OK;
 }
 ULONG STDMETHODCALLTYPE AddRef()override{return InterlockedIncrement(&refs);}
 ULONG STDMETHODCALLTYPE Release()override{auto n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
 static HRESULT CALLBACK create(IUnknown**out){
  *out=static_cast<ID2D1EffectImpl*>(new(std::nothrow) Effect);
  return *out?S_OK:E_OUTOFMEMORY;
 }
 static HRESULT CALLBACK set(IUnknown*obj,const BYTE*p,UINT32 n){
  if(!p||n!=sizeof(Frame))return E_INVALIDARG;
  std::memcpy(&static_cast<Effect*>(static_cast<ID2D1EffectImpl*>(obj))->frame,p,n);return S_OK;
 }
 static HRESULT CALLBACK get(const IUnknown*obj,BYTE*p,UINT32 n,UINT32*size){
  if(size)*size=sizeof(Frame);
  if(!p)return S_OK;
  if(n<sizeof(Frame))return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
  std::memcpy(p,&static_cast<const Effect*>(static_cast<const ID2D1EffectImpl*>(obj))->frame,sizeof(Frame));return S_OK;
 }
 HRESULT STDMETHODCALLTYPE Initialize(ID2D1EffectContext*ctx,ID2D1TransformGraph*graph)override{
  if(!ctx->IsShaderLoaded(shaderId)){
   // Only the compiled bytes outlive the render thread's COM initialization.
   static std::vector<BYTE> bytecode;
   if(bytecode.empty()){
    Com<ID3DBlob> code;
    HRESULT hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"main","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.put(),nullptr);
    if(FAILED(hr))return hr;
    const auto*data=static_cast<const BYTE*>(code->GetBufferPointer());
    try{bytecode.assign(data,data+code->GetBufferSize());}
    catch(...){return E_OUTOFMEMORY;}
   }
   HRESULT hr=ctx->LoadPixelShader(shaderId,bytecode.data(),UINT32(bytecode.size()));
   if(FAILED(hr))return hr;
  }
  return graph->SetSingleTransformNode(this);
 }
 HRESULT STDMETHODCALLTYPE SetGraph(ID2D1TransformGraph*)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE SetDrawInfo(ID2D1DrawInfo*d)override{
  d->AddRef();*info.put()=d;return d->SetPixelShader(shaderId);
 }
 HRESULT STDMETHODCALLTYPE PrepareForRender(D2D1_CHANGE_TYPE)override{
  return info->SetPixelShaderConstantBuffer(reinterpret_cast<const BYTE*>(&frame),sizeof(frame));
 }
 UINT32 STDMETHODCALLTYPE GetInputCount()const override{return 0;}
 HRESULT STDMETHODCALLTYPE MapOutputRectToInputRects(const D2D1_RECT_L*,D2D1_RECT_L*,UINT32 n)const override{return n?E_INVALIDARG:S_OK;}
 HRESULT STDMETHODCALLTYPE MapInputRectsToOutputRect(const D2D1_RECT_L*,const D2D1_RECT_L*,UINT32 n,D2D1_RECT_L*out,D2D1_RECT_L*opaque)override{
  *opaque=*out={0,0,outputWidth,outputHeight};return n?E_INVALIDARG:S_OK;
 }
 HRESULT STDMETHODCALLTYPE MapInvalidRect(UINT32,D2D1_RECT_L,D2D1_RECT_L*)const override{return E_INVALIDARG;}
};

// Render once per background tick on the window device, then sample the bitmap
// on every lyric frame. The separate context leaves the window state untouched.
class Gpu {
 Com<ID2D1Factory1> factory;
 Com<ID2D1DeviceContext> dc;
 Com<ID2D1Bitmap1> bitmap;
 Com<ID2D1Effect> effect;
 public:
 explicit Gpu(ID2D1RenderTarget*target){
  Com<ID2D1DeviceContext> live;Com<ID2D1Device> device;
  ensure(target->QueryInterface(IID_PPV_ARGS(live.put())),"target->QueryInterface");
  live->GetDevice(device.put());
  ensure(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,dc.put()),"device->CreateDeviceContext");
  dc->SetDpi(96,96);
  D2D1_BITMAP_PROPERTIES1 props{};
  props.pixelFormat={DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED};
  props.dpiX=props.dpiY=96;props.bitmapOptions=D2D1_BITMAP_OPTIONS_TARGET;
  ensure(dc->CreateBitmap({outputWidth,outputHeight},nullptr,0,&props,bitmap.put()),"CreateBitmap");
  dc->SetTarget(bitmap.get());
  Com<ID2D1Factory> f;dc->GetFactory(f.put());
  ensure(f->QueryInterface(IID_PPV_ARGS(factory.put())),"f->QueryInterface");
  static constexpr wchar_t xml[]=LR"(<?xml version='1.0'?>
  <Effect>
   <Property name="DisplayName" type="string" value="MiniLyrics Soft Light"/>
   <Property name="Author" type="string" value="MiniLyrics"/>
   <Property name="Category" type="string" value="Generator"/>
   <Property name="Description" type="string" value="Album light field"/>
   <Inputs/>
   <Property name="Frame" type="blob"><Property name="DisplayName" type="string" value="Frame"/></Property>
  </Effect>)";
  static const D2D1_PROPERTY_BINDING binding{L"Frame",Effect::set,Effect::get};
  ensure(factory->RegisterEffectFromString(effectId,xml,&binding,1,Effect::create),"factory->RegisterEffectFromString");
  HRESULT hr=dc->CreateEffect(effectId,effect.put());
  if(FAILED(hr)){factory->UnregisterEffect(effectId);ensure(hr,"CreateEffect");}
 }
 ~Gpu(){effect.reset();factory->UnregisterEffect(effectId);}
 ID2D1Bitmap*output()const{return bitmap.get();}
 void draw(const Frame&frame){
  ensure(effect->SetValue(0u,D2D1_PROPERTY_TYPE_BLOB,reinterpret_cast<const BYTE*>(&frame),sizeof(frame)),"effect->SetValue");
  dc->BeginDraw();
  dc->DrawImage(effect.get());
  ensure(dc->EndDraw(),"dc->EndDraw");
 }
};
}
