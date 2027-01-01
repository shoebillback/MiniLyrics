// MiniLyrics. GPL-3.0-or-later. App member definitions.
#pragma once
inline void App::finishMenu(int choice){
  if(closing)return;
  if(choice==6){DestroyWindow(hwnd);return;}
  if(choice==7){focusMainWindow();return;}
  bool persist=false;
  switch(choice){
   case 1:translation=!translation;layoutDirty=true;persist=true;break;
   case 2:{const bool previous=top;setTop(!top);persist=top!=previous;break;}
   case 9:showTime=!showTime;persist=true;break;
   case 8:opacityEnabled=!opacityEnabled;refreshOpacity();persist=true;break;
   case 3:setThrough(!through);break;
  }
  if(choice!=3)syncHover();
  update();
  if(persist)save();
  if(choice==1||choice==2||choice==8||choice==9)report("window-state");
 }

inline void App::menu(POINT point){
  HMENU menu=CreatePopupMenu();
  AppendMenuW(menu,MF_STRING|(translation?MF_CHECKED:0),1,L"显示翻译");
  AppendMenuW(menu,MF_STRING|(showTime?MF_CHECKED:0),9,L"显示播放时间");
  AppendMenuW(menu,MF_STRING|(top?MF_CHECKED:0),2,L"置顶");
  AppendMenuW(menu,MF_STRING|(opacityEnabled?MF_CHECKED:0),8,L"启用不透明度调整");
  AppendMenuW(menu,MF_STRING|(through?MF_CHECKED:0),3,L"鼠标穿透（在插件设置中恢复）");
  AppendMenuW(menu,MF_STRING,7,L"返回主窗口");
  AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
  AppendMenuW(menu,MF_STRING,6,L"关闭小窗");
  SetForegroundWindow(hwnd);
  int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,hwnd,nullptr);
  DestroyMenu(menu);finishMenu(choice);
 }

inline LRESULT App::message(UINT msg,WPARAM wp,LPARAM lp){
  switch(msg){
   case WM_CREATE:{auto getWindowDpi=reinterpret_cast<UINT(WINAPI*)(HWND)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow")));if(getWindowDpi){UINT value=getWindowDpi(hwnd);if(value)dpi=float(value);}return 0;}
   case WM_PAINT:paint();return 0;case WM_ERASEBKGND:return 1;case WM_MOUSEACTIVATE:return windowMouseActivate(top,through);
   case Incoming:{
    std::unique_ptr<Json> value(reinterpret_cast<Json*>(lp));
    if(!closing&&(!bridge||(*value)["_connection"].n()==double(bridge->session())))receive(*value);
    return 0;
   }
   case BridgeDisconnected:if(!closing&&bridge&&!bridge->connected())freezeConnection();return 0;
   case CoverReady:{
    if(coverQueue){std::unique_ptr<CoverData> value;{std::lock_guard<std::mutex> lock(coverQueue->mutex);value=std::move(coverQueue->ready);}
     if(value)onCover(std::move(value));}
    return 0;
   }
   case FrameReady:if(systemMoving&&modalFrames.accepts(wp)&&frameArmed&&nowMs()+1>=frameDeadline){frameArmed=false;update();if(renderVisible)UpdateWindow(hwnd);}return 0;
   case WM_DISPLAYCHANGE:refreshRecoveryBudget();break;
   case WM_POWERBROADCAST:
    if(wp==PBT_APMRESUMEAUTOMATIC){refreshRecoveryBudget();return TRUE;}
    break;
   case WM_GETMINMAXINFO:{auto*limits=reinterpret_cast<MINMAXINFO*>(lp);limits->ptMinTrackSize.x=LONG(std::ceil(360.f*scale()));limits->ptMinTrackSize.y=LONG(std::ceil(MinWindowHeight*scale()));return 0;}
   case WM_WINDOWPOSCHANGED:{auto result=DefWindowProcW(hwnd,msg,wp,lp);setRenderVisible(IsWindowVisible(hwnd)&&!IsIconic(hwnd));
    if(!renderVisible){trackTool(-1);dismissHint();}
    if(through)syncUnlock();
    return result;}
   case WM_SIZE:if(wp==SIZE_MINIMIZED){setRenderVisible(false);return 0;}if(wp!=SIZE_MAXHIDE&&wp!=SIZE_MAXSHOW&&factory&&textFactory&&hwnd&&geometry()){update();if(resizing&&renderVisible)UpdateWindow(hwnd);}return 0;
   case WM_DPICHANGED:{dpi=float(HIWORD(wp));if(target)target->SetDpi(dpi,dpi);graphics.clearRowTextures();auto*rect=reinterpret_cast<RECT*>(lp);SetWindowPos(hwnd,nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS);recordNormalBounds();if(resizing){GetCursorPos(&resizeStart);RECT current{};GetWindowRect(hwnd,&current);resizeSize={current.right-current.left,current.bottom-current.top};}if(geometry())update();if(renderVisible)UpdateWindow(hwnd);return 0;}
   case WM_TIMER:
    if(wp==WheelSeekTimer){
     const double target=wheelTarget;cancelWheelSeek();
     if(target>=0&&duration>0&&valid&&!connectionStale)requestSeek(std::min(target,duration));
     return 0;
    }
    if(wp==HintTimer||wp==FadeTimer||wp==ToolTimer){popupTimer(wp);return 0;}
    if(wp==RecoveryTimer)recoverGraphics();else if(wp==1||wp==4){update();if(systemMoving&&renderVisible)UpdateWindow(hwnd);}else if(wp==3&&seeking()){cancelSeek();error="seek-timeout";update();}else if(wp==2&&!demo){if(ownerProcess.exited())DestroyWindow(hwnd);else if(!bridge||!bridge->connected()||nowMs()-received>45000)freezeConnection();}else if(wp==LayoutWarmupTimer)warmLyricLayouts();return 0;
   case WM_MOUSEWHEEL:{
    if(through||dragProgress||resizing)return 0;
    const int modifiers=GET_KEYSTATE_WPARAM(wp)&(MK_CONTROL|MK_SHIFT);
    if(modifiers==(MK_CONTROL|MK_SHIFT))return 0;
    if(modifiers==MK_SHIFT){
     if(!valid||duration<=0||connectionStale)return 0;
     seekWheel+=GET_WHEEL_DELTA_WPARAM(wp);
     int steps=seekWheel/WHEEL_DELTA;seekWheel%=WHEEL_DELTA;
     if(!steps)return 0;
     trackTool(-1);
     if(wheelTarget<0)wheelOrigin=wheelTarget=clamp(seeking()?pendingTarget:current(),0.,duration);
     wheelTarget=clamp(wheelTarget+5000.*steps,0.,duration);
     const auto delta=std::llround((wheelTarget-wheelOrigin)/1000.);
     const auto label=(delta>0?L"+":L"")+std::to_wstring(delta)+L" 秒";
     showHint(label,playbackTimestamp((long long)(wheelTarget/1000))+L" / "+playbackTimestamp((long long)(duration/1000)),wheelTarget/duration);
     SetTimer(hwnd,WheelSeekTimer,120,nullptr);
     return 0;
    }
    if(modifiers==MK_CONTROL){
     trackTool(-1);
     opacityWheel+=GET_WHEEL_DELTA_WPARAM(wp);
     int steps=opacityWheel/WHEEL_DELTA;opacityWheel%=WHEEL_DELTA;
     if(!steps)return 0;
     int next=int(clamp(opacity+5*steps,10,100));
     if(!opacityEnabled||next!=opacity){
      opacityEnabled=true;opacity=next;refreshOpacity();save();report("window-state");
     }
     showHint(L"不透明度",std::to_wstring(opacity)+L"%",opacity/100.);return 0;
    }
    if(lines.empty())return 0;POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(hwnd,&p);float x=p.x/scale(),y=p.y/scale();
    if(x<textX||x>width-12||y<viewportTop||y>viewportBottom)return 0;
    wheelRemainder+=GET_WHEEL_DELTA_WPARAM(wp);int steps=wheelRemainder/WHEEL_DELTA;wheelRemainder%=WHEEL_DELTA;if(!steps)return 0;
    int origin=browseIndex>=0?browseIndex:(untimed&&focusIndex>=0?focusIndex:index);
    int next=browseStep(origin,steps);if(next<0)return 0;flight=LyricFlight();browseIndex=next;manualTransition=manualLayoutPending=true;browseUntil=animationWall()+4000;if(!untimed)SetTimer(hwnd,4,4000,nullptr);layoutDirty=true;update();return 0;
   }
   case WM_SETCURSOR:{
    if(LOWORD(lp)==HTCLIENT&&!through){
     POINT pt{};GetCursorPos(&pt);ScreenToClient(hwnd,&pt);float x=pt.x/scale(),y=pt.y/scale();LPCWSTR id=IDC_ARROW;
     const int tb=hover?toolbarHit(x,y):-1;
     if(x>width-17&&y>height-17)id=IDC_SIZENWSE;
     else if((tb>0||(tb==0&&likeAvailable))||(hover&&y>=transport.y-14&&transport.hit(x,y)!=ControlHit::None))id=IDC_HAND;
     else if(!untimed&&y>=viewportTop&&y<=viewportBottom&&x>=textX&&x<=width-12){
      double now=motionNow();
      for(const auto&item:groups){if(!groupVisible(item.second,now))continue;float top=item.second.y.value(now);if(y>=top-2&&y<=top+item.second.renderedHeight(item.second.zoom.value(now))){id=IDC_HAND;break;}}
     }
     SetCursor(LoadCursorW(nullptr,id));return TRUE;
    }
    break;
   }
   case WM_MOUSEMOVE:{float x=GET_X_LPARAM(lp)/scale();
    trackTool(through||dragProgress||resizing?-1:toolbarHit(x,GET_Y_LPARAM(lp)/scale()));
    if(resizing){POINT point;GetCursorPos(&point);int w=int(clamp(resizeSize.cx+point.x-resizeStart.x,360*scale(),900*scale())),h=int(clamp(resizeSize.cy+point.y-resizeStart.y,MinWindowHeight*scale(),240*scale()));if(w!=geometryPixels.cx||h!=geometryPixels.cy)SetWindowPos(hwnd,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);}else if(dragProgress){dragRatio=transport.ratio(x);update();}else if(!hover&&!through&&syncHover())update();return 0;}
   case WM_MOUSELEAVE:trackTool(-1);if(!dragProgress&&!resizing&&!systemMoving&&hover){hover=false;update();}return 0;
   case WM_LBUTTONDOWN:{trackTool(-1);if(through)return 0;float x=GET_X_LPARAM(lp)/scale(),y=GET_Y_LPARAM(lp)/scale();if(x>width-17&&y>height-17){resizing=true;GetCursorPos(&resizeStart);RECT r;GetWindowRect(hwnd,&r);resizeSize={r.right-r.left,r.bottom-r.top};SetCapture(hwnd);update();return 0;}const int tb=hover?toolbarHit(x,y):-1;if(tb>=0){quietTool=tb;if(tb==0){if(likeAvailable)command("like");}else if(tb==1){focusMainWindow();}else if(tb==2){const bool previous=top;setTop(!top);if(top!=previous)save();update();report("window-state");}else if(tb==3){setThrough(true);update();}else DestroyWindow(hwnd);return 0;}
    const auto hit=hover?transport.hit(x,y):ControlHit::None;
    if(hit!=ControlHit::None){
     switch(hit){
      case ControlHit::Seek:if(duration>0){dragProgress=true;dragRatio=transport.ratio(x);SetCapture(hwnd);update();}break;
      case ControlHit::Previous:command("previous");break;case ControlHit::Play:command("play");break;case ControlHit::Next:command("next");break;default:break;
     }return 0;
    }
    if(x<textX||y<32){ReleaseCapture();SendMessageW(hwnd,WM_NCLBUTTONDOWN,HTCAPTION,0);return 0;}
    if(!untimed&&y>=viewportTop&&y<=viewportBottom&&x>=textX&&x<=width-12){for(const auto&item:groups){if(!groupVisible(item.second,motionNow()))continue;float top=item.second.y.value(motionNow());if(y>=top-2&&y<=top+item.second.renderedHeight(item.second.zoom.value(motionNow()))){requestSeek(std::max(0.,item.second.content->model.time-offset));update();break;}}}return 0;}
   case WM_LBUTTONUP:if(dragProgress){requestSeek(duration*dragRatio);dragProgress=false;ReleaseCapture();update();}if(resizing)ReleaseCapture();return 0;
   case WM_LBUTTONDBLCLK:if(GET_X_LPARAM(lp)/scale()<textX)command("play");return 0;
   case WM_CAPTURECHANGED:{bool sized=resizing;dragProgress=false;resizing=false;if(sized&&graphics.target&&!cover.pixels.empty()&&graphics.coverTargetSide!=coverDisplayPixels()){try{graphics.updateCover(cover,coverDisplayPixels());}catch(...){graphics.clear();}}syncHover();update();if(sized)save();return 0;}
   case WM_CONTEXTMENU:{trackTool(-1);POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};if(p.x==-1)GetCursorPos(&p);menu(p);return 0;}
   case WM_ENTERSIZEMOVE:stopFrames();if(frameTimer)WaitForSingleObject(frameTimer,0);systemMoving=true;modalFrames.start(hwnd,frameTimer,FrameReady);update();return 0;
   case WM_EXITSIZEMOVE:systemMoving=false;stopFrames();modalFrames.stop();syncHover();update();save();return 0;
   case WM_CLOSE:DestroyWindow(hwnd);return 0;
   case WM_DESTROY:try{if(bridge)bridge->finish();}catch(...){}closing=true;systemMoving=false;stopFrames();modalFrames.stop();save();KillTimer(hwnd,1);KillTimer(hwnd,2);KillTimer(hwnd,3);KillTimer(hwnd,4);KillTimer(hwnd,LayoutWarmupTimer);KillTimer(hwnd,RecoveryTimer);stopCoverWorker();PostQuitMessage(0);return 0;
  }return DefWindowProcW(hwnd,msg,wp,lp);
 }
