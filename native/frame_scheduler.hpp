// MiniLyrics. GPL-3.0-or-later.
#pragma once
// One-shot high precision deadlines with a WM_TIMER fallback during modal moves.
struct FrameScheduler {
 HANDLE frameTimer=nullptr;
 bool frameArmed=false,frameRunning=false;
 double frameDeadline=0,framePeriod=0;
 UINT intervalMs=200;
 void cancelFrames(HWND hwnd){
  if(frameRunning||frameArmed){
   KillTimer(hwnd,1);
   if(frameTimer)CancelWaitableTimer(frameTimer);
  }
  frameArmed=frameRunning=false;
  frameDeadline=0;
 }
 void arm(HWND hwnd,ModalFrames& modalFrames,bool systemMoving,double wanted){
  if(frameTimer&&(!systemMoving||modalFrames.active())){
   bool same=frameRunning&&wanted<=200&&std::abs(framePeriod-wanted)<.001;if(same&&frameArmed)return;
   double now=nowMs();if(!same||frameDeadline<=0)frameDeadline=now+wanted;else{frameDeadline+=wanted;if(now-frameDeadline>wanted*2)frameDeadline=now+wanted;}
   LARGE_INTEGER due;due.QuadPart=-LONGLONG(std::max(.2,frameDeadline-now)*10000);
   if(SetWaitableTimer(frameTimer,&due,0,nullptr,nullptr,FALSE)){frameArmed=true;frameRunning=true;framePeriod=wanted;intervalMs=UINT(std::ceil(wanted));return;}
   modalFrames.stop();CloseHandle(frameTimer);frameTimer=nullptr;frameArmed=false;frameRunning=false;
  }
  UINT period=UINT(std::ceil(wanted));if(!frameRunning||period!=intervalMs){KillTimer(hwnd,1);SetTimer(hwnd,1,period,nullptr);}intervalMs=period;framePeriod=wanted;frameRunning=true;
 }
};
