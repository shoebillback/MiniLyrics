// Two decode cases through the production HTTP/WIC path, without a player.
#include "../native/Host.cpp"
#include <iostream>
static void require(bool value,const char*message){if(!value)throw std::runtime_error(message);}
int main(int argc,char**argv){try{
 require(argc>=3,"expected fixture URL and results directory");
 auto large=downloadCover(widen(std::string(argv[1])+"/large.bmp"),1);
 if(large->pixels.empty())throw std::runtime_error("production large cover decode returned empty; Win32 error "+std::to_string(GetLastError()));
 require(large->status==CoverStatus::Ok&&large->width==512&&large->height==512&&large->pixels.size()==512*512*4,"large artwork retains a 512px cover through production decoding");
 auto small=downloadCover(widen(std::string(argv[1])+"/small.bmp"),2);
 require(small->status==CoverStatus::Ok&&small->width==64&&small->height==64&&small->pixels.size()==64*64*4,"small artwork keeps its native dimensions");
 const auto dir=std::filesystem::path(argv[2]);
 const auto marker=dir/"slow-cover-started";
 const auto base=widen(argv[1]);
 CoverQueue queue;queue.epoch=3;
 std::unique_ptr<CoverData> stale,latest;
 std::thread worker([&]{
  CoverDownloader downloader;
  stale=downloader.fetch(base+L"/slow.bmp",3,&queue);
  latest=downloader.fetch(base+L"/small.bmp",4,&queue);
 });
 auto start=nowMs();
 while(!std::filesystem::exists(marker)&&nowMs()-start<2500)std::this_thread::sleep_for(std::chrono::milliseconds(10));
 {std::lock_guard<std::mutex> lock(queue.mutex);queue.epoch=4;}
 worker.join();
 require(std::filesystem::exists(marker),"the superseded cover request reached the loopback server");
 require(stale&&stale->status==CoverStatus::Cancelled&&stale->pixels.empty()&&stale->epoch==3,"superseded response is discarded");
 require(latest&&latest->status==CoverStatus::Ok&&latest->width==64&&latest->epoch==4,"worker can decode the next cover after cancelling the old request");
 require(downloadCover(L"",5)->status==CoverStatus::Empty,"empty URL returns Empty status");
 require(downloadCover(L"ftp://example.com/bad.png",6)->status==CoverStatus::PermanentError,"non-HTTP URL is a permanent failure");
 require(downloadCover(base+L"/missing.bmp",7)->status==CoverStatus::PermanentError,"HTTP 404 is a permanent failure");
 require(downloadCover(base+L"/corrupt.bmp",8)->status==CoverStatus::PermanentError,"corrupt image payload is a permanent failure");
 require(downloadCover(base+L"/transient.bmp",9)->status==CoverStatus::TransientError,"HTTP 503 is a transient failure");
 require(neteaseCoverThumbnailUrl(L"http://p2.music.126.net/GZzxFWRPjHzt2o_3aUddzg==/109951173017722451.jpg")==L"https://p2.music.126.net/GZzxFWRPjHzt2o_3aUddzg==/109951173017722451.jpg?param=512y512","NetEase cover URL upgrades to https and appends param=512y512");
 require(neteaseCoverThumbnailUrl(L"https://p1.music.126.net/abc.jpg?imageView=1")==L"https://p1.music.126.net/abc.jpg?imageView=1&param=512y512","NetEase cover URL with existing query appends &param=512y512");
 require(neteaseCoverThumbnailUrl(L"https://p1.music.126.net/abc.jpg?param=300y300").empty(),"NetEase HTTPS cover URL that already specifies param is unchanged");
 require(neteaseCoverThumbnailUrl(L"http://p1.music.126.net/abc.jpg?param=300y300")==L"https://p1.music.126.net/abc.jpg?param=300y300","NetEase HTTP cover URL with existing param upgrades scheme without duplicating param");
 require(neteaseCoverThumbnailUrl(L"http://127.0.0.1:8080/large.bmp").empty()&&neteaseCoverThumbnailUrl(L"https://example.com/a.jpg").empty(),"non-NetEase cover URLs are left untouched");
 {
  std::vector<BYTE> solid(512u*512u*4u);
  for(size_t i=0;i<solid.size();i+=4){solid[i]=40;solid[i+1]=120;solid[i+2]=180;solid[i+3]=220;}
  auto solidOut=resampleCoverSquare(solid,512,512,96);
  require(solidOut.size()==96u*96u*4u,"resampled solid cover has exact 96x96 premultiplied BGRA size");
  require(solidOut[0]==40&&solidOut[1]==120&&solidOut[2]==180&&solidOut[3]==220,"resampled solid cover preserves premultiplied color");
  std::vector<BYTE> rect(512u*256u*4u,0);
  for(UINT y=0;y<256;++y)for(UINT x=0;x<512;++x){
   size_t idx=(size_t(y)*512u+x)*4u;
   const bool center=(x>=128&&x<384);
   rect[idx]=center?10:240;rect[idx+1]=center?200:20;rect[idx+2]=center?30:240;rect[idx+3]=255;
  }
  auto rectOut=resampleCoverSquare(rect,512,256,96);
  require(rectOut.size()==96u*96u*4u,"non-square artwork resamples cleanly to 96x96");
  const size_t mid=(48u*96u+48u)*4u;
  require(rectOut[mid]<30&&rectOut[mid+1]>180&&rectOut[mid+2]<40,"non-square resample center-crops to central square");
  std::vector<BYTE> diag(512u*512u*4u,255);
  for(UINT y=0;y<512;++y)for(UINT x=0;x<512;++x){
   if(std::abs(int(x)-int(y))<=1){
    size_t idx=(size_t(y)*512u+x)*4u;
    diag[idx]=0;diag[idx+1]=0;diag[idx+2]=0;diag[idx+3]=255;
   }
  }
  auto diagOut=resampleCoverSquare(diag,512,512,96);
  require(diagOut.size()==96u*96u*4u,"diagonal test artwork resamples to 96x96");
  for(UINT d=1;d<95;++d){
   size_t idx=(size_t(d)*96u+d)*4u;
   require(diagOut[idx]<=diagOut[idx+3]&&diagOut[idx+1]<=diagOut[idx+3]&&diagOut[idx+2]<=diagOut[idx+3],"premultiplied channel invariant holds");
   require(diagOut[idx+1]<210,"diagonal line stays continuous after 512->96 Mitchell downsampling");
  }
  size_t bgIdx=(10u*96u+80u)*4u;
  require(diagOut[bgIdx]>=250&&diagOut[bgIdx+1]>=250&&diagOut[bgIdx+2]>=250,"flat background remains clean white");
 }
 FluidBackground background;background.setCover(large->pixels,large->width,large->height,0,true);BackgroundSettings settings;settings.mode=1;
 background.prepare(settings,0,0);require(background.gpuReady(),background.gpuError.c_str());
 require(background.pixels.size()==192*72*4,"higher resolution cover keeps the existing background output size");
 std::ofstream report(std::filesystem::path(argv[2])/"cover-resolution-results.json");
 report<<"{\"largeDecoded\":[512,512],\"smallDecoded\":[64,64],\"backgroundOutput\":[192,72],\"gpuReady\":true}";
 std::cout<<"PASS: cover decoding, superseded HTTP request and independent GPU background size\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
