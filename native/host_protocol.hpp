// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline Json App::state(const std::string&type,bool accepted){
  Json j=Json::obj();j["type"]=type;j["accepted"]=accepted;j["songId"]=songId;j["lyricCount"]=int(lines.size());j["lyricStatus"]=lyricMode;j["hasClock"]=hasClock;j["revision"]=revision;j["positionMs"]=current();j["playing"]=playing;j["clockValid"]=valid;j["seekPending"]=seeking();j["seekRequest"]=double(seekRequest);j["error"]=error;j["connectionStale"]=connectionStale;j["ownerMonitored"]=ownerProcess.monitored();
  j["protocol"]=sync.v2?2:1;
  j["flipModel"]=target.flip();
  j["sharedBackgroundTexture"]=fluid.sharedOutput()!=nullptr;
  j["backgroundBackend"]=fluid.backend(background.mode);j["backgroundGpuReady"]=fluid.gpuReady();
  if(!fluid.gpuError.empty())j["backgroundGpuError"]=fluid.gpuError;
  if(type=="background-state")j["background"]=backgroundState();
  else if(type=="window-state"){j["showTime"]=showTime;j["opacity"]=opacity;j["opacityEnabled"]=opacityEnabled;j["translation"]=translation;j["top"]=top;j["fps"]=fps;}
  return j;
 }

inline Json App::diagnostics(const std::string&type,bool accepted){
  const double now=motionNow(),wall=animationWall();
  Json j=state(type,accepted);
  j["currentLineIndex"]=index;
  j["index"]=index;
  j["frameRunning"]=frameRunning;
  j["intervalMs"]=int(intervalMs);
  j["renderCalls"]=double(renderCalls);
  j["lineBuildCalls"]=double(lineBuildCalls);
  j["backend"]="Direct2D/DirectWrite";
  j["hardware"]=hardware;
  j["renderVisible"]=renderVisible;
  j["through"]=through;
  j["top"]=top;
  j["windowTopmost"]=(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
  j["windowNoActivate"]=(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_NOACTIVATE)!=0;
  j["fps"]=fps;
  j["fontSize"]=currentFontSize;
  j["systemMoving"]=systemMoving;
  j["frameScheduler"]=frameTimer&&(!systemMoving||modalFrames.active())?(systemMoving?"waitable-posted":"waitable-deadline"):"window-timer";
  j["coverLoaded"]=!cover.pixels.empty();
  j["dpi"]=double(dpi);
  j["coverLeftPx"]=std::round(artBounds.left*scale());
  j["coverTopPx"]=std::round(artBounds.top*scale());
  j["coverSidePx"]=std::round(artSize*scale());
  j["coverRadiusPx"]=std::round(artRadius*scale());
  j["windowHeightPx"]=std::round(height*scale());
  j["iconBackend"]="vector";
  j["windowWidthPx"]=std::round(width*scale());
  j["barLeftPx"]=transport.left*scale();
  j["barRightPx"]=transport.right*scale();
  j["controlYPx"]=transport.y*scale();
  j["previousPx"]=transport.previous*scale();
  j["playPx"]=transport.play*scale();
  j["nextPx"]=transport.next*scale();
  j["rowStartedMs"]=rowSince;
  j["focusIndex"]=focusIndex;
  j["browsing"]=browseIndex>=0;
  j["browseIndex"]=browseIndex;
  j["browseRemainingMs"]=browseIndex>=0?std::max(0.,browseUntil-wall):0;
  j["groupCacheLimit"]=32;
  j["transitionActive"]=transitionActive;
  j["transitionProgress"]=unit((now-rowSince-200)/500);
  j["transitionMode"]=transitionActive?"group-scroll":"none";
  j["animationTimeMs"]=now;
  j["retainedRows"]=int(groups.size());
  j["layoutChanges"]=double(layoutChanges);
  j["lookaheadMs"]=stagger?StaggerLeadMs:0;
  j["stagger"]=stagger;
  j["curve"]=lineCurve;
  j["wordMode"]=wordMode;
  j["rowTextureBuilds"]=double(graphics.rowTextureBuilds);
  j["viewportTop"]=viewportTop;
  j["viewportBottom"]=viewportBottom;
  j["groupGap"]=GroupGap;
  j["layoutAnchor"]=layoutAnchor;
  j["groups"].kind=Json::Array;
  for(const auto&item:groups){const auto&g=item.second;const float zoom=g.zoom.value(now);Json v=Json::obj();
   v["index"]=item.first;
   v["identity"]=double(g.identity);
   v["text"]=narrow(g.content->model.text);
   v["translation"]=g.translated?narrow(g.content->model.translation):"";
   v["top"]=g.y.value(now);
   v["target"]=g.y.to;
   v["startAt"]=g.y.start;
   v["durationMs"]=g.y.duration;
   v["height"]=g.renderedHeight(1.f);
   v["scale"]=zoom;
   v["scaleTarget"]=g.zoom.to;
   v["scaleStartAt"]=g.zoom.start;
   v["scaleDurationMs"]=g.zoom.duration;
   v["renderedHeight"]=g.renderedHeight(zoom);
   v["fontSize"]=currentFontSize*zoom;
   v["translationFontSize"]=g.translated?translationFontSize*zoom:0.f;
   v["rendered"]=groupVisible(g,now);
   v["mainHeight"]=g.content->mainHeight;
   v["subOffset"]=g.subtitleOffset(zoom);
   v["mainAlpha"]=g.mainAlpha.value(now);
   v["subAlpha"]=g.subAlpha.value(now);
   v["active"]=g.active;
   j["groups"].array.push_back(std::move(v));
  }
  j["seekFlight"]=!flight.rows.empty();
  if(!flight.rows.empty()){
   j["transitionMode"]="seek-flight";
   j["transitionActive"]=true;
   j["transitionProgress"]=unit((wall-flight.started)/(500+(flight.stagger?400:0)));
  }
  j["background"]=backgroundState();
  j["backgroundAnimating"]=backgroundAnimating();
  j["backgroundFrameBuilds"]=double(fluid.revision);
  if(j["backgroundGpuError"].kind==Json::Null)j["backgroundGpuError"]="";
  j["backgroundTimeMs"]=backgroundClock.time(wall);
  const bool hasRow=index>=0&&index<int(lines.size());
  j["first"]=hasRow?narrow(lines[index].text):"";
  std::string second;
  if(hasRow){
   if(translation&&!lines[index].translation.empty())second=narrow(lines[index].translation);
   else if(index+1<int(lines.size()))second=narrow(lines[index+1].text);
  }
  j["second"]=second;
  return j;
 }

inline void App::report(const std::string&type,bool accepted,bool detailed){if(bridge)bridge->send(detailed?diagnostics(type,accepted):state(type,accepted),false,sync.generation);}

inline void App::command(const std::string&action,double pos){if(!bridge)return;Json j=Json::obj();j["type"]="command";j["action"]=action;j["position"]=pos;if(action=="seek"){j["requestId"]=double(seekRequest);j["songId"]=songId;}bridge->send(j,false,sync.generation);}
