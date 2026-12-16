// Original MiniLyrics soft-light renderer. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace soft_light {
inline constexpr unsigned outputWidth=192,outputHeight=72;
struct Color {float r=0,g=0,b=0;};
struct Palette {std::array<Color,4> colors{};};

inline Color mix(Color a,Color b,float t){
 return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t};
}

inline float luminance(Color c){return .2126f*c.r+.7152f*c.g+.0722f*c.b;}

struct Lab {float L,a,b;};
inline Color linearColor(Color c);
inline float encodedByte(float light);
inline Lab toLab(Color rgb){
 const auto c=linearColor(rgb);
 const float l=std::cbrt(.41222147f*c.r+.53633254f*c.g+.05144599f*c.b);
 const float m=std::cbrt(.21190350f*c.r+.68069955f*c.g+.10739696f*c.b);
 const float s=std::cbrt(.08830246f*c.r+.28171884f*c.g+.62997870f*c.b);
 return {.21045426f*l+.79361779f*m-.00407205f*s,1.9779985f*l-2.4285922f*m+.4505937f*s,.02590404f*l+.78277177f*m-.80867577f*s};
}
inline Color labToLinear(Lab p){
 const auto [L,a,b]=p;
 auto cube=[](float x){return x*x*x;};
 const float l=cube(L+.39633778f*a+.21580376f*b);
 const float m=cube(L-.10556135f*a-.06385417f*b);
 const float s=cube(L-.08948418f*a-1.29148555f*b);
 return {4.07674166f*l-3.30771159f*m+.23096993f*s,
         -1.268438f*l+2.6097574f*m-.3413194f*s,
         -.00419609f*l-.70341861f*m+1.7076147f*s};
}
inline Color fromLab(Lab p){
 const auto c=labToLinear(p);
 return {encodedByte(c.r)/255,encodedByte(c.g)/255,encodedByte(c.b)/255};
}

inline Color perceptualMix(Color x,Color y,float t){
 if(t<=0)return x;
 if(t>=1)return y;
 const auto p=toLab(x),q=toLab(y);
 return fromLab({p.L+t*(q.L-p.L),p.a+t*(q.a-p.a),p.b+t*(q.b-p.b)});
}

inline float chroma2(Lab p,Lab q={}){
 const float a=p.a-q.a,b=p.b-q.b;
 return a*a+b*b;
}
struct Cluster {Lab tone{};float mass=0;};
inline void accumulate(Cluster&c,Lab p,float w){
 c.tone.L+=p.L*w;c.tone.a+=p.a*w;c.tone.b+=p.b*w;c.mass+=w;
}
inline Lab center(Cluster c){return {c.tone.L/c.mass,c.tone.a/c.mass,c.tone.b/c.mass};}

inline constexpr size_t clusterLimit=8;
inline Palette assignSpots(const std::vector<Cluster>&points,float total,
                            const std::array<Cluster,clusterLimit>&groups,size_t n){
 auto sat=[](Lab c){return std::sqrt(chroma2(c));};
 auto delta=[](Lab p,Lab q){return std::sqrt(chroma2(p,q));};
 auto bound=[](float x){return std::clamp(x,0.f,1.f);};
 // Average chroma controls the merge radius. Preserve low-chroma differences.
 float richness=0;
 for(auto p:points)richness+=sat(p.tone)*p.mass/total;
 float radius=std::clamp(.021f+.32f*richness,.025f,.065f);
 std::array<Cluster,clusterLimit> families{};size_t count=0;
 for(size_t i=0;i<n;++i){
  const auto g=groups[i];if(g.mass<=0)continue;
  size_t k=count;float best=radius;
  for(size_t j=0;j<count;++j){
   const float d=delta(g.tone,center(families[j]));
   if(d<best){k=j;best=d;}
  }
  if(k==count)++count;
  accumulate(families[k],g.tone,g.mass);
 }
 for(size_t i=0;i<count;++i){
  auto&f=families[i];f.tone=center(f);f.mass/=total;
 }
 std::stable_sort(families.begin(),families.begin()+count,[](auto a,auto b){return a.mass>b.mass;});
 const Lab main=families[0].tone;
 // Look for two supported directions in the original bins. A colorful
 // detail can be split across several lightness bins by K-means.
 struct Pick{Lab tone; float support;};
 auto pick=[&](Lab ref,bool other){
  float best=0;Pick result{main,0};
  for(auto p:points){
   if(p.mass<std::min(3.f,total*.003f)||sat(p.tone)<.026f)continue;
   float dist=delta(ref,p.tone);
   if(other&&dist<.052f)continue;
   float support=0;
   for(size_t j=0;j<count;++j){
    auto f=families[j];float d=delta(f.tone,p.tone);
    support+=f.mass/(1+300*d*d);
   }
   float coherence=bound(std::sqrt(p.mass/(total*.003f)));
   float score=std::min(.195f,sat(p.tone))*(.38f+.62f*bound(std::sqrt(support/.34f)))*
     (.32f+.68f*coherence)*(.55f+.45f*bound(dist/.13f));
   if(other){
    const float apart=dist/std::max(.001f,sat(ref)+sat(p.tone));
    score*=apart*apart*std::min(1.f,dist/.12f)*std::sqrt(support);
   }
   if(score>best){best=score;result={p.tone,support};}
  }
  return result;
 };
 auto first=pick(main,false),second=pick(first.tone,true);
 if(second.support==0||delta(first.tone,second.tone)<.60f*(sat(first.tone)+sat(second.tone)))second={main,0};
 if(second.tone.b<first.tone.b)std::swap(first,second);
 auto shade=[&](Lab x,float l,float vibrance){
  float scale=std::min(vibrance,.20f/std::max(.001f,sat(x)));
  return fromLab({l,x.a*scale,x.b*scale});
 };
 float l=std::clamp(.24f+.57f*main.L,.26f,.64f);
 Color base=shade(main,l,1.18f);
 auto tinted=[&](Pick p,float L,float amount){
  float w=amount*(.40f+.60f*bound(std::sqrt(p.support/.25f)));
  return perceptualMix(shade(main,L,1.15f),shade(p.tone,L,1.32f),w);
 };
 const float detail=bound(richness/.015f);
 const Color coolAccent=perceptualMix(base,shade(first.tone,l-.105f,1.14f),.68f*detail);
 const Color warmAccent=tinted(second,std::min(.78f,l+.12f),.98f*detail);
 // Broad spots use the original clusters, before merging by chromaticity.
 const Lab dominant=groups[0].tone;
 Lab secondary=dominant;
 float bestScore=-1;
 // Sub-0.3% details can still contribute to the accents above.
 for(size_t i=1;i<n&&groups[i].mass>=total*.003f;++i){
  const auto&g=groups[i];
  const float L=g.tone.L,mid=4*L*(1-L),dL=L-dominant.L;
  const float separation=std::sqrt(dL*dL+chroma2(g.tone,dominant));
  const float score=g.mass*mid*mid*bound(separation/.12f);
  if(score>bestScore){bestScore=score;secondary=g.tone;}
 }
 return {{{fromLab(dominant),fromLab(secondary),coolAccent,warmAccent}}};
}

inline Palette coverPalette(const std::vector<uint8_t>&pixels,unsigned width,unsigned height){
 const Palette defaults{{{{.25f,.32f,.58f},{.34f,.60f,.76f},{.29f,.23f,.42f},{.58f,.48f,.70f}}}};
 if(!width||!height||uint64_t(width)*height>pixels.size()/4)return defaults;
 // WIC pixels are premultiplied. Sum alpha to weight translucent edges.
 struct Bin {double r=0,g=0,b=0,alpha=0;};
 std::vector<Bin> bins(4096);
 for(size_t i=0;i<size_t(width)*height*4;i+=4){
  const auto*p=pixels.data()+i;
  if(p[3]<64)continue;
  auto key=[&](int k){return p[3]==255?p[k]>>4:std::min(15,p[k]*16/p[3]);};
  auto&bin=bins[key(2)*256+key(1)*16+key(0)];
  bin.r+=p[2];bin.g+=p[1];bin.b+=p[0];bin.alpha+=p[3];
 }
 std::vector<Cluster> points;
 float total=0;
 for(const auto&b:bins)if(b.alpha){
  const float w=float(b.alpha/255.);
  points.push_back({toLab({float(b.r/b.alpha),float(b.g/b.alpha),float(b.b/b.alpha)}),w});
  total+=w;
 }
 if(points.empty())return defaults;

 // Use square-root mass only when seeding, so rare chromatic details
 // can compete with broad areas of similar shades. Stable bin
 // order breaks ties, including when the same cover is decoded again.
 std::array<Cluster,clusterLimit> groups{};
 std::vector<float> residual(points.size(),1.f);
 auto distance=[](Lab x,Lab y){const float d=x.L-y.L;return .20f*d*d+chroma2(x,y);};
 size_t n=0;
 while(n<clusterLimit){
  float best=0;Lab seed{};
  for(size_t i=0;i<points.size();++i){
   const float score=std::sqrt(points[i].mass)*residual[i];
   if(score>best){best=score;seed=points[i].tone;}
  }
  if(best<=0)break;
  groups[n++].tone=seed;
  for(size_t i=0;i<points.size();++i)residual[i]=std::min(residual[i],distance(points[i].tone,seed));
 }
 for(int round=0;round<10;++round){
  std::array<Cluster,clusterLimit> sums{};
  for(auto&p:points){
   size_t nearest=0;float best=distance(p.tone,groups[0].tone);
   for(size_t j=1;j<n;++j){
    const float d=distance(p.tone,groups[j].tone);
    if(d<best){best=d;nearest=j;}
   }
   accumulate(sums[nearest],p.tone,p.mass);
  }
  float movement=0;
  for(size_t j=0;j<n;++j){
   groups[j].mass=sums[j].mass;
   if(!sums[j].mass)continue;
   const Lab next=center(sums[j]);
   movement=std::max(movement,distance(groups[j].tone,next));
   groups[j].tone=next;
  }
  if(movement<1e-8f)break;
 }
 // Consolidate similar chromaticities regardless of shade. Keep strong
 // dominant families together before selecting smaller distinct accents.
 std::stable_sort(groups.begin(),groups.begin()+n,[](auto x,auto y){return x.mass>y.mass;});
 return assignSpots(points,total,groups,n);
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

// Linear RGB scaled by the spot intensity.
struct Spot {Color light;float x,y,xx,xy,yy;};
enum class Motion {Natural,Classic,Auto};
struct Frame {std::array<Spot,4> spots;Color base;float aspect;float width,height,bend,twist;float warp,seconds,exposureK,autoFlow;};
class Renderer {
 struct Path {float y,travelY,rx,ry,angle,power;};
 static constexpr Path paths[]={
  {.37f,.27f,.44f,.64f,-.17f,.53f},
  {.56f,.31f,.40f,.63f,.16f,.63f},
  {.62f,.38f,.33f,.52f,-.07f,.27f},
  {.29f,.33f,.46f,.58f,.09f,.24f}
 };

 static constexpr double spotMs=500.,staggerMs=50.,totalMs=spotMs+3*staggerMs;
 static constexpr float warpPeak=1.35f*.87f;
 Palette previous=coverPalette({},0,0),current=previous;
 float currentK=estimateK(current),previousK=currentK;
 double transitionAt=-totalMs;
 std::array<double,4> delay{};
 float inheritedWarp=0;

 static float falloff(float radius){
  float f=std::max(0.f,1.f-.28f*radius);
  f*=f;return f*f;
 }
 static void addLight(Color&c,const Spot&s,float radius){
  const float f=falloff(radius);
  c.r+=s.light.r*f;c.g+=s.light.g*f;c.b+=s.light.b*f;
 }
 struct Orbit {float x,travel,rate,offset;};
 static constexpr Orbit classicPaths[]={
  {.25f,.24f,.47f,.40f},{.72f,.28f,.59f,1.10f},
  {.48f,.30f,.39f,3.15f},{.66f,.26f,.53f,4.65f}
 };
 static float motionSeconds(double phaseMs){return float(phaseMs/1000.);}
 // Seeded 1D value noise. Time alone determines each sample, including
 // after a pause or skipped frame. Quintic interpolation gives C2 continuity.
 static float noise(float t,unsigned channel){
  const auto value=[channel](uint32_t i){
   uint32_t x=i+(1624u+channel)*0x9e3779b9u;
   x=(x^(x>>16))*0x7feb352du;
   x=(x^(x>>15))*0x846ca68bu;
   return float(x^(x>>16))*(1.f/2147483648.f)-1.f;
  };
  const auto i=uint32_t(t);
  const float u=t-float(i),w=u*u*u*(10.f+u*(6.f*u-15.f));
  const float a=value(i);
  return a+(value(i+1)-a)*w;
 }
 struct Position {float angle,x;};
 static Position position(size_t i,float seconds,Motion motion){
  if(motion==Motion::Natural){
   const float t=seconds*(1.f+.057f*i)+1.73f*i+.41f;
   return {t,.5f+.45f*noise(t*.103f,unsigned(i)*8)};
  }
  const auto&o=classicPaths[i];
  float t=seconds*o.rate+o.offset;
  if(motion==Motion::Classic)return {t,o.x+o.travel*std::cos(t)};
  const float p=o.offset+i*1.38f;
  t+=.57f*std::sin(.165f*seconds+p)+.29f*std::sin(.094f*seconds+2*p);
  return {t,.5f+(.34f+.065f*std::sin(.183f*seconds+p))*std::cos(t)+.065f*std::sin(.23f*seconds+p)};
 }
 static float smooth(double time){
  const float t=float(std::clamp(time/spotMs,0.,1.));
  return t*t*(3.f-2.f*t);
 }
 float warpAt(double elapsed)const{
  const double age=elapsed-transitionAt;
  if(age>=totalMs)return 0;
  if(age<=0)return inheritedWarp;
  const float pulse=float(std::sin(3.141592653589793*age/totalMs));
  return inheritedWarp*(1.f-smooth(age))+warpPeak*pulse*pulse;
 }
 public:
 Palette paletteAt(double elapsed)const{
  if(!coverFading(elapsed))return current;
  Palette result{};
  for(size_t i=0;i<delay.size();++i)
   result.colors[i]=perceptualMix(previous.colors[i],current.colors[i],smooth(elapsed-transitionAt-delay[i]));
  return result;
 }

 bool coverFading(double elapsed)const{return elapsed<transitionAt+totalMs;}
 struct Prepared {Palette palette;float exposure;};
 static Prepared prepareCover(const std::vector<uint8_t>&pixels,unsigned width,unsigned height){
  auto palette=coverPalette(pixels,width,height);
  return {palette,estimateK(palette)};
 }
 void setCover(const std::vector<uint8_t>&pixels,unsigned width,unsigned height,double elapsed,bool immediate,double phase=0,Motion motion=Motion::Natural,bool gradient=false){
  setPrepared(prepareCover(pixels,width,height),elapsed,immediate,phase,motion,gradient);
 }
 void setPrepared(const Prepared&prepared,double elapsed,bool immediate,double phase,Motion motion,bool gradient){
  const auto&next=prepared.palette;
  const float nextK=prepared.exposure;
  if(immediate){
   currentK=nextK;current=next;transitionAt=elapsed-totalMs;inheritedWarp=0;return;
  }
  previousK=exposureAt(elapsed);currentK=nextK;
  previous=paletteAt(elapsed);
  inheritedWarp=warpAt(elapsed);
  current=next;transitionAt=elapsed;
  if(gradient){delay={0,3*staggerMs,0,0};return;}
  // Freeze the order now, even if two spots cross before the fade ends.
  std::array<float,4> x{};
  std::array<size_t,4> order{0,1,2,3};
  for(size_t i:order)x[i]=position(i,motionSeconds(phase),motion).x;
  std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return x[a]<x[b];});
  for(size_t rank=0;rank<order.size();++rank)delay[order[rank]]=rank*staggerMs;
 }

 private:
 static Frame makeFrame(const Palette&palette,float aspect,float seconds,Motion motion,float warp,float k){
  const bool natural=motion==Motion::Natural,flow=motion==Motion::Auto;
  std::array<Spot,4> spots{};
  const Color base=mix({.004f,.004f,.006f},linearColor(palette.colors[0]),.14f);
  for(size_t i=0;i<spots.size();++i){
   const auto&p=paths[i];
   const auto [t,x]=position(i,seconds,motion);
   const float offset=classicPaths[i].offset+i*1.38f;
   const unsigned channel=unsigned(i)*8;
   const float rotation=natural?noise(t*.21f,channel+2):std::sin(t*.73f);
   const float angle=p.angle+(flow?.32f*rotation+.11f*std::cos(.19f*seconds+offset):.24f*rotation);
   const float c=std::cos(angle),s=std::sin(angle);
   const float breath=1.f+(!natural?.14f*std::sin(t*.83f+.6f):.16f*noise(t*.17f,channel+3));
   const float shape=flow?.16f*breath*std::sin(.29f*seconds+2*offset):natural?.08f*noise(t*.145f,channel+4):0.f;
   const float rx=p.rx*aspect*(breath+shape),ry=p.ry*(breath-shape);
   const float a=1.f/(rx*rx),b=1.f/(ry*ry);
   const float power=p.power*(.86f+.14f*(!natural?std::cos(t*.77f):noise(t*.19f,channel+5)));
   const Color color=linearColor(palette.colors[i]);
   spots[i]={{color.r*power,color.g*power,color.b*power},
       x*aspect,p.y+p.travelY*(!natural?std::sin(t*1.21f):noise(t*.235f,channel+1)),
       c*c*a+s*s*b,2.f*c*s*(a-b),s*s*a+c*c*b};
  }
  return {spots,base,aspect,outputWidth,outputHeight,
          .065f*std::sin(seconds*.31f),.045f*std::cos(seconds*.43f),
          warp,seconds,k,flow?1.f:0.f};
 }
 // Match the preview's fixed reference viewport so resizing never changes exposure.
 static float estimateK(const Palette&palette){
  constexpr int frames=36,cols=24,rows=9;
  double sum=0;
  for(int t=0;t<frames;++t){
   const auto f=makeFrame(palette,360.f/130.f,5.f*t,Motion::Natural,0,0);
   for(int x=0;x<cols;++x){
    const float u=(x+.5f)/cols,z=2*u-1,shift=(1-z*z)*(f.bend+3*z*f.twist);
    for(int y=0;y<rows;++y){
     Color c=f.base;
     for(const auto&s:f.spots){
      const float dx=u*f.aspect-s.x,dy=(y+.5f)/rows+shift-s.y;
      addLight(c,s,s.xx*dx*dx+s.xy*dx*dy+s.yy*dy*dy);
     }
     sum+=std::log(luminance(c));
    }
   }
  }
  return std::max(.035f,float(std::exp(sum/(frames*cols*rows))));
 }
 float exposureAt(double elapsed)const{
  if(!coverFading(elapsed))return currentK;
  const float t=smooth((elapsed-transitionAt)*spotMs/totalMs);
  return previousK+(currentK-previousK)*t;
 }
 public:
 Frame frame(float viewWidth,float viewHeight,double elapsed,double phase,Motion motion=Motion::Natural,bool deform=true)const{
  return makeFrame(paletteAt(elapsed),viewWidth/viewHeight,motionSeconds(phase),motion,
                   deform?warpAt(elapsed):0.f,motion==Motion::Classic?0.f:exposureAt(elapsed));
 }
#if defined(__GNUC__) && !defined(__clang__)
 __attribute__((optimize("O3")))
#endif
 void draw(unsigned width,unsigned height,float viewWidth,float viewHeight,double elapsed,double phase,std::vector<uint8_t>&pixels,Motion motion=Motion::Natural,bool deform=true)const{
  const auto data=frame(viewWidth,viewHeight,elapsed,phase,motion,deform);
  const auto&spots=data.spots;
  const auto base=data.base;
  const float aspect=data.aspect;
  // Stable ordered dithering decorrelates 8-bit bands without adding temporal noise.
  static constexpr unsigned dither[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
  pixels.resize(size_t(width)*height*4);
  // Factor the quadratic into column and row terms. A fixed-size tile
  // keeps scratch storage independent of the window size.
  constexpr unsigned tile=192;
  struct Column {float xx,xy;};
  std::array<std::array<Column,tile>,4> columns;
  for(unsigned left=0;left<width;left+=tile){
   const unsigned n=std::min(tile,width-left);
   auto project=[&](const auto&s,auto&out){
    for(unsigned j=0;j<n;++j){
     const float dx=(left+j+.5f)*aspect/width-s.x;
     // Fold vertical distortion into the quadratic once per column.
     const float u=2.f*(left+j+.5f)/width-1.f;
     const float shift=(1.f-u*u)*(data.bend+3.f*u*data.twist);
     out[j]={s.xx*dx*dx+s.xy*dx*shift+s.yy*shift*shift,s.xy*dx+2.f*s.yy*shift};
    }
   };
   if(!data.warp&&!data.autoFlow)for(size_t i=0;i<spots.size();++i)project(spots[i],columns[i]);
   // Separate the two independent waves into row and column terms.
   // Keep the coupled displacements below in their original order.
   struct Wave {float s,c;};
   auto waveAt=[](float angle){return Wave{std::sin(angle),std::cos(angle)};};
   std::array<Wave,tile> horizontal,vertical;
   if(data.autoFlow)for(unsigned j=0;j<n;++j){
    const float u=(left+j+.5f)/width;
    horizontal[j]=waveAt(5.6f*u);
    vertical[j]=waveAt(3*u);
   }
   for(unsigned y=0;y<height;++y){
    const float py=(y+.5f)/height;
    std::array<Color,tile> row;
    std::fill_n(row.begin(),n,base);
    if(data.warp||data.autoFlow){
     const float t=data.seconds,wy=.13f*std::sin(5*py+.58f*t),wave=.14f*std::sin(4.1f*py+.36f*t);
     Wave x{},yWave{};
     if(data.autoFlow){x=waveAt(-2.5f*py-.27f*t);yWave=waveAt(6*py+.29f*t);}
     for(unsigned j=0;j<n;++j){
      const float u=(left+j+.5f)/width,z=2*u-1;
      float px=u*aspect,v=py+(1-z*z)*(data.bend+3*z*data.twist);
      if(data.autoFlow){
       const float dx=wave+.105f*(horizontal[j].s*x.c+horizontal[j].c*x.s);
       const float dy=.12f*std::sin(6.4f*u+2.3f*dx-.32f*t)+.065f*(vertical[j].c*yWave.c-vertical[j].s*yWave.s);
       px+=dx+.087f*std::sin(4*dy+3*py+.22f*t);
       v+=dy;
      }
      if(data.warp){
       const float dx=wy+.07f*std::sin(6*u-3*py-.39f*t);
       const float dy=.095f*std::sin(6.8f*u+3*dx-.51f*t)+.046f*std::cos(8*py+4*u+.33f*t);
       px+=data.warp*(dx+.075f*std::sin(6*dy+3*py+.49f*t));
       v+=data.warp*dy;
      }
      for(size_t i=0;i<spots.size();++i){
       const auto&s=spots[i];
       const float x=px-s.x,y=v-s.y;
       addLight(row[j],s,s.xx*x*x+s.xy*x*y+s.yy*y*y);
      }
     }
    }else for(size_t i=0;i<spots.size();++i){
     const auto&s=spots[i];const float dy=py-s.y,yy=s.yy*dy*dy;
     for(unsigned j=0;j<n;++j){
      const auto&col=columns[i][j];
      const float radius=col.xx+col.xy*dy+yy;
      addLight(row[j],s,radius);
     }
    }
    for(unsigned j=0;j<n;++j){
     const unsigned x=left+j;
     const Color color=row[j];
     const float light=luminance(color),peak=std::max({color.r,color.g,color.b});
     float gain;
     if(motion==Motion::Classic){
      gain=1.f/std::max(1.f,peak);
      if(light>.095f){
       const float excess=light-.095f;
       gain=std::min(gain,(.095f+.060f*excess/(.060f+excess))/light);
      }
     }else gain=std::min(.155f/(light+data.exposureK),1.f/peak);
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
