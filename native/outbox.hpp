// GPL-3.0-or-later. One producer-facing queue per host, one blocking writer.
// No socket operation holds the queue lock. Every entry belongs to one session.
#pragma once
#include <condition_variable>
#include <deque>
#include <algorithm>
#include <functional>
#include <thread>
#include <mutex>
#include <chrono>
#include <cstdint>
#include <string>

class Outbox {
 public:
 struct Packet {
  uint64_t session;
  int opcode;
  std::string body;
  bool replaceable=false;
 };
 static constexpr size_t MaxPackets=128,MaxBytes=4*1024*1024;
 private:
 std::mutex guard;
 std::condition_variable wake,drained;
 std::deque<Packet> pending;
 size_t bytes=0;
 bool stopping=false,busy=false;
 std::function<void(const Packet&)> write;
 std::thread worker;
 void run(){
  std::unique_lock<std::mutex> lock(guard);
  for(;;){
   wake.wait(lock,[&]{return stopping||!pending.empty();});
   if(stopping)return;
   Packet p=std::move(pending.front());
   pending.pop_front();bytes-=p.body.size();busy=true;
   lock.unlock();
   write(p);
   lock.lock();busy=false;
   if(pending.empty())drained.notify_all();
  }
 }
 public:
 explicit Outbox(std::function<void(const Packet&)> fn):write(std::move(fn)),worker([this]{run();}){}
 ~Outbox(){stop();}
 bool push(Packet packet){
  std::lock_guard<std::mutex> lock(guard);
  if(stopping)return false;
  // Only collapse adjacent telemetry. A command or ack always forms a barrier.
  if(packet.replaceable&&!pending.empty()&&pending.back().replaceable&&pending.back().session==packet.session){
   bytes-=pending.back().body.size();pending.pop_back();
  }
  while(pending.size()>=MaxPackets||packet.body.size()>MaxBytes-bytes){
   auto drop=std::find_if(pending.begin(),pending.end(),[](const Packet&p){return p.replaceable;});
   if(drop==pending.end())return packet.replaceable;
   bytes-=drop->body.size();pending.erase(drop);
  }
  pending.push_back(std::move(packet));bytes+=pending.back().body.size();
  wake.notify_one();return true;
 }
 void discard(){
  std::lock_guard<std::mutex> lock(guard);
  pending.clear();bytes=0;
  if(!busy)drained.notify_all();
 }
 bool drain(std::chrono::milliseconds timeout){
  std::unique_lock<std::mutex> lock(guard);
  return drained.wait_for(lock,timeout,[&]{return !busy&&pending.empty();});
 }
 void stop(){
  {std::lock_guard<std::mutex> lock(guard);stopping=true;}
  wake.notify_one();
  if(worker.joinable())worker.join();
 }
};
