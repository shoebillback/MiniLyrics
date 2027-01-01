// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline void App::text(Graphics&g,const Layout&l,float x,float y,D2D1_COLOR_F color,float alpha){if(!l.value)return;g.brush->SetColor(color);g.brush->SetOpacity(alpha);g.target->DrawTextLayout(D2D1::Point2F(x,y),l.value.get(),g.brush.get(),D2D1_DRAW_TEXT_OPTIONS_NONE);g.brush->SetOpacity(1);}

inline float App::rowWidth(const LyricGroup&g)const{return g.content->glyphs.empty()?g.content->main.width:g.content->glyphs.back().x+g.content->glyphs.back().layout.width;}

inline bool App::canScroll(int id)const{return !staticPreview()&&browseIndex<0&&id<=index;}

inline float App::timedHorizontalPhase(const LyricGroup&g,double time,int id)const{
  if(!canScroll(id))return 0;
  const HorizontalScroll scroll(g.content->model);
  return float(clamp((time-scroll.begin)/scroll.duration,0,1));
 }

inline float App::horizontalPhaseAtZoom(const LyricGroup&g,double time,int id,float zoom)const{
  if(g.content->glyphs.empty())return timedHorizontalPhase(g,time,id);
  if(!canScroll(id))return 0;
  float available=std::max(1.f,width-textX-12),overflow=rowWidth(g)*zoom-available;
  if(overflow<=0)return 0;
  const auto&last=g.content->glyphs.back();if(time>=last.time+last.duration)return 1;
  // Track the sung position in measured text space. Gaps hold this cursor;
  // seeking is stateless, and contiguous word boundaries stay continuous.
  float cursor=0;
  for(const auto&w:g.content->glyphs)if(time>=w.time)cursor=std::max(cursor,w.x+w.layout.width*float(unit((time-w.time)/w.duration)));
  return float(clamp((cursor*zoom-available*.5f)/overflow,0,1));
 }

inline float App::horizontalPhase(const LyricGroup&g,double time,int id)const{return horizontalPhaseAtZoom(g,time,id,g.zoom.value(motionNow()));}

inline void App::drawInterludeAt(Graphics&g,const InterludeAnimation&animation,float x,float y,double time,double start,double duration,double now,float opacity){
  const float exitAlpha=animation.exitAlpha(time,start,duration),exitScale=animation.exitScale(time,start,duration);
  float alpha=opacity*animation.opacity.value(now)*exitAlpha;if(alpha<=0)return;
  float breath=animation.scale(now)*exitScale,diameter=currentFontSize*.7f,gap=currentFontSize*.5f;
  g.brush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
  for(int i=0;i<3;i++){auto dot=animation.dot(time,start,duration,i,now);float radius=diameter*.5f*dot.scale*breath;g.brush->SetOpacity(alpha*dot.alpha);g.target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x+(diameter*.5f+i*(diameter+gap))*breath,y+mainRowHeight*.5f),radius,radius),g.brush.get());}
  g.brush->SetOpacity(1);
 }

inline bool App::hasVocalChar(const std::wstring&text){
  if(text.empty())return false;
  std::vector<WORD> types(text.size(),0);
  if(!GetStringTypeW(CT_CTYPE1,text.data(),int(text.size()),types.data()))return false;
  for(WORD t:types)if(t&(C1_ALPHA|C1_DIGIT))return true;
  return false;
 }

inline void App::rebuildNextVocalTimes(){
   nextVocalTimes.resize(lines.size());
   double next=-1.;
   for(size_t i=lines.size();i>0;){
    --i;
    nextVocalTimes[i]=next;
    if(!isInterlude(lines[i])&&hasVocalChar(lines[i].text))next=lines[i].time;
   }
  }
inline double App::longNoteTailGap(int lineId,const Glyph&word)const{
   if(!word.lineTail||lineId<0||size_t(lineId)>=nextVocalTimes.size()||nextVocalTimes[lineId]<0.)return 0.;
   const double gap=nextVocalTimes[lineId]-(word.time+word.duration);
   return (gap>0.&&gap<LongNoteTailMaxGap)?gap:0.;
  }

inline float App::wordEmphasisScale(const LyricGroup&row,size_t wordIdx,double time,double now)const{
  if(row.active){
   const auto&w=row.content->glyphs[wordIdx];
   const double elapsed=time-w.time;
   if(w.maxEmphasisScale<=1.f||(!w.emphasize&&!w.longNote)||w.duration<LongNoteFullDuration||elapsed<=0.||elapsed>=w.duration)return 1.f;
    return std::min(w.maxEmphasisScale,emphasisScale(elapsed,w.duration,w.emphasize,w.longNote,w.lineTail));
  }
  if(wordIdx<row.resetWords.size()&&now-row.resetAt<200){
   const double p=unit((now-row.resetAt)/200.);
   return mixf(row.resetWords[wordIdx].scale,1.f,lyricEase(p));
  }
  return 1.f;
 }

inline float App::wordGlowIntensity(const LyricGroup&row,int lineId,size_t wordIdx,double time,double now)const{
  if(!row.active){
   for(const auto&gr:row.resetGlows){
    if(gr.wordIndex==wordIdx){
     const double age=now-row.resetAt;
     const float tail=gr.longNote*float(1.-unit(age/gr.longNoteDuration));
     const float emphasis=gr.emphasis*float(1.-unit(age/200.));
     return std::max(tail,emphasis);
    }
   }
  }
  const auto&w=row.content->glyphs[wordIdx];
  const double elapsed=time-w.time;
  if(!row.active&&elapsed<w.duration)return 0.f;
  float glow=0.f;
   if(w.longNote)glow=longNoteGlow(elapsed,w.duration,longNoteTailGap(lineId,w));
   if(w.emphasize&&row.active)glow=std::max(glow,emphasisGlow(elapsed,w.duration,w.lineTail));
  return glow;
 }

inline bool App::hasLongNoteGlow(const LyricGroup&row,int id,double time,double now)const{
  if(!valid||untimed||id>index)return false;
  const float zoom=std::max(.01f,row.zoom.value(now)),y=row.y.value(now);
  std::optional<float> rowLeft;
  for(size_t i=0;i<row.content->glyphs.size();++i){
   if(wordGlowIntensity(row,id,i,time,now)<=0.f)continue;
   if(!rowLeft)rowLeft=textX-scrollOffset(row,id,time,zoom);
   if(glowMayBeVisible(row.content->glyphs[i],wordPlacement(row,i,time,now,*rowLeft,y,zoom)))return true;
  }
  return false;
 }

inline bool App::hasLongNoteGlow(const LyricGroup&row,int id,double time)const{return hasLongNoteGlow(row,id,time,motionNow());}

inline FloatWord App::wordMotion(const LyricGroup&row,size_t index,double time,double now)const{
  const auto&word=row.content->glyphs[index];
  if(row.active)return floatWord(time-word.time,word.duration);
  if(index<row.resetWords.size()&&now-row.resetAt<200){
   const double p=unit((now-row.resetAt)/200);
   return {mixf(row.resetWords[index].motion.alpha,.4f,p),mixf(row.resetWords[index].motion.lift,0,lyricEase(p))};
  }
  return {.4f,0};
 }

// A line that fits after shrinking must not stop moving horizontally
// halfway through the zoom. Stagger can start that zoom before the cue.
inline float App::scrollReference(const LyricGroup&row,float measured,float zoom)const{
  const float small=contextFontSize/currentFontSize;
  if(measured*small<=width-textX-12&&row.zoom.to==small&&row.zoom.from>small)
   return row.zoom.from;
  return zoom;
}

inline float App::scrollOffset(const LyricGroup&row,int id,double time,float zoom,bool subtitle)const{
  if(!canScroll(id))return 0;
  const float measured=subtitle?row.content->subtitle.width:rowWidth(row);
  const float available=std::max(1.f,width-textX-12);
  const float small=contextFontSize/currentFontSize;
  const bool departing=id<index;
  if(departing&&row.releaseZoom<=small)return 0;
  const float reference=scrollReference(row,measured,departing?row.releaseZoom:zoom);
  const float overflow=measured*reference-available;
  if(overflow<=0)return 0;
  const float remaining=reference>small?float(unit((zoom-small)/(reference-small))):1.f;
  const float phase=departing?(subtitle?row.releaseSubPhase:row.releaseMainPhase)
    :(subtitle?timedHorizontalPhase(row,time,id):horizontalPhaseAtZoom(row,time,id,reference));
  return overflow*remaining*phase;
}

inline App::WordPlacement App::wordPlacement(const LyricGroup&row,size_t i,double time,double now,float left,float y,float zoom)const{
  const auto&w=row.content->glyphs[i];const auto motion=wordMotion(row,i,time,now);
  const float scale=zoom*wordEmphasisScale(row,i,time,now);
  const float anchorShift=(zoom-scale)*.5f;
  return {left+w.x*zoom+w.layout.width*anchorShift,y-motion.lift*zoom+w.baselineOffset*scale+row.content->mainHeight*anchorShift,scale,motion.alpha};
 }

inline float App::glowClipLeft()const{return std::max({5.f,artBounds.right+2.f,textX-5.f});}

inline bool App::glowMayBeVisible(const Glyph&word,const WordPlacement&p)const{
  // Include the rasterizer's maximum ink overhang and Gaussian padding, even before a bitmap exists.
  const float pad=16.f+std::max(16.f,currentFontSize*.51f+8.f);
  return p.x+(word.layout.width+pad)*p.scale>glowClipLeft()&&p.x-pad*p.scale<width-7.f&&
         p.y+(word.layout.height+pad)*p.scale>viewportTop&&p.y-pad*p.scale<viewportBottom;
 }

inline void App::drawGroupAt(Graphics&g,const LyricGroup&r,int id,double time,double now,bool glowOnly){
   if(r.opacity<=0||(glowOnly&&(!valid||untimed||id>index)))return;
  float zoom=std::max(.01f,r.zoom.value(now)),y=r.y.value(now);
  if(glowOnly){
    std::optional<float> rowLeft;
   for(size_t i=0;i<r.content->glyphs.size();i++){
    const auto&w=r.content->glyphs[i];
    if(!w.longNote&&!w.emphasize&&r.resetGlows.empty())continue;
    const float glow=wordGlowIntensity(r,id,i,time,now)*r.opacity;
    if(glow<=0.f)continue;
     if(!rowLeft)rowLeft=textX-scrollOffset(r,id,time,zoom);
     const auto p=wordPlacement(r,i,time,now,*rowLeft,y,zoom);
    if(!glowMayBeVisible(w,p))continue;
    GlowTexture* gt=g.acquireGlowTexture(*r.content,i,currentFontSize);
    if(gt&&gt->ready&&gt->bitmap){
     const D2D1_RECT_F dst=D2D1::RectF(
      p.x+gt->left*p.scale,p.y+gt->top*p.scale,
      p.x+(gt->left+gt->width)*p.scale,p.y+(gt->top+gt->height)*p.scale);
     if(dst.right<=glowClipLeft()||dst.left>=width-7.f||dst.bottom<=viewportTop||dst.top>=viewportBottom)continue;
     g.target->DrawBitmap(gt->bitmap.get(),dst,glow,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
   }
   return;
  }
  const float available=std::max(1.f,width-textX-12),scrollX=scrollOffset(r,id,time,zoom),rowLeft=textX-scrollX;
  const float clipLeft=textX-2.f,clipRight=textX+available+2.f;
  const bool useMain=r.content->glyphs.empty()||staticPreview();
  RowTexture* tex=g.acquireRowTexture(*r.content,useMain,!useMain,r.translated);
  auto withSeamClip=[&](const TextSlice&s,const D2D1_RECT_F&dst,float baseX,float drawScale,auto&&fn){
   if(s.clipLeftEdge||s.clipRightEdge){
    const float seamL=s.clipLeftEdge?baseX+s.clipLeft*drawScale:dst.left-2.f;
    const float seamR=s.clipRightEdge?baseX+s.clipRight*drawScale:dst.right+2.f;
    if(seamR<=clipLeft||seamL>=clipRight)return;
    g.target->PushAxisAlignedClip(D2D1::RectF(seamL,dst.top-2.f,seamR,dst.bottom+2.f),D2D1_ANTIALIAS_MODE_ALIASED);
    fn();
    g.target->PopAxisAlignedClip();
   }else{
    fn();
   }
  };
  auto drawAtlasSlice=[&](const TextAtlas&atlas,size_t idx,float baseX,float baseY,float drawScale,float opacity){
   if(idx>=atlas.slices.size()||!atlas.slices[idx].valid)return;
   const auto&s=atlas.slices[idx];
   const D2D1_RECT_F dst=D2D1::RectF(baseX+s.left*drawScale,baseY+s.top*drawScale,baseX+(s.left+s.width)*drawScale,baseY+(s.top+s.height)*drawScale);
   if(dst.right<clipLeft||dst.left>clipRight)return;
   withSeamClip(s,dst,baseX,drawScale,[&]{
    g.target->DrawBitmap(atlas.pages[s.page].get(),dst,opacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,s.src);
   });
  };
  auto sweepBrushFor=[&](float x,float y,float scale,float wordWidth,float progress,float highAlpha,float glowWeight){
   auto*brush=g.ensureSweepBrush(highAlpha);
   if(!brush)return brush;
   const float baseFeather=std::min(r.content->mainHeight*.5f,std::max(6.f,wordWidth*.75f));
   const float extraFeather=std::min(r.content->mainHeight*.45f,std::max(4.f,wordWidth*.35f))*glowWeight;
   const float feather=(baseFeather+extraFeather)*scale;
   const float start=x-feather+(std::max(1.f,wordWidth)*scale+feather)*progress;
   brush->SetStartPoint(D2D1::Point2F(start,y));
   brush->SetEndPoint(D2D1::Point2F(start+feather,y));
   brush->SetOpacity(r.opacity);
   return brush;
  };
  auto drawSweepSlice=[&](const TextAtlas&atlas,size_t idx,float baseX,float baseY,float drawScale,float wordWidthDip,float progress,float highAlpha,float glowWeight,float rowOpacity){
   if(idx>=atlas.slices.size()||!atlas.slices[idx].valid)return;
   const auto&s=atlas.slices[idx];
   const D2D1_RECT_F dst=D2D1::RectF(baseX+s.left*drawScale,baseY+s.top*drawScale,baseX+(s.left+s.width)*drawScale,baseY+(s.top+s.height)*drawScale);
   if(dst.right<clipLeft||dst.left>clipRight)return;
   withSeamClip(s,dst,baseX,drawScale,[&]{
    if(progress<=0.f||highAlpha<=.401f){g.target->DrawBitmap(atlas.pages[s.page].get(),dst,.4f*rowOpacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,s.src);return;}
    if(progress>=1.f){g.target->DrawBitmap(atlas.pages[s.page].get(),dst,highAlpha*rowOpacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,s.src);return;}
    auto*brush=sweepBrushFor(baseX,baseY,drawScale,wordWidthDip,progress,highAlpha,glowWeight);
    if(!brush){g.target->DrawBitmap(atlas.pages[s.page].get(),dst,mixf(.4f,highAlpha,progress)*rowOpacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,s.src);return;}
    const auto prevAA=g.target->GetAntialiasMode();
    g.target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    g.target->FillOpacityMask(atlas.pages[s.page].get(),brush,D2D1_OPACITY_MASK_CONTENT_GRAPHICS,&dst,&s.src);
    g.target->SetAntialiasMode(prevAA);
   });
  };
  auto drawFallback=[&](auto&&fn){
   D2D1_MATRIX_3X2_F transform{};const bool scaled=zoom!=1.f;float originX=textX,originY=y;
   if(scaled){g.target->GetTransform(&transform);g.target->SetTransform(D2D1::Matrix3x2F::Scale(zoom,zoom)*D2D1::Matrix3x2F::Translation(textX,y)*transform);originX=originY=0;}
   fn(originX,originY);
   if(scaled)g.target->SetTransform(transform);
  };
  if(useMain){
   const float alpha=(staticPreview()?(id==focusIndex?1.f:.4f):r.mainAlpha.value(now))*r.opacity;
   if(tex&&tex->main.ready){
    for(size_t i=0;i<tex->main.slices.size();++i)drawAtlasSlice(tex->main,i,rowLeft,y,zoom,alpha);
   }else{
    drawFallback([&](float ox,float oy){text(g,r.content->main,ox-scrollX/zoom,oy,D2D1::ColorF(D2D1::ColorF::White),alpha);});
   }
  }else{
   const bool cachedWords=tex&&tex->words.ready&&tex->words.itemSpans.size()==r.content->glyphs.size();
   for(size_t i=0;i<r.content->glyphs.size();++i){
    const auto&w=r.content->glyphs[i];
    if(!w.layout.value)continue;
    const auto placement=wordPlacement(r,i,time,now,rowLeft,y,zoom);
    const float glowWeight=w.longNote?longNoteStrength(w.duration):(w.emphasize?.65f:0.f);
    const bool activeSweep=wordMode==1&&r.active;
    const bool exitSweep=!activeSweep&&wordMode==1&&i<r.resetWords.size()&&now-r.resetAt<200;
    const bool sweeping=activeSweep||exitSweep;
    const float p=activeSweep?float(unit((time-w.time)/std::max(1.,w.duration))):(exitSweep?r.resetWords[i].sweep:0.f);
    const float highAlpha=exitSweep?mixf(1.f,.4f,unit((now-r.resetAt)/200.)):1.f;
    if(cachedWords){
     const auto span=tex->words.itemSpans[i];
     for(size_t k=0;k<span.count;++k){
      const size_t sIdx=span.begin+k;
      if(sweeping)drawSweepSlice(tex->words,sIdx,placement.x,placement.y,placement.scale,w.layout.width,p,highAlpha,glowWeight,r.opacity);
      else drawAtlasSlice(tex->words,sIdx,placement.x,placement.y,placement.scale,placement.alpha*r.opacity);
     }
     continue;
    }
    if(placement.x+w.inkRight*placement.scale<clipLeft||placement.x+w.inkLeft*placement.scale>clipRight)continue;
    auto drawWord=[&](float x,float y){
     float alpha=placement.alpha;
     if(sweeping){
      if(p>0.f&&p<1.f&&highAlpha>.401f){
       if(auto*brush=sweepBrushFor(x,y,1.f,w.layout.width,p,highAlpha,glowWeight)){
        g.target->DrawTextLayout(D2D1::Point2F(x,y),w.layout.value.get(),brush,D2D1_DRAW_TEXT_OPTIONS_NONE);
        return;
       }
      }
      alpha=highAlpha<=.401f?.4f:mixf(.4f,highAlpha,p);
     }
     text(g,w.layout,x,y,D2D1::ColorF(D2D1::ColorF::White),alpha*r.opacity);
    };
    if(placement.scale==1.f){drawWord(placement.x,placement.y);continue;}
    D2D1_MATRIX_3X2_F transform{};
    g.target->GetTransform(&transform);
    g.target->SetTransform(D2D1::Matrix3x2F::Scale(placement.scale,placement.scale)*D2D1::Matrix3x2F::Translation(placement.x,placement.y)*transform);
    drawWord(0,0);
    g.target->SetTransform(transform);
   }
  }
  if(indicatorVisible(r,id,time)){
   drawFallback([&](float ox,float oy){
    drawInterludeAt(g,r.dots,ox,oy,time,r.content->model.time,interludeDuration(r.content->model,id),indicatorNow(),r.mainAlpha.value(now)*r.opacity);
   });
  }
  if(r.translated){
   const float subScroll=scrollOffset(r,id,time,zoom,true);
   const float subLeft=textX-subScroll,subTop=y+r.subtitleOffset(zoom);
   const float subAlpha=(staticPreview()?(id==focusIndex?.8f:.4f):r.subAlpha.value(now))*r.opacity;
   if(tex&&tex->subtitle.ready){
    for(size_t i=0;i<tex->subtitle.slices.size();++i)drawAtlasSlice(tex->subtitle,i,subLeft,subTop,zoom,subAlpha);
   }else{
    drawFallback([&](float ox,float oy){text(g,r.content->subtitle,ox-subScroll/zoom,oy+r.subtitleOffset(1.f),D2D1::ColorF(D2D1::ColorF::White),subAlpha);});
   }
  }
 }

inline void App::drawGroup(Graphics&g,const LyricGroup&r,int id,double time){double now=motionNow();drawGroupAt(g,r,id,time,now,true);drawGroupAt(g,r,id,time,now);}
