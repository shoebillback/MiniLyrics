// MiniLyrics window presentation. GPL-3.0-or-later.
#pragma once
#include <dxgi1_4.h>
#include <d2d1_1.h>

// The app owns a single active target. Keep the classic HWND path for
// incompatible drivers and software rendering. All drawing stays in Direct2D.
class WindowTarget {
 Com<IDXGISwapChain1> swap;
 Com<ID2D1DeviceContext> dc;
 Com<ID2D1HwndRenderTarget> classic;
 bool incompatible=false,fallbackOnce=false;

 void bindBuffer(){
  Com<IDXGISurface> surface;
  check(swap->GetBuffer(0,IID_PPV_ARGS(surface.put())));
  D2D1_BITMAP_PROPERTIES1 props{};
  props.pixelFormat={DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE};
  props.bitmapOptions=D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
  dc->GetDpi(&props.dpiX,&props.dpiY);
  Com<ID2D1Bitmap1> bitmap;
  check(dc->CreateBitmapFromDxgiSurface(surface.get(),&props,bitmap.put()));
  dc->SetTarget(bitmap.get());
 }
 void createFlip(ID2D1Factory* factory,HWND hwnd,D2D1_SIZE_U size,float dpi){
  Com<ID3D11Device> device;
  check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                          nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,nullptr));
  Com<IDXGIDevice> dxgi;
  check(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
  Com<ID2D1Factory1> factory1;
  check(factory->QueryInterface(IID_PPV_ARGS(factory1.put())));
  Com<ID2D1Device> d2d;
  check(factory1->CreateDevice(dxgi.get(),d2d.put()));
  check(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,dc.put()));
  dc->SetDpi(dpi,dpi);
  Com<IDXGIAdapter> adapter;
  check(dxgi->GetAdapter(adapter.put()));
  Com<IDXGIFactory2> parent;
  check(adapter->GetParent(IID_PPV_ARGS(parent.put())));
  DXGI_SWAP_CHAIN_DESC1 desc{};
  desc.Width=size.width;desc.Height=size.height;
  desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
  desc.SampleDesc.Count=1;
  desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.BufferCount=2;
  desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
  desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
  check(parent->CreateSwapChainForHwnd(device.get(),hwnd,&desc,nullptr,nullptr,swap.put()));
  parent->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER);
  bindBuffer();
 }
 public:
 ID2D1RenderTarget* get()const{
  if(dc)return dc.get();
  return classic.get();
 }
 ID2D1RenderTarget* operator->()const{return get();}
 explicit operator bool()const{return get()!=nullptr;}
 bool flip()const{return bool(swap);}
 bool retryable()const{return classic&&!incompatible;}
 void reset(){
  if(dc)dc->SetTarget(nullptr);
  dc.reset();swap.reset();classic.reset();
 }
 bool create(ID2D1Factory* factory,HWND hwnd,D2D1_SIZE_U size,float dpi){
  if(!incompatible&&!fallbackOnce){
   try{createFlip(factory,hwnd,size,dpi);return true;}
   catch(const GraphicsFailure&e){
    reset();incompatible=e.code==E_NOINTERFACE||e.code==DXGI_ERROR_UNSUPPORTED;
   }
  }
  fallbackOnce=false;
  auto window=D2D1::HwndRenderTargetProperties(hwnd,size,D2D1_PRESENT_OPTIONS_IMMEDIATELY);
  auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_HARDWARE,
    D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN,D2D1_ALPHA_MODE_UNKNOWN),dpi,dpi);
  if(SUCCEEDED(factory->CreateHwndRenderTarget(props,window,classic.put())))return true;
  props.type=D2D1_RENDER_TARGET_TYPE_SOFTWARE;
  check(factory->CreateHwndRenderTarget(props,window,classic.put()));
  return false;
 }
 bool resize(D2D1_SIZE_U size){
  if(!swap)return SUCCEEDED(classic->Resize(size));
  dc->SetTarget(nullptr);
  try{
   check(swap->ResizeBuffers(0,size.width,size.height,DXGI_FORMAT_UNKNOWN,0));
   bindBuffer();
   return true;
  }catch(const std::exception&){return false;}
 }
 HRESULT finish(){
  HRESULT hr=get()->EndDraw();
  if(FAILED(hr)||!swap)return hr;
  hr=swap->Present(0,0);
  if(SUCCEEDED(hr))return hr;
  incompatible=hr==DXGI_ERROR_UNSUPPORTED||hr==E_NOINTERFACE;
  fallbackOnce=true;
  return D2DERR_RECREATE_TARGET;
 }
};
