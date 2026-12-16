// MiniLyrics. GPL-3.0-or-later.
#pragma once
enum class CoverStatus {Ok,Empty,Cancelled,TransientError,PermanentError};
struct CoverGradient {
 D2D1_COLOR_F a=D2D1::ColorF(33/255.f,42/255.f,66/255.f),b=D2D1::ColorF(76/255.f,67/255.f,99/255.f);
};
struct CoverData {uint64_t epoch=0;CoverStatus status=CoverStatus::Empty;UINT width=0,height=0;std::vector<BYTE> pixels;
 CoverGradient gradient;
 std::optional<soft_light::Renderer::Prepared> palette;
 UINT preparedSide=0;
 std::vector<BYTE> scaled;
 bool opaque=true;
 void prepare(UINT side);
};
struct CoverQueue {
 UINT side=0;
 std::mutex mutex;std::condition_variable changed;bool stop=false,pending=false;std::wstring url;uint64_t epoch=0;
 std::unique_ptr<CoverData> ready;
 bool cancelled(uint64_t requestEpoch){std::lock_guard<std::mutex> lock(mutex);return stop||epoch!=requestEpoch;}
};

inline std::wstring neteaseCoverThumbnailUrl(const std::wstring&url){
 if(url.empty())return {};
 URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);
 parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=DWORD(-1);
 if(!WinHttpCrackUrl(url.c_str(),0,0,&parts)||(parts.nScheme!=INTERNET_SCHEME_HTTP&&parts.nScheme!=INTERNET_SCHEME_HTTPS))return {};
 std::wstring host(parts.lpszHostName,parts.dwHostNameLength);
 std::wstring hostLower=host;
 for(auto&ch:hostLower)ch=wchar_t(std::towlower(ch));
 const bool isNeteaseHost=hostLower==L"music.126.net"||(hostLower.size()>14&&hostLower.compare(hostLower.size()-14,14,L".music.126.net")==0);
 if(!isNeteaseHost)return {};
 std::wstring path(parts.lpszUrlPath,parts.dwUrlPathLength);
 if(path.empty())path=L"/";
 std::wstring extra(parts.lpszExtraInfo,parts.dwExtraInfoLength);
 const size_t hashPos=extra.find(L'#');
 if(hashPos!=std::wstring::npos)extra.resize(hashPos);
 std::wstring extraLower=extra;
 for(auto&ch:extraLower)ch=wchar_t(std::towlower(ch));
 const bool hasParam=extraLower.rfind(L"?param=",0)==0||extraLower.find(L"&param=")!=std::wstring::npos;
 if(!hasParam)extra+=(extra.find(L'?')==std::wstring::npos?L"?param=512y512":L"&param=512y512");
 const bool defaultPort=(parts.nScheme==INTERNET_SCHEME_HTTP&&parts.nPort==INTERNET_DEFAULT_HTTP_PORT)||
                        (parts.nScheme==INTERNET_SCHEME_HTTPS&&parts.nPort==INTERNET_DEFAULT_HTTPS_PORT);
 std::wstring out=defaultPort?L"https://":(parts.nScheme==INTERNET_SCHEME_HTTPS?L"https://":L"http://");
 out+=host;
 if(!defaultPort&&parts.nPort>0){out.push_back(L':');out+=std::to_wstring(parts.nPort);}
 out+=path;
 out+=extra;
 return out==url?std::wstring{}:out;
}

inline std::vector<BYTE> resampleCoverSquare(const std::vector<BYTE>&src,UINT srcW,UINT srcH,UINT dstSide){
 if(!srcW||!srcH||!dstSide||src.size()<size_t(srcW)*srcH*4)return {};
 const UINT srcSide=std::min(srcW,srcH);
 const UINT cropX=(srcW-srcSide)/2,cropY=(srcH-srcSide)/2;
 const double ratio=double(srcSide)/double(dstSide);
 const double scale=std::max(1.,ratio);
 const double radius=2.*scale;
 auto mitchell=[](double x){
  x=std::abs(x);
  if(x<1.)return ((7.*x-12.)*x*x+16./3.)/6.;
  if(x<2.)return (((-7./3.*x+12.)*x-20.)*x+32./3.)/6.;
  return 0.;
 };
 struct TapSpan {int lo=0;size_t offset=0,count=0;};
 std::vector<TapSpan> spans(dstSide);
 std::vector<float> weights;
 weights.reserve(size_t(dstSide)*size_t(std::ceil(radius*2.)+4));
 for(UINT d=0;d<dstSide;++d){
  const double center=(double(d)+.5)*ratio-.5;
  const int lo=std::max(0,int(std::floor(center-radius)));
  const int hi=std::min(int(srcSide)-1,int(std::ceil(center+radius)));
  const size_t offset=weights.size();
  double sum=0.;
  for(int k=lo;k<=hi;++k){
   const float w=float(mitchell((double(k)-center)/scale));
   weights.push_back(w);
   sum+=w;
  }
  if(std::abs(sum)<1e-6){
   weights.resize(offset);
   const int fallback=std::max(0,std::min(int(srcSide)-1,int(std::lround(center))));
   weights.push_back(1.f);
   spans[d]={fallback,offset,1};
  }else{
   const float invSum=float(1./sum);
   for(size_t i=offset;i<weights.size();++i)weights[i]*=invSum;
   spans[d]={lo,offset,weights.size()-offset};
  }
 }
 std::vector<float> tmp(size_t(srcSide)*dstSide*4,0.f);
 for(UINT sy=0;sy<srcSide;++sy){
  const size_t srcRow=(size_t(cropY+sy)*srcW+cropX)*4;
  const size_t dstRow=size_t(sy)*dstSide*4;
  for(UINT dx=0;dx<dstSide;++dx){
   const auto&sp=spans[dx];
   float b=0.f,g=0.f,r=0.f,a=0.f;
   for(size_t i=0;i<sp.count;++i){
    const float w=weights[sp.offset+i];
    const size_t idx=srcRow+size_t(sp.lo+int(i))*4;
    b+=src[idx]*w;g+=src[idx+1]*w;r+=src[idx+2]*w;a+=src[idx+3]*w;
   }
   const size_t outIdx=dstRow+size_t(dx)*4;
   tmp[outIdx]=b;tmp[outIdx+1]=g;tmp[outIdx+2]=r;tmp[outIdx+3]=a;
  }
 }
 std::vector<BYTE> out(size_t(dstSide)*dstSide*4,0);
 for(UINT dy=0;dy<dstSide;++dy){
  const auto&sp=spans[dy];
  const size_t outRow=size_t(dy)*dstSide*4;
  for(UINT dx=0;dx<dstSide;++dx){
   float b=0.f,g=0.f,r=0.f,a=0.f;
   for(size_t i=0;i<sp.count;++i){
    const float w=weights[sp.offset+i];
    const size_t idx=(size_t(sp.lo+int(i))*dstSide+dx)*4;
    b+=tmp[idx]*w;g+=tmp[idx+1]*w;r+=tmp[idx+2]*w;a+=tmp[idx+3]*w;
   }
   const int alpha=int(std::lround(clamp(a,0.,255.)));
   const size_t outIdx=outRow+size_t(dx)*4;
   out[outIdx]=BYTE(std::lround(clamp(b,0.,double(alpha))));
   out[outIdx+1]=BYTE(std::lround(clamp(g,0.,double(alpha))));
   out[outIdx+2]=BYTE(std::lround(clamp(r,0.,double(alpha))));
   out[outIdx+3]=BYTE(alpha);
  }
 }
 return out;
}

inline bool coverIsOpaque(const std::vector<BYTE>&pixels){
 for(size_t i=3;i<pixels.size();i+=4)if(pixels[i]<255)return false;
 return true;
}
inline void CoverData::prepare(UINT side){
 palette=soft_light::Renderer::prepareCover(pixels,width,height);
 gradient={};
 scaled.clear();
 if(!pixels.empty()){
  uint64_t r=0,g=0,b=0;
  for(size_t i=0;i<pixels.size();i+=4){b+=pixels[i];g+=pixels[i+1];r+=pixels[i+2];}
  const float count=float(pixels.size()/4);
  gradient.a=D2D1::ColorF((r/count*.3f+15)/255,(g/count*.3f+15)/255,(b/count*.3f+22)/255);
  gradient.b=D2D1::ColorF(std::min(100/255.f,gradient.a.r+24/255.f),std::min(100/255.f,gradient.a.g+17/255.f),std::min(120/255.f,gradient.a.b+30/255.f));
  if(side&&std::min(width,height)>side)scaled=resampleCoverSquare(pixels,width,height,side);
 }
 opaque=coverIsOpaque(scaled.empty()?pixels:scaled);
 preparedSide=side;
}

struct CoverDownloader {
 HINTERNET session=nullptr;Com<IWICImagingFactory> factory;bool comInit=false;
 CoverDownloader(){
  HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);comInit=SUCCEEDED(hr);
  session=WinHttpOpen(L"MiniLyrics/0.8",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
  if(session)WinHttpSetTimeouts(session,2000,2000,3000,3000);
 }
 ~CoverDownloader(){factory.reset();if(session)WinHttpCloseHandle(session);if(comInit)CoUninitialize();}
 std::unique_ptr<CoverData> fetch(const std::wstring&url,uint64_t epoch,CoverQueue*queue=nullptr){
  if(url.empty()){auto out=std::make_unique<CoverData>();out->epoch=epoch;out->status=CoverStatus::Empty;return out;}
  std::wstring thumb=neteaseCoverThumbnailUrl(url);
  if(!thumb.empty()){
   auto primary=fetchOnce(thumb,epoch,queue);
   if(primary->status!=CoverStatus::PermanentError)return primary;
  }
  return fetchOnce(url,epoch,queue);
 }
private:
 std::unique_ptr<CoverData> fetchOnce(const std::wstring&url,uint64_t epoch,CoverQueue*queue){
  auto out=std::make_unique<CoverData>();out->epoch=epoch;
  auto cancelled=[&]{return queue&&queue->cancelled(epoch);};
  if(url.empty()){out->status=CoverStatus::Empty;return out;}
  if(cancelled()){out->status=CoverStatus::Cancelled;return out;}
  if(!session){out->status=CoverStatus::PermanentError;return out;}
  URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=DWORD(-1);
  if(!WinHttpCrackUrl(url.c_str(),0,0,&parts)||(parts.nScheme!=INTERNET_SCHEME_HTTP&&parts.nScheme!=INTERNET_SCHEME_HTTPS)){out->status=CoverStatus::PermanentError;return out;}
  std::wstring host(parts.lpszHostName,parts.dwHostNameLength),path(parts.lpszUrlPath,parts.dwUrlPathLength);
  if(parts.dwExtraInfoLength)path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);if(path.empty())path=L"/";
  std::vector<BYTE> bytes;
  {
   using HttpHandle=std::unique_ptr<void,decltype(&WinHttpCloseHandle)>;
   HttpHandle connection(WinHttpConnect(session,host.c_str(),parts.nPort,0),WinHttpCloseHandle);
   if(!connection||cancelled()){out->status=cancelled()?CoverStatus::Cancelled:CoverStatus::TransientError;return out;}
   HttpHandle request(WinHttpOpenRequest(connection.get(),L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,
    WINHTTP_DEFAULT_ACCEPT_TYPES,parts.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0),WinHttpCloseHandle);
   if(!request||cancelled()||!WinHttpSendRequest(request.get(),WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)){out->status=cancelled()?CoverStatus::Cancelled:CoverStatus::TransientError;return out;}
   if(cancelled()||!WinHttpReceiveResponse(request.get(),nullptr)){out->status=cancelled()?CoverStatus::Cancelled:CoverStatus::TransientError;return out;}
   DWORD status=0,size=sizeof(status);
   if(cancelled()||!WinHttpQueryHeaders(request.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr)){out->status=cancelled()?CoverStatus::Cancelled:CoverStatus::TransientError;return out;}
   if(status!=200){out->status=(status==408||status==429||(status>=500&&status<600))?CoverStatus::TransientError:CoverStatus::PermanentError;return out;}
   BYTE buffer[8192];
   for(;;){
    DWORD count=0;
    if(cancelled()){out->status=CoverStatus::Cancelled;return out;}
    if(!WinHttpReadData(request.get(),buffer,sizeof(buffer),&count)){out->status=cancelled()?CoverStatus::Cancelled:CoverStatus::TransientError;return out;}
    if(bytes.size()+count>8*1024*1024){out->status=CoverStatus::PermanentError;return out;}
    if(!count)break;
    bytes.insert(bytes.end(),buffer,buffer+count);
   }
  }
  if(cancelled()){out->status=CoverStatus::Cancelled;return out;}
  return decode(bytes,epoch);
 }
 public:
 // Split the WIC decode from transport so offline checks use the same path.
 std::unique_ptr<CoverData> decode(std::vector<BYTE>&bytes,uint64_t epoch){
  auto out=std::make_unique<CoverData>();out->epoch=epoch;
  if(bytes.empty()||bytes.size()>8*1024*1024){out->status=CoverStatus::PermanentError;return out;}
  try{
   if(!factory)check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.put())));
   Com<IWICStream> stream;check(factory->CreateStream(stream.put()));check(stream->InitializeFromMemory(bytes.data(),DWORD(bytes.size())));
   Com<IWICBitmapDecoder> decoder;check(factory->CreateDecoderFromStream(stream.get(),nullptr,WICDecodeMetadataCacheOnLoad,decoder.put()));
   Com<IWICBitmapFrameDecode> frame;check(decoder->GetFrame(0,frame.put()));UINT w=0,h=0;check(frame->GetSize(&w,&h));if(!w||!h||w>8192||h>8192||uint64_t(w)*h>32*1024*1024)throw std::runtime_error("cover dimensions");
   // Keep enough detail for the 160-DIP cover at up to 300% display scaling.
   // Palette extraction uses the decoded pixels before display scaling.
   double scale=std::min(1.,512./std::max(w,h));out->width=std::max(1u,UINT(w*scale));out->height=std::max(1u,UINT(h*scale));
   Com<IWICBitmapScaler> scaler;check(factory->CreateBitmapScaler(scaler.put()));check(scaler->Initialize(frame.get(),out->width,out->height,WICBitmapInterpolationModeFant));
   Com<IWICFormatConverter> converter;check(factory->CreateFormatConverter(converter.put()));check(converter->Initialize(scaler.get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
   out->pixels.resize(size_t(out->width)*out->height*4);check(converter->CopyPixels(nullptr,out->width*4,UINT(out->pixels.size()),out->pixels.data()));
   out->status=CoverStatus::Ok;
  }catch(...){out->width=out->height=0;out->pixels.clear();out->status=CoverStatus::PermanentError;}
  return out;
 }
};

inline std::unique_ptr<CoverData> downloadCover(const std::wstring&url,uint64_t epoch){CoverDownloader downloader;return downloader.fetch(url,epoch);}
