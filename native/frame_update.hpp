// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline void App::stopFrames(){cancelFrames(hwnd);}

inline void App::setRenderVisible(bool visible){
  if(renderVisible==visible)return;renderVisible=visible;
  if(!visible){indicatorMotion.setRunning(false,animationWall());flight=LyricFlight();stopBrowsing();snapRow=true;layoutDirty=true;}
  update();
 }

inline void App::schedule(FrameTiming timing){
  if(!renderVisible){stopFrames();return;}
  const double playback=current(),time=playback+offset;
  // A plain, settled line has no periodic work. Keep the progress bar
  // and manual browsing cadence, and wake exactly at the next cue.
  const bool settled=index>=0&&index<int(lines.size())&&!untimed&&browseIndex<0&&!hover
      &&lines[index].words.empty()&&!isInterlude(lines[index]);
  double next=settled?std::numeric_limits<double>::infinity():200.;
  bool active=manualTransition||(playing&&valid&&(transitionActive||lyricView()==LyricView::Prelude));
  if(playing&&valid&&!untimed){
   if(index>=-1&&index+1<int(lines.size())){
    const double until=lines[index+1].time-time;
    const bool lookAhead=browseIndex<0&&stagger&&focusIndex<=index;
    next=std::min(next,std::max(1.,until-(lookAhead?StaggerLeadMs:0.)));
   }
   const double now=motionNow();
   for(const auto&item:groups){
    const auto&g=item.second;
    if(!groupVisible(g,now,item.first,time))continue;
    const auto&line=g.content->model;
    if(indicatorVisible(g,item.first,time)||hasLongNoteGlow(g,item.first,time,now))active=true;
    if(g.active)for(const auto&word:line.words){
     if(time>=word.time&&time<word.time+word.duration+150)active=true;
     else if(word.time>time)next=std::min(next,word.time-time);
    }
    if(!g.active||browseIndex>=0)continue;
    const float zoom=g.zoom.value(now),available=width-textX-12;
    const bool scrollMain=g.content->glyphs.empty()&&rowWidth(g)*zoom>available;
    const bool scrollSub=g.translated&&g.content->subtitle.width*zoom>available;
    if(scrollMain||scrollSub){
     const HorizontalScroll scroll(line);
     if(time<scroll.begin)next=std::min(next,scroll.begin-time);
     else if(time<scroll.begin+scroll.duration)active=true;
    }
   }
  }
  const bool clockVisible=showTime&&!hover&&duration>0&&playback<duration;
  if(clockVisible){
   const double tick=1000.-std::fmod(std::max(0.,playback),1000.);
   next=std::min(next,tick);
  }
  const bool hoverAnimating=hoverTrack.active(timing.wall);
  bool flying=!flight.rows.empty(),coverAnimating=coverSince>=0&&nowMs()-coverSince<250;active=active||coverAnimating||flying||hoverAnimating;
  const bool backgroundActive=timing.flowing,backgroundFade=timing.fading;
  bool run=flying||manualTransition||backgroundFade||hoverAnimating||(playing&&valid&&((!untimed&&!lines.empty())||clockVisible||hover||coverAnimating||backgroundActive));
  double wanted=active?1000./fps:std::max(1.,next);
  if(backgroundActive||backgroundFade)wanted=std::min(wanted,1000./background.fps);
  if(!run||!std::isfinite(wanted)){stopFrames();return;}
  wanted=std::min(wanted,60000.); // Bound waits for malformed timestamps.
  arm(hwnd,modalFrames,systemMoving,wanted);
 }
 // All protocol changes pass through the same flush boundary. Windows
 // coalesces paint requests. A controls-only change needs no layout work.

inline void App::invalidate(unsigned changes){
  dirty|=changes;
  if(sync.batching)return;
  const unsigned work=dirty;dirty=0;
  if(work&Settings)persistSettings();
  if(work&Scene){updateScene();syncWarmupTimer();return;}
  if((work&Controls)&&renderVisible&&hwnd)InvalidateRect(hwnd,nullptr,FALSE);
  if(work&Deadline)schedule();
 }

inline void App::update(){invalidate(Scene);}

inline void App::updateScene(){
  syncHoverTransition(false);
  if(valid)hasClock=true;
  if(!renderVisible||(!valid&&!untimed))manualTransition=manualLayoutPending=false;
  // Browse animation can run while paused; the playback and background clocks stay separate.
  if(browseIndex>=0&&(lines.empty()||(!untimed&&animationWall()>=browseUntil))){
   bool animateReturn=renderVisible&&valid&&!untimed&&!lines.empty();
   if(animateReturn){
    const double time=current()+offset;
    const int actual=rowAt(time),desired=focusRow(time,actual);
    if(layoutDistance(desired,focusIndex,4)>3){beginFlight(desired,actual);flight.stagger=false;animateReturn=false;}
   }
   stopBrowsing(animateReturn);
  }
  const auto timing=frameTiming();
  motion.setRunning(renderVisible&&((valid&&!untimed&&playing)||manualTransition),timing.wall);
  backgroundClock.update(timing.flowing,background.speed,timing.wall,timing.fading);
  if(!renderVisible){stopFrames();return;}
  if(!valid&&!flight.rows.empty()){flight=LyricFlight();layoutDirty=true;}
  if(browseIndex>=0){int normalized=browseFocus(browseIndex);if(normalized<0)stopBrowsing();else if(normalized!=browseIndex){browseIndex=normalized;layoutDirty=true;}}
  double time=current()+offset;int next=staticPreview()?-1:rowAt(time);bool actualChanged=next!=index;if(next<index&&flight.rows.empty())snapRow=true;index=next;
  if(!flight.rows.empty()){
   if(flight.rows.size()!=lines.size())flight=LyricFlight();
   else{const int desired=focusRow(time,index);if(desired!=flight.focus||flight.playbackIndex!=index)beginFlight(desired,index);if(actualChanged)roles(false);applyFlight(animationWall());snapRow=false;returnFromBrowse=false;transitionActive=false;
    if(flight.running(animationWall())){updateIndicators();InvalidateRect(hwnd,nullptr,FALSE);schedule(timing);return;}flight=LyricFlight();layoutDirty=true;
   }
  }
  // A layout snap (including a small clock correction across a line boundary)
  // must not cancel the user's browse session. Explicit seeks and track changes
  // already leave browse mode at their own entry points.
  int desired=focusIndex;
  if(browseIndex>=0)desired=browseIndex=std::min(browseIndex,int(lines.size())-1);
  else if(staticPreview())desired=untimed&&focusIndex>=0?focusIndex:std::max(0,preludePreview);
  else if(lyricView()==LyricView::Prelude)desired=std::max(0,preludePreview);
  else if(snapRow||focusIndex<0||groups.empty()||(!playing&&actualChanged))desired=std::max(0,index);
  else if(returnFromBrowse||(playing&&valid))desired=index<0?0:focusRow(time,index);
  bool animate=((playing&&valid&&!untimed)||manualLayoutPending)&&!snapRow&&focusIndex>=0&&layoutDistance(desired,focusIndex,4)<=3;
  if(snapRow)layoutDirty=true;
  const bool allowRelease=!snapRow&&(playing||browseIndex>=0);
  // Prelude and the first active row can share an index but use different anchors.
  bool reflowed=layoutDirty||desired!=focusIndex||groups.empty()||layoutAnchor!=rowAnchor();if(reflowed)reflow(desired,animate,allowRelease);
  if(actualChanged&&!reflowed)roles(allowRelease);
  if(snapRow||(!playing&&browseIndex<0&&actualChanged))for(auto&item:groups){auto&g=item.second;g.mainAlpha.snap(g.mainAlpha.to);g.subAlpha.snap(g.subAlpha.to);g.resetWords.clear();g.resetGlows.clear();}
  snapRow=false;returnFromBrowse=false;transitionActive=false;double now=motionNow();
  updateIndicators();
  if(lyricView()==LyricView::Rows)for(const auto&item:groups){
   const auto&g=item.second;
   bool hasContent=!emptyGroup(g)||indicatorVisible(g,item.first,time);
   if(!hasContent&&!g.middleInterlude)continue;
   bool visible=groupVisible(g,now,item.first,time);
   const float curY=g.y.value(now),curZ=g.zoom.value(now);
   bool crosses=std::min({g.y.from,g.y.to,curY})<=viewportBottom&&std::max({g.y.from,g.y.to,curY})+g.renderedHeight(std::max({g.zoom.from,g.zoom.to,curZ}))>=viewportTop;
   bool contentAnimating=hasContent&&(g.mainAlpha.active(now)||g.subAlpha.active(now)||(!g.active&&!g.resetWords.empty()&&now-g.resetAt<200));
   if((g.y.active(now)&&crosses)||(visible&&(g.zoom.active(now)||contentAnimating))){transitionActive=true;break;}
  }
  if(manualTransition){
   manualTransition=std::any_of(groups.begin(),groups.end(),[now](const auto&item){
    const auto&g=item.second;return g.y.active(now)||g.zoom.active(now);
   });
  }
  manualLayoutPending=false;
  motion.setRunning((valid&&!untimed&&playing)||manualTransition,animationWall());
  InvalidateRect(hwnd,nullptr,FALSE);schedule(timing);
 }
