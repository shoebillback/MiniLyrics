// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline const std::shared_ptr<LyricLayout>& App::cachedLayout(size_t at){
  if(lyricLayouts.size()!=lines.size())lyricLayouts.resize(lines.size());
  auto&cached=lyricLayouts[at];const auto&line=lines[at];
  if(cached&&cached->model==line)return cached;
  auto built=std::make_shared<LyricLayout>();built->serial=++layoutSerial;built->model=line;
  built->main=layout(line.text,mainFormat.get());built->mainHeight=built->main.height;
  built->glyphs.reserve(line.words.size());
  const bool explicitTail=std::any_of(line.words.begin(),line.words.end(),[](const Word&word){return word.lineTail;});
  size_t firstTail=line.words.size();
  if(!explicitTail){
   while(firstTail>0){
    --firstTail;
    if(hasVocalChar(line.words[firstTail].text))break;
   }
  }
  // A trailing Latin space can change DirectWrite's fallback font metrics.
  // Align each timed run to the complete line, keeping its original advance.
  auto baseline=[](const Layout& part,float fallback){
   DWRITE_LINE_METRICS metrics{};UINT32 count=0;
   if(part.value&&SUCCEEDED(part.value->GetLineMetrics(&metrics,1,&count))&&count==1)
    return metrics.baseline;
   return fallback;
  };
  const float rowBaseline=line.words.empty()?0.f:baseline(built->main,0.f);
  float x=0;
  for(const auto&word:line.words){
   Glyph glyph;
   glyph.layout=layout(word.text,mainFormat.get());
   if(glyph.layout.value){
    if(rowBaseline>0)glyph.baselineOffset=rowBaseline-baseline(glyph.layout,rowBaseline);
    DWRITE_OVERHANG_METRICS ink{};
    if(SUCCEEDED(glyph.layout.value->GetOverhangMetrics(&ink))){
     glyph.inkLeft=-ink.left;
     glyph.inkRight=glyph.layout.value->GetMaxWidth()+ink.right;
    }else glyph.inkRight=glyph.layout.width;
   }
   glyph.time=word.time;
   glyph.duration=word.duration;
   glyph.longNote=word.longNote;
   glyph.emphasize=word.emphasize;
   glyph.lineTail=explicitTail?word.lineTail:built->glyphs.size()>=firstTail;
   glyph.x=x;
   x+=glyph.layout.width;
   built->mainHeight=std::max(built->mainHeight,glyph.layout.height);
   built->glyphs.push_back(std::move(glyph));
  }
  Glyph* previousInk=nullptr;
  for(auto&glyph:built->glyphs){
   if(glyph.inkRight<=glyph.inkLeft)continue;
   if(previousInk){
    // Reserve equal space on both sides, including when adjacent words animate together.
    const float room=std::max(0.f,glyph.x+glyph.inkLeft-previousInk->x-previousInk->inkRight)*.5f;
    const float previousReach=previousInk->inkRight-previousInk->layout.width*.5f;
    const float currentReach=glyph.layout.width*.5f-glyph.inkLeft;
    if(previousReach>0.f)previousInk->maxEmphasisScale=std::min(previousInk->maxEmphasisScale,1.f+room/previousReach);
    if(currentReach>0.f)glyph.maxEmphasisScale=std::min(glyph.maxEmphasisScale,1.f+room/currentReach);
   }
   previousInk=&glyph;
  }
  if(built->mainHeight<=0)built->mainHeight=mainRowHeight;
  built->subtitle=layout(line.translation,secondaryFormat.get());
  auto&owner=layoutOwners[at%CacheSlots];
  if(owner&&owner-1!=at&&owner<=lyricLayouts.size())lyricLayouts[owner-1].reset();
  owner=at+1;
  if(measuredHeights.size()!=lines.size())measuredHeights.resize(lines.size());
  measuredHeights[at]={built->height(false),built->height(true)};
  cached=std::move(built);lineBuildCalls++;return cached;
 }

inline void App::updateWarmupRange(){
  const size_t focus=size_t(std::max(0,focusIndex));
  const size_t start=std::min(focus>16?focus-16:0,lines.size()>WarmCount?lines.size()-WarmCount:0);
  const size_t end=std::min(lines.size(),start+WarmCount);
  // Only the newly exposed tail needs warming during forward playback.
  if(end<warmEnd||nextLayoutToWarm<start)nextLayoutToWarm=start;
  warmEnd=end;
 }

inline void App::syncWarmupTimer(){
  const bool wanted=nextLayoutToWarm<warmEnd&&renderVisible&&!closing&&!seeking()&&
                    flight.rows.empty()&&!resizing&&!systemMoving;
  if(wanted==warmupArmed||!hwnd)return;
  if(wanted)warmupArmed=SetTimer(hwnd,LayoutWarmupTimer,15,nullptr)!=0;
  else{KillTimer(hwnd,LayoutWarmupTimer);warmupArmed=false;}
 }

inline void App::warmLyricLayouts(){
  if(!warmupArmed)return; // A cancelled timer may still have a queued message.
  // WM_TIMER lets painting and input take priority. Yield after a small batch.
  const double deadline=nowMs()+2;
  for(int count=0;count<8&&nextLayoutToWarm<warmEnd;++count){
   cachedLayout(nextLayoutToWarm++);
   if(nowMs()>=deadline)break;
  }
  if(nextLayoutToWarm>=warmEnd)syncWarmupTimer();
 }

inline LyricGroup& App::group(int at){
  const auto&content=cachedLayout(at);const auto&line=content->model;
  auto&g=groups.try_emplace(at).first->second;
  bool translated=translation&&!line.translation.empty();
  if(g.content==content&&g.translated==translated)return g;
  bool same=g.content&&g.content->model.time==line.time&&g.content->model.text==line.text;
  auto y=g.y,z=g.zoom,ma=g.mainAlpha,sa=g.subAlpha;auto dots=g.dots;float opacity=g.opacity;bool placed=g.placed;uint64_t id=same?g.identity:++groupSerial;
  g=LyricGroup();g.content=content;g.identity=id;g.translated=translated;g.y=y;g.zoom=z;g.placed=placed;g.mainAlpha=ma;g.subAlpha=sa;g.opacity=opacity;
  if(same)g.dots=dots;
  g.mainAlpha.snap(at==index?1.f:.4f);g.subAlpha.snap(at==index?.8f:.4f);g.active=at==index;return g;
 }

inline float App::groupScale(int at,int focus){return at==focus&&lyricView()!=LyricView::Prelude?1.f:contextFontSize/currentFontSize;}

inline int App::layoutDistance(int at,int focus,int limit)const{
  if(at<0||focus<0||at>=int(lines.size())||focus>=int(lines.size()))return limit;
  int lo=std::min(at,focus),hi=std::max(at,focus);
  if(browseIndex>=0){
   const auto bounds=browseBounds();
   lo=std::max(lo,bounds.first);hi=std::min(hi,bounds.second+1);
  }
  return std::clamp(hi-lo,0,limit);
 }

inline float App::positionFor(int at,int focus,float anchorY){
  if(at<0||focus<0||at>=int(lines.size())||focus>=int(lines.size()))return anchorY+(at>focus?1:-1)*(height+200);
  float y=anchorY;int from=std::min(at,focus),to=std::max(at,focus);
  auto bounds=browseIndex>=0?browseBounds():std::make_pair(-1,-1);auto included=[&](int n){return browseIndex<0||(n>=bounds.first&&n<=bounds.second);};
  for(int n=from;n<to;n++)if(included(n))y+=(at>focus?1:-1)*(group(n).renderedHeight(groupScale(n,focus))+GroupGap);
  return y;
 }

inline void App::roles(bool captureRelease){
  double now=motionNow(),time=current()+offset;
  for(auto&item:groups){auto&g=item.second;bool active=item.first==index;
   if(!captureRelease||browseIndex>=0||active!=g.active)g.releaseZoom=0;
   if(active==g.active)continue;
   if(g.active){
    if(captureRelease&&item.first<index&&canScroll(item.first)){
     g.releaseZoom=g.zoom.value(now);
     const float ref=scrollReference(g,rowWidth(g),g.releaseZoom);
     g.releaseMainPhase=horizontalPhaseAtZoom(g,time,item.first,ref);
     if(g.translated)g.releaseSubPhase=timedHorizontalPhase(g,time,item.first);
    }
    g.resetWords.clear();g.resetGlows.clear();
    if(captureRelease){
     for(size_t i=0;i<g.content->glyphs.size();++i){
      const auto&w=g.content->glyphs[i];
      g.resetWords.push_back({floatWord(time-w.time,w.duration),float(unit((time-w.time)/std::max(1.,w.duration))),wordEmphasisScale(g,i,time,now)});
      if((w.longNote||w.emphasize)&&time>w.time&&time<w.time+w.duration){
       const double elapsed=time-w.time;
       const float tail=w.longNote?longNoteGlow(elapsed,w.duration):0.f;
        const float emphasis=w.emphasize?emphasisGlow(elapsed,w.duration,w.lineTail):0.f;
       if(tail>0.f||emphasis>0.f)g.resetGlows.push_back({i,tail,emphasis,elapsed>=w.duration*.35?LongNoteFadeOut:200.});
      }
     }
     g.resetAt=now;
    }
   }else{
    g.resetGlows.clear();
   }
   g.active=active;g.mainAlpha.target(active?1.f:.4f,now);g.subAlpha.target(active?.8f:.4f,now);
  }
 }

inline void App::beginFlight(int desired,int playbackIndex){
  if(lines.empty()||focusIndex<0)return;if(playbackIndex<0&&preludePreview>=0)desired=preludePreview;desired=std::max(0,std::min(int(lines.size())-1,desired));double now=animationWall(),motionTime=motionNow();bool sourcePrelude=flight.rows.empty()&&lyricView()==LyricView::Prelude,sourceBrowse=browseIndex>=0;int sourceFocus=std::max(0,std::min(int(lines.size())-1,focusIndex));
  // Only the destination rows need exact heights before we know what is visible.
  group(desired);
  if(playbackIndex>=0&&playbackIndex!=desired)group(playbackIndex);
  if(secondaryRowHeight<=0)secondaryRowHeight=layout(L"Ag",secondaryFormat.get()).height;
  std::vector<float> heights(lines.size()),prefix(lines.size()+1),sourcePrefix(lines.size()+1);auto bounds=sourceBrowse?browseBounds():std::make_pair(-1,-1);float context=contextFontSize/currentFontSize;
  for(size_t i=0;i<lines.size();i++){
   const auto&cached=lyricLayouts[i];const bool translated=translation&&!lines[i].translation.empty();
   float measured=i<measuredHeights.size()?(translated?measuredHeights[i].second:measuredHeights[i].first):0;
   heights[i]=cached?cached->height(translated):measured>0?measured:mainRowHeight+(translated?TranslationGap+secondaryRowHeight:0);
   const float step=heights[i]*context+GroupGap;prefix[i+1]=prefix[i]+step;sourcePrefix[i+1]=sourcePrefix[i]+(!sourceBrowse||(int(i)>=bounds.first&&int(i)<=bounds.second)?step:0);
  }
  auto previous=std::move(flight);auto previousPhase=previous.phase(now);flight=LyricFlight();flight.rows.resize(lines.size());flight.focus=desired;flight.playbackIndex=playbackIndex;flight.curve=lineCurve;flight.stagger=stagger&&desired!=sourceFocus;flight.prelude=playbackIndex<0;int direction=desired>=sourceFocus?1:-1;
  float destinationAnchor=lyricAnchor()+(flight.prelude?mainRowHeight+GroupGap:0),sourceAnchor=layoutAnchor;
  for(size_t i=0;i<lines.size();i++){
   auto&r=flight.rows[i];r.height=heights[i];r.bucket=std::max(-4,std::min(4,int(i)-desired))*direction+4;
   r.from={sourceAnchor+sourcePrefix[i]-sourcePrefix[sourceFocus]+(!sourcePrelude&&int(i)>sourceFocus?heights[sourceFocus]*(1-context):0),!sourcePrelude&&int(i)==sourceFocus?1.f:context,int(i)==index?1.f:.4f,int(i)==index?.8f:.4f,1.f};
   if(previous.rows.size()==lines.size())r.from=previous.sample(previous.rows[i],previousPhase);
   else{auto found=groups.find(int(i));if(found!=groups.end()&&found->second.placed&&((!sourcePrelude&&std::abs(int(i)-sourceFocus)<=6)||groupVisible(found->second,motionTime))){const auto&g=found->second;r.from={g.y.value(motionTime),g.zoom.value(motionTime),g.mainAlpha.value(motionTime),g.subAlpha.value(motionTime),g.opacity};}}
   r.to={destinationAnchor+prefix[i]-prefix[desired]+(!flight.prelude&&int(i)>desired?heights[desired]*(1-context):0),!flight.prelude&&int(i)==desired?1.f:context,int(i)==playbackIndex?1.f:.4f,int(i)==playbackIndex?.8f:.4f,1.f};
  }
 }

inline void App::applyFlight(double now){
  auto phase=flight.phase(now);
  // Preserve the visible-first ordering and cap without scanning every row twice.
  std::array<int,32> margin{};size_t count=0;
  std::array<int,32> ids{};size_t used=0;
  for(size_t i=0;i<flight.rows.size();++i){
   auto&r=flight.rows[i];r.point=flight.sample(r,phase);
   float top=r.point.y,bottom=top+r.height*r.point.zoom;
   if(bottom>=viewportTop&&top<=viewportBottom){if(used<ids.size())ids[used++]=int(i);}
   else if(count<margin.size()&&bottom>=viewportTop-mainRowHeight*2&&top<=viewportBottom+mainRowHeight*2)margin[count++]=int(i);
  }
  for(size_t i=0;i<count&&used<ids.size();++i)ids[used++]=margin[i];
  auto add=[&](int id){
   if(id>=0&&id<int(lines.size())&&used<ids.size()&&std::find(ids.begin(),ids.begin()+used,id)==ids.begin()+used)ids[used++]=id;
  };
  add(flight.focus);add(flight.playbackIndex);
  const auto end=ids.begin()+used;
  for(auto it=groups.begin();it!=groups.end();){
   if(std::find(ids.begin(),end,it->first)==end)it=groups.erase(it);
   else ++it;
  }
  auto interludeBounds=browseBounds();
  for(auto it=ids.begin();it!=end;++it){int id=*it;auto&g=group(id);const auto&p=flight.rows[id].point;g.y.snap(p.y);g.zoom.snap(p.zoom);g.mainAlpha.snap(p.mainAlpha);g.subAlpha.snap(p.subAlpha);g.opacity=p.opacity;g.placed=true;g.active=id==index;g.middleInterlude=interludeBounds.first>=0&&id>interludeBounds.first&&id<interludeBounds.second&&isInterlude(g);}
  focusIndex=flight.focus;layoutAnchor=lyricAnchor()+(flight.prelude?mainRowHeight+GroupGap:0);layoutDirty=false;
  // Keep layout work from consuming the first frames of the transition.
  if(flight.firstFrame){flight.started=animationWall();flight.firstFrame=false;}
 }

inline void App::seekTo(double target){
  target=std::max(0.,duration>0?std::min(duration,target):target);bool canFly=renderVisible&&!untimed&&valid&&!lines.empty()&&focusIndex>=0&&!groups.empty();
  for(auto&item:groups){item.second.releaseZoom=0;item.second.resetWords.clear();item.second.resetGlows.clear();}
  if(canFly){
   const double time=target+offset;
   const int actual=rowAt(time);
   const int desired=playing&&stagger?rowAt(time+StaggerLeadMs):actual;
   beginFlight(std::max(0,desired),actual);
  }else flight=LyricFlight();
  if(browseIndex>=0&&!untimed)stopBrowsing();returnFromBrowse=false;error.clear();snapRow=!canFly;position=target;anchor=nowMs();valid=true;layoutDirty=true;
 }

inline void App::reflow(int desired,bool animate,bool captureRelease){
  if(lines.empty()){groups.clear();focusIndex=-1;transitionActive=false;layoutDirty=false;return;}
  desired=std::max(0,std::min(int(lines.size())-1,desired));int previous=focusIndex;
  std::vector<int>wanted;auto add=[&](int n){if(n>=0&&n<int(lines.size())&&std::find(wanted.begin(),wanted.end(),n)==wanted.end())wanted.push_back(n);};
  add(desired);group(desired);
  float newAnchor=rowAnchor();
  std::map<int,float>targets;targets[desired]=newAnchor;
  auto bounds=browseIndex>=0?browseBounds():std::make_pair(-1,-1);
  auto included=[&](int n){return browseIndex<0||(n>=bounds.first&&n<=bounds.second);};
  int before=desired,after=desired,prevUp=desired,prevDown=desired;float yUp=newAnchor,yDown=newAnchor;bool up=true,down=true;
  // Fill the viewport plus a row of overscan, retaining a bounded working set.
  while((up||down)&&wanted.size()<28){for(int direction:{-1,1}){bool&more=direction<0?up:down;int&at=direction<0?before:after;if(!more)continue;
   at=browseIndex>=0?browseNeighbor(at,direction):at+direction;if(at<0||at>=int(lines.size())){more=false;continue;}
   add(at);auto&g=group(at);
   float y=0;
   if(direction<0){
    if(at==prevUp-1)yUp-=included(at)?(g.renderedHeight(groupScale(at,desired))+GroupGap):0.f;
    else yUp=positionFor(at,desired,newAnchor);
    prevUp=at;y=yUp;
   }else{
    if(at==prevDown+1){const auto&pg=group(prevDown);yDown+=included(prevDown)?(pg.renderedHeight(groupScale(prevDown,desired))+GroupGap):0.f;}
    else yDown=positionFor(at,desired,newAnchor);
    prevDown=at;y=yDown;
   }
   targets[at]=y;
   more=direction<0?y+g.renderedHeight(groupScale(at,desired))>=viewportTop-mainRowHeight:y<=viewportBottom+mainRowHeight;
  }}
  for(int d=-2;d<=2;d++)add(index+d);
  for(int n:wanted)group(n);
  double now=motionNow();int direction=desired>=previous?1:-1;
  for(int n:wanted){auto&g=group(n);g.opacity=1;
   if(!g.placed){int initial=previous>=0&&animate?previous:desired;g.y.snap(positionFor(n,initial,previous>=0&&animate?layoutAnchor:newAnchor));g.zoom.snap(groupScale(n,initial));g.placed=true;}
   auto itTarget=targets.find(n);
   float target=itTarget!=targets.end()?itTarget->second:positionFor(n,desired,newAnchor);
   if(animate){double delay=browseIndex>=0||returnFromBrowse||previous==desired?0:rnpDelay(n-desired,direction,stagger),duration=browseIndex>=0?250:500;
    if(lineCurve==LineCurveSpring){
     const bool isBrowse=browseIndex>=0;
     const SpringParams ySpring=isBrowse?SpringParams{.7,160.,21.,.02}:(stagger?SpringParams{.9,72.,15.,.02}:SpringParams{.9,90.,12.,.02});
     const SpringParams zSpring=isBrowse?SpringParams{1.2,160.,24.,.0002}:SpringParams{2.,100.,25.,.0002};
     g.y.targetSpring(target,now,delay,ySpring);g.zoom.targetSpring(groupScale(n,desired),now,delay,zSpring);
    }else{
     g.y.target(target,now,delay,duration,lineCurve);g.zoom.target(groupScale(n,desired),now,delay,duration,lineCurve);
    }
   }else{g.y.snap(target);g.zoom.snap(groupScale(n,desired));}
  }
  layoutAnchor=newAnchor;focusIndex=desired;
  updateWarmupRange();
  for(auto it=groups.begin();it!=groups.end();){
   bool keep=std::find(wanted.begin(),wanted.end(),it->first)!=wanted.end();float y=it->second.y.value(now);
   if(!keep&&(!animate||!it->second.y.active(now)||y+it->second.renderedHeight(it->second.zoom.value(now))<viewportTop-8||y>viewportBottom+8))it=groups.erase(it);else ++it;
  }
  while(groups.size()>32){auto farthest=groups.end();for(auto it=groups.begin();it!=groups.end();++it)if(it->first!=index&&(farthest==groups.end()||std::abs(it->first-desired)>std::abs(farthest->first-desired)))farthest=it;if(farthest==groups.end())break;groups.erase(farthest);}
  auto interludeBounds=browseIndex>=0?bounds:browseBounds();
  for(auto&item:groups)item.second.middleInterlude=interludeBounds.first>=0&&item.first>interludeBounds.first&&item.first<interludeBounds.second&&isInterlude(item.second);
  if(previous!=desired){rowSince=now;layoutChanges++;}
  roles(captureRelease);layoutDirty=false;
 }

inline void App::updatePlaceholders(){
  if(lines.empty())preludeDots=InterludeAnimation();
  const wchar_t*message=L"等待歌词";
  if(lyricMode=="loading")message=L"正在获取歌词";
  else if(lyricMode=="empty")message=L"暂无歌词";
  else if(lyricMode=="instrumental")message=L"纯音乐";
  else if(lyricMode=="unsupported")message=L"暂无在线歌词";
  else if(lyricMode=="error")message=L"歌词获取失败";
  placeholder=layout(message,mainFormat.get());
  preludePreview=-1;for(size_t i=0;i<lines.size();i++){const auto&line=lines[i];if(!line.isInterlude&&(!line.text.empty()||!line.translation.empty()||std::any_of(line.words.begin(),line.words.end(),[](const Word&w){return !w.text.empty();}))){preludePreview=int(i);break;}}
 }
