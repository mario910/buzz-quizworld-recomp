#ifdef NDEBUG
#undef NDEBUG
#endif
// Include the host adapter to drive its slot routing with deterministic LED timestamps.
#include "../port/buzzer_input_win32.cpp"
#include "../port/phone_sessions.h"

#include <cassert>

uint32_t report(unsigned receiver,uint8_t mask,uint64_t now) {
    bool restored_only=false;
    const auto release=observe_join_lights(receiver,mask,now,restored_only);
    assert(!release || restored_only);
    return release;
}

void gameplay(unsigned players) {
    config.players=players;
    const auto full=(1u<<players)-1;
    in_game_mask=full;
    pad_auto_player[0]=0;
    connected[0]=true;
    buzz_input_set_phone_slots(full&~1u);
    // Each bank flashes independently during a round transition.
    for(unsigned receiver=0;receiver<players/4;++receiver){
        report(receiver,0,1000);
        assert(report(receiver,15,1300)==0);
        report(receiver,14,1600);
        assert(!join_open(1600));
    }
    // A later round's flash cannot reuse the previous round's evidence.
    report(0,0,4600);
    assert(report(0,15,4900)==0);
    bool restored_only=false;
    assert(close_join(7900,restored_only)==0);
    assert(!join_open(7900));
    assert(pad_auto_player[0]==0);
    assert(in_game_mask==full);
    assert(!reserve_phone_slot(0,false,7900));
    assert(phone_slot_mask==(full&~1u));
}

void joining(unsigned players) {
    config.players=players;
    uint64_t now=0;
    unsigned token=0;
    buzz_phone::Sessions phones(players,[&]{return std::to_string(++token);},
        [](unsigned,uint8_t,uint8_t,bool){});
    phones.set_join_open([&]{return may_claim(now);});
    phones.set_reserve([&](unsigned p,bool restoring){return reserve_phone_slot(p,restoring,now);});
    assert(phones.join({},1,"Phone",now).status==425);
    if(players==4){
        report(1,0,50); report(1,15,100); report(1,0,150); report(1,15,200);
        assert(!join_open(200));
    }
    for(unsigned r=0;r<players/4;++r)report(r,0,300);
    for(unsigned r=0;r<players/4;++r)report(r,15,600);
    // One return per bank and repeated all-on reports do not count as a second cycle.
    report(0,15,700);
    assert(!join_open(700));
    for(unsigned r=0;r<players/4;++r)report(r,0,900);
    for(unsigned r=0;r<players/4;++r)report(r,15,1200);
    now=1200;
    assert(join_open(now));
    assert(claim_place(now)==0);
    pad_auto_player[0]=0;
    connected[0]=true;
    const auto physical=players-1;
    const auto unused=players-2;
    physical_connected[physical/4]=true;
    physical_held[physical/4]=1u<<((physical%4)*5);
    route_physical(physical/4,true,now);
    assert(physical_claims==(1u<<physical));
    assert(phones.join({},0,"Phone",now).status==409);
    assert(phones.join({},physical,"Phone",now).status==409);
    assert(!reserve_phone_slot(0,true,now));
    assert(!reserve_phone_slot(physical,true,now));
    const auto first=phones.join({},buzz_phone::auto_slot,"First",now);
    assert(first.status==200&&first.player==1);
    assert(claim_place(now)!=1);
    const auto unjoined=phones.join({},unused,"Unjoined",now);
    assert(unjoined.status==200);
    const auto kept=uint32_t(3)|(1u<<physical);
    for(unsigned r=0;r<players/4;++r)report(r,uint8_t(kept>>(4*r))&15,1500);
    for(unsigned r=0;r<players/4;++r)report(r,15,1800);
    assert(joined_in_game()==kept);
    for(unsigned r=0;r<players/4;++r)report(r,uint8_t(kept>>(4*r))&15,2100);
    now=3801;
    bool restored_only=true;
    assert(close_join(now,restored_only)==(1u<<unused)&&!restored_only);
    assert(phones.release_slots(1u<<unused,false)==(1u<<unused));
    buzz_input_set_phone_slots(phones.reserved_mask());
    assert(in_game_mask==kept);
    std::string ini,error;
    assert(buzz_input_format_config(config,ini,error));
    assert(buzz_input_reconfigure(ini,error)&&pad_auto_player[0]==0);
    assert(phones.leave(first.control));
    buzz_input_set_phone_slots(phones.reserved_mask());
    assert(phones.join({},0,"Phone",now).status==409);
    const auto replacement=phones.join({},buzz_phone::auto_slot,"Replacement",now);
    assert(replacement.status==200&&replacement.player==1);
    assert(phones.join({},0,"Phone",now).status==425);
    buzz_input_physical_state(physical/4,0,false);
    const auto handset_replacement=phones.join({},buzz_phone::auto_slot,"Replacement",now);
    assert(handset_replacement.status==200&&handset_replacement.player==physical);
}

void full_bank(unsigned players) {
    config.players=players;
    phone_slot_mask=(1u<<players)-1;
    for(unsigned r=0;r<players/4;++r)report(r,7,100);
    for(unsigned r=0;r<players/4;++r)report(r,15,400);
    for(unsigned r=0;r<players/4;++r)report(r,7,700);
    for(unsigned r=0;r<players/4;++r)report(r,15,1000);
    if(players==8){
        // The first bank is full and stops blinking before the second bank.
        report(1,7,1300);
        report(1,15,1600);
        assert(join_open(3200));
    }
    // A report after the timeout must settle the old screen before applying
    // the new gameplay mask.
    bool restored_only=false;
    assert(observe_join_lights(0,0,4000,restored_only)==0);
    assert(in_game_mask==phone_slot_mask);
    assert(!join_open(4000));
}

void sessions(unsigned players) {
    unsigned counter=0;
    auto token=[&]{char value[33];std::snprintf(value,sizeof(value),"%032x",++counter);return std::string(value);};
    uint8_t held=0,pressed=0;
    auto input=[&](unsigned,uint8_t next,uint8_t edge,bool){held=next;pressed=edge;};
    buzz_phone::Sessions saved(players,token,input);
    const auto p1=saved.join({},0,"Former player",0);
    const auto p2=saved.join({},1,"Phone",0);
    const auto last=saved.join({},players-1,"Unresumed",0);
    const auto before=saved.save();
    buzz_phone::Sessions phones(players,token,input);
    phones.set_reserve([](unsigned p,bool restoring){return !restoring||p!=0;});
    assert(phones.restore(before));
    assert(phones.join(p1.resume,buzz_phone::auto_slot,"",0).status==401);
    auto active=phones.join(p2.resume,buzz_phone::auto_slot,"",100);
    assert(active.status==200&&active.player==1);
    assert(phones.update(active.control,1,1,1,200)==200&&held==1&&pressed==1);
    const auto expired_at=200+buzz_phone::input_lease_ms;
    phones.expire(expired_at);
    assert(!phones.players[1].online&&held==0&&pressed==0);
    assert(phones.reserved_mask()==(2u|(1u<<(players-1))));
    assert(phones.release_slots(phones.reserved_mask(),true)==(1u<<(players-1)));
    assert(phones.join(last.resume,buzz_phone::auto_slot,"",expired_at).status==401);
    assert(phones.update(active.control,2,1,1,expired_at+5)==200&&held==0&&pressed==0);
    assert(phones.update(active.control,3,0,0,expired_at+10)==200);
    assert(phones.update(active.control,4,0,1,expired_at+15)==200&&pressed==1);
    const auto resumed=phones.join(active.resume,buzz_phone::auto_slot,"",expired_at+20);
    assert(resumed.status==200&&resumed.player==1&&resumed.control!=active.control);
    assert(phones.update(active.control,5,0,1,expired_at+25)==401);
    assert(phones.leave(resumed.control));
    assert(phones.reserved_mask()==0);
}

void keyboard_menu(unsigned players) {
    config.players=players;
    const auto key=buzz_input::bits(2,1);
    route_keyboard(key,100);
    assert(router.sample(100)==1); // Menu navigation still reaches P1.
    const auto held=players==8 ? key : 0;
    route_keyboard(held,150);
    report(0,1,200); report(0,15,500);
    route_keyboard(held,600);
    report(0,1,800); report(0,15,1100);
    assert(join_open(1100));
    route_keyboard(held,1200);
    assert(key_player[2]==-1&&claimed_slots()==0);
    assert(reserve_phone_slot(0,false,1250));
    route_keyboard(0,1300);
    route_keyboard(key,1400); // A fresh press on the player screen can still join.
    assert(key_player[2]==1);
}

void early_p1(unsigned players) {
    config.players=players;
    report(0,0,100); report(0,15,400);
    if(players==4){
        route_keyboard(buzz_input::bits(2,1),500);
        route_keyboard(0,550);
    }else{
        connected[1]=true;
        assert(unjoined_target(101,true,false,500)==0);
        report(1,0,550); report(1,15,650);
    }
    report(0,1,700); report(0,15,1000);
    if(players==8){
        report(1,0,1100); report(1,15,1200); report(1,0,1250);
        assert(join_open(1250));
    }
    report(0,1,1300); report(0,15,1600); report(0,1,1900);
    assert(!reserve_phone_slot(0,false,2000));
    bool restored_only=false;
    close_join(3700,restored_only);
    assert(in_game_mask==1);
    assert(!reserve_phone_slot(0,false,3701));
    assert((players==4?key_player[2]:pad_auto_player[1])==0);
}

void early_bank() {
    config.players=8;
    phone_slot_mask=0xff;
    report(0,7,100); report(1,7,101);
    report(0,15,400); report(1,15,401);
    assert(!join_open(401));
    // P4 joins before the second bank confirms the screen. No more edges on bank one.
    report(1,7,700); report(1,15,1000); report(0,15,1100);
    bool restored_only=false;
    assert(close_join(3100,restored_only)==0);
    assert(in_game_mask==0xff);
    buzz_input::JoinWatch stale;
    stale.lights(7,100); stale.lights(15,400);
    assert(stale.settled(2401)==0);
}

void early_handset(unsigned players) {
    config.players=players;
    const unsigned bank=players/4-1, player=bank*4+1;
    physical_connected[bank]=true;
    report(bank,0,100); report(bank,15,400);
    physical_held[bank]=1u<<5;
    route_physical(bank,true,500);
    physical_held[bank]=0;
    route_physical(bank,true,550);
    assert(!may_claim(550)&&physical_claims==0);
    report(bank,2,700); report(bank,15,1000);
    assert(!join_open(1000));
    report(bank,2,1300); report(bank,15,1600);
    assert(join_open(1600));
    assert(!reserve_phone_slot(player,false,1700));
    assert(physical_claims==(1u<<player));
    assert(reserve_phone_slot(player+1,false,1700));
    buzz_input_physical_state(bank,0,false);
    assert(reserve_phone_slot(player,false,1750));
}

void abandoned_handsets() {
    config.players=4;
    physical_connected[0]=true;
    report(0,0,100); report(0,15,400);
    route_keyboard(1,450); route_keyboard(0,460);
    physical_held[0]=1;
    route_physical(0,true,500);
    physical_held[0]=0;
    route_physical(0,true,510);
    // The first flash expired. A second tap belongs to a disconnected receiver.
    report(0,1,3000); report(0,15,3300);
    assert(pending_handsets==0);
    physical_held[0]=1u<<5;
    route_physical(0,true,3400);
    buzz_input_physical_state(0,0,false);
    physical_connected[0]=true;
    report(0,1,3600); report(0,15,3900);
    assert(key_player[0]==-1); // The earlier flash cannot bind a menu tap to P1.
    assert(reserve_phone_slot(0,false,3900));
    assert(reserve_phone_slot(1,false,3900));
}

void late_bank() {
    config.players=8;
    phone_slot_mask=0xff;
    report(0,7,100); report(0,15,400); report(0,7,700); report(0,15,1000);
    // The second bank fills before it has emitted two complete blinks.
    report(1,7,1300); report(1,15,1600);
    bool restored_only=false;
    assert(close_join(3001,restored_only)==0);
    assert(in_game_mask==0xff);
}

int main(int argc,char** argv) {
    assert(argc==3);
    const auto players=unsigned(std::atoi(argv[1]));
    const std::string scenario=argv[2];
    if(scenario=="gameplay")gameplay(players);
    else if(scenario=="joining")joining(players);
    else if(scenario=="full-bank")full_bank(players);
    else if(scenario=="sessions")sessions(players);
    else if(scenario=="early-handset")early_handset(players);
    else if(scenario=="early-p1")early_p1(players);
    else if(scenario=="keyboard-menu")keyboard_menu(players);
    else if(scenario=="abandoned-handsets"&&players==4)abandoned_handsets();
    else if(scenario=="early-bank"&&players==8)early_bank();
    else if(scenario=="late-bank"&&players==8)late_bank();
    else return 2;
    std::printf("PASS %u players / %s\n",players,argv[2]);
}
