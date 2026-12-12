// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline void App::freezeConnection(){
  if(connectionStale)return;
  position=current();anchor=nowMs();playing=false;connectionStale=true;
  cancelSeek();flight=LyricFlight();error="disconnected";update();
 }

inline void App::receive(const Json&m){
  const auto type=m["type"].s();
  if(type=="hello")sync.begin(m);
  else if(!sync.accept(m))return;
  received=nowMs();
  if(type=="snapshot"&&sync.v2){
   applySnapshot(m);
   return;
  }
  applyMessage(m);
 }

inline void App::applySnapshot(const Json& snapshot){
  const auto& items=snapshot["items"].array;
  if(items.empty()||items.size()>8)return;
  static const std::array<std::string,8> order={"track","like","lyrics","clock","font","style","background","window"};
  auto it=order.begin();
  std::string snapshotSong=songId;
  for(const auto& item:items){
   it=std::find(it,order.end(),item["type"].s());
   if(it==order.end())return;
   if(*it=="track")snapshotSong=item["id"].s();
   if((*it=="lyrics"||*it=="clock"||*it=="like")&&item["songId"].s()!=snapshotSong)return;
   ++it;
  }
  sync.batching=true;
  try{for(const auto& item:items)applyMessage(item);}
  catch(...){sync.batching=false;throw;}
  sync.batching=false;
  update();scheduleLayoutWarmup();
  report("host-state");
 }

inline void App::applyMessage(const Json&m){
  const auto type=m["type"].s();
  if(type=="hello"){cancelSeek();connectionStale=false;if(error=="disconnected")error.clear();update();}
  else if(type=="ping"){if(connectionStale||error=="disconnected"){connectionStale=false;if(error=="disconnected")error.clear();update();}}
  else if(type=="track"){
   auto id=m["id"].s();
   const auto nextTitle=widen(m["title"].s()),nextArtist=widen(m["artist"].s());
   const bool metaChanged=id!=songId||nextTitle!=title||nextArtist!=artist;
   if(id!=songId){
    KillTimer(hwnd,LayoutWarmupTimer);nextLayoutToWarm=0;
    flight=LyricFlight();stopBrowsing();songId=id;groups.clear();resetLayoutCache();graphics.clearRowTextures();
    focusIndex=-999;layoutDirty=true;snapRow=true;cancelSeek();lines.clear();nextVocalTimes.clear();lyricMode="waiting";untimed=false;resetTrack();updatePlaceholders();index=-999;revision=0;liked=false;likeAvailable=false;error.clear();
   }
   title=nextTitle;artist=nextArtist;duration=std::max(0.,m["duration"].n());
   if(metaChanged)rebuildMeta();
   auto cover=widen(m["cover"].s());if(cover!=coverUrl)loadCover(cover);update();
  }
  else if(type=="like"){
   if(m["songId"].kind==Json::String&&!m["songId"].s().empty()&&m["songId"].s()!=songId)return;
   const bool nextLiked=m["liked"].b(),nextAvail=m["available"].b();
   if(nextLiked!=liked||nextAvail!=likeAvailable){
    liked=nextLiked;likeAvailable=nextAvail;
    invalidate(Controls);
   }
  }
  else if(type=="lyrics"){
   if(m["songId"].s()!=songId){error="song-mismatch";report("lyrics-ack",false);return;}
   if(sync.v2&&!sync.batching&&m["revision"].n()<revision){report("lyrics-ack",false);return;}
   std::vector<Line> next;for(const auto&raw:m["lines"].array){if(next.size()>=5000)break;if(raw.kind!=Json::Object)continue;Line line;line.time=std::max(0.,raw["time"].n());line.duration=std::max(0.,raw["duration"].n());line.text=widen(raw["text"].s());line.isInterlude=raw["isInterlude"].b();line.translation=widen(raw["translation"].s());for(const auto&w:raw["words"].array){if(line.words.size()>=500)break;if(w.kind!=Json::Object)continue;line.words.push_back({widen(w["text"].s()),w["time"].n(),std::max(1.,w["duration"].n(1)),w["longNote"].b(),w["lineTail"].b(),w["emphasize"].b()});}if(line.text.empty())for(const auto&w:line.words)line.text+=w.text;next.push_back(std::move(line));}
   const auto mode=m["mode"].s();
   bool nextUntimed=!next.empty()&&mode=="untimed";
   std::string nextMode=nextUntimed?"untimed":"timed";
   if(next.empty()){
    nextMode="empty";
    if(mode=="loading"||mode=="instrumental"||mode=="unsupported"||mode=="error")nextMode=mode;
   }
   bool modeChanged=nextMode!=lyricMode;lyricMode=std::move(nextMode);
   if(!nextUntimed)std::stable_sort(next.begin(),next.end(),[](const Line&a,const Line&b){return a.time<b.time;});
   bool contentChanged=next!=lines||nextUntimed!=untimed;
   if(contentChanged){if(nextUntimed!=untimed){stopBrowsing();focusIndex=-999;snapRow=true;}untimed=nextUntimed;bool same=index>=0&&index<int(lines.size())&&index<int(next.size())&&lines[index].time==next[index].time&&lines[index].text==next[index].text;
    measuredHeights.resize(next.size());
    for(size_t i=0;i<next.size();++i)
     if(i>=lines.size()||!(lines[i]==next[i]))measuredHeights[i]={};
    flight=LyricFlight();lines=std::move(next);rebuildNextVocalTimes();layoutDirty=true;if(!same)snapRow=true;
    lyricLayouts.resize(lines.size());
    for(size_t i=0;i<lyricLayouts.size();++i)if(lyricLayouts[i]&&!(lyricLayouts[i]->model==lines[i]))lyricLayouts[i].reset();
    nextLayoutToWarm=warmEnd=0;
   }
   if(contentChanged||modeChanged)updatePlaceholders();
   revision=m["revision"].n();error.clear();
   if(contentChanged||modeChanged)update();
   if(contentChanged)scheduleLayoutWarmup();
   report("lyrics-ack");
  }else if(type=="clock"){
   if(!acceptsClock(m,songId))return;
   const auto seekState=m["seekState"].s();
   const bool stateChange=sync.batching||connectionStale||!seekState.empty()||!error.empty()||
      playing!=m["playing"].b()||valid!=m["valid"].b()||offset!=m["offset"].n()||
      (m["duration"].n()>0&&m["duration"].n()!=duration);
   const double drift=std::abs(current()-m["position"].n());
   const bool steady=!stateChange&&!layoutDirty&&!snapRow&&flight.rows.empty()&&!manualTransition;
   // Let active animation timers paint small corrections. For settled lines
   // adjust the next deadline only when neither focus nor row would change.
   const bool following=steady&&playing&&valid&&browseIndex<0&&index>=0&&index<int(lines.size());
   const double nextTime=m["position"].n()+offset;
   const bool sameRow=following&&rowAt(nextTime)==index&&rowAt(nextTime+(stagger?200:0))==focusIndex;
   if(seekState=="confirmed"||seekState=="failed")cancelSeek();
   double incoming=std::max(0.,m["position"].n());bool changed=std::abs(incoming-current())>1500;
   bool animate=!untimed&&valid&&m["valid"].b()&&seekState!="failed"&&seekState!="pending"&&(changed||seekState=="confirmed");
   connectionStale=false;if(error=="disconnected")error.clear();
   playing=m["playing"].b();offset=m["offset"].n();if(m["duration"].n()>0)duration=m["duration"].n();
   bool becomeValid=!valid&&m["valid"].b();
   // Retain the displayed geometry before accepting the new playback anchor.
   if(animate)seekTo(incoming);else{if((becomeValid||(valid&&changed))&&flight.rows.empty())snapRow=true;position=incoming;anchor=nowMs();}
   valid=m["valid"].b();
   const bool duplicate=steady&&drift<.01;
   const bool nextFrameSoon=sameRow&&drift<20&&frameRunning&&framePeriod<=100;
   if(!duplicate&&!nextFrameSoon){
    if(sameRow&&drift<20&&!hover&&lines[index].words.empty()&&!isInterlude(lines[index])&&
       (!frameRunning||framePeriod>200))invalidate(Deadline);
    else update();
   }
   // Legacy clients expect a reply for each sample. In v2, acknowledge
   // changes immediately and keep the diagnostic mirror fresh at 1 Hz.
   if(!sync.batching&&bridge&&(!sync.v2||stateChange||changed||sync.lastReport<0||received-sync.lastReport>=1000)){
    bridge->send(state("host-state"),sync.v2&&!stateChange&&!changed,sync.generation);
    sync.lastReport=received;
   }
  }
  else if(type=="style"){
   int curve=lineCurve;
   if(m["curve"].kind==Json::Number){const double v=m["curve"].n();if(std::isfinite(v)&&std::floor(v)==v&&v>=0&&v<=LineCurveSpring)curve=int(v);}
   const bool wave=m["stagger"].kind==Json::Bool?m["stagger"].b():stagger;
   int highlight=wordMode;
   if(m["wordMode"].kind==Json::Number){const double v=m["wordMode"].n();if(std::isfinite(v)&&std::floor(v)==v&&(v==0||v==1))highlight=int(v);}
   const bool curveChanged=curve!=lineCurve,staggerChanged=wave!=stagger,wordModeChanged=highlight!=wordMode;
   if(curveChanged)lineCurve=curve;
   if(staggerChanged)stagger=wave;
   if(wordModeChanged)wordMode=highlight;
   if(staggerChanged){if(!manualTransition)update();}
   else if(wordModeChanged)invalidate(Controls);
  }
  else if(type=="font"){if(m["size"].kind==Json::Number)setLyricFontSize(m["size"].n());report("host-state");}
  else if(type=="background"){if(readBackground(m))invalidate(Settings|Scene);report("background-state");}
  else if(type=="window"){
   bool changed=false;
   if(m["translation"].kind==Json::Bool&&m["translation"].b()!=translation){
    translation=m["translation"].b();layoutDirty=true;changed=true;
   }
   if(m["top"].kind==Json::Bool&&m["top"].b()!=top){
    const bool previous=top;setTop(m["top"].b());if(top!=previous)changed=true;
   }
   const double nextFps=m["fps"].n();
   if((nextFps==30||nextFps==60)&&nextFps!=fps){fps=int(nextFps);changed=true;}
   if(changed)invalidate(Settings|Scene);
   report("window-state");
  }
  else if(type=="show"){ShowWindow(hwnd,SW_SHOWNOACTIVATE);constrain();}
  else if(type=="unlock"){setThrough(false);update();}
  else if(type=="reset"){setThrough(false);SetWindowPos(hwnd,nullptr,int(80*scale()),int(80*scale()),int(360*scale()),int(130*scale()),SWP_NOZORDER|SWP_NOACTIVATE);ShowWindow(hwnd,SW_SHOWNOACTIVATE);save();update();}
  else if(type=="exit")DestroyWindow(hwnd);
  else if(type=="capture")capture();
  else if(type=="test-wheel"&&!capturePath.empty()){POINT p{int(std::round(m["x"].n()*scale())),int(std::round(m["y"].n()*scale()))};ClientToScreen(hwnd,&p);message(WM_MOUSEWHEEL,MAKEWPARAM(0,SHORT(clamp(m["delta"].n(),-12000,12000))),MAKELPARAM(p.x,p.y));report("test-wheel-ack",true,true);}
  else if(type=="test-click"&&!capturePath.empty()){int x=int(std::round(m["x"].n()*scale())),y=int(std::round(m["y"].n()*scale()));message(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));report("test-click-ack",true,true);}
  else if(type=="inspect"&&!capturePath.empty())report("inspection",true,true);
  else if(type=="test-settings"&&!capturePath.empty()){
   if(m["motionWall"].kind==Json::Number){testWall=true;testWallMs=m["motionWall"].n();}
   if(m["freezeClock"].kind==Json::Bool)freezePlayback=m["freezeClock"].b();
   if(m["width"].kind==Json::Number&&m["height"].kind==Json::Number)SetWindowPos(hwnd,nullptr,0,0,int(clamp(m["width"].n(),360,900)*scale()),int(clamp(m["height"].n(),MinWindowHeight,240)*scale()),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
   if(m["hover"].kind==Json::Bool)hover=m["hover"].b();
   if(m["translation"].kind==Json::Bool&&translation!=m["translation"].b()){translation=m["translation"].b();layoutDirty=true;}
   if(m["through"].kind==Json::Bool)setThrough(m["through"].b());
   if(m["fps"].kind==Json::Number)fps=m["fps"].n()==60?60:30;
   if(m["top"].kind==Json::Bool)setTop(m["top"].b());
   syncHoverTransition(true);
   update();report("test-settings-ack",true,true);
  }
 }
