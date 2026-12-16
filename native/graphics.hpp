// MiniLyrics. GPL-3.0-or-later.
#pragma once
struct TextSlice {
 size_t page=0;
 D2D1_RECT_F src{};
 float left=0,top=0,width=0,height=0;
 float clipLeft=0,clipRight=0;
 bool clipLeftEdge=false,clipRightEdge=false;
 bool valid=false;
};
struct TextAtlas {
 struct SliceSpan {size_t begin=0,count=0;};
 std::vector<Com<ID2D1Bitmap>> pages;
 std::vector<TextSlice> slices;
 std::vector<SliceSpan> itemSpans;
 size_t bytes=0;
 bool ready=false,failed=false;
};
struct GlowTexture {
 Com<ID2D1Bitmap> bitmap;
 float left=0,top=0,width=0,height=0,fontSize=0;
 size_t bytes=0;
 bool ready=false,failed=false;
};
struct RowTexture {
 float dpi=96.f;
 uint64_t lastUsed=0;
 IDWriteTextLayout* mainKey=nullptr;
 IDWriteTextLayout* subKey=nullptr;
 size_t wordCountKey=0;
 IDWriteTextLayout* firstWordKey=nullptr;
 TextAtlas main,subtitle,words;
 std::unordered_map<size_t,GlowTexture> glows;
 size_t bytes()const{
  size_t total=main.bytes+subtitle.bytes+words.bytes;
  for(const auto&kv:glows)total+=kv.second.bytes;
  return total;
 }
};

struct Graphics {
 ID2D1RenderTarget*target=nullptr;Com<ID2D1SolidColorBrush> brush;Com<ID2D1LinearGradientBrush> gradient,sweepBrush,sweepFadeBrush,metaFadeBrush;Com<ID2D1Bitmap> cover,background;Com<ID2D1BitmapBrush> coverBrush,backgroundBrush;bool sharedBackground=false;uint64_t backgroundRevision=0;UINT coverTargetSide=0;bool coverOpaque=true;
 float sweepFadeHigh=-1.f;
 std::unordered_map<uint64_t,RowTexture> rowTextures;uint64_t textTick=0,rowTextureBuilds=0,glowTextureBuilds=0;
 size_t totalRowTextureBytes=0,maxAtlasBytes=4u*1024u*1024u,maxRowTextureBytes=32u*1024u*1024u;
 void clearRowTextures(){rowTextures.clear();totalRowTextureBytes=0;}
 Com<ID2D1LinearGradientBrush> breathing;
 soft_light::Color breathA{},breathB{};
 void drawBreathing(const D2D1_ROUNDED_RECT&card,const FluidBackground::Gradient&g,float w,float h){
  auto same=[](soft_light::Color a,soft_light::Color b){return a.r==b.r&&a.g==b.g&&a.b==b.b;};
  if(!breathing||!same(g.a,breathA)||!same(g.b,breathB)){
   // Limit linear luminance for white text. Only a palette change needs new stops.
   auto stop=[](soft_light::Color color,float gain){
    using namespace soft_light;
    Color c=linearColor(color);
    float k=gain*std::min(1.f,.15f/std::max(.001f,luminance(c)));
    return D2D1::ColorF(encodedByte(c.r*k)/255,encodedByte(c.g*k)/255,encodedByte(c.b*k)/255);
   };
   D2D1_GRADIENT_STOP stops[]={{0,stop(g.a,.40f)},{.23f,stop(g.a,1.f)},
                               {.77f,stop(g.b,1.f)},{1,stop(g.b,.40f)}};
   Com<ID2D1GradientStopCollection> collection;
   check(target->CreateGradientStopCollection(stops,4,collection.put()));
   check(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
    D2D1::Point2F(0,0),D2D1::Point2F(w,0)),collection.get(),breathing.put()));
   breathA=g.a;breathB=g.b;
  }
  // Move through the two dimmer ends independently without rebuilding the brush.
  const float dy=g.tilt*h;
  breathing->SetStartPoint(D2D1::Point2F(-g.left*w,.5f*(h-dy)));
  breathing->SetEndPoint(D2D1::Point2F((1+g.right)*w,.5f*(h+dy)));
  target->FillRoundedRectangle(card,breathing.get());
 }
 void clearBackground(){
  breathing.reset();
  backgroundBrush.reset();background.reset();sharedBackground=false;backgroundRevision=0;
 }
 void bindBackground(FluidBackground& source){
  ID2D1Bitmap* shared=source.sharedOutput();
  constexpr UINT stride=FluidBackground::width*4;
  if(sharedBackground!=(shared!=nullptr)||(shared&&background.get()!=shared))clearBackground();
  if(!background){
   if(shared){
    check(shared->QueryInterface(IID_PPV_ARGS(background.put())));
    sharedBackground=true;
   }else{
    const auto size=D2D1::SizeU(FluidBackground::width,FluidBackground::height);
    const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    check(target->CreateBitmap(size,source.pixels.data(),stride,props,background.put()));
   }
   check(target->CreateBitmapBrush(background.get(),backgroundBrush.put()));
  }else if(!shared&&backgroundRevision!=source.revision){
   check(background->CopyFromMemory(nullptr,source.pixels.data(),stride));
  }
  backgroundRevision=source.revision;
 }
 void clear(){clearRowTextures();metaFadeBrush.reset();sweepFadeBrush.reset();sweepFadeHigh=-1.f;sweepBrush.reset();clearBackground();coverBrush.reset();cover.reset();coverTargetSide=0;coverOpaque=true;gradient.reset();brush.reset();target=nullptr;}
 void resize(float w,float h){if(gradient)gradient->SetEndPoint(D2D1::Point2F(w,h*.5f));}
 ID2D1LinearGradientBrush* ensureMetaFadeBrush(float fadeStart,float fadeEnd){
  if(!target)return nullptr;
  if(!metaFadeBrush){
   D2D1_GRADIENT_STOP stops[]={{0.f,D2D1::ColorF(1.f,1.f,1.f,1.f)},{1.f,D2D1::ColorF(1.f,1.f,1.f,0.f)}};
   Com<ID2D1GradientStopCollection> collection;Com<ID2D1LinearGradientBrush> next;
   if(SUCCEEDED(target->CreateGradientStopCollection(stops,2,collection.put()))&&
      SUCCEEDED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(fadeStart,0.f),D2D1::Point2F(fadeEnd,0.f)),collection.get(),next.put()))){
    metaFadeBrush=std::move(next);
   }
  }
  if(metaFadeBrush){
   metaFadeBrush->SetStartPoint(D2D1::Point2F(fadeStart,0.f));
   metaFadeBrush->SetEndPoint(D2D1::Point2F(fadeEnd,0.f));
  }
  return metaFadeBrush.get();
 }
 ID2D1LinearGradientBrush* ensureSweepBrush(float highAlpha=1.f){
  if(!target)return nullptr;
  if(highAlpha>=.999f){
   if(!sweepBrush){
    D2D1_GRADIENT_STOP stops[]={{0.f,D2D1::ColorF(1.f,1.f,1.f,1.f)},{1.f,D2D1::ColorF(1.f,1.f,1.f,.4f)}};
    Com<ID2D1GradientStopCollection> collection;Com<ID2D1LinearGradientBrush> next;
    if(SUCCEEDED(target->CreateGradientStopCollection(stops,2,collection.put()))&&
       SUCCEEDED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0,0),D2D1::Point2F(1,0)),collection.get(),next.put()))){
     sweepBrush=std::move(next);
    }
   }
   return sweepBrush.get();
  }
  if(!sweepFadeBrush||std::abs(sweepFadeHigh-highAlpha)>.001f){
   D2D1_GRADIENT_STOP stops[]={{0.f,D2D1::ColorF(1.f,1.f,1.f,highAlpha)},{1.f,D2D1::ColorF(1.f,1.f,1.f,.4f)}};
   Com<ID2D1GradientStopCollection> collection;Com<ID2D1LinearGradientBrush> next;
   if(SUCCEEDED(target->CreateGradientStopCollection(stops,2,collection.put()))&&
      SUCCEEDED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0,0),D2D1::Point2F(1,0)),collection.get(),next.put()))){
    sweepFadeBrush=std::move(next);sweepFadeHigh=highAlpha;
   }
  }
  return sweepFadeBrush.get();
 }
 TextAtlas rasterizeLayouts(const std::vector<const Layout*>&items,float dpi,uint64_t rowSerial){
  TextAtlas atlas;
  atlas.itemSpans.resize(items.size());
  if(!target||items.empty())return atlas;
  const float s=std::max(.5f,dpi/96.f);
  const UINT maxBmp=std::max(512u,target->GetMaximumBitmapSize());
  const UINT shelfMaxW=std::min(maxBmp,4096u);
  constexpr UINT padPx=2u,gapPx=2u,tileOverlapPx=2u;
  const UINT stepPx=shelfMaxW>2u*tileOverlapPx?shelfMaxW-2u*tileOverlapPx:shelfMaxW;
  struct PendingSlice {
   IDWriteTextLayout* layout=nullptr;
   float left=0,top=0,width=0,height=0;
   float clipLeft=0,clipRight=0;
   UINT pxW=0,pxH=0,atlasX=0,atlasY=0;
   size_t page=0;
   bool clipLeftEdge=false,clipRightEdge=false,valid=false;
  };
  std::vector<PendingSlice> pending;
  pending.reserve(items.size());
  for(size_t idx=0;idx<items.size();++idx){
   const Layout* item=items[idx];
   const size_t spanBegin=pending.size();
   if(!item||!item->value){atlas.itemSpans[idx]={spanBegin,0};continue;}
   DWRITE_OVERHANG_METRICS ov{};
   if(FAILED(item->value->GetOverhangMetrics(&ov))){atlas.itemSpans[idx]={spanBegin,0};continue;}
   const float boxW=item->value->GetMaxWidth(),boxH=item->value->GetMaxHeight();
   const float inkLeft=std::max(-16.f,std::min(0.f,-ov.left));
   const float inkTop=std::max(-16.f,std::min(0.f,-ov.top));
   const float inkRight=std::max(item->width,std::min(item->width+16.f,boxW+ov.right));
   const float inkBottom=std::max(item->height,std::min(item->height+16.f,boxH+ov.bottom));
   const float padDip=float(padPx)/s;
   const float originX=std::floor((inkLeft-padDip)*s)/s;
   const float originY=std::floor((inkTop-padDip)*s)/s;
   const UINT totalPxW=std::max(1u,UINT(std::ceil((inkRight+padDip-originX)*s)));
   const UINT pxH=std::min(maxBmp,std::max(1u,UINT(std::ceil((inkBottom+padDip-originY)*s))));
   if(totalPxW>shelfMaxW){
    for(UINT spanStart=0;spanStart<totalPxW;spanStart+=stepPx){
     const UINT spanEnd=std::min(totalPxW,spanStart+stepPx);
     const UINT srcStart=spanStart>0u?spanStart-tileOverlapPx:0u;
     const UINT srcEnd=spanEnd<totalPxW?std::min(totalPxW,spanEnd+tileOverlapPx):totalPxW;
     PendingSlice ps;
     ps.layout=item->value.get();
     ps.left=originX+float(srcStart)/s;
     ps.top=originY;
     ps.pxW=srcEnd-srcStart;
     ps.pxH=pxH;
     ps.width=float(ps.pxW)/s;
     ps.height=float(pxH)/s;
     ps.clipLeft=originX+float(spanStart)/s;
     ps.clipRight=originX+float(spanEnd)/s;
     ps.clipLeftEdge=spanStart>0u;
     ps.clipRightEdge=spanEnd<totalPxW;
     ps.valid=true;
     pending.push_back(ps);
    }
   }else{
    PendingSlice ps;
    ps.layout=item->value.get();
    ps.left=originX;
    ps.top=originY;
    ps.pxW=totalPxW;
    ps.pxH=pxH;
    ps.width=float(ps.pxW)/s;
    ps.height=float(ps.pxH)/s;
    ps.valid=true;
    pending.push_back(ps);
   }
   atlas.itemSpans[idx]={spanBegin,pending.size()-spanBegin};
  }
  struct PageSpec {UINT width=0,height=0;std::vector<size_t> indices;};
  std::vector<PageSpec> pages;
  UINT curX=0,curY=0,shelfH=0,pageW=0;
  std::vector<size_t> currentIndices;
  auto flushPage=[&]{
   if(currentIndices.empty())return;
   const UINT finalH=std::min(maxBmp,std::max(1u,curY+shelfH));
   pages.push_back({std::max(1u,pageW),finalH,std::move(currentIndices)});
   currentIndices.clear();curX=curY=shelfH=pageW=0;
  };
  for(size_t i=0;i<pending.size();++i){
   auto& ps=pending[i];
   if(!ps.valid)continue;
   if(curX>0&&curX+gapPx+ps.pxW>shelfMaxW){
    curY+=shelfH+gapPx;curX=0;shelfH=0;
   }
   if(curY+ps.pxH>maxBmp){
    flushPage();
   }
   if(curX>0)curX+=gapPx;
   ps.page=pages.size();
   ps.atlasX=curX;
   ps.atlasY=curY;
   curX+=ps.pxW;
   pageW=std::max(pageW,curX);
   shelfH=std::max(shelfH,ps.pxH);
   currentIndices.push_back(i);
  }
  flushPage();
  if(pages.empty()){atlas.ready=true;atlas.slices.resize(pending.size());return atlas;}
  size_t totalBytes=0;
  for(const auto&spec:pages){
   const uint64_t pb=uint64_t(spec.width)*spec.height*4ull;
   if(pb>maxAtlasBytes||totalBytes+pb>maxAtlasBytes){atlas.failed=true;return atlas;}
   totalBytes+=size_t(pb);
  }
  if(!reserveRowTextureBytes(rowSerial,totalBytes)){atlas.failed=true;return atlas;}
  auto failAtlas=[&]{
   TextAtlas out;out.itemSpans.resize(items.size());out.failed=true;return out;
  };
  for(const auto& spec:pages){
   Com<ID2D1BitmapRenderTarget> rt;
   const auto dipSize=D2D1::SizeF(float(spec.width)/s,float(spec.height)/s);
   const auto pxSize=D2D1::SizeU(spec.width,spec.height);
   const auto fmt=D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
   if(FAILED(target->CreateCompatibleRenderTarget(&dipSize,&pxSize,&fmt,D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,rt.put())))return failAtlas();
   rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
   Com<ID2D1SolidColorBrush> white;
   if(FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),white.put())))return failAtlas();
   rt->BeginDraw();
   rt->Clear(D2D1::ColorF(0.f,0.f,0.f,0.f));
   for(size_t idx:spec.indices){
    const auto& ps=pending[idx];
    const D2D1_RECT_F clip=D2D1::RectF(float(ps.atlasX)/s,float(ps.atlasY)/s,float(ps.atlasX+ps.pxW)/s,float(ps.atlasY+ps.pxH)/s);
    rt->PushAxisAlignedClip(clip,D2D1_ANTIALIAS_MODE_ALIASED);
    rt->DrawTextLayout(D2D1::Point2F(clip.left-ps.left,clip.top-ps.top),ps.layout,white.get(),D2D1_DRAW_TEXT_OPTIONS_NONE);
    rt->PopAxisAlignedClip();
   }
   if(FAILED(rt->EndDraw()))return failAtlas();
   Com<ID2D1Bitmap> bmp;
   if(FAILED(rt->GetBitmap(bmp.put())))return failAtlas();
   atlas.pages.push_back(std::move(bmp));
  }
  atlas.slices.resize(pending.size());
  for(size_t i=0;i<pending.size();++i){
   const auto& ps=pending[i];
   if(!ps.valid)continue;
   TextSlice ts;
   ts.page=ps.page;
   ts.src=D2D1::RectF(float(ps.atlasX)/s,float(ps.atlasY)/s,float(ps.atlasX+ps.pxW)/s,float(ps.atlasY+ps.pxH)/s);
   ts.left=ps.left;ts.top=ps.top;ts.width=ps.width;ts.height=ps.height;
   ts.clipLeft=ps.clipLeft;ts.clipRight=ps.clipRight;
   ts.clipLeftEdge=ps.clipLeftEdge;ts.clipRightEdge=ps.clipRightEdge;
   ts.valid=true;
   atlas.slices[i]=ts;
  }
  atlas.bytes=totalBytes;
  atlas.ready=true;
  ++rowTextureBuilds;
  return atlas;
 }
 static std::vector<float> gaussianBlur1D(const std::vector<float>&src,UINT w,UINT h,float sigma){
  if(w==0||h==0||src.size()!=size_t(w)*h)return {};
  const int radius=std::max(1,std::min(40,int(std::ceil(sigma*3.f))));
  std::vector<float> kernel(size_t(radius)*2+1);
  float kSum=0.f;
  const float invTwoSigSq=1.f/(2.f*std::max(.1f,sigma)*std::max(.1f,sigma));
  for(int i=-radius;i<=radius;++i){
   const float v=std::exp(-float(i*i)*invTwoSigSq);
   kernel[size_t(i+radius)]=v;
   kSum+=v;
  }
  for(float&v:kernel)v/=kSum;
  std::vector<float> tmp(src.size(),0.f),dst(src.size(),0.f);
  for(UINT y=0;y<h;++y){
   const size_t row=size_t(y)*w;
   for(UINT x=0;x<w;++x){
    float acc=0.f;
    const int xMin=std::max(0,int(x)-radius),xMax=std::min(int(w)-1,int(x)+radius);
    for(int sx=xMin;sx<=xMax;++sx)acc+=src[row+size_t(sx)]*kernel[size_t(sx-int(x)+radius)];
    tmp[row+x]=acc;
   }
  }
  for(UINT y=0;y<h;++y){
   const int yMin=std::max(0,int(y)-radius),yMax=std::min(int(h)-1,int(y)+radius);
   const size_t row=size_t(y)*w;
   for(int sy=yMin;sy<=yMax;++sy){
    const float kw=kernel[size_t(sy-int(y)+radius)];
    const size_t sRow=size_t(sy)*w;
    for(UINT x=0;x<w;++x)dst[row+x]+=tmp[sRow+x]*kw;
   }
  }
  return dst;
 }
 GlowTexture rasterizeGlow(const Layout&item,float dpi,float fontSize,uint64_t rowSerial){
  GlowTexture gt;gt.fontSize=fontSize;
  if(!target||!item.value){gt.failed=true;return gt;}
  const float s=std::max(.5f,dpi/96.f);
  const UINT maxBmp=std::max(512u,target->GetMaximumBitmapSize());
  const UINT shelfMaxW=std::min(maxBmp,4096u);
  DWRITE_OVERHANG_METRICS ov{};
  if(FAILED(item.value->GetOverhangMetrics(&ov))){gt.failed=true;return gt;}
  const float boxW=item.value->GetMaxWidth(),boxH=item.value->GetMaxHeight();
  const float inkLeft=std::max(-16.f,std::min(0.f,-ov.left));
  const float inkTop=std::max(-16.f,std::min(0.f,-ov.top));
  const float inkRight=std::max(item.width,std::min(item.width+16.f,boxW+ov.right));
  const float inkBottom=std::max(item.height,std::min(item.height+16.f,boxH+ov.bottom));
  const float sigmaInner=std::max(.8f,fontSize*.065f*s);
  const float sigmaOuter=std::max(2.f,fontSize*.17f*s);
  const UINT padPx=std::min(48u,UINT(std::ceil(sigmaOuter*3.f))+2u);
  const float padDip=float(padPx)/s;
  const float originX=std::floor((inkLeft-padDip)*s)/s;
  const float originY=std::floor((inkTop-padDip)*s)/s;
  const UINT pxW=std::max(1u,UINT(std::ceil((inkRight+padDip-originX)*s)));
  const UINT pxH=std::max(1u,UINT(std::ceil((inkBottom+padDip-originY)*s)));
  const uint64_t byteCount=uint64_t(pxW)*pxH*4ull;
  if(pxW>shelfMaxW||pxH>maxBmp||byteCount>maxAtlasBytes||!reserveRowTextureBytes(rowSerial,size_t(byteCount))){gt.failed=true;return gt;}
  Com<ID2D1Factory> fac;target->GetFactory(fac.put());
  if(!fac){gt.failed=true;return gt;}
  struct DibGuard {
   HDC dc=nullptr;HBITMAP bmp=nullptr;HGDIOBJ old=nullptr;BYTE* bits=nullptr;
   ~DibGuard(){if(old&&dc)SelectObject(dc,old);if(bmp)DeleteObject(bmp);if(dc)DeleteDC(dc);}
  } dib;
  dib.dc=CreateCompatibleDC(nullptr);
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=LONG(pxW);info.bmiHeader.biHeight=-LONG(pxH);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  if(dib.dc)dib.bmp=CreateDIBSection(dib.dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&dib.bits),nullptr,0);
  if(!dib.dc||!dib.bmp||!dib.bits){gt.failed=true;return gt;}
  dib.old=SelectObject(dib.dc,dib.bmp);
  std::memset(dib.bits,0,size_t(byteCount));
  Com<ID2D1DCRenderTarget> dcRt;
  const auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),dpi,dpi);
  if(FAILED(fac->CreateDCRenderTarget(&props,dcRt.put()))){gt.failed=true;return gt;}
  RECT bindRect{0,0,LONG(pxW),LONG(pxH)};
  if(FAILED(dcRt->BindDC(dib.dc,&bindRect))){gt.failed=true;return gt;}
  dcRt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  Com<ID2D1SolidColorBrush> white;
  if(FAILED(dcRt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),white.put()))){gt.failed=true;return gt;}
  dcRt->BeginDraw();dcRt->Clear(D2D1::ColorF(0.f,0.f,0.f,0.f));
  dcRt->DrawTextLayout(D2D1::Point2F(-originX,-originY),item.value.get(),white.get(),D2D1_DRAW_TEXT_OPTIONS_NONE);
  if(FAILED(dcRt->EndDraw())){gt.failed=true;return gt;}
  GdiFlush();
  const size_t nPix=size_t(pxW)*pxH;
  std::vector<float> src(nPix,0.f);
  for(size_t k=0;k<nPix;++k)src[k]=dib.bits[k*4+1]/255.f;
  const auto inner=gaussianBlur1D(src,pxW,pxH,sigmaInner);
  const auto outer=gaussianBlur1D(src,pxW,pxH,sigmaOuter);
  std::vector<BYTE> bgra(size_t(byteCount),0);
  for(size_t k=0;k<nPix;++k){
   const float aInner=std::min(1.f,inner[k]*.85f);
   const float aOuter=std::min(1.f,outer[k]*.72f);
   const float alpha=std::min(1.f,aInner+aOuter*(1.f-aInner));
   const uint8_t v=uint8_t(std::lround(alpha*255.f));
   bgra[k*4+0]=v;bgra[k*4+1]=v;bgra[k*4+2]=v;bgra[k*4+3]=v;
  }
  if(FAILED(target->CreateBitmap(D2D1::SizeU(pxW,pxH),bgra.data(),pxW*4,D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),dpi,dpi),gt.bitmap.put()))){gt.failed=true;return gt;}
  gt.left=originX;gt.top=originY;gt.width=float(pxW)/s;gt.height=float(pxH)/s;
  gt.bytes=size_t(byteCount);gt.ready=true;++glowTextureBuilds;
  return gt;
 }
 // Soft limit after painting. Never evict a texture used in this frame.
 // Keep the existing hard limit for pathological glyphs and high DPI.
 void trimColdRows(uint64_t startTick,float width,float height,float dpi){
  const double scale=dpi/96.;
  const auto viewportBytes=size_t(width*height*scale*scale*4);
  const size_t budget=std::min(maxRowTextureBytes,std::max(size_t(4u<<20),viewportBytes*16));
  if(totalRowTextureBytes>budget)evictRowTextures(0,budget,startTick);
 }
 void evictRowTextures(uint64_t keepSerial,size_t budget,uint64_t cutoff=UINT64_MAX){
  while(rowTextures.size()>48||totalRowTextureBytes>budget){
   auto oldest=rowTextures.end();
   for(auto it=rowTextures.begin();it!=rowTextures.end();++it){
    if(it->first==keepSerial||it->second.lastUsed>cutoff)continue;
    if(oldest==rowTextures.end()||it->second.lastUsed<oldest->second.lastUsed)oldest=it;
   }
   if(oldest==rowTextures.end())break;
   totalRowTextureBytes-=std::min(totalRowTextureBytes,oldest->second.bytes());
   rowTextures.erase(oldest);
  }
 }
 bool reserveRowTextureBytes(uint64_t serial,size_t bytes){
  const auto row=rowTextures.find(serial);
  if(bytes>maxRowTextureBytes||(row!=rowTextures.end()&&row->second.bytes()>maxRowTextureBytes-bytes))return false;
  const size_t budget=maxRowTextureBytes-bytes;
  evictRowTextures(serial,budget);
  return totalRowTextureBytes<=budget;
 }
 RowTexture* acquireRowTexture(const LyricLayout&content,bool needMain,bool needWords,bool needSubtitle){
  if(!target||content.serial==0)return nullptr;
  FLOAT dx=96.f,dy=96.f;target->GetDpi(&dx,&dy);
  const float dpi=dx>0.f?dx:96.f;
  auto& entry=rowTextures[content.serial];
  if(std::abs(entry.dpi-dpi)>.01f){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,entry.bytes());
   entry=RowTexture{};entry.dpi=dpi;
  }
  IDWriteTextLayout* mainPtr=content.main.value.get();
  IDWriteTextLayout* subPtr=content.subtitle.value.get();
  IDWriteTextLayout* firstWordPtr=content.glyphs.empty()?nullptr:content.glyphs.front().layout.value.get();
  auto replaceAtlas=[&](TextAtlas&slot,TextAtlas next){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,slot.bytes);
   slot=std::move(next);
   totalRowTextureBytes+=slot.bytes;
  };
  if(entry.mainKey!=mainPtr){replaceAtlas(entry.main,TextAtlas{});entry.mainKey=mainPtr;}
  if(entry.subKey!=subPtr){replaceAtlas(entry.subtitle,TextAtlas{});entry.subKey=subPtr;}
  if(entry.wordCountKey!=content.glyphs.size()||entry.firstWordKey!=firstWordPtr){
   replaceAtlas(entry.words,TextAtlas{});
   for(const auto&kv:entry.glows)totalRowTextureBytes-=std::min(totalRowTextureBytes,kv.second.bytes);
   entry.glows.clear();
   entry.wordCountKey=content.glyphs.size();entry.firstWordKey=firstWordPtr;
  }
  if(needMain&&!entry.main.ready&&!entry.main.failed&&mainPtr){
   replaceAtlas(entry.main,rasterizeLayouts({&content.main},dpi,content.serial));
  }
  if(needWords&&!entry.words.ready&&!entry.words.failed&&!content.glyphs.empty()){
   std::vector<const Layout*> items;items.reserve(content.glyphs.size());
   for(const auto& g:content.glyphs)items.push_back(&g.layout);
   replaceAtlas(entry.words,rasterizeLayouts(items,dpi,content.serial));
  }
  if(needSubtitle&&!entry.subtitle.ready&&!entry.subtitle.failed&&subPtr){
   replaceAtlas(entry.subtitle,rasterizeLayouts({&content.subtitle},dpi,content.serial));
  }
  entry.lastUsed=++textTick;
  evictRowTextures(content.serial,maxRowTextureBytes);
  return &entry;
 }
 GlowTexture* acquireGlowTexture(const LyricLayout&content,size_t wordIdx,float fontSize){
  if(!target||content.serial==0||wordIdx>=content.glyphs.size())return nullptr;
  FLOAT dx=96.f,dy=96.f;target->GetDpi(&dx,&dy);
  const float dpi=dx>0.f?dx:96.f;
  auto& entry=rowTextures[content.serial];
  if(std::abs(entry.dpi-dpi)>.01f){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,entry.bytes());
   entry=RowTexture{};entry.dpi=dpi;
  }
  IDWriteTextLayout* firstWordPtr=content.glyphs.empty()?nullptr:content.glyphs.front().layout.value.get();
  if(entry.wordCountKey!=content.glyphs.size()||entry.firstWordKey!=firstWordPtr){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,entry.words.bytes);
   entry.words=TextAtlas{};
   for(const auto&kv:entry.glows)totalRowTextureBytes-=std::min(totalRowTextureBytes,kv.second.bytes);
   entry.glows.clear();
   entry.wordCountKey=content.glyphs.size();entry.firstWordKey=firstWordPtr;
  }
  auto& slot=entry.glows[wordIdx];
  if(slot.ready&&std::abs(slot.fontSize-fontSize)>.01f){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,slot.bytes);
   slot=GlowTexture{};
  }
  if(!slot.ready&&!slot.failed){
   totalRowTextureBytes-=std::min(totalRowTextureBytes,slot.bytes);
   slot=rasterizeGlow(content.glyphs[wordIdx].layout,dpi,fontSize,content.serial);
   totalRowTextureBytes+=slot.bytes;
  }
  entry.lastUsed=++textTick;
  evictRowTextures(content.serial,maxRowTextureBytes);
  return &slot;
 }
 void updateGradient(D2D1_COLOR_F a,D2D1_COLOR_F b,float w,float h){
  D2D1_GRADIENT_STOP stops[]={{0,a},{1,b}};Com<ID2D1GradientStopCollection> collection;Com<ID2D1LinearGradientBrush> next;
  check(target->CreateGradientStopCollection(stops,2,collection.put()));check(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0,0),D2D1::Point2F(w,h*.5f)),collection.get(),next.put()));gradient=std::move(next);
 }
 void updateCover(const CoverData&image,UINT targetSidePx=0){
  if(image.pixels.empty()){coverBrush.reset();cover.reset();coverTargetSide=0;coverOpaque=true;return;}
  std::vector<BYTE> scaled;
  const std::vector<BYTE>*sourcePixels=&image.pixels;
  UINT uploadW=image.width,uploadH=image.height;
  const UINT srcSide=std::min(image.width,image.height);
  if(targetSidePx>0&&srcSide>targetSidePx){
   scaled=resampleCoverSquare(image.pixels,image.width,image.height,targetSidePx);
   if(!scaled.empty()){sourcePixels=&scaled;uploadW=uploadH=targetSidePx;}
  }
  coverTargetSide=targetSidePx;
  bool opaque=true;for(size_t i=3;i<sourcePixels->size();i+=4)if((*sourcePixels)[i]<255){opaque=false;break;}
  coverOpaque=opaque;
  if(cover&&cover->GetPixelSize().width==uploadW&&cover->GetPixelSize().height==uploadH){
   check(cover->CopyFromMemory(nullptr,sourcePixels->data(),uploadW*4));
   if(!coverBrush)check(target->CreateBitmapBrush(cover.get(),D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP,D2D1_EXTEND_MODE_CLAMP,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),coverBrush.put()));
   return;
  }
  Com<ID2D1Bitmap> next;check(target->CreateBitmap(D2D1::SizeU(uploadW,uploadH),sourcePixels->data(),uploadW*4,D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),next.put()));
  Com<ID2D1BitmapBrush> nextBrush;check(target->CreateBitmapBrush(next.get(),D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP,D2D1_EXTEND_MODE_CLAMP,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),nextBrush.put()));
  cover=std::move(next);coverBrush=std::move(nextBrush);
 }
 void init(ID2D1RenderTarget*t,D2D1_COLOR_F a,D2D1_COLOR_F b,const CoverData&image,float w,float h,UINT coverSidePx=0){
  clear();target=t;check(t->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),brush.put()));
  updateGradient(a,b,w,h);updateCover(image,coverSidePx);
 }
};
