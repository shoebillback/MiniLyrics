// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline bool App::backgroundPlaying()const{return renderVisible&&background.mode>0&&background.animated&&playing&&valid;}

inline bool App::backgroundAnimating()const{return !resizing&&backgroundPlaying();}

inline bool App::backgroundCoverFading(double wall)const{
  return renderVisible&&!resizing&&background.mode!=0&&fluid.softLightCoverFading(backgroundClock.time(wall));
 }

inline Json App::backgroundState()const{Json j=Json::obj();j["mode"]=background.mode;j["animated"]=background.animated;j["speed"]=background.speed;j["fps"]=background.fps;return j;}

inline bool App::readBackground(const Json&m){
  auto next=background;
  if(m["mode"].kind==Json::Number)next.mode=backgroundMode(m["mode"].n());
  if(m["animated"].kind==Json::Bool)next.animated=m["animated"].b();
  if(m["speed"].kind==Json::Number)next.speed=clamp(m["speed"].n(),.25,3);
  if(m["fps"].kind==Json::Number)next.fps=backgroundFrameRate(int(m["fps"].n()));
  if(next==background)return false;
  if(next.mode!=background.mode&&!(fluidMode(next.mode)&&fluidMode(background.mode))){
   graphics.clearBackground();
   fluid.releaseGpu();
  }
  background=next;fluid.invalidate();return true;
 }

inline void App::prepareBackground(ID2D1RenderTarget* live){
  if(!background.mode)return;
  // Freeze during live sizing. Render once at the final dimensions.
  if(resizing&&live&&(graphics.background||graphics.breathing))return;
  const double wall=animationWall();
  fluid.setSize(width,height);
  fluid.prepare(background,backgroundClock.time(wall),backgroundClock.position(wall),
                target.flip()?live:nullptr);
 }

inline void App::drawBackground(Graphics&g,const D2D1_ROUNDED_RECT&card){
  if(background.mode==0){g.target->FillRoundedRectangle(card,g.gradient.get());return;}
  // Offscreen captures use their own software target.
  std::optional<FluidBackground> capture;
  if(g.target!=target.get()){
   if(fluid.gpuReady()){
    capture.emplace(fluid.snapshot());
    const double wall=animationWall();
    capture->setSize(width,height);
    capture->prepare(background,backgroundClock.time(wall),backgroundClock.position(wall));
    g.clearBackground();
   }else prepareBackground(nullptr);
  }
  if(background.mode==BreathingBackgroundMode){
   g.drawBreathing(card,fluid.gradient,width,height);
   return;
  }
  g.bindBackground(capture?*capture:fluid);
  const auto size=g.background->GetSize();
  g.backgroundBrush->SetTransform(D2D1::Matrix3x2F::Scale(width/size.width,height/size.height));g.target->FillRoundedRectangle(card,g.backgroundBrush.get());
 }

inline void App::drawLyricGlowsAt(Graphics&g,double time,double now){
  if(!valid||untimed||index<0)return;
  // Give the halo room in the side gutters. Keep normal text clipping intact.
  g.target->PushAxisAlignedClip(D2D1::RectF(glowClipLeft(),viewportTop,width-7,viewportBottom),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  for(const auto&item:groups)if(groupVisible(item.second,now,item.first,time))drawGroupAt(g,item.second,item.first,time,now,true);
  g.target->PopAxisAlignedClip();
 }

inline void App::drawLyricsAt(Graphics&g,double time,double now){
  float y=lyricAnchor();double dotsNow=indicatorNow();
  if(!flight.rows.empty()){if(preludeDots.visible(dotsNow,time,0,lines.empty()?0.:lines.front().time))drawInterludeAt(g,preludeDots,textX,y,time,0,lines.empty()?0.:lines.front().time,dotsNow);}
  else switch(lyricView()){
   case LyricView::Waiting:text(g,placeholder,textX,y,D2D1::ColorF(D2D1::ColorF::White));return;
   case LyricView::StaticPreview:break;
   case LyricView::Prelude:if(preludeDots.visible(dotsNow,time,0,lines.empty()?0.:lines.front().time))drawInterludeAt(g,preludeDots,textX,y,time,0,lines.empty()?0.:lines.front().time,dotsNow);break;
   case LyricView::Rows:break;
  }
  for(const auto&item:groups)if(groupVisible(item.second,now,item.first,time))drawGroupAt(g,item.second,item.first,time,now);
 }

inline void App::drawLyrics(Graphics&g,double time){double now=motionNow();drawLyricGlowsAt(g,time,now);drawLyricsAt(g,time,now);}

inline void App::drawMeta(Graphics&g,float hoverMix)const{
  if(!metaLayout.value)return;
  const float metaRight=metaRightFor(hoverMix);
  const float metaWidth=std::max(1.f,metaRight-textX);
  const float overflow=metaLayout.width-metaWidth;
  auto drawText=[&]{
   g.brush->SetColor(D2D1::ColorF(.87f,.89f,.94f));g.brush->SetOpacity(1.f);
   g.target->DrawTextLayout(D2D1::Point2F(textX,12.f),metaLayout.value.get(),g.brush.get(),D2D1_DRAW_TEXT_OPTIONS_NONE);
  };
  if(overflow<=.5f){drawText();return;}
  const float maxFade=std::min(16.f,metaWidth*.35f);
  const float fadeWidth=std::max(1.f,std::min(maxFade,overflow));
  const D2D1_RECT_F metaRect=D2D1::RectF(textX,8.f,metaRight,viewportTop);
  if(auto*mask=g.ensureMetaFadeBrush(metaRight-fadeWidth,metaRight)){
   g.target->PushLayer(D2D1::LayerParameters(metaRect,nullptr,D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,D2D1::IdentityMatrix(),1.f,mask),nullptr);
   drawText();
   g.target->PopLayer();
  }else{
   g.target->PushAxisAlignedClip(metaRect,D2D1_ANTIALIAS_MODE_ALIASED);
   drawText();
   g.target->PopAxisAlignedClip();
  }
 }

inline std::wstring playbackTimestamp(long long seconds){
 auto pair=[](long long n){return (n<10?L"0":L"")+std::to_wstring(n);};
 auto minutes=seconds>=3600?std::to_wstring(seconds/3600)+L":"+pair(seconds/60%60):std::to_wstring(seconds/60);
 return minutes+L":"+pair(seconds%60);
}

inline void App::draw(Graphics&g){
  auto*t=g.target;const double playback=current(),time=playback+offset,now=motionNow();
  const float hoverMix=hoverTrack.value(animationWall());

  t->Clear(D2D1::ColorF(0,0));auto card=D2D1::RoundedRect(D2D1::RectF(.5f,.5f,width-.5f,height-.5f),WindowRadius,WindowRadius);drawBackground(g,card);g.brush->SetColor(D2D1::ColorF(.62f,.65f,.80f,.65f));t->DrawRoundedRectangle(card,g.brush.get(),1);
  float coverAlpha=(g.cover&&playing)?float(clamp((nowMs()-coverSince)/250,0,1)):1.f;
  if(!g.cover){
   g.brush->SetColor(D2D1::ColorF(.33f,.39f,.51f));
   t->FillRoundedRectangle(D2D1::RoundedRect(artBounds,artRadius,artRadius),g.brush.get());
  }else if(g.coverBrush&&coverAlpha>=.999f&&g.coverOpaque){
   const auto sz=g.cover->GetPixelSize();
   float side=float(std::min(sz.width,sz.height)),x=(float(sz.width)-side)*.5f,y=(float(sz.height)-side)*.5f;
   float scaleArt=artSize/std::max(1.f,side);
   g.coverBrush->SetTransform(D2D1::Matrix3x2F::Translation(-x,-y)*D2D1::Matrix3x2F::Scale(scaleArt,scaleArt)*D2D1::Matrix3x2F::Translation(artBounds.left,artBounds.top));
   t->FillRoundedRectangle(D2D1::RoundedRect(artBounds,artRadius,artRadius),g.coverBrush.get());
  }else{
   // One rounded mask for both layers avoids accumulated antialiasing halos.
   t->PushLayer(D2D1::LayerParameters(artBounds,coverClip.get()),nullptr);
   g.brush->SetColor(D2D1::ColorF(.33f,.39f,.51f));t->FillRectangle(artBounds,g.brush.get());
   const auto sz=g.cover->GetPixelSize();
   float side=float(std::min(sz.width,sz.height)),x=(float(sz.width)-side)*.5f,y=(float(sz.height)-side)*.5f;
   t->DrawBitmap(g.cover.get(),artBounds,coverAlpha,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,D2D1::RectF(x,y,x+side,y+side));
   t->PopLayer();
  }
  drawMeta(g,hoverMix);
  drawLyricGlowsAt(g,time,now);
  t->PushAxisAlignedClip(D2D1::RectF(textX,viewportTop,width-12,viewportBottom),D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  drawLyricsAt(g,time,now);
  t->PopAxisAlignedClip();
  // Fade the numbers out before the seek rail crosses their baseline.
  if(showTime&&duration>0&&hoverMix<.5f){
   const auto total=static_cast<long long>(std::min(duration/1000.,35999999.));
   const auto elapsed=static_cast<long long>(clamp(playback/1000.,0.,double(total)));
   if(elapsed!=elapsedSecond){
    elapsedLayout=layout(playbackTimestamp(elapsed),metaFormat.get());elapsedSecond=elapsed;
   }
   if(total!=durationSecond){
    durationLayout=layout(L"/ "+playbackTimestamp(total),metaFormat.get());durationSecond=total;
   }
   // Measure once, so changing digits and the slash cannot move the baseline.
   if(!timeInkBottom){
    auto digits=layout(L"0123456789",metaFormat.get());
    DWRITE_OVERHANG_METRICS ink{};
    check(digits.value->GetOverhangMetrics(&ink));
    timeInkBottom=digits.value->GetMaxHeight()+ink.bottom;
   }
   const float timeY=height-timeInset()-timeInkBottom;
   const float alpha=1.f-2.f*hoverMix;
   auto stamp=[&](const Layout&label,float x,float opacity){
    g.brush->SetColor(D2D1::ColorF(1,1,1,opacity*alpha));
    t->DrawTextLayout(D2D1::Point2F(x,timeY),label.value.get(),g.brush.get());
   };
   stamp(elapsedLayout,transport.left,.52f);
   stamp(durationLayout,transport.left+elapsedLayout.width+3.5f,.42f);
  }
  if(hoverMix>.01f){
   const float railMix=showTime&&duration>0?std::max(0.f,2.f*hoverMix-1.f):hoverMix;
   float y=transport.y;g.brush->SetColor(D2D1::ColorF(.55f,.58f,.69f,railMix));t->DrawLine(D2D1::Point2F(textX,y),D2D1::Point2F(transport.right,y),g.brush.get(),3);
   float ratio=float(dragProgress?dragRatio:duration>0?clamp(playback/duration,0,1):0);g.brush->SetColor(D2D1::ColorF(.91f,.93f,.99f,railMix));t->DrawLine(D2D1::Point2F(textX,y),D2D1::Point2F(transport.left+transport.length()*ratio,y),g.brush.get(),3);t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(transport.left+transport.length()*ratio,y),3,3),g.brush.get());
   // Transport buttons use vectors, not font glyphs with different baselines.
   float cy=y,previous=transport.previous,next=transport.next,play=transport.play;
   g.brush->SetColor(D2D1::ColorF(1,1,1,hoverMix));
   t->DrawLine(D2D1::Point2F(previous+3,cy-5),D2D1::Point2F(previous-3,cy),g.brush.get(),2);
   t->DrawLine(D2D1::Point2F(previous-3,cy),D2D1::Point2F(previous+3,cy+5),g.brush.get(),2);
   t->DrawLine(D2D1::Point2F(next-3,cy-5),D2D1::Point2F(next+3,cy),g.brush.get(),2);
   t->DrawLine(D2D1::Point2F(next+3,cy),D2D1::Point2F(next-3,cy+5),g.brush.get(),2);
   if(playing){float halfGap=std::round(2*scale())/scale(),barWidth=std::round(3*scale())/scale(),halfHeight=std::round(7*scale())/scale();t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(play-halfGap-barWidth,cy-halfHeight,play-halfGap,cy+halfHeight),.6f,.6f),g.brush.get());t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(play+halfGap,cy-halfHeight,play+halfGap+barWidth,cy+halfHeight),.6f,.6f),g.brush.get());}
   else {D2D1_MATRIX_3X2_F transform;t->GetTransform(&transform);t->SetTransform(D2D1::Matrix3x2F::Translation(play,cy)*transform);t->FillGeometry(playGeometry.get(),g.brush.get());t->SetTransform(transform);}
   ensureHeartGeometry();
   if(heartGeometry){
    float x=width-106;D2D1_MATRIX_3X2_F transform{};t->GetTransform(&transform);
    t->SetTransform(D2D1::Matrix3x2F::Translation(x,19.f)*transform);
    // Reveal the heart only once the title fade has cleared its left edge.
    const float heartMix=metaLayout.width+textX<x-9?hoverMix:float(clamp((x-7-metaRightFor(hoverMix))/9,0,1));
    if(liked){g.brush->SetColor(D2D1::ColorF(.95f,.33f,.39f,heartMix));t->FillGeometry(heartGeometry.get(),g.brush.get());}
    else{g.brush->SetColor(D2D1::ColorF(1,1,1,(likeAvailable?.92f:.35f)*heartMix));t->DrawGeometry(heartGeometry.get(),g.brush.get(),1.35f);}
    t->SetTransform(transform);
   }
   g.brush->SetColor(D2D1::ColorF(1,1,1,hoverMix));
   {
    float x=width-84,ry=19.f;
    t->DrawLine(D2D1::Point2F(x-1.f,ry-4.f),D2D1::Point2F(x-4.5f,ry-4.f),g.brush.get(),1.3f);
    t->DrawLine(D2D1::Point2F(x-4.5f,ry-4.f),D2D1::Point2F(x-4.5f,ry+4.5f),g.brush.get(),1.3f);
    t->DrawLine(D2D1::Point2F(x-4.5f,ry+4.5f),D2D1::Point2F(x+4.f,ry+4.5f),g.brush.get(),1.3f);
    t->DrawLine(D2D1::Point2F(x+4.f,ry+4.5f),D2D1::Point2F(x+4.f,ry+1.f),g.brush.get(),1.3f);
    t->DrawLine(D2D1::Point2F(x-.5f,ry+.5f),D2D1::Point2F(x+4.2f,ry-4.2f),g.brush.get(),1.35f);
    t->DrawLine(D2D1::Point2F(x+.8f,ry-4.2f),D2D1::Point2F(x+4.2f,ry-4.2f),g.brush.get(),1.35f);
    t->DrawLine(D2D1::Point2F(x+4.2f,ry-4.2f),D2D1::Point2F(x+4.2f,ry-.8f),g.brush.get(),1.35f);
   }
   g.brush->SetColor(D2D1::ColorF(1,1,1,(top?1.f:.4f)*hoverMix));float x=width-62;t->DrawLine(D2D1::Point2F(x-3,15),D2D1::Point2F(x+3,15),g.brush.get(),2);t->DrawLine(D2D1::Point2F(x,13),D2D1::Point2F(x,25),g.brush.get(),1.5f);
   g.brush->SetColor(D2D1::ColorF(1,1,1,hoverMix));x=width-40;
   // Split the pointer outline around the diagonal strike.
   auto stroke=[&](float a,float b,float c,float d){
    t->DrawLine(D2D1::Point2F(x+a,19+b),D2D1::Point2F(x+c,19+d),g.brush.get(),1.35f);
   };
   stroke(-5,-6,6,-1);stroke(6,-1,3,0);
   stroke(-5,-6,-1,6);stroke(-1,6,1,2);stroke(1,2,5,6);
   stroke(-6,6,6,-6);
   x=width-18;t->DrawLine(D2D1::Point2F(x-3,16),D2D1::Point2F(x+3,22),g.brush.get(),1.5f);t->DrawLine(D2D1::Point2F(x+3,16),D2D1::Point2F(x-3,22),g.brush.get(),1.5f);
  }
  g.brush->SetColor(D2D1::ColorF(1,1,1,.2f));t->DrawLine(D2D1::Point2F(width-12,height-3),D2D1::Point2F(width-3,height-12),g.brush.get(),1);
 }
