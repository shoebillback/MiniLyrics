// MiniLyrics. GPL-3.0-or-later.
#pragma once
// Authoritative player anchors and the single outstanding local seek.
struct PlaybackState {
 bool playing=false,valid=false,hasClock=false,freezePlayback=false;
 double position=0,anchor=0,duration=0,offset=0;
 bool seekPending=false;
 uint64_t seekSerial=0,seekRequest=0;
 double seekStarted=0,seekFallback=0;

 double current()const{
  return position+(playing&&valid&&!freezePlayback?std::max(0.,nowMs()-anchor):0.);
 }
 bool acceptsClock(const Json&m,const std::string& song)const{
  if(m["songId"].kind==Json::String&&m["songId"].s()!=song)return false;
  if(seekRequest&&m["seekRequest"].n()!=double(seekRequest))return false;
  const auto& status=m["seekState"].text;
  return !seekPending||status=="pending"||status=="confirmed"||status=="failed";
 }
 void resetTrack(){
  playing=valid=hasClock=false;
  position=duration=0;
  anchor=nowMs();
 }
};

// WebSocket ordering covers delivery. A sequence guard also rejects replayed
// deltas after resync. A new authenticated connection starts a fresh sequence.
struct SyncSession {
 uint64_t generation=0;
 double sequence=0,lastReport=-1;
 bool v2=false,batching=false;
 void begin(const Json& hello){
  *this={};
  generation=uint64_t(hello["_connection"].n());
  v2=hello["protocol"].n()==2;
 }
 bool accept(const Json& message){
  if(message["_connection"].n()!=double(generation))return false;
  if(!v2)return true;
  if(message["seq"].kind==Json::Null){
   // The initial font probe negotiates v2. Retirement can race that probe.
   const auto& type=message["type"].text;
   return type=="exit"||(!sequence&&type=="font");
  }
  double next=message["seq"].n();
  if(next<=sequence||std::floor(next)!=next||next>9007199254740991.)return false;
  sequence=next;
  return true;
 }
};
