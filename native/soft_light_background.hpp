// Original MiniLyrics soft-light renderer. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace soft_light {
struct Color {float r=0,g=0,b=0;};
using Palette=std::array<Color,4>;

inline Color mix(Color a,Color b,float t){
 return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t};
}

inline float luminance(Color c){return .2126f*c.r+.7152f*c.g+.0722f*c.b;}

inline float colorDistance(Color a,Color b){
 const float r=a.r-b.r,g=a.g-b.g,blue=a.b-b.b;
 const float light=luminance({r,g,blue});
 const float warm=r-g,cool=blue-(r+g)*.5f;
 return light*light+.5f*(warm*warm+cool*cool);
}

inline float chroma(Color c){return std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b});}

inline Color hueDirection(Color c,float span){
 const float low=std::min({c.r,c.g,c.b});
 return {(c.r-low)/span,(c.g-low)/span,(c.b-low)/span};
}

inline constexpr unsigned hueSectors=24;
inline unsigned hueSector(Color c,float span){
 float hue;
 if(c.r>=c.g&&c.r>=c.b)hue=(c.g-c.b)/span;
 else if(c.g>=c.b)hue=2.f+(c.b-c.r)/span;
 else hue=4.f+(c.r-c.g)/span;
 if(hue<0)hue+=6.f;
 return std::min(hueSectors-1,unsigned(hue*(hueSectors/6.f)));
}

inline Palette coverPalette(const std::vector<uint8_t>&pixels,unsigned width,unsigned height){
 const Palette defaults{{{.25f,.32f,.58f},{.34f,.60f,.76f},{.29f,.23f,.42f},{.58f,.48f,.70f}}};
 if(!width||!height||uint64_t(width)*height>pixels.size()/4)return defaults;
 struct Bin {Color color;unsigned count=0,neighbors=0;int hue=-1;};
 constexpr unsigned grid=8;
 std::array<Bin,grid*grid> regions{};
 std::vector<Bin> bins(4096);
 const auto key=[](const uint8_t*p){
  // WIC supplies premultiplied BGRA. Skip transparent pixels and quantize the unassociated color.
  if(p[3]<64)return -1;
  const auto channel=[&](int index){return std::min(15,int(p[index])*16/p[3]);};
  return channel(2)*256+channel(1)*16+channel(0);
 };
 std::vector<int> above(width,-1);
 std::vector<unsigned> regionColumn(width);
 for(unsigned x=0;x<width;++x)regionColumn[x]=x*grid/width;
 for(unsigned y=0;y<height;++y){
  auto*regionRow=regions.data()+(y*grid/height)*grid;
  int left=-1;
  for(unsigned x=0;x<width;++x){
   const auto*p=pixels.data()+(size_t(y)*width+x)*4;
   const int index=key(p);
   if(index>=0){
    auto&bin=bins[index];
    const float inverseAlpha=1.f/p[3];
    const Color color{p[2]*inverseAlpha,p[1]*inverseAlpha,p[0]*inverseAlpha};
    auto&region=regionRow[regionColumn[x]];
    region.color.r+=color.r;region.color.g+=color.g;region.color.b+=color.b;++region.count;
    bin.color.r+=color.r;bin.color.g+=color.g;bin.color.b+=color.b;
    ++bin.count;
    bin.neighbors+=(left==index)+(above[x]==index);
   }
   above[x]=left=index;
  }
 }
 const auto average=[](const Bin&bin){
  const float inverseCount=1.f/bin.count;
  return Color{bin.color.r*inverseCount,bin.color.g*inverseCount,bin.color.b*inverseCount};
 };
 // Broad regions supply the main, dark and light tones. Bright or dark outliers
 // are kept out of the base, even when many individual pixels share their exact color.
 std::array<Color,grid*grid> tones{};
 size_t count=0;
 unsigned visiblePixels=0;
 for(const auto&region:regions)if(region.count){
  tones[count++]=average(region);
  visiblePixels+=region.count;
 }
 if(!count)return defaults;
 std::sort(tones.begin(),tones.begin()+count,[](Color a,Color b){return luminance(a)<luminance(b);});
 const Color primary=mix(tones[(count-1)*2/5],tones[(count-1)*3/5],.5f);
 const Color shadow=mix(primary,tones[(count-1)/5],.85f);
 const Color highlight=mix(primary,tones[(count-1)*4/5],.85f);

 // Estimate a hue family's coverage across shade variations before ranking the
 // individual color bins. An isolated detail gets much less influence than a broad region.
 std::array<unsigned,hueSectors> hueCoverage{};
 for(auto&bin:bins)if(bin.count){
  bin.color=average(bin);
  const float span=chroma(bin.color);
  if(span<=.08f)continue;
  bin.hue=int(hueSector(bin.color,span));
  hueCoverage[bin.hue]+=bin.count;
 }

 Color accent=highlight;
 float bestScore=0.f;
 const float primaryChroma=chroma(primary);
 const Color primaryHue=primaryChroma>0.f?hueDirection(primary,primaryChroma):Color{};
 const float primaryHueWeight=std::clamp((primaryChroma-.04f)/.14f,0.f,1.f);
 for(const auto&bin:bins){
  if(bin.hue<0||(!bin.neighbors&&bin.count<8))continue;
  const Color candidate=bin.color;
  const float span=chroma(candidate);
  const float distance=std::min(1.f,colorDistance(primaryHue,hueDirection(candidate,span)));
  const float distinct=1.f-primaryHueWeight*(1.f-distance);
  const float strength=std::clamp((span-.08f)/.36f,0.f,1.f)*distinct;
  const unsigned hue=unsigned(bin.hue);
  const float support=hueCoverage[hue]+.5f*(hueCoverage[(hue+hueSectors-1)%hueSectors]+hueCoverage[(hue+1)%hueSectors]);
  const float t=std::min(1.f,support/(visiblePixels*.10f));
  const float influence=.20f+.64f*t*t*(3.f-2.f*t);
  const float score=strength*influence;
  if(score>bestScore){bestScore=score;accent=mix(highlight,candidate,score);}
 }
 return {primary,highlight,shadow,accent};
}

inline Color linearColor(Color c){
 const auto decode=[](float x){return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);};
 return {decode(c.r),decode(c.g),decode(c.b)};
}

inline float encodedByte(float light){
 static const auto table=[]{
  std::array<float,2049> curve{};
  for(size_t i=0;i<curve.size();++i){
   const float value=float(i)/(curve.size()-1);
   curve[i]=255.f*(value<=.0031308f?12.92f*value:1.055f*std::pow(value,1.f/2.4f)-.055f);
  }
  return curve;
 }();
 const float index=std::clamp(light,0.f,1.f)*(table.size()-1);
 const auto low=std::min(int(index),int(table.size()-2));
 return table[low]+(table[low+1]-table[low])*(index-low);
}

class Renderer {
 static constexpr double coverFadeMs=500.;
 Palette previous=coverPalette({},0,0),current=previous;
 double transitionAt=-coverFadeMs;

 Palette paletteAt(double elapsed)const{
  const float t=float(std::clamp((elapsed-transitionAt)/coverFadeMs,0.,1.));
  const float blend=t*t*(3.f-2.f*t);
  Palette result{};
  for(size_t i=0;i<result.size();++i)result[i]=mix(previous[i],current[i],blend);
  return result;
 }

 public:
 bool coverFading(double elapsed)const{return elapsed<transitionAt+coverFadeMs;}

 void setCover(const std::vector<uint8_t>&pixels,unsigned width,unsigned height,double elapsed,bool immediate){
  previous=paletteAt(elapsed);
  current=coverPalette(pixels,width,height);
  transitionAt=immediate?elapsed-coverFadeMs:elapsed;
  if(immediate)previous=current;
 }

 // Optimize only this hot loop for throughput. Keep IEEE ordering for dithering.
#if defined(__GNUC__) && !defined(__clang__)
 __attribute__((optimize("O3")))
#endif
 void draw(unsigned width,unsigned height,float viewWidth,float viewHeight,double elapsed,double phase,std::vector<uint8_t>&pixels)const{
  struct Path {float x,y,travelX,travelY,rx,ry,rate,angle,power,offset;};
  static constexpr Path paths[]={
   {.25f,.37f,.24f,.27f,.44f,.64f,.47f,-.17f,.53f,.40f},
   {.72f,.56f,.28f,.31f,.40f,.63f,.59f,.16f,.63f,1.10f},
   {.48f,.62f,.30f,.38f,.33f,.52f,.39f,-.07f,.27f,3.15f},
   {.66f,.29f,.26f,.33f,.46f,.58f,.53f,.09f,.24f,4.65f}
  };
  struct Spot {Color light;float x,y,xx,xy,yy;};
  std::array<Spot,4> spots{};
  const auto palette=paletteAt(elapsed);
  const float aspect=viewWidth/viewHeight;
  for(size_t i=0;i<spots.size();++i){
   const auto&p=paths[i];
   const float t=float(phase/1000.)*p.rate+p.offset;
   const float angle=p.angle+.24f*std::sin(t*.73f);
   const float c=std::cos(angle),s=std::sin(angle);
   const float breath=1.f+.14f*std::sin(t*.83f+.6f);
   const float rx=p.rx*aspect*breath,ry=p.ry*breath;
   const float a=1.f/(rx*rx),b=1.f/(ry*ry);
   const float power=p.power*(.86f+.14f*std::cos(t*.77f));
   const auto color=linearColor(palette[i]);
   spots[i]={{color.r*power,color.g*power,color.b*power},
       (p.x+p.travelX*std::cos(t))*aspect,p.y+p.travelY*std::sin(t*1.21f),
       c*c*a+s*s*b,2.f*c*s*(a-b),s*s*a+c*c*b};
  }
  // Stable ordered dithering decorrelates 8-bit bands without adding temporal noise.
  static constexpr unsigned dither[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
  const auto base=mix({.004f,.004f,.006f},linearColor(palette[0]),.14f);
  pixels.resize(size_t(width)*height*4);
  // Factor the quadratic into column and row terms. A fixed-size tile
  // keeps scratch storage independent of the window size.
  constexpr unsigned tile=192;
  struct Column {float xx,xy;};
  std::array<std::array<Column,tile>,4> columns;
  for(unsigned left=0;left<width;left+=tile){
   const unsigned n=std::min(tile,width-left);
   for(size_t i=0;i<spots.size();++i){
    const auto&s=spots[i];
    for(unsigned j=0;j<n;++j){
     const float dx=(left+j+.5f)*aspect/width-s.x;
     columns[i][j]={s.xx*dx*dx,s.xy*dx};
    }
   }
   for(unsigned y=0;y<height;++y){
    const float py=(y+.5f)/height;
    std::array<Color,tile> row;
    std::fill_n(row.begin(),n,base);
    for(size_t i=0;i<spots.size();++i){
     const auto&s=spots[i];const float dy=py-s.y,yy=s.yy*dy*dy;
     for(unsigned j=0;j<n;++j){
      const auto&col=columns[i][j];
      const float radius=col.xx+col.xy*dy+yy;
      float falloff=std::max(0.f,1.f-.28f*radius);
      falloff*=falloff;falloff*=falloff;
      row[j].r+=s.light.r*falloff;
      row[j].g+=s.light.g*falloff;
      row[j].b+=s.light.b*falloff;
     }
    }
    for(unsigned j=0;j<n;++j){
     const unsigned x=left+j;
     const Color color=row[j];
     // Protect white text using relative luminance, while preserving saturated colors.
     const float peak=std::max({color.r,color.g,color.b});
     const float light=luminance(color);
     float gain=1.f/std::max(1.f,peak);
     if(light>.095f){
      const float excess=light-.095f;
      gain=std::min(gain,(.095f+.060f*excess/(.060f+excess))/light);
     }
     const float noise=(dither[y%4][x%4]+.5f)/16.f;
     auto*out=pixels.data()+(size_t(y)*width+x)*4;
     out[0]=uint8_t(encodedByte(color.b*gain)+noise);
     out[1]=uint8_t(encodedByte(color.g*gain)+noise);
     out[2]=uint8_t(encodedByte(color.r*gain)+noise);
     out[3]=255;
    }
   }
  }
 }
};
}
