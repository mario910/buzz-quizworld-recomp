#pragma once
#include <algorithm>
#include <charconv>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

// The game creates new Lua states between the menu, lobby and rounds.
namespace buzz_lobby {
inline std::mutex mutex;
inline bool (*submit)(std::string) = nullptr;
inline unsigned generation = 0;
inline std::string selection, opponent;
inline std::vector<unsigned> agreed, alternatives;
using Clock = std::chrono::steady_clock;
inline Clock::time_point deadline{};
enum State : unsigned { idle=0, checking=17, verifying, waiting, standard, failed,
    different, missing, version, none, mode, again, unconfirmed };
inline unsigned state=idle;
inline std::string rematch_peer;
inline unsigned world=0;
inline bool hosting=false;
inline bool awaiting_pair=false,local_first=false;
inline bool restore_design=false;
// Discovery is only needed after two consoles have committed the same
// character. A pack agreement already proves that the peer cooperates.
enum class AvatarPeer { unknown, probing, compatible, stock };
inline AvatarPeer avatar_peer=AvatarPeer::unknown;
inline Clock::time_point avatar_deadline{};
inline void exchange(unsigned id,bool retail=false) {
    ++generation;
    awaiting_pair=retail;
    world=0;
    deadline=Clock::now()+std::chrono::seconds(29);
    if(!submit || !submit(std::to_string(generation)+(retail?"/retail/":"/rematch/")+std::to_string(id)+"/"+rematch_peer))
        deadline=Clock::now();
}

inline bool slots(const std::string& data,std::vector<unsigned>& result) {
    std::vector<unsigned> temp;
    const auto* end=data.data()+data.size();
    for(const char* p=data.data();p<end;){
        unsigned n=0;
        auto [q,ec]=std::from_chars(p,end,n);
        if(ec!=std::errc{} || n<=100 || n>9999 || temp.size()>=16 ||
           std::find(temp.begin(),temp.end(),n)!=temp.end())return false;
        temp.push_back(n);
        if(q==end)break;
        if(*q!=',' || q+1==end)return false;
        p=q+1;
    }
    result=std::move(temp);
    return true;
}

inline void receive(std::string reply) {
    std::lock_guard lock(mutex);
    auto prefix=std::to_string(generation)+"/";
    if(!reply.starts_with(prefix))return;
    auto body=reply.substr(prefix.size());
    if(!rematch_peer.empty() && !hosting && !world){
        if(body=="paired" && awaiting_pair && Clock::now()<deadline){
            awaiting_pair=false;
            hosting=local_first;
            if(!hosting)exchange(0);
            return;
        }
        if(body=="failed")deadline=Clock::now();
        if(body.starts_with("world/") && Clock::now()<deadline){
            unsigned id=0;
            auto end=body.data()+body.size();
            auto [p,ec]=std::from_chars(body.data()+6,end,id);
            if(ec==std::errc{} && p==end && id && id<0x1000000)world=id;
        }
    }
    if(opponent.empty())return;
    if(avatar_peer==AvatarPeer::probing && (body=="avatar" || body=="failed")){
        avatar_peer=body=="avatar" ? AvatarPeer::compatible : AvatarPeer::stock;
        return;
    }
    // A peer that never joined our opt-in room may be a retail client.
    // Once paired, failures must still cancel the agreement on both sides.
    if(body=="failed" && state==checking){state=unconfirmed;return;}
    if(body=="failed" && state>=checking && state!=standard){state=failed;return;}
    if(state!=checking && state!=waiting && state!=verifying)return;
    if(body=="hold" && state==checking){
        state=verifying;
        deadline=Clock::now()+std::chrono::seconds(15);
        return;
    }
    if(body=="standard" && state==waiting){state=standard;return;}
    const char* reasons[]={"different","missing","version","none","mode","again"};
    for(unsigned i=0;i<6;i++){
        const auto key=std::string(reasons[i])+":";
        if(body.starts_with(key) && slots(body.substr(key.size()),alternatives)){
            if(state!=waiting)deadline=Clock::now()+std::chrono::seconds(85);
            state=different+i;
            return;
        }
    }
    if(slots(body,agreed) && !agreed.empty())state=unsigned(agreed.size());
    else state=failed;
}

inline void clear(){
    if(!opponent.empty() && state>=checking && state!=standard && submit)
        submit("vote/"+std::to_string(generation)+"/99");
    ++generation;
    avatar_peer=AvatarPeer::unknown;
    agreed.clear(); alternatives.clear(); opponent.clear(); state=idle;
}

// A connection loss is not a normal lobby transition. Do not send a vote
// over the failed channel or reuse a previous user's world on the next login.
inline void disconnected() {
    std::lock_guard lock(mutex);
    ++generation;
    selection.clear();
    opponent.clear();
    rematch_peer.clear();
    alternatives.clear();
    agreed.clear();
    hosting = awaiting_pair = local_first = restore_design = false;
    world = 0;
    deadline = avatar_deadline = {};
    avatar_peer = AvatarPeer::unknown;
    state = failed;
}

inline unsigned command(const std::string& msg) {
    std::lock_guard lock(mutex);
    if(msg=="avatar"){
        if(opponent.empty())return 0;
        if(!selection.empty()){
            if(!agreed.empty() || state==standard)return 1;
            return 0;
        }
        if(avatar_peer==AvatarPeer::unknown){
            avatar_deadline=Clock::now()+std::chrono::seconds(6);
            avatar_peer=submit && submit(std::to_string(++generation)+"/avatar/0/"+opponent)
                ? AvatarPeer::probing : AvatarPeer::stock;
        }
        if(avatar_peer==AvatarPeer::probing && Clock::now()>=avatar_deadline)
            avatar_peer=AvatarPeer::stock;
        return avatar_peer==AvatarPeer::compatible ? 1 : avatar_peer==AvatarPeer::stock ? 2 : 0;
    }
    if(msg=="selected")return !selection.empty();
    if(msg=="restore-design")return restore_design;
    if(msg=="restored"){restore_design=false;return 0;}
    if(msg.starts_with("rematch/")){
        if(opponent.empty() || opponent==msg.substr(8))return 0;
        const bool retail=selection.empty();
        if(!retail && agreed.empty() && state!=standard)return 0;
        rematch_peer=opponent;
        local_first=msg.substr(8)<opponent;
        hosting=!retail && local_first;
        clear();
        if(!hosting)exchange(0,retail);
        return hosting ? 1 : 2;
    }else if(msg=="world"){
        if(hosting)return 0x1000002; // exactly representable in a Lua float
        if(world)return world;
        return Clock::now()>=deadline ? 0x1000000 : 0;
    }else if(msg.starts_with("mode/")){
        rematch_peer.clear();world=0;hosting=false;
        clear();
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
        selection=msg.substr(5);
#else
        selection.clear();
#endif
    }else if(msg=="leave"){
        clear();
        state=failed;
    }else if(msg.starts_with("peer/")){
        auto peer=msg.substr(5);
        // Keep only the opponent from the current two-console lobby.
        // No room or social traffic for ordinary matchmaking.
        if(selection.empty()){
            if(opponent!=peer)avatar_peer=AvatarPeer::unknown;
            opponent=peer;
            return idle;
        }
        if(peer!=opponent){
            clear();
            opponent=peer;
            if(!peer.empty()){
                state=checking;
                deadline=Clock::now()+std::chrono::seconds(24);
                if(!submit || !submit(std::to_string(generation)+"/"+selection+"/"+peer)) state=failed;
            }
        }
        // The local fallback prompt uses the live game countdown. The
        // earlier discovery deadline must not dismiss it while joining.
        if(state>=checking && state!=standard && state!=unconfirmed && Clock::now()>=deadline)
            state=failed;
        return state;
    }else if(msg.starts_with("stock/") && state==unconfirmed && !opponent.empty() &&
             msg.substr(6)==opponent){
        state=standard;
        selection.clear();
        restore_design=true;
        rematch_peer.clear();world=0;hosting=false;
        return 1;
    }else if(msg.starts_with("vote/") && state>=different && state<=again){
        state=waiting;
        if(!submit || !submit("vote/"+std::to_string(generation)+"/"+msg.substr(5))) state=failed;
    }else if(msg.starts_with("candidate/")){
        unsigned i=0;
        auto end=msg.data()+msg.size();
        auto [p,ec]=std::from_chars(msg.data()+10,end,i);
        if(ec==std::errc{} && p==end && i && i<=alternatives.size()) return alternatives[i-1];
    }else if(msg.starts_with("slot/")){
        if(selection.empty() || (state==standard && msg.size()>7 && msg.substr(7)==opponent))return 0;
        if(msg.size()>7 && msg[6]=='/' && msg.substr(7)==opponent && !agreed.empty() &&
           state<=16 && msg[5]>='1' && msg[5]<='5')
            return agreed[(msg[5]-'1') % agreed.size()];
        return 1; // custom session without a valid plan must not select stock questions
    }
    return 0;
}
}
