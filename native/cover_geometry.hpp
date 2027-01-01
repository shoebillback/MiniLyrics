// MiniLyrics pixel-aligned album bounds. GPL-3.0-or-later.
#pragma once
#include <algorithm>
#include <cmath>
inline constexpr float WindowRadius=17.f,CoverInset=12.f,MinWindowHeight=130.f;
struct CoverGeometry {float left,top,side,radius,gap;};
inline CoverGeometry coverGeometry(int clientWidthPx,int clientHeightPx,float scale){
 scale=std::max(.25f,scale);
 float logicalWidth=clientWidthPx/scale,logicalHeight=clientHeightPx/scale;
 // Ease the compact layout into wider gutters without crowding the lyrics.
 const float growth=std::clamp((logicalHeight-MinWindowHeight)/70.f,0.f,1.f);
 const float extra=std::clamp(std::min(logicalHeight-200,logicalWidth-412)/40.f,0.f,1.f);
 const float margin=CoverInset+4*growth+2*extra;
 const float desired=std::max(72.f,std::min(logicalHeight-2*margin,logicalWidth-254+10*growth));
 int side=std::max(1,int(std::lround(desired*scale)));
 if((side&1)!=(clientHeightPx&1))--side;
 side=std::max(1,std::min(side,clientHeightPx));
 int left=int(std::lround(margin*scale)),top=(clientHeightPx-side)/2;
 const float radius=std::min(side/(2*scale),WindowRadius-CoverInset+3*growth+extra);
 return {left/scale,top/scale,side/scale,radius,margin};
}
