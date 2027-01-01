// MiniLyrics. GPL-3.0-or-later. Owned popups stay independent of the main window alpha.
#pragma once
inline LRESULT CALLBACK App::popupProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 if(msg==WM_NCCREATE){
  SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
 }
 auto*a=reinterpret_cast<App*>(GetWindowLongPtrW(w,GWLP_USERDATA));
 if(!a)return DefWindowProcW(w,msg,wp,lp);
 const bool button=w==a->unlockButton;
 switch(msg){
 case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
 case WM_ERASEBKGND:return 1;
 case WM_PAINT:{
  PAINTSTRUCT ps{};auto dc=BeginPaint(w,&ps);a->paintPopup(w,dc,button);EndPaint(w,&ps);return 0;
 }
 case WM_SETCURSOR:if(button){SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}break;
 case WM_MOUSEMOVE:
  if(button&&!a->unlockHot){
   a->unlockHot=true;
   TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,w,0};TrackMouseEvent(&track);
   SetLayeredWindowAttributes(w,0,238,LWA_ALPHA);InvalidateRect(w,nullptr,FALSE);
  }
  return 0;
 case WM_MOUSELEAVE:
  if(button){a->unlockHot=false;SetLayeredWindowAttributes(w,0,146,LWA_ALPHA);InvalidateRect(w,nullptr,FALSE);}
  return 0;
 case WM_LBUTTONDOWN:if(button)SetCapture(w);return 0;
 case WM_LBUTTONUP:
  if(button&&GetCapture()==w){
   ReleaseCapture();RECT box{};GetClientRect(w,&box);
   if(a->through&&PtInRect(&box,POINT{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})){
    a->setThrough(false);a->update();
   }
  }
  return 0;
 case WM_CLOSE:return 0;
 }
 return DefWindowProcW(w,msg,wp,lp);
}

inline HWND App::createPopup(bool button){
 WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.hInstance=GetModuleHandleW(nullptr);
 wc.lpszClassName=L"MiniLyrics.Overlay";wc.lpfnWndProc=popupProc;
 if(!RegisterClassExW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
 return CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|(button?0:WS_EX_TRANSPARENT),
  wc.lpszClassName,button?L"退出鼠标穿透":L"",WS_POPUP,0,0,0,0,hwnd,nullptr,wc.hInstance,this);
}

inline void App::paintPopup(HWND w,HDC dc,bool button){
 RECT r{};GetClientRect(w,&r);
 auto px=[&](int n){return int(std::round(n*scale()));};
 SetDCBrushColor(dc,RGB(26,30,49));auto brush=SelectObject(dc,GetStockObject(DC_BRUSH));
 SetDCPenColor(dc,RGB(75,82,107));auto pen=SelectObject(dc,GetStockObject(DC_PEN));
 const int round=px(button?12:22);
 RoundRect(dc,0,0,r.right,r.bottom,round,round);
 if(button){
  // Supersample the small, unslashed pointer so it stays legible at 100% DPI.
  HDC buffer=CreateCompatibleDC(dc);
  HBITMAP bitmap=CreateCompatibleBitmap(dc,80,80);
  if(buffer&&bitmap){
   auto old=SelectObject(buffer,bitmap);
   SelectObject(buffer,GetStockObject(NULL_PEN));
   SelectObject(buffer,GetStockObject(DC_BRUSH));
   SetDCBrushColor(buffer,RGB(31,36,56));
   RECT bounds{0,0,80,80};
   FillRect(buffer,&bounds,(HBRUSH)GetStockObject(DC_BRUSH));
   auto outline=CreatePen(PS_SOLID,int(std::round(PointerStroke*4)),RGB(255,255,255));
   auto prior=SelectObject(buffer,outline);
   POINT cursor[std::size(PointerPath)]{};
   for(size_t i=0;i<std::size(PointerPath);++i)cursor[i]={40+PointerPath[i].x,40+PointerPath[i].y};
   SelectObject(buffer,GetStockObject(NULL_BRUSH));
   Polygon(buffer,cursor,int(std::size(cursor)));
   SelectObject(buffer,prior);DeleteObject(outline);
   const int mode=SetStretchBltMode(dc,HALFTONE);
   SetBrushOrgEx(dc,0,0,nullptr);
   StretchBlt(dc,0,0,r.right,r.bottom,buffer,0,0,80,80,SRCCOPY);
   SetStretchBltMode(dc,mode);
   SelectObject(buffer,old);
  }
  if(bitmap)DeleteObject(bitmap);
  if(buffer)DeleteDC(buffer);
 }else{
  auto font=CreateFontW(-px(12),0,0,0,FW_MEDIUM,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Microsoft YaHei UI");
  auto prev=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);
  RECT line{px(12),0,r.right-px(12),r.bottom-(hintRatio>=0?px(10):0)};
  const UINT format=DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX;
  SetTextColor(dc,RGB(227,231,248));
  DrawTextW(dc,hintLabel.c_str(),-1,&line,format|(hintValue.empty()?DT_CENTER:DT_LEFT));
  if(!hintValue.empty()){
   SetTextColor(dc,RGB(255,255,255));DrawTextW(dc,hintValue.c_str(),-1,&line,format|DT_RIGHT);
  }
  if(hintRatio>=0){
   RECT bar{line.left,r.bottom-px(12),line.right,r.bottom-px(9)};
   SetDCBrushColor(dc,RGB(65,73,99));FillRect(dc,&bar,(HBRUSH)GetStockObject(DC_BRUSH));
   bar.right=bar.left+LONG((bar.right-bar.left)*clamp(hintRatio,0,1));
   SetDCBrushColor(dc,RGB(190,202,255));FillRect(dc,&bar,(HBRUSH)GetStockObject(DC_BRUSH));
  }
  SelectObject(dc,prev);DeleteObject(font);
 }
 SelectObject(dc,pen);SelectObject(dc,brush);
}

inline void App::positionPopup(HWND w,int x,int y,int widthPx,int heightPx,int radius){
 RECT old{};GetWindowRect(w,&old);
 if(old.right-old.left!=widthPx||old.bottom-old.top!=heightPx){
  auto region=CreateRoundRectRgn(0,0,widthPx+1,heightPx+1,radius,radius);
  if(region&&!SetWindowRgn(w,region,FALSE))DeleteObject(region);
 }
 SetWindowPos(w,nullptr,x,y,widthPx,heightPx,SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
 InvalidateRect(w,nullptr,FALSE);
}

inline void App::syncUnlock(){
 if(!through||!renderVisible||closing){
  if(unlockButton&&IsWindowVisible(unlockButton))ShowWindow(unlockButton,SW_HIDE);
  unlockHot=false;return;
 }
 if(!unlockButton)unlockButton=createPopup(true);
 if(!unlockButton)return; // The settings command remains available.
 RECT r{};GetWindowRect(hwnd,&r);int side=int(std::round(20*scale()));
 SetLayeredWindowAttributes(unlockButton,0,unlockHot?238:146,LWA_ALPHA);
 positionPopup(unlockButton,r.right-int(28*scale()),r.top+int(8*scale()),side,side,int(12*scale()));
}

inline void App::dismissHint(){
 KillTimer(hwnd,HintTimer);KillTimer(hwnd,FadeTimer);
 if(hintWindow)ShowWindow(hintWindow,SW_HIDE);
 hintTool=-1;
}

inline void App::showHint(std::wstring label,std::wstring value,double ratio,int hold,int slot){
 if(!renderVisible||closing)return;
 if(!hintWindow)hintWindow=createPopup(false);
 if(!hintWindow)return;
 const bool repeat=IsWindowVisible(hintWindow)&&hintTool==slot;
 hintLabel=std::move(label);hintValue=std::move(value);hintRatio=ratio;hintTool=slot;
 RECT r{};GetWindowRect(hwnd,&r);
 int w=int((slot>=0?116:ratio>=0?178:246)*scale()),h=int((ratio>=0?46:32)*scale());
 int x=(r.left+r.right-w)/2,y=(r.top+r.bottom-h)/2;
 if(slot>=0){
  x=std::min(int(r.right-8*scale())-w,int(r.right-(106-22*slot)*scale())-w/2);
  y=r.top+int(34*scale());
 }
 KillTimer(hwnd,FadeTimer);fadingOut=false;fadeStart=nowMs();
 SetLayeredWindowAttributes(hintWindow,0,repeat?244:18,LWA_ALPHA);
 positionPopup(hintWindow,x,y,w,h,int(22*scale()));
 if(!repeat)SetTimer(hwnd,FadeTimer,16,nullptr);
 SetTimer(hwnd,HintTimer,hold,nullptr);
}

inline void App::trackTool(int slot){
 if(slot>=0&&slot==quietTool)return;
 quietTool=-1;
 if(slot==pendingTool)return;
 KillTimer(hwnd,ToolTimer);pendingTool=slot;
 if(hintTool>=0)dismissHint();
 if(slot>=0)SetTimer(hwnd,ToolTimer,950,nullptr);
}

inline void App::popupTimer(UINT_PTR id){
 if(id==ToolTimer){
  KillTimer(hwnd,ToolTimer);
  if(pendingTool<0||!hover||through||dragProgress||resizing)return;
  const wchar_t*labels[]={likeAvailable?(liked?L"取消喜欢":L"喜欢"):L"暂不可用",L"返回网易云音乐",top?L"取消置顶":L"窗口置顶",L"开启鼠标穿透",L"关闭小窗"};
  showHint(labels[pendingTool],L"",-1,2400,pendingTool);
 }else if(id==HintTimer){
  KillTimer(hwnd,HintTimer);fadeStart=nowMs();fadingOut=true;SetTimer(hwnd,FadeTimer,16,nullptr);
 }else{
  const double t=clamp((nowMs()-fadeStart)/(fadingOut?180.:120.),0,1);
  if(t>=1&&fadingOut){dismissHint();return;}
  if(t>=1)KillTimer(hwnd,FadeTimer);
  if(hintWindow)SetLayeredWindowAttributes(hintWindow,0,BYTE(244*(fadingOut?1-t:t)),LWA_ALPHA);
 }
}
