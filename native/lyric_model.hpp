// MiniLyrics. GPL-3.0-or-later.
#pragma once
struct Word {std::wstring text;double time=0,duration=1;bool longNote=false,lineTail=false,emphasize=false;bool operator==(const Word&o)const{return text==o.text&&time==o.time&&duration==o.duration&&longNote==o.longNote&&lineTail==o.lineTail&&emphasize==o.emphasize;}};
struct Line {std::wstring text,translation;double time=0,duration=0;std::vector<Word> words;bool isInterlude=false;bool operator==(const Line&o)const{return text==o.text&&translation==o.translation&&time==o.time&&duration==o.duration&&words==o.words&&isInterlude==o.isInterlude;}};
struct HorizontalScroll {
 double begin,duration;
 explicit HorizontalScroll(const Line&line):begin(line.time+900),duration(std::max(1200.,(line.duration>0?line.duration:4000)-1600)){}
};
struct Layout {Com<IDWriteTextLayout> value;float width=0,height=0;};
struct Glyph {
 Layout layout;double time=0,duration=1;float x=0,baselineOffset=0,inkLeft=0,inkRight=0,maxEmphasisScale=1.075f;
 bool longNote=false,emphasize=false,lineTail=false;
};
struct LyricLayout {
 uint64_t serial=0;
 Line model;Layout main,subtitle;std::vector<Glyph> glyphs;float mainHeight=0;
 float height(bool translated)const{return mainHeight+(translated?TranslationGap+subtitle.height:0);}
};
struct LyricGroup {
 struct GlowRelease {size_t wordIndex=0;float longNote=0,emphasis=0;double longNoteDuration=LongNoteFadeOut;};
 struct ResetWord {FloatWord motion;float sweep=0.f;float scale=1.f;};
 std::shared_ptr<LyricLayout> content;
 std::vector<ResetWord> resetWords;std::vector<GlowRelease> resetGlows;InterludeAnimation dots;
 // Freeze the departing line's scroll phase and use its existing zoom as the clock.
 float releaseZoom=0,releaseMainPhase=0,releaseSubPhase=0;
 LineTrack y,zoom,mainAlpha,subAlpha;float opacity=1;double resetAt=-1000;uint64_t identity=0;bool translated=false,placed=false,active=false,middleInterlude=false;
 float subtitleOffset(float scale)const{return (content->mainHeight+TranslationGap)*scale;}
 float renderedHeight(float scale)const{return content->height(translated)*scale;}
};
// Whole-row visibility is independent of plain-text emphasis and word progress.
struct FlightPoint {float y=0,zoom=1,mainAlpha=.4f,subAlpha=.4f,opacity=1;};
struct FlightRow {FlightPoint from,to,point;float height=0;int bucket=0;};
struct LyricFlight {
 std::vector<FlightRow> rows;double started=0;int focus=0,playbackIndex=-1,curve=0;bool stagger=true,prelude=false,firstFrame=true;
 bool running(double now)const{return !rows.empty()&&now<started+500+(stagger?400:0);}
 struct Phase {double p[9]{},alpha=0;};
 Phase phase(double now)const{Phase out;double elapsed=firstFrame?0:now-started;for(int i=0;i<9;i++)out.p[i]=lineEase(unit((elapsed-(stagger?i*50:0))/500),curve);out.alpha=lyricEase(unit(elapsed/500));return out;}
 FlightPoint sample(const FlightRow&r,const Phase&p)const{return {mixf(r.from.y,r.to.y,p.p[r.bucket]),mixf(r.from.zoom,r.to.zoom,p.p[r.bucket]),mixf(r.from.mainAlpha,r.to.mainAlpha,p.alpha),mixf(r.from.subAlpha,r.to.subAlpha,p.alpha),mixf(r.from.opacity,r.to.opacity,p.alpha)};}
};
