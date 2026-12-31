#pragma once
#include <atomic>
#include <algorithm>
#include <chrono>
#include <string_view>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace buzz_social {
using Fields = std::vector<std::string>;
inline std::atomic<bool> available{}, overlayReady{};
enum Prompt { Idle, Requested, Showing };
inline std::atomic<Prompt> prompt{Idle};
inline bool (*submit)(std::string &) = nullptr;
inline std::mutex guard;
inline std::deque<Fields> events;
inline std::string identity;
inline std::string player() {
  std::lock_guard lock(guard);
  return identity;
}
inline void publish(Fields event) {
  std::lock_guard lock(guard);
  if (event.front() == "login")
    identity = event.at(1);
  if (event.front() == "logout" || event.front() == "lost")
    identity.clear();
  events.push_back(std::move(event));
}
inline std::deque<Fields> poll() {
  std::lock_guard lock(guard);
  std::deque<Fields> batch;
  batch.swap(events);
  return batch;
}
// Lobby actions are consumed only on the game's menu coroutine.
struct Party {
  std::mutex mutex;
  std::string host, guest, slot, activity;
  std::vector<std::pair<std::string,std::string>> packs;
  uint64_t heartbeat{};
  bool cancel{}, accepted{}, waiting{};
  void reset() {
    host.clear(); guest.clear(); slot.clear(); activity.clear();
    cancel = accepted = waiting = false;
  }
};
inline Party party;
inline uint64_t milliseconds(){
  using namespace std::chrono;
  return duration_cast<std::chrono::milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline void activity(std::string state,std::string slot={}){
  if(!available || player().empty())return;
  if(state!="menu" && slot.empty()){
    std::lock_guard lock(party.mutex);
    slot=party.slot;
  }
  std::string frame("BQS/activity\0",13);
  frame+=state;frame+='\0';frame+=slot;
  {
    std::lock_guard lock(party.mutex);
    if(party.activity==frame)return;
    party.activity=frame;
  }
  submit(frame);
}
inline int control(std::string_view op){
  std::lock_guard lock(party.mutex);
  if(op=="tick"){
    if(party.host.empty() && party.guest.empty())party.slot.clear();
    party.heartbeat=milliseconds();
    return !party.host.empty();
  }
  if(op.starts_with("char/")){
    unsigned n=0;
    for(char c:op.substr(5)){if(c<'0'||c>'9'||n>16)return 0;n=n*10+c-'0';}
    return n && n<=party.host.size()?party.host[n-1]:0;
  }
  if(op.starts_with("pack/")){
    auto data=op.substr(5);
    auto slash=data.find('/');
    if(slash>=4 && slash<=7 && data.size()>slash+1 && data.size()<180){
      std::string id(data.substr(0,slash));
      if(std::none_of(party.packs.begin(),party.packs.end(),[&](auto& p){return p.first==id;}))
        party.packs.emplace_back(id,data.substr(slash+1));
    }
  }else if(op=="clear")party.packs.clear();
  else if(op=="waiting"){party.waiting=true;return 1;}
  else if(op=="cancel")return party.cancel;
  else if(op=="end" || op=="failure"){
    if(op=="failure")publish({"failed"});
    auto slot=party.slot;
    party.reset();
    if(op=="end")party.slot=slot;
  }else if(op.starts_with("in/") && overlayReady && op.size()>3 && op.size()<=19){
    party.guest=op.substr(3);
    party.accepted=false;
    prompt=Requested;
    return 1;
  }else if(op=="answer"){
    party.guest.clear();
    return party.accepted;
  }
  return 0;
}
} // namespace buzz_social
