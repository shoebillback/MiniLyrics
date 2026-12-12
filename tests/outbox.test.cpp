// No sockets. Stall the consumer deliberately and exercise ordering under pressure.
#include "../native/outbox.hpp"
#include <future>
#include <cassert>
#include <vector>
#include <iostream>
using namespace std::chrono_literals;
int main(){
 std::promise<void> entered,release;
 auto gate=release.get_future().share();
 std::vector<Outbox::Packet> sent;
 Outbox q([&](const Outbox::Packet&p){
  if(p.body=="stall"){entered.set_value();gate.wait();}
  sent.push_back(p);
 });
 assert(q.push({1,1,"stall"}));
 assert(entered.get_future().wait_for(3s)==std::future_status::ready);
 assert(!q.drain(1ms));
 for(int i=0;i<5000;++i)assert(q.push({1,1,std::to_string(i),true}));
 assert(q.push({1,1,"seek"}));
 assert(q.push({1,1,"state",true}));
 assert(q.push({1,1,"ack"}));
 assert(q.push({2,1,"next",true}));
 release.set_value();
 assert(q.drain(3s));
 assert(sent.size()==6&&sent[1].body=="4999"&&sent[2].body=="seek"&&sent[3].body=="state");
 assert(sent[4].body=="ack"&&sent[5].session==2);
 q.stop();
 assert(!q.push({2,1,"closed"}));

 std::promise<void> hold,started;
 auto resume=hold.get_future().share();
 std::vector<std::string> received;
 Outbox pressure([&](const Outbox::Packet&p){
  if(p.body=="hold"){started.set_value();resume.wait();}
  received.push_back(p.body);
 });
 assert(pressure.push({2,1,"hold"}));
 started.get_future().wait();
 assert(pressure.push({2,1,"diagnostics",true}));
 for(size_t i=0;i<Outbox::MaxPackets;++i)assert(pressure.push({2,1,"command"}));
 assert(!pressure.push({2,1,"overflow"}));
 pressure.discard();
 assert(!pressure.push({3,1,std::string(Outbox::MaxBytes+1,'x')}));
 assert(pressure.push({3,8,"close"}));
 hold.set_value();
 assert(pressure.drain(3s));
 assert(received.size()==2&&received.back()=="close");
 std::cout<<"PASS: async writes, telemetry coalescing, barriers, capacity, reconnect, shutdown\n";
}
