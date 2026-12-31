// Game-specific frontend policy applied to the original scripts at runtime.
#include "ppu_recomp.h"
#include "frontend_policy.h"
#ifdef BUZZ_REVIVAL
#include "online_config.h"
#include "rpcn_lobby.h"
#include "rpcn_social.h"
#include "buzzer_input.h"
#endif
#include "studio_graphics.h"

#include "mod_catalog.h"
#include "round_caption.h"
#include "mod_scene.h"
#include "mod_audio.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include <algorithm>
#include "gameplay_api.h"
#include "frontend_api.h"
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#ifdef BUZZ_ROUND_VOICES
void buzz_round_voice(unsigned, const std::string&, const std::string&);
#endif

extern "C" {
#ifdef BUZZ_REVIVAL
int ppu_guest_call_ct_checked(uint32_t, uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t, uint64_t*);
#endif
void ppu_register_function(uint64_t,void(*)(ppu_context*));
extern vm_stack_alloc g_vm_stack_alloc;
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
}
namespace {
bool offline=false,hide_store=false;
uint32_t script_memory=0;
std::mutex route_mutex;
// One title process, but separate Lua VMs for the frontend and RoundEnd.
// Values select an existing Lua argument; no guest string pointer is retained.
std::map<std::string, std::string> round_routes;
std::map<unsigned, uint32_t> round_mounts;
unsigned active_round_pack=0;
unsigned pack_number(const char* p){
    unsigned value=0;
    for(unsigned i=0;i<4;++i){
        if(p[i]<'0'||p[i]>'9')return 0;
        value=value*10+unsigned(p[i]-'0');
    }
    return value;
}
constexpr char store_policy[]=
    "assert(Menu and Menu.Callbacks, 'Buzz port: missing menu callbacks')\n"
    "Menu.Callbacks.ShouldAllowAccessToDLC = function() return false end\n";

// The two-set warning replaces the body text when the second receiver appears.
// Reuse both localized strings at that transition and leave device mapping to Lua.
constexpr char buzzer_test_policy[]=R"lua(
local tester = assert(BuzzerTester, 'Buzz port: missing buzzer tester')
if tester.buzzPortExitHintInstalled then return end
local check = assert(tester.CheckForBuzzerMovement)
tester.CheckForBuzzerMovement = function()
    local previous = tester.NumBuzzersInserted
    local ready = check()
    if previous < 2 and tester.NumBuzzersInserted >= 2 then
        local warning = Text.GetTextFromNamedString('MainMenu_BuzzerTest_TooManyBuzzers')
        local exitHint = Text.GetTextFromNamedString('MainMenu_BuzzerTest_Instructions')
        Text.SetTextString(warning .. '\n' .. exitHint, tester.buzzTestBodyHandle)
    end
    return ready
end
tester.buzzPortExitHintInstalled = true
)lua";

// Adapted from eftsev/BuzzQWMods (MIT, see THIRD_PARTY_NOTICES.md).
#ifdef BUZZ_REVIVAL
// Build a separate design after the stock designs, before GameSetup. The
// guest uses float32, so keep every intermediate integer below 2^24.
// Every participant supplies the same code. Never consume the game's RNG.
constexpr char sofa_policy[]=R"lua(
-- Stock network games use the original per-round player limits. Only
-- explicit pack sessions opt into a design with all five rounds in a duel.
if IncludeScript('@buzz/packdesign')==1 then
    CreateGamePlanDesign('GAMEPLAN_BUZZ_PACK_SOFA')
    SetRoundMinimumPlayersOverride(2)
    AddGamePlanDesignChoice('SUBJECT')
    for _,kind in ipairs({'PointBuilder','BoilingPoint','BetIt','TriggerFinger','FinalCountdown'}) do
        AddGamePlanDesignRound(kind, kind=='FinalCountdown' and 3 or 0)
    end
    SaveGamePlanDesign()
end
local seed = IncludeScript('@buzz/sofa')
if not seed or seed == 0 then return end
local pool = {'PointBuilder', 'FastestFingerFirst', 'BoilingPoint', 'TriggerFinger'}
if IncludeScript('@buzz/sofa4') == 1 then pool[5] = 'PieFight' end
local plan = {}
for i = 1, 4 do
    seed = (seed * 173 + 31) % 65521
    plan[i] = table.remove(pool, 1 + seed % #pool)
end
plan[5] = 'BetIt'
CreateGamePlanDesign('GAMEPLAN_BUZZ_SOFA')
if SetRoundMinimumPlayersOverride then SetRoundMinimumPlayersOverride(2) end
AddGamePlanDesignChoice('SUBJECT')
for _, name in ipairs(plan) do AddGamePlanDesignRound(name, 0) end
SaveGamePlanDesign()
IncludeScript('@buzz/sofaready/' .. table.concat(plan, '/'))
)lua";

// The launcher supplies local inventory at boot and agreed slots after lobby discovery.
// No peer-provided script, filename, display text or asset is loaded.
constexpr char paired_policy[]=R"lua(
do
local P = BuzzPairedPacks
local log = IncludeScript
if P.dynamic and Menu_Instance and Menu_Instance.CheckSustainCallback and
   Menu_Instance.CheckSustainCallback~=P.panelTick then
    local tick=Menu_Instance.CheckSustainCallback
    local function list()
        local manager=Menu.PackManagement
        if not manager or not manager.GetListOfDownloadedPacks or not Text then return end
        local lang=string.upper(GetDataLocaleString())
        log('@buzz/party/clear')
        local available={}
        for _,p in ipairs(P.packs) do if p[1]==lang then available[p[2]]=true end end
        for _,pack in ipairs(manager.GetListOfDownloadedPacks()) do
            local game=GetPackInfo4PlayerGameName(pack.id) or ''
            local slot=tonumber(string.match(game,'^p(%d+)PackGame4p$'))
            if available[slot] and IsPackAtIndexEnabled(pack.nth) then
                local label=Text.GetTextFromNamedString(GetPackInfoMenuNameKey(pack.id))
                if label then log('@buzz/party/pack/'..lang..slot..'/'..label) end
            end
        end
        P.listed=true
    end
    P.panelTick=function(self,...)
        local svc=Menu.OnlineSupport
        if svc and svc.StartSofaVsSofaFriend and self.m_bShouldActOnBuddyInvite then
            if not P.listed then list() end
            if log('@buzz/party/tick')==1 then
                local peer=''
                for i=1,16 do
                    local ch=log('@buzz/party/char/'..i)
                    if ch==0 then break end
                    peer=peer..string.char(ch)
                end
                if peer~='' and svc.ShouldProvideAccessToOnlineMenu() and svc.StartSofaVsSofaFriend(1) then
                    ResetInviteCountForTrophies()
                    Network.InviteBuddyByName(peer)
                    log('@buzz/party/waiting')
                    local start=GetTimeNow()
                    while Network.IsUnityInGameLobby() and log('@buzz/party/cancel')~=1 and GetTimeDifferenceSecondsNow(start)<60 do
                        Network.CheckInviteList()
                        Network.RemoveTimedOutInvites()
                        if not svc.AreNoFriendsJoined() then
                            log('@buzz/party/end')
                            return Menu.Callbacks.StartFriendGameWithFriendsOnly(1,nil,nil)
                        end
                        coroutine.yield()
                    end
                    Network.LeaveGame()
                end
                log('@buzz/party/failure')
            end
        end
        return tick(self,...)
    end
    Menu_Instance.CheckSustainCallback=P.panelTick
end
local function trace(s)
    if log('@buzz/trace') == 1 then log('@buzz/log/net/' .. s) end
end
if Network and Network.JoinRematchGame and Network.JoinRematchGame~=P.joinRematch then
    local join=Network.JoinRematchGame
    P.joinRematch=function(...)
        local role=log('@buzz/lobby/rematch/'..P.me)
        trace('rematch/role/'..role)
        if role==2 then
            local world=0
            ActivateInGameDownloadingIcon()
            repeat
                coroutine.yield()
                world=log('@buzz/lobby/world')
            until world~=0
            DeactivateInGameDownloadingIcon()
            trace('rematch/received/'..world)
            if world==16777218 then return join(...) end -- paired standard host
            if world>=16777216 then return false end
            Network.SetRematchGameId(world)
            if Network.GetRematchGameId()~=world then return false end
            if log('@buzz/rematch-route')~=1 then return false end
            local ok=join(...)
            if not ok then log('@buzz/rematch-reset') end
            return ok
        end
        return join(...)
    end
    Network.JoinRematchGame=P.joinRematch
    local busy=Network.IsUnityBusy
    if busy and busy~=P.busy then
        P.busy=function(...)
            log('@buzz/rematch-reset')
            return busy(...)
        end
        Network.IsUnityBusy=P.busy
    end
end
if Network and Network.SendRematchGameIdToRematchPlayers and Network.SendRematchGameIdToRematchPlayers~=P.sendWorld then
    local send=Network.SendRematchGameIdToRematchPlayers
    P.sendWorld=function(...)
        trace('rematch/publish/'..log('@buzz/rematch-publish'))
        return send(...)
    end
    Network.SendRematchGameIdToRematchPlayers=P.sendWorld
end
local function peer()
    if not Network or not Network.GetClientNameInGame or Network.GetClientCountInGame() ~= 2 then return '' end
    local a = string.lower(Network.GetClientNameInGame(1) or '')
    local b = string.lower(Network.GetClientNameInGame(2) or '')
    if a == b then return '' end
    if P.dynamic then
        if log('@buzz/self/'..a)==1 then return b end
        if log('@buzz/self/'..b)==1 then return a end
    else
        if a == P.me then return b end
        if b == P.me then return a end
    end
    return ''
end
local words = {
 DEU={"Pakete werden geprüft…","Warte auf die andere Entscheidung…","Pakete stimmen überein","Standardspiel","Keine Einigung","Verschiedene Pakete gewählt","Ein Paket fehlt","Verschiedene Paketversionen","Keine gemeinsamen Pakete","Verschiedene Spielmodi","Wählt dieselbe Option","Gemeinsames Paket","Spielen","Nächstes Paket","Lobby verlassen","Wenn ihr beide zustimmt, könnt ihr ein Standardspiel spielen.","Gehe zurück zum Menü und versuche es erneut."},
 FRA={"Vérification des packs…","En attente de l’autre joueur…","Packs compatibles","Partie standard","Aucun accord","Packs différents","Il manque un pack","Versions différentes","Aucun pack commun","Modes différents","Faites le même choix","Pack commun","Jouer","Pack suivant","Quitter le salon","Vous pouvez jouer une partie standard si vous acceptez tous les deux.","Retournez au menu et réessayez."},
 ITA={"Verifica dei pacchetti…","In attesa dell’altro giocatore…","Pacchetti compatibili","Partita standard","Nessun accordo","Pacchetti diversi","Manca un pacchetto","Versioni diverse","Nessun pacchetto comune","Modalità diverse","Scegliete la stessa opzione","Pacchetto comune","Gioca","Pacchetto successivo","Esci dalla sala","Potete giocare una partita standard se siete entrambi d’accordo.","Torna al menu e riprova."},
 ESP={"Comprobando packs…","Esperando al otro jugador…","Packs compatibles","Partida estándar","Sin acuerdo","Packs diferentes","Falta un pack","Versiones distintas","No hay packs comunes","Modos distintos","Elegid la misma opción","Pack común","Jugar","Siguiente pack","Salir de la sala","Podéis jugar una partida estándar si los dos estáis de acuerdo.","Vuelve al menú e inténtalo de nuevo."},
 PRT={"A verificar pacotes…","À espera do outro jogador…","Pacotes compatíveis","Jogo normal","Sem acordo","Pacotes diferentes","Falta um pacote","Versões diferentes","Sem pacotes comuns","Modos diferentes","Escolham a mesma opção","Pacote comum","Jogar","Próximo pacote","Sair da sala","Podem jogar um jogo normal se ambos concordarem.","Volta ao menu e tenta novamente."},
 NLD={"Pakketten controleren…","Wachten op de andere speler…","Pakketten komen overeen","Standaardspel","Geen akkoord","Andere pakketten gekozen","Er ontbreekt een pakket","Andere versies","Geen gedeelde pakketten","Andere speltypen","Kies dezelfde optie","Gedeeld pakket","Spelen","Volgend pakket","Lobby verlaten","Als jullie allebei akkoord gaan, kunnen jullie een standaardspel spelen.","Ga terug naar het menu en probeer het opnieuw."},
 CZE={"Kontrola balíčků…","Čekání na druhého hráče…","Balíčky se shodují","Standardní hra","Bez shody","Různé balíčky","Jednomu hráči chybí balíček","Různé verze balíčku","Žádné společné balíčky","Různé režimy","Zvolte stejnou možnost","Společný balíček","Hrát","Další balíček","Opustit místnost","Pokud oba souhlasíte, můžete hrát standardní hru.","Vraťte se do nabídky a zkuste to znovu."},
 CRO={"Provjera paketa…","Čekanje drugog igrača…","Paketi se podudaraju","Standardna igra","Nema dogovora","Različiti paketi","Jednom igraču nedostaje paket","Različite verzije paketa","Nema zajedničkih paketa","Različiti načini igre","Odaberite istu opciju","Zajednički paket","Igraj","Sljedeći paket","Napusti predvorje","Ako se oboje slažete, možete igrati standardnu igru.","Vrati se na izbornik i pokušaj ponovno."},
 GRC={"Έλεγχος πακέτων…","Αναμονή για τον άλλο παίκτη…","Τα πακέτα ταιριάζουν","Κανονικό παιχνίδι","Δεν υπάρχει συμφωνία","Διαφορετικά πακέτα","Λείπει ένα πακέτο","Διαφορετικές εκδόσεις","Δεν υπάρχουν κοινά πακέτα","Διαφορετικοί τρόποι παιχνιδιού","Κάντε την ίδια επιλογή","Κοινό πακέτο","Παίξε","Επόμενο πακέτο","Έξοδος","Αν συμφωνείτε και οι δύο, μπορείτε να παίξετε κανονικό παιχνίδι.","Επιστρέψτε στο μενού και δοκιμάστε ξανά."},
 RUS={"Проверка наборов…","Ждём второго игрока…","Наборы совпадают","Обычная игра","Нет согласия","Выбраны разные наборы","У игрока нет набора","Разные версии набора","Нет общих наборов","Разные режимы игры","Выберите один вариант","Общий набор","Играть","Другой набор","Выйти","Если вы оба согласны, можно сыграть в обычную игру.","Вернитесь в меню и повторите попытку."},
 DNK={"Kontrollerer pakker…","Venter på den anden spiller…","Pakkerne passer","Standardspil","Ingen aftale","Forskellige pakker","En spiller mangler en pakke","Forskellige versioner","Ingen fælles pakker","Forskellige spiltilstande","Vælg samme mulighed","Fælles pakke","Spil","Næste pakke","Forlad lobbyen","I kan spille et standardspil, hvis I begge er enige.","Gå tilbage til menuen og prøv igen."},
 SWE={"Kontrollerar paket…","Väntar på den andra spelaren…","Paketen matchar","Standardspel","Ingen överenskommelse","Olika paket","En spelare saknar ett paket","Olika versioner","Inga gemensamma paket","Olika spellägen","Välj samma alternativ","Gemensamt paket","Spela","Nästa paket","Lämna lobbyn","Ni kan spela ett standardspel om båda vill.","Gå tillbaka till menyn och försök igen."},
 NOR={"Sjekker pakker…","Venter på den andre spilleren…","Pakkene samsvarer","Standardspill","Ingen enighet","Ulike pakker","En spiller mangler en pakke","Ulike versjoner","Ingen felles pakker","Ulike spillmoduser","Velg samme alternativ","Felles pakke","Spill","Neste pakke","Forlat lobbyen","Dere kan spille et standardspill hvis begge vil.","Gå tilbake til menyen og prøv igjen."},
 FIN={"Tarkistetaan paketteja…","Odotetaan toista pelaajaa…","Paketit täsmäävät","Tavallinen peli","Ei yhteistä valintaa","Eri paketit","Toiselta puuttuu paketti","Eri versiot","Ei yhteisiä paketteja","Eri pelitilat","Valitkaa sama vaihtoehto","Yhteinen paketti","Pelaa","Seuraava paketti","Poistu aulasta","Voitte pelata tavallista peliä, jos molemmat hyväksyvät sen.","Palaa valikkoon ja yritä uudelleen."},
 POL={'Sprawdzanie paczek…','Czekamy na decyzję drugiego gracza…','Paczki zgodne','Gra standardowa','Nie udało się uzgodnić paczek','Wybraliście różne paczki','Jednemu z graczy brakuje paczki','Różne wersje paczki','Brak wspólnych paczek','Różne tryby gry','Wybierzcie tę samą opcję','Wspólna paczka','Zagraj','Następna paczka','Opuść lobby','Możecie zagrać w grę standardową, jeśli oboje ją wybierzecie.','Wróć do menu i spróbuj ponownie.'},
 ENG={'Checking packs…','Waiting for the other player…','Packs matched','Standard game','Could not agree on packs','Different packs selected','One player is missing a pack','Different pack versions','No shared packs','Different game modes','Choose the same option','Shared pack','Play','Next pack','Leave lobby','You can play a standard game if you both agree.','Return to the menu and try again.'}
}
-- RoundEnd loads PlayerSummary before PrepareForNextRound. When the
-- remote player wins, the local client can report IsGameOver=false and
-- wait for another round choice while its peer waits for the rematch.
-- FinalCountdown always closes the agreed two-client pack plan. Only
-- override the decision in RoundEnd, leaving scoring and winners native.
if EndOfRound and EndOfRound.DoEndLastRound and IsGameOver and not P.ending
   and AmDoingSofaVsSofaGame and AmDoingSofaVsSofaGame()
   and GetCurrentRoundName and string.lower(GetCurrentRoundName() or '')=='finalcountdown'
   and log('@buzz/lobby/slot/5/'..peer())>100 then
    local gameOver=IsGameOver
    P.ending=true
    IsGameOver=function(...)
        local over=gameOver(...)
        trace(over and 'finish/native' or 'finish/paired')
        return true
    end
end
local function leave(inLobby)
    if P.leaving then return end
    P.leaving=true
    log('@buzz/lobby/leave')
    Network.LeaveGame(false,false)
    if inLobby and CancelContestantSetup then
        if PauseMenuSetQuitSelected then PauseMenuSetQuitSelected() end
        CancelContestantSetup()
    end
end
local types = {'PointBuilder','BoilingPoint','BetIt','TriggerFinger','FinalCountdown'}
-- Flush retains the design's choices. Refill its rounds as in the
-- game's own custom round selector, without touching the retail design.
local function setPackMinimum(minimum)
    FlushGamePlanDesign('GAMEPLAN_BUZZ_PACK_SOFA')
    SetRoundMinimumPlayersOverride(minimum)
    for _,kind in ipairs(types) do
        AddGamePlanDesignRound(kind,kind=='FinalCountdown' and 3 or 0)
    end
    SaveGamePlanDesign()
end
local unconfirmed={
    POL='Rywal nie potwierdził obsługi paczek. Zagrać bez nich?',
    ENG='Pack support was not confirmed. Play without packs?',
    DEU='Paketunterstützung nicht bestätigt. Ohne Pakete spielen?',
    FRA='Packs non confirmés. Jouer sans packs ?',
    ITA='Pacchetti non confermati. Giocare senza pacchetti?',
    ESP='No se han confirmado los paquetes. ¿Jugar sin ellos?',
    PRT='Suporte para pacotes não confirmado. Jogar sem pacotes?',
    NLD='Pakketten niet bevestigd. Zonder pakketten spelen?',
    CZE='Podpora balíčků nebyla potvrzena. Hrát bez nich?',
    CRO='Podrška za pakete nije potvrđena. Igrati bez njih?',
    GRC='Δεν επιβεβαιώθηκε η υποστήριξη πακέτων. Παιχνίδι χωρίς πακέτα;',
    RUS='Поддержка наборов не подтверждена. Играть без них?',
    DNK='Pakker blev ikke bekræftet. Spil uden pakker?',
    FIN='Pakettien tukea ei vahvistettu. Pelataanko ilman paketteja?',
    NOR='Pakkestøtte er ikke bekreftet. Spille uten pakker?',
    SWE='Paketstöd har inte bekräftats. Spela utan paket?'
}
local function lobby()
    if P.leaving then P.status=nil;return end
    -- A guest can enter character selection while the host is still
    -- inviting friends. Begin discovery together on the native countdown.
    if Network.IsBuddyGame and Network.IsBuddyGame() and P.timerStarted
       and not P.timerStarted() and log('@buzz/lobby/selected')==1 then
        P.status=nil
        return
    end
    local other=peer()
    local state=log('@buzz/lobby/peer/'..other)
    local box=MessageBoxMediator
    local text=words[string.upper(GetDataLocaleString and GetDataLocaleString() or '')] or words.ENG
    if P.other~=other or P.count~=state then
        P.other,P.count=other,state
        P.offerReady,P.offered=nil,nil
        P.changed=GetTimeNow and GetTimeNow()
        P.index=1
        trace('lobby/'..Network.GetClientCountInGame()..'/'..state)
        if P.dialog and box.IsMessageBoxOpen() then box.HideMessageBox() end
        P.dialog=nil
    end
    if state==0 then P.status=nil;return end
    if state>=18 and state<=27 and state~=20 and state~=21 and other~='' and P.timerStarted and P.timerStarted()
       and ContestantSelection.StartCountdown and not ContestantSelection.IsGameLocked() then
        ContestantSelection.StartCountdown()
    end
    P.status=nil
    if state==17 or state==18 then P.status=text[1];return end
    if state==19 then
        P.status=text[2]
        if box and not box.IsMessageBoxOpen() and GetTimeDifferenceSecondsNow(P.changed)>0.6 then
            if P.dialog then leave(true);return end
            box.ShowGenericMessageBox(false,false,text[2],false,P.proposal or text[2],false,
                text[15],false)
            P.dialog=true
        end
        return
    end
    if state<=16 or state==20 then
        if P.changed and GetTimeDifferenceSecondsNow(P.changed)<4 then P.status=text[state==20 and 4 or 3] end
        return
    end
    if state==28 then
        -- A stock peer cannot pause its countdown or participate in a vote.
        if ContestantSelection.IsGameLocked() then
            if P.dialog and box and box.IsMessageBoxOpen() then box.HideMessageBox() end
            leave(true)
            return
        end
        if not box or box.IsMessageBoxOpen() then return end
        if P.dialog then
            P.dialog=nil
            -- Ignore an edge carried over from selecting the profile.
            if GetTimeDifferenceSecondsNow(P.offered)<0.35 then P.offerReady=nil;return end
            if box.GetButtonPress()~=0 or log('@buzz/lobby/stock/'..other)~=1 then leave(true);return end
            setPackMinimum(0)
            trace('fallback')
            return
        end
        -- Discovery may have finished before the first local buzzer joined.
        -- Start the guard here so that joining cannot accept standard play.
        if ContestantSelection.GetNumberLocalParticipants()==0 then P.offerReady=nil;return end
        if not P.offerReady then P.offerReady=GetTimeNow();return end
        if GetTimeDifferenceSecondsNow(P.offerReady)<0.8 then return end
        P.offered=GetTimeNow()
        local lang=string.upper(GetDataLocaleString and GetDataLocaleString() or '')
        box.ShowGenericMessageBox(false,false,'Buzz!',false,unconfirmed[lang] or unconfirmed.ENG,false,text[4],false,text[15],false)
        P.dialog=true
        return
    end
    if state==21 and GetTimeDifferenceSecondsNow(P.changed)>8 then leave(true);return end
    if not box or box.IsMessageBoxOpen() then return end
    -- Let the local player claim a buzzer before displaying a choice. The
    -- same red press that joins the lobby must not also cast a vote.
    if state~=21 and not P.dialog then
        if ContestantSelection.GetNumberLocalParticipants()==0 then return end
        if not P.joined then P.joined=GetTimeNow() end
        if GetTimeDifferenceSecondsNow(P.joined)<1 then return end
    end
    local function candidate(i) return log('@buzz/lobby/candidate/'..i) end
    local id=candidate(P.index)
    local multi=candidate(2)>0
    if P.dialog then
        local btn=box.GetButtonPress()
        P.dialog=nil
        trace('vote/'..btn)
        if state==21 or btn==(multi and 3 or (id>0 and 2 or 1)) then leave(true);return
        elseif btn==1 and multi then
            P.index=P.index+1
            id=candidate(P.index)
            if id==0 then P.index=1;id=candidate(1) end
        elseif btn==0 or btn==(multi and 2 or 1) then
            if btn~=0 or id==0 then P.proposal=text[4] end
            log('@buzz/lobby/vote/'..((btn==0 and id>0) and P.index or 0))
            return
        end
    end
    if state==21 then
        box.ShowGenericMessageBox(false,false,text[5],false,text[17],false,text[15],false)
    else
        local title=text[state-16]
        local body=text[16]
        if id>0 then
            local name=Text.GetTextFromNamedString('PackTitlePk'..id..'Pack')
            P.proposal=name
            body=text[12]..'\n'..name
        end
        box.ShowGenericMessageBox(false,false,title,false,body,false,
            id>0 and text[13] or text[4],false,multi and text[14] or (id>0 and text[4] or text[15]),false,
            multi and text[4] or (id>0 and text[15] or nil),false,
            multi and text[15] or nil,false,nil,nil,nil)
    end
    P.dialog=true
end
if Network and ContestantSelection and ContestantSelection.SetOnlineCSStateString and ContestantSelection.SetOnlineCSStateString~=P.set then
    local set=ContestantSelection.SetOnlineCSStateString
    P.set=function(text,...) return set(P.status or text,...) end
    ContestantSelection.SetOnlineCSStateString=P.set
end
if Network and ContestantSelection then
    for _,key in ipairs({'HasLobbyCountdownStarted','GetLobbyCounter','NumClientsJoined'}) do
        local native = ContestantSelection[key]
        if native and native ~= P[key] and not
           (BuzzRoundFix and native==BuzzRoundFix.checkAvatar) then
            if key=='HasLobbyCountdownStarted' then P.timerStarted=native end
            P[key] = function(...)
                lobby()
                return native(...)
            end
            ContestantSelection[key] = P[key]
        end
    end
end
if #P.packs>0 then
local function copy(t)
    local r = {}
    for k,v in pairs(t) do r[k]=v end
    return r
end
local labels = {
 POL={'Wspólne paczki','Wybierz paczkę','Zagrajcie na paczkach, które macie oboje.','Oboje wybierzcie tę samą paczkę.'},
 CRO={'Zajednički paketi','Odaberi paket','Igrajte s paketima koje oboje imate.','Oboje odaberite isti paket.'},
 CZE={'Společné balíčky','Vybrat balíček','Hrajte s balíčky, které máte oba.','Oba vyberte stejný balíček.'},
 GRC={'Κοινά πακέτα','Επιλογή πακέτου','Παίξτε με τα πακέτα που έχετε και οι δύο.','Επιλέξτε και οι δύο το ίδιο πακέτο.'},
 RUS={'Общие наборы','Выбрать набор','Играйте с наборами, которые есть у обоих.','Выберите один и тот же набор.'},
 DEU={'Gemeinsame Pakete','Paket wählen','Spielt mit den Paketen, die ihr beide habt.','Wählt beide dasselbe Paket.'},
 FRA={'Packs communs','Choisir un pack','Jouez avec les packs que vous avez en commun.','Choisissez tous les deux le même pack.'},
 ITA={'Pacchetti comuni','Scegli un pacchetto','Giocate con i pacchetti che avete in comune.','Scegliete entrambi lo stesso pacchetto.'},
 NLD={'Gedeelde pakketten','Pakket kiezen','Speel met de pakketten die jullie allebei hebben.','Kies allebei hetzelfde pakket.'},
 ESP={'Packs comunes','Elegir un pack','Jugad con los packs que tengáis en común.','Elegid los dos el mismo pack.'},
 PRT={'Pacotes comuns','Escolher pacote','Joguem com os pacotes que têm em comum.','Escolham ambos o mesmo pacote.'},
 DNK={'Fælles pakker','Vælg pakke','Spil med de pakker, I begge har.','Vælg begge den samme pakke.'},
 FIN={'Yhteiset paketit','Valitse paketti','Pelatkaa paketeilla, jotka teillä molemmilla on.','Valitkaa molemmat sama paketti.'},
 NOR={'Felles pakker','Velg pakke','Spill med pakkene dere begge har.','Velg samme pakke begge to.'},
 SWE={'Gemensamma paket','Välj paket','Spela med paketen som ni båda har.','Välj samma paket båda två.'}
}
if Menu and Menu.Online and Menu.Online.BuildMenu and Menu.Online.BuildMenu ~= P.build then
    local build = Menu.Online.BuildMenu
    P.build = function(...)
        local lang = string.upper(GetDataLocaleString())
        local words = labels[lang] or {'Shared packs','Choose a pack','Play with the packs you both have.','Both players must choose the same pack.'}
        local players,template,friends = {},nil,nil
        local add = Menu_Instance.AddMenuItem
        Menu_Instance.AddMenuItem = function(self,item,...)
            if item._ActivationCallback == Menu.Callbacks.StartSofaVsSofa and item._ActivationCallback then
                table.insert(players,copy(item))
            elseif item._TitleString and item._TitleString[2]=='MainMenu_Online_NormalGame_Title' then
                template=copy(item)
            elseif item._TitleString and item._TitleString[2]=='MainMenu_Online_CustomGame_Title' then
                friends=copy(item)
            end
            return add(self,item,...)
        end
        local menu = build(...)
        Menu_Instance.AddMenuItem = add
        trace('menu/' .. lang .. '/' .. #players)
        if not template or #players==0 then return menu end
        local installed,ids = {},{}
        local function choose(id)
            log('@buzz/lobby/mode/' .. lang .. '/' .. id .. ',' .. (#ids<=16 and table.concat(ids,',') or tostring(id)))
            if log('@buzz/lobby/restore-design')==1 then
                setPackMinimum(2)
                log('@buzz/lobby/restored')
            end
            trace('mode/' .. id)
            P.leaving,P.joined,P.proposal=nil,nil,nil
        end
        local function playerMenu(id)
            local sub = Menu_Instance:New({})
            sub:Initialise(Menu.Type._Text,'BuzzPack' .. id)
            for _,player in ipairs(players) do
                local entry=copy(player)
                local start=entry._ActivationCallback
                entry._ActivationCallback=function(...)
                    choose(id)
                    P.custom=true
                    return start(...)
                end
                sub:AddMenuItem(entry)
            end
            return sub
        end
        -- Arm the selected pack before an invitation can switch menus. Reuse
        -- the native friend branch, including its access and player checks.
        local inviteHints={
            POL='Gospodarz zaprasza znajomego. Gość czeka tutaj na zaproszenie.',
            FRA='L’hôte invite un ami. L’invité attend ici.',
            ITA='Chi ospita invita un amico. Chi riceve l’invito aspetta qui.',
            DEU='Der Gastgeber lädt ein. Der Gast wartet hier.',
            ESP='El anfitrión invita a un amigo. El invitado espera aquí.',
            PRT='O anfitrião convida um amigo. O convidado espera aqui.',
            NLD='De host nodigt een vriend uit. De gast wacht hier.',
            RUS='Ведущий приглашает друга. Гость ждёт здесь.',
            CZE='Hostitel pozve přítele. Host čeká zde.',
            CRO='Domaćin poziva prijatelja. Gost čeka ovdje.',
            GRC='Ο οικοδεσπότης προσκαλεί έναν φίλο. Ο καλεσμένος περιμένει εδώ.',
            DNK='Værten inviterer en ven. Gæsten venter her.',
            FIN='Isäntä kutsuu ystävän. Vieras odottaa tässä.',
            NOR='Verten inviterer en venn. Gjesten venter her.',
            SWE='Värden bjuder in en vän. Gästen väntar här.'
        }
        local function attach(item,id)
            item._StaticSubMenu=playerMenu(id)
            if not friends then return end
            local routes=Menu_Instance:New({})
            routes:Initialise(Menu.Type._Text,'BuzzPackRoutes'..id)
            local public=copy(template)
            public._StaticSubMenu=item._StaticSubMenu
            public._BackCallback=function() log('@buzz/lobby/mode/') end
            local private=copy(friends)
            private._TooltipString={Menu.RAWSTRING,inviteHints[lang] or 'The host invites a friend. The guest waits here for the invitation.'}
            routes:AddMenuItem(public)
            routes:AddMenuItem(private)
            item._StaticSubMenu=routes
            item._HeaderString=item._TitleString
            local allowed=item._Precondition
            item._Precondition=function(...)
                if allowed and not allowed(...) then return false end
                choose(id)
                return true
            end
        end
        local manager = Menu.PackManagement
        if not manager or not manager.GetListOfDownloadedPacks then return menu end
        for _,pack in ipairs(P.packs) do
            if pack[1]==lang then installed[pack[2]]=true end
        end
        local picker = Menu_Instance:New({})
        picker:Initialise(Menu.Type._Text,'BuzzPackPicker')
        for _,pack in ipairs(manager.GetListOfDownloadedPacks()) do
            local game = GetPackInfo4PlayerGameName(pack.id) or ''
            local slot = tonumber(string.match(game,'^p(%d+)PackGame4p$'))
            if installed[slot] and IsPackAtIndexEnabled(pack.nth) then
                local item=copy(template)
                item._TitleString={Menu.NAMEDTEXT,GetPackInfoMenuNameKey(pack.id)}
                item._TooltipString={Menu.NAMEDTEXT,GetPackInfoDescriptionKey(pack.id)}
                attach(item,slot)
                picker:AddMenuItem(item)
                table.insert(ids,slot)
            end
        end
        trace('picker/' .. #ids)
        if #ids==0 then return menu end
        local function option(i,sub)
            local item=copy(template)
            item._StaticSubMenu=sub
            item._TitleString={Menu.RAWSTRING,words[i]}
            item._TooltipString={Menu.RAWSTRING,words[i+2]}
            if i==2 then item._HeaderString={Menu.RAWSTRING,words[i]} else attach(item,0) end
            menu:AddMenuItem(item)
        end
        if #ids<=16 then option(1,nil) end
        option(2,picker)
        return menu
    end
    Menu.Online.BuildMenu=P.build
end
if Menu and Menu.Callbacks and Menu.Callbacks.StartSofaVsSofa and Menu.Callbacks.StartSofaVsSofa ~= P.start then
    local start = Menu.Callbacks.StartSofaVsSofa
    P.start=function(...)
        if not P.custom then log('@buzz/lobby/mode/') end
        P.custom=nil
        return start(...)
    end
    Menu.Callbacks.StartSofaVsSofa=P.start
end
local function ticket(slot, round)
    return 12000000 + 10 * slot + round
end
if AddRoundNew and P.add ~= AddRoundNew then
    local add = AddRoundNew
    P.add = function(id,game,channel,kind,category,dir,file,...)
        local result = add(id,game,channel,kind,category,dir,file,...)
        if type(game)=='string' and kind=='PointBuilder' then
            local slot = tonumber(string.match(game,'^p(%d+)PackGame[48]p$'))
            for _,pack in ipairs(P.packs) do
                local number = pack[2]
                if number == slot and dir == string.format('PACK%04d',slot) and not P.seen[slot] then
                    P.seen[slot] = true
                    for j,name in ipairs(types) do
                        add(ticket(slot,j),'NetworkGame',channel,name,category,dir,file)
                    end
                    trace('registered/' .. slot)
                end
            end
        end
        return result
    end
    AddRoundNew = P.add
end
if AddRoundChoice and AddRoundChoice~=P.choice then
    local nativeChoice=AddRoundChoice
    P.choice=function(id,...)
        local num=tonumber(id)
        if num and num>=12001011 and num<=12099995 and AmDoingSofaVsSofaGame() then
            local step=num%10
            local slot=log('@buzz/lobby/slot/'..step..'/'..peer())
            if slot<=100 then leave();return end
            trace('local/'..step..'/'..slot)
            id=string.format('%.0f',ticket(slot,step))
        end
        return nativeChoice(id,...)
    end
    AddRoundChoice=P.choice
end
if ProcessSelectedRounds and ProcessSelectedRounds ~= P.process and AddRoundChoice then
    local process = ProcessSelectedRounds
    P.process = function(...)
        local other=peer()
        if not AmDoingSofaVsSofaGame() then
            trace('standard')
            return process(...)
        end
        local step = GetCurrentRoundInGame() + 1
        local name = GetNextRoundName and GetNextRoundName() or ''
        trace('round/' .. step .. '/' .. tostring(name))
        for j,t in ipairs(types) do
            if string.lower(t) == string.lower(name or '') then step = j end
        end
        local slot = log('@buzz/lobby/slot/' .. step .. '/' .. other)
        if slot==0 then trace('standard'); return process(...) end
        if step < 1 or step > #types or slot<=100 then leave();return end
        AddRoundChoice(string.format('%.0f',ticket(slot,step)))
        local count = GetNumberOfRoundChoicesAvailable()
        trace('choices/' .. count .. '/' .. slot)
        if count == 0 then leave() end
    end
    ProcessSelectedRounds = P.process
end
end -- installed packs
end
)lua";

static const char* pack_slots() {
#ifdef BUZZ_ONLINE_CUSTOM_PACKS
    return getenv("BUZZ_PACK_SLOTS");
#else
    return nullptr;
#endif
}

static std::string paired_script() {
    const char* me = getenv("PS3_NP_ONLINE_ID");
    const char* ids = pack_slots();
    if(!ids)ids="";
    if (!buzz_revival::attached() || !me || strlen(me)<3 || strlen(me)>16 ||
        strspn(me,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=strlen(me) ||
        strlen(ids)>4096) return {};
    std::string packs;
    const char* end=ids+strlen(ids);
    for(const char* at=ids;at<end;){
        if(end-at<6 || strspn(at,"ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=3) return {};
        unsigned value=0;
        auto [next,ec]=std::from_chars(at+3,end,value);
        if(ec!=std::errc{} || value<=100 || value>9999)return {};
        packs+="{'" + std::string(at,3) + "'," + std::to_string(value)+"},";
        if(next==end)break;
        if(*next!=',' || next+1==end)return {};
        at=next+1;
    }
    // This script is cached at boot, before the player may have signed in.
    return std::string("BuzzPairedPacks=BuzzPairedPacks or {seen={},dynamic=")+
        (buzz_social::available?"true":"false")+",me=string.lower('"+me+"'),packs={"+packs+"}}\n"+paired_policy;
}

#endif
constexpr char rounds_policy[]=R"lua(
if type(BuzzRoundFix) == 'table' then return BuzzRoundFix.install() end
local M = {}
BuzzRoundFix = M

local TEXT, PICTURE, MUSIC, VIDEO, GRADUAL = 1, 2, 4, 8, 16
local KINDS = TEXT + PICTURE + MUSIC + VIDEO
-- The game's own settings (roundtypes.clu), by AddRoundType argument 2, lowercased.
local textOnly = {passthebomb = true, piefight = true, finalcountdown = true, eliminator = true,
                  onthespot = true, boilingpoint = true}
local gradualRounds = {piefight = true, eliminator = true}

local function has(flags, flag) return ((flags - flags % flag) / flag) % 2 == 1 end
local function lower(name)
    if type(name) ~= 'string' then return '' end
    return string.lower(name)
end
local function defaults(round)
    return (textOnly[round] and TEXT or KINDS) + (gradualRounds[round] and GRADUAL or 0)
end
local function currentRound()
    if type(GetCurrentRoundName) ~= 'function' then return '' end
    return lower(GetCurrentRoundName())
end

-- The pack game being played (from its launch), and its rounds' settings.
M.parsed = {}
local function rounds(game)
    if type(game) ~= 'string' or type(_G) ~= 'table' then return nil end
    local data = _G['BuzzRoundFix_' .. game]
    if type(data) ~= 'string' then return nil end
    local cached = M.parsed[game]
    if cached and cached.data == data then return cached.list end
    local list, from = {}, 1
    while from <= string.len(data) do
        local stop = string.find(data, ',', from, true) or (string.len(data) + 1)
        local item = string.sub(data, from, stop - 1)
        local eq = string.find(item, '=', 1, true)
        if eq then
            local flags = tonumber(string.sub(item, eq + 1))
            if flags then table.insert(list, {type = lower(string.sub(item, 1, eq - 1)), flags = flags}) end
        end
        from = stop + 1
    end
    M.parsed[game] = {data = data, list = list}
    return list
end
-- Registration, menu and gameplay can run in separate Lua environments.
-- The port consumes @buzz/ messages locally, before file resolution.
local bridge = IncludeScript
local tracing = bridge('@buzz/trace') == 1
local function registerPlan()
    local add = AddGamePlanRounds
    if type(add) ~= 'function' then return end
    if add == M.add then add = M.original end
    M.original = add
    local positions = {}
    M.add = function(game, kind, count, ...)
        if type(game) == 'string' and string.find(game, '^p%d+PackGame[48]p$') then
            local index = (positions[game] or 0) + 1
            positions[game] = index
            local list = rounds(game)
            local entry = list and list[index]
            local flags = entry and entry.type == lower(kind) and entry.flags or defaults(lower(kind))
            bridge('@buzz/add/' .. lower(game) .. '/' .. index .. '/' .. lower(kind), flags, count or 0)
        end
        return add(game, kind, count, ...)
    end
    AddGamePlanRounds = M.add
end
M.registerPlan = registerPlan
M.currentSettings = function()
    local round = currentRound()
    if round == '' or type(GetCurrentRoundInGame) ~= 'function' then return nil, round end
    local index = GetCurrentRoundInGame()
    if type(index) ~= 'number' then return nil, round end
    local flags, count = bridge('@buzz/round/' .. index .. '/' .. round, 0)
    if flags and flags > 0 then return flags, round, count end
    return nil, round
end

-- Custom packs normally launch the four-player plan directly. Reuse the
-- home menu's player selector and its check for a second receiver.
local function installPackSelector()
    local home = type(Menu) == 'table' and Menu.Home
    local list = type(home) == 'table' and home.GetPackList
    if type(list) ~= 'function' or list == M.list then return end
    local function prepare(item)
        local params = type(item) == 'table' and item._ActivationParam
        if type(params) == 'table' and params[1] == 'GAMEPLAN_PACK_4P'
           and type(params[2]) == 'string' and item._DynamicSubMenu == nil then
            local _, _, id = string.find(params[2], '^p(%d+)PackGame4p$')
            local wide = string.match(params[2], '^p(%d+)QtvWideGame4p$')
            id = id or wide
            if id and tonumber(id) >= 101 and type(home.BuildMenu) == 'function'
               and type(home.SetGameLaunchParams) == 'function' then
                item._ActivationCallback = home.SetGameLaunchParams
                item._ActivationParam = {params[1], params[2], 'GAMEPLAN_PACK_8P', 'p' .. id .. (wide and 'QtvWideGame8p' or 'PackGame8p')}
                item._DynamicSubMenu = home.BuildMenu
            end
        end
    end
    M.list = function(...)
        local class = Menu_Instance
        local add = type(class) == 'table' and class.AddMenuItem
        if type(add) ~= 'function' then return list(...) end
        class.AddMenuItem = function(self, item, ...)
            prepare(item)
            return add(self, item, ...)
        end
        local ok, a, b, c = pcall(list, ...)
        class.AddMenuItem = add
        if not ok then error(a) end
        return a, b, c
    end
    home.GetPackList = M.list
end

local function installPackGamePlan()
    if type(Menu) ~= 'table' or type(Menu.Callbacks) ~= 'table' then return end
    local callbacks = Menu.Callbacks
    local launch = callbacks.SetGameLaunch
    -- Already ours, or the menu callbacks were loaded again (then wrap the new one).
    if type(launch) ~= 'function' or launch == M.launch then return end
    M.launch = function(context, params, flag)
        local game = ""
        local name = type(params) == 'table' and params[2]
)lua"
#ifdef BUZZ_REVIVAL
R"lua(
        local sofa = name == 'NetworkGame' and params[1] == 'GAMEPLAN_SOFA_SOFA'
        local preview = name == 'ChannelHopperGame4p' and params[1] == 'GAMEPLAN_STANDARD_4P'
        if (sofa or preview) and bridge(preview and '@buzz/preview' or '@buzz/online') == 1 then
            local copy = {}
            for k,v in pairs(params) do copy[k] = v end
            copy[1] = 'GAMEPLAN_BUZZ_SOFA'
            if tracing then bridge('@buzz/log/sofa/' .. name) end
            params = copy
        elseif sofa and bridge('@buzz/lobby/selected')==1 then
            local copy = {}
            for k,v in pairs(params) do copy[k] = v end
            copy[1]='GAMEPLAN_BUZZ_PACK_SOFA'
            params=copy
        end
)lua"
#endif
R"lua(
        local first, last, number
        if type(name) == 'string' then first, last, number = string.find(name, '^p(%d+)PackGame') end
        if number and tonumber(number) >= 101 then
            game = lower(name)
            if params[1] == 'GAMEPLAN_PACK_4P' or params[1] == 'GAMEPLAN_PACK_8P' then
                params = {'GAMEPLAN_DEFAULT', params[2], params[3]}
            end
        end
        -- The new selector can launch either mixed design. Older Studio
        -- packs only carry the original four-player one.
        if type(name)=='string' then
            local four = params[1]=='GAMEPLAN_PACK_4P'
            local eight = params[1]=='GAMEPLAN_PACK_8P'
            local id = four and (string.match(lower(name),'^p(%d+)qtvpackgame4p$') or
                                 string.match(lower(name),'^p(%d+)qtvwidegame4p$')) or
                       eight and string.match(lower(name),'^p(%d+)qtvwidegame8p$')
            if id then
                game = lower(name)
                local copy = {}
                for k,v in pairs(params) do copy[k]=v end
                copy[1]='GAMEPLAN_BUZZ_QTV_'..id..(eight and '_8P' or '')
                params=copy
            end
        end
        bridge("@buzz/start/" .. game)
        return launch(context, params, flag)
    end
    callbacks.SetGameLaunch = M.launch
end

)lua"
#ifdef BUZZ_REVIVAL
R"lua(
-- Launching with RPCN still permits couch play. Keep two-player local
-- designs available without changing the stock network round registry.
local function installLocalPlans()
    local create=CreateGamePlanDesign
    if type(create)~='function' or create==M.createPlan or
       type(SetRoundMinimumPlayersOverride)~='function' or bridge('@buzz/rpcn')~=1 then return end
    M.createPlan=function(name,...)
        create(name,...)
        if type(name)=='string' and (string.match(name,'_[48]P$') or name=='GAMEPLAN_RANDOM') then
            SetRoundMinimumPlayersOverride(2)
        end
    end
    CreateGamePlanDesign=M.createPlan
end

)lua"
#endif
R"lua(
local function installRoundTypes()
    local addRoundType = AddRoundType
    if type(addRoundType) ~= 'function' or addRoundType == M.addRoundType then return end
    M.addRoundType = function(a1, roundName, a3, a4, a5, questionPlan, a7, a8, a9, a10,
                              a11, a12, a13, a14, a15, minPlayers, textFlag, a18, a19, a20, ...)
)lua"
#ifdef BUZZ_REVIVAL
R"lua(
        -- A stock peer drops BetIt below three contestants. Lowering its
        -- minimum here makes the peers disagree on the penultimate round.
        if type(minPlayers)=='number' and minPlayers>2 and
           (lower(roundName)~='betit' or bridge('@buzz/rpcn')~=1) then minPlayers=2 end
)lua"
#else
R"lua(
        if type(minPlayers) == 'number' and minPlayers > 2 then minPlayers = 2 end
)lua"
#endif
R"lua(
        if textOnly[lower(roundName)] and textFlag == 1 then textFlag = 0 end
        return addRoundType(a1, roundName, a3, a4, a5, questionPlan, a7, a8, a9, a10,
                            a11, a12, a13, a14, a15, minPlayers, textFlag, a18, a19, a20, ...)
    end
    AddRoundType = M.addRoundType
end

-- Resource types: 0 text, 1 music, 2 video, 3 picture (RoundPlanPreferAssets order).
local preferences = {
    {2, 3, 0, 1}, {3, 1, 2, 0}, {3, 0, 2, 1}, {0, 2, 3, 1},
    {3, 2, 1, 0}, {1, 3, 0, 2}, {0, 3, 2, 1}, {3, 0, 2, 1},
}
local resourceFlag = {[0] = TEXT, [1] = MUSIC, [2] = VIDEO, [3] = PICTURE}
local function storePlan(flags)
    CreateRoundQuestionPlan()
    for i, order in ipairs(preferences) do
        local step = i - 1
        AddRoundQuestionPlanOrder(step, 'QUORDER_CLEARPREFERREDRESOURCETYPE', 0, 0)
        for _, resourceType in ipairs(order) do
            if has(flags, resourceFlag[resourceType]) then
                AddRoundQuestionPlanOrder(step, 'QUORDER_ADDPREFERREDRESOURCETYPE', resourceType, 0)
            end
        end
        AddRoundQuestionPlanOrder(step, 'QUORDER_QUESTIONBYPREFERREDRESOURCETYPE', 0, 0)
    end
    AddRoundQuestionPlanOrder(table.getn(preferences), 'QUORDER_JUMPTOSTEP', 0, 0)
    StoreRoundQuestionPlan()
end

local function installQuestionPlans()
    local planName = GetRoundQuestionPlanScriptName
    if type(planName) ~= 'function' or planName == M.planName then return end
    if type(CreateRoundQuestionPlan) ~= 'function' or type(AddRoundQuestionPlanOrder) ~= 'function'
       or type(StoreRoundQuestionPlan) ~= 'function' then return end
    M.planName = function(...)
        local name = planName(...)
        local flags, round, count = M.currentSettings()
        if count and count > 0 and type(SetNumberOfRoundIterations) == 'function' then
            SetNumberOfRoundIterations(count)
        end
        -- AddRoundType removed the global text restriction, including for non-pack games.
        if textOnly[round] and not flags then flags = defaults(round) end
        if flags and (textOnly[round] or flags % GRADUAL ~= KINDS) and type(IncludeScript) == 'function' then
            -- Replace only the next include, of this plan, with the stored plan.
            local includeScript = IncludeScript
            IncludeScript = function(script, ...)
                IncludeScript = includeScript
                if script == name then
                    if tracing then bridge('@buzz/log/plan/' .. round .. '/' .. flags) end
                    return storePlan(flags)
                end
                return includeScript(script, ...)
            end
        end
        return name
    end
    GetRoundQuestionPlanScriptName = M.planName
end

local function installAnswerBars()
    local bars = AnswerBarSupport
    if type(bars) ~= 'table' or bars.buzzRoundFixHooked then return end
    local present, pause, finish = bars.PresentAnswers, bars.PauseAnswersTeletype, bars.FinishAnswersTeletype
    if type(present) ~= 'function' or type(pause) ~= 'function' or type(finish) ~= 'function' then return end
    local revealing = false
    local function completeReveal()
        if revealing then
            revealing = false
            pause()
            finish()
        end
    end
    bars.PresentAnswers = function(time, style, ...)
        completeReveal()
        local flags, round = M.currentSettings()
        local function show(duration, mode, ...)
            if tracing then bridge('@buzz/log/answers/' .. round .. '/' .. tostring(mode)) end
            return present(duration, mode, ...)
        end
        if flags then
            local gradual = has(flags, GRADUAL)
            if gradual ~= (gradualRounds[round] == true) then
                if gradual and style == nil then
                    revealing = true
                    return show(10, 'RevealText', ...)
                elseif not gradual and style == 'RevealText' then
                    return show(0.5, nil, ...)
                end
            end
        end
        return show(time, style, ...)
    end
    for _, name in ipairs({'ShowIncorrectAnswers', 'ObscureIncorrectAnswers', 'WithdrawAnswers',
                           'WithdrawUnShuffledAnswers', 'UnshuffleAnswers'}) do
        local original = bars[name]
        if type(original) == 'function' then
            bars[name] = function(...)
                completeReveal()
                return original(...)
            end
        end
    end
    bars.buzzRoundFixHooked = true
end

)lua"
#ifdef BUZZ_REVIVAL
R"lua(
-- The retail client resolves duplicate characters independently on each
-- console. Reopen only the conflicting seat before the final profile sync.
local function installCharacterNotice()
    local cs=ContestantSelection
    if not cs or not cs.HasLobbyCountdownStarted or cs.HasLobbyCountdownStarted==M.checkAvatar
       or bridge('@buzz/rpcn')~=1 then return end
    local countdown=cs.HasLobbyCountdownStarted
    local messages={
        POL='Ta postać jest zajęta. Zmień ją po zamknięciu komunikatu.', ENG='Character taken. Choose another character.',
        CRO='Lik je zauzet. Promijeni ga.', CZE='Postava je obsazená. Změň ji.',
        GRC='Διάλεξε άλλον χαρακτήρα.', RUS='Выберите другого персонажа.',
        DEU='Figur belegt. Bitte ändern.', FRA='Personnage pris. Changez-le.',
        ITA='Personaggio occupato. Cambialo.', NLD='Kies een ander personage.',
        ESP='Personaje ocupado. Cámbialo.', PRT='Escolhe outra personagem.',
        DNK='Vælg en anden figur.', FIN='Valitse toinen hahmo.',
        NOR='Velg en annen figur.', SWE='Välj en annan figur.'
    }
    local since,warned,keep,extended
    local function extendLatePick()
        if extended or not Network or not Network.AmPeerToPeerHost
           or not Network.AmPeerToPeerHost() or not Network.SendMessage
           or not cs.StartCountdown or not cs.IsGameLocked or cs.IsGameLocked()
           or not cs.GetLobbyCounter then return end
        local remaining=cs.GetLobbyCounter()
        if not remaining or remaining<=0 or remaining>20 then return end
        -- Same in-game message as the original lobby start. The host must
        -- also start its own timer, since DME does not loop the message back.
        extended=true
        Network.SendMessage('DMEMessageTypeStartCountdown',false)
        cs.StartCountdown()
        if tracing then bridge('@buzz/log/avatar/extend/'..remaining) end
    end
    M.checkAvatar=function(...)
        local started=countdown(...)
        if not started then extended=nil end
        local box=MessageBoxMediator
        local modal=box and box.IsMessageBoxOpen()
        local conflict=bridge(modal and '@buzz/avatar-modal' or '@buzz/avatar')
        if started and conflict>=4 and not keep then extendLatePick() end
        -- Retail clients cannot undo ready. The recomp yields to them
        -- even when hosting. Two cooperating clients use the game's
        -- actual host, independently of RPCN name or controller order.
        if conflict<4 then
            keep=nil
        elseif not modal and not keep and Network and Network.AmPeerToPeerHost then
            local paired=bridge('@buzz/lobby/avatar')
            local host=Network.AmPeerToPeerHost()
            if host and paired==1 then
                keep=true
                if tracing then bridge('@buzz/log/avatar/keep') end
            elseif not host or paired==2 then
                local changed=bridge('@buzz/avatar-retry')
                if changed>=8 and tracing then bridge('@buzz/log/avatar/reselect') end
            end
        end
        if conflict%4>=2 and not modal and cs.SetOnlineCSStateString then
            local lang=string.upper(GetDataLocaleString and GetDataLocaleString() or '')
            cs.SetOnlineCSStateString(lang=='POL' and 'Postać zajęta. Wybierz inną.' or messages[lang] or messages.ENG)
        end
        if conflict%2~=1 or conflict>=4 then
            since,warned=nil,nil
        elseif not since then
            -- Do not let the red press selecting a profile dismiss this dialog.
            since=GetTimeNow()
        elseif not warned and box and not box.IsMessageBoxOpen() and GetTimeDifferenceSecondsNow(since)>0.6 then
            if tracing then bridge('@buzz/log/avatar/notice') end
            local lang=string.upper(GetDataLocaleString and GetDataLocaleString() or '')
            warned=true
            box.ShowGenericMessageBox(false,false,'Buzz!',false,messages[lang] or messages.ENG,false,'OK',false)
        end
        return started
    end
    cs.HasLobbyCountdownStarted=M.checkAvatar
end

)lua"
#endif
R"lua(
function M.install()
)lua"
#ifdef BUZZ_REVIVAL
R"lua(
    installCharacterNotice()
)lua"
#endif
R"lua(
    installPackSelector()
    installPackGamePlan()
    installRoundTypes()
)lua"
#ifdef BUZZ_REVIVAL
R"lua(
    installLocalPlans()
)lua"
#endif
R"lua(
    installQuestionPlans()
    installAnswerBars()
end
M.install()
)lua";

constexpr char questions_policy[]=R"lua(
if type(BuzzNoRepeat) == 'table' then return BuzzNoRepeat.install() end
local M = {}
local bridge = IncludeScript
BuzzNoRepeat = M
function M.plays(id) return bridge('@buzz/plays/' .. id) end
function M.pick(id) return bridge('@buzz/pick/' .. id) end
local tracing = bridge('@buzz/trace') == 1

local function reset()
    bridge('@buzz/reset')
    M.lastId = nil
    M.lastIteration = nil
    M.prompt = nil
    M.spoken = nil
end

function M.install()
    if type(PrepareForAndStartGame) == 'function' and PrepareForAndStartGame ~= M.start then
        local original = PrepareForAndStartGame
        M.start = function(...)
            reset()
            local selection = ContestantSelection
            -- Completed slots include unused handsets (e.g. two players on a four-slot receiver).
            local players = 0
            if selection and selection.GetNumberOfCompletedParticipants and selection.IsParticipantActive then
                for slot = 1, selection.GetNumberOfCompletedParticipants() do
                    if selection.IsParticipantActive(slot) then players = players + 1 end
                end
            end
            bridge('@buzz/gameplay', players)
            return original(...)
        end
        PrepareForAndStartGame = M.start
    end
    if type(PrepareForAndEndGame) == 'function' and PrepareForAndEndGame ~= M.finish then
        local original = PrepareForAndEndGame
        M.finish = function(...)
            reset()
            return original(...)
        end
        PrepareForAndEndGame = M.finish
    end
    local setCurrent = SetQuestionForCurrentIteration
    local draw = SetQuestionIntoCacheForCurrentIteration
    local speechId = GetCurrentQuestionSpeechId
    local resourceType = GetCachedQuestionResourceType
    if type(setCurrent) ~= 'function' or setCurrent == M.wrapper or type(draw) ~= 'function'
       or type(speechId) ~= 'function' or type(resourceType) ~= 'function' then return end
    -- A new definition: a round loaded the script again, so its iteration count starts over.
    M.lastId = nil
    M.lastIteration = nil
    local function iteration()
        if type(GetRoundIterationNumber) ~= 'function' then return nil end
        return GetRoundIterationNumber()
    end
    local function identity()
        local id = speechId()
        if type(id) == 'number' and id > 0 then id = string.format('%.0f', id) end
        if type(id) == 'string' and #id == 10 and string.find(id, '^%d+$')
           and string.sub(id, -5) ~= '00000' then return id end
    end
    local function narrate(ucq)
        if bridge('@buzz/narrator') ~= 1 then M.spoken = nil; return end
        local id = ucq and 'ucq' or tostring(speechId())
        local text = ''
        -- Studio packs 101..9999 share a silent track at offset zero.
        local pack = tonumber(string.match(id, '^6(%d%d%d%d)%d%d%d%d%d$'))
        if (ucq or (pack and pack >= 101 and
            (string.sub(id,-5) == '00000' or bridge('@buzz/silent/'..id)==1)))
           and Text and type(Text.DEBUGGetQuestionText) == 'function' then
            local ok, value = pcall(Text.DEBUGGetQuestionText)
            if ok and type(value) == 'string' then text = value end
        end
        local tab = QuestionTabSupport
        -- Bet It reuses the question tab for the stake prompt. Closing that
        -- prompt must not cancel the audio prepared for the actual question.
        if tab and type(tab.PrepareQuestionTabWithNamedText) == 'function' and
           tab.PrepareQuestionTabWithNamedText ~= M.named then
            local named = tab.PrepareQuestionTabWithNamedText
            M.named = function(key, ...)
                M.prompt = key == 'BetItBettingPrompt'
                return named(key, ...)
            end
            tab.PrepareQuestionTabWithNamedText = M.named
        end
        if tab and type(tab.PresentQuestion) == 'function' and tab.PresentQuestion ~= M.present then
            local present = tab.PresentQuestion
            M.present = function(...)
                M.prompt = nil
                bridge('@buzz/read')
                return present(...)
            end
            tab.PresentQuestion = M.present
        end
        if tab and type(tab.WithdrawQuestion) == 'function' and tab.WithdrawQuestion ~= M.withdraw then
            local withdraw = tab.WithdrawQuestion
            M.withdraw = function(...)
                if not M.prompt then
                    bridge('@buzz/narrate', '')
                    M.spoken = nil
                end
                M.prompt = nil
                return withdraw(...)
            end
            tab.WithdrawQuestion = M.withdraw
        end
        local round = type(GetCurrentRoundInGame) == 'function' and GetCurrentRoundInGame()
        local key = tostring(round) .. '/' .. tostring(iteration()) .. '/' .. id .. '/' .. text
        if key ~= M.spoken then
            M.prompt = nil
            M.spoken = key
            bridge('@buzz/narrate', text)
        end
    end
    M.wrapper = function(...)
        -- Downloaded quizzes are ordered. Never draw a replacement locally
        -- for a question chosen by the network host or the UCQ playlist.
        local ucq = type(AmDoingAnyKindOfUCQGame) == 'function' and AmDoingAnyKindOfUCQGame()
        if ucq or (type(AmDoingSofaVsSofaGame) == 'function' and AmDoingSofaVsSofaGame()) then
            setCurrent(...)
            return narrate(ucq)
        end
        local kind = resourceType()
        if tracing then bridge('@buzz/log/resource/' .. tostring(kind)) end
        setCurrent(...)
        -- Some mods only use the native cache to drive transitions.
        -- Record the actual card in that case, never the placeholder.
        if M.customDeck then return end
        local id = identity()
        local step = iteration()
        local round = type(GetCurrentRoundInGame) == 'function' and GetCurrentRoundInGame()
        if not id or (step ~= nil and M.lastIteration == step and M.lastRound == round and M.lastId == id) then
            return narrate()
        end
        if M.plays(id) > 0 then
            local file = type(GetCurrentRoundPackageInfo)=='function' and GetCurrentRoundPackageInfo(1)
            local kinds = {text=0, wave=1, music=1, video=2, picture=3, null=0}
            local pool = string.lower(file or '') .. '/' .. tostring(kinds[kind] or kind)
            local target, size = bridge('@buzz/minimum/' .. pool, 0)
            if tracing then bridge('@buzz/log/pool/' .. pool .. '/' .. tostring(size)) end
            -- The title owns the random cursor and can exclude a category or
            -- difficulty. Bound retries even if a damaged pack never advances.
            local limit = math.min(1024, math.max(64, (size or 0)*4))
            for attempt = 1, limit do
                if M.plays(id) <= (target or 0) then break end
                draw()
                if resourceType() == kind then
                    if type(SetupCachedQuestionAnswerOrder) == 'function' then SetupCachedQuestionAnswerOrder() end
                    setCurrent(...)
                    id = identity()
                    if not id then return narrate() end
                end
            end
        end
        M.lastId, M.lastIteration, M.lastRound = id, step, round
        M.pick(id)
        narrate()
    end
    SetQuestionForCurrentIteration = M.wrapper
end
M.install()
)lua";

constexpr char register_plan_policy[]=R"lua(
if BuzzRoundFix then BuzzRoundFix.registerPlan() end
)lua";
struct LuaChunk {
    const char* source;
    uint32_t length;
    const char* name;
    uint32_t address = 0;
};
// RoundEnd starts a fresh Lua environment. In particular it must unload
// exactly the QAK that Frontend3 loaded. Read the selected DLC's own mapping
// (not its registration script, which mutates game plans). Ordinary games
// and non-Studio packs retain the stock (file, directory) pair.
constexpr char round_packages_policy[]=R"lua(
if BuzzPortRoundRoutingInstalled then return end
local tried = {}
local supported = {}
for _,v in ipairs(BuzzRouteTypes or {}) do supported[v]=true end
local function route(info, name, nextRound)
    return function(index)
        local file, pack = info(index)
        if type(pack) ~= 'string' or type(file) ~= 'string' then return file, pack end
        local id = string.match(string.upper(pack), '^PACK(%d%d%d%d)$')
        if not id then return file, pack end
        local key = string.lower(pack .. '/' .. file)
        local kind
        if nextRound then kind = name()
        else kind = IncludeScript('@buzz-port/recall-round', key, '', unpack(BuzzRouteTypes or {})) end
        -- A special round can share the native bank. Its start script
        -- still needs the selected pack mount even when the file is unchanged.
        local mapped
        if supported[kind] then
            if not tried[id] then
                tried[id] = true
                IncludeScript('Generated/BuzzRoutes' .. id)
            end
            local routes = BuzzPackRoundFiles and BuzzPackRoundFiles[key]
            mapped = routes and routes[kind]
            file = mapped or file
        end
        if nextRound then IncludeScript('@buzz-port/remember-round', key, mapped and kind or '',
                                       index == 1 and 'first' or '') end
        return file, pack
    end
end
GetCurrentRoundPackageInfo = route(GetCurrentRoundPackageInfo, GetCurrentRoundName, false)
GetNextRoundPackageInfo = route(GetNextRoundPackageInfo, GetNextRoundName, true)
BuzzPortRoundRoutingInstalled = true
BuzzPackRoutingInstalled = true
)lua";
LuaChunk round_packages{round_packages_policy, sizeof(round_packages_policy)-1, "@buzz-port/round-packages"};
constexpr char support_install[] = "BuzzGameplay.install('support')";
LuaChunk support{support_install, sizeof(support_install)-1, "@buzz-port/round-support"};
constexpr char pie_install[] = "BuzzGameplay.install('pie')";
constexpr char eliminator_install[] = "BuzzGameplay.install('eliminator')";
LuaChunk api{gameplay_api, sizeof(gameplay_api)-1, "@buzz-port/gameplay"};
LuaChunk pie{pie_install, sizeof(pie_install)-1, "@buzz-port/pie"};
LuaChunk eliminator{eliminator_install, sizeof(eliminator_install)-1, "@buzz-port/eliminator"};
constexpr char early_run[] = "BuzzFrontend.run(false)";
constexpr char home_run[] = "BuzzFrontend.home()";
LuaChunk home_ready{home_run,sizeof(home_run)-1,"@buzz-port/home"};
constexpr char menu_run[] = "BuzzFrontend.run(true)";
LuaChunk front{frontend_api, sizeof(frontend_api)-1, "@buzz-port/frontend"};
LuaChunk early{early_run, sizeof(early_run)-1, "@buzz-port/early"};
LuaChunk menu_ready{menu_run, sizeof(menu_run)-1, "@buzz-port/menu"};
std::vector<LuaChunk> menu_hooks, gameplay_hooks, frontend_hooks;
bool developmentLibrary(const std::string &id) {
    const char *selected=std::getenv("BUZZ_DEV_ROUND");
    return selected && id==selected;
}
void load_hook(const std::string& id, const char* file, std::vector<LuaChunk>& hooks) {
    std::ifstream input(buzz_mods::folder(id)/file,std::ios::binary|std::ios::ate);
    const auto size=input.tellg();
    if(size<=0 || size>256*1024)return;
    const auto length=uint32_t(size);
    const bool live=developmentLibrary(id) && !strcmp(file,"rounds.lua");
    const auto bytes=(live ? 256u*1024 : length)+uint32_t(id.size())+1;
    const auto ptr=vm_stack_allocate(&g_vm_stack_alloc,bytes);
    if(!ptr || vm_commit(ptr,bytes)!=0)return;
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(vm_base+ptr),length))return;
    memcpy(vm_base+ptr+length,id.c_str(),id.size()+1);
    hooks.push_back({nullptr,length,id.c_str(),ptr});
}
LuaChunk registration{register_plan_policy, sizeof(register_plan_policy)-1, "@buzz-port/registration"};
#ifdef BUZZ_REVIVAL
LuaChunk sofa{sofa_policy, sizeof(sofa_policy)-1, "@buzz-port/sofa"};
#endif
LuaChunk rounds{rounds_policy, sizeof(rounds_policy)-1, "@buzz-port/rounds"};
LuaChunk questions{questions_policy, sizeof(questions_policy)-1, "@buzz-port/questions"};
#ifdef BUZZ_REVIVAL
// An absent account at boot permanently disables online menus in Quiz World.
// Keep the account-capable path. Only replace the console sign-in prompt,
// returning the game's "continue offline" choice until RPCN is connected.
constexpr char social_policy[]=R"lua(
if type(DisplayNotSignedInScreen)=='function' then
    DisplayNotSignedInScreen=function()
        return IncludeScript('@buzz/rpcn')==1
    end
end
)lua";
constexpr char social_menu_policy[]=R"lua(
local online=Menu and Menu.OnlineSupport
if online and online.ShouldProvideAccessToOnlineMenu and
   online.ShouldProvideAccessToOnlineMenu~=online.buzzPanel then
    local access=online.ShouldProvideAccessToOnlineMenu
    online.buzzPanel=function(...)
        if IncludeScript('@buzz/rpcn')~=1 and IncludeScript('@buzz/social/open')==1 then
            while IncludeScript('@buzz/social/wait')==1 do coroutine.yield() end
            if IncludeScript('@buzz/rpcn')~=1 then return false end
        end
        return access(...)
    end
    online.ShouldProvideAccessToOnlineMenu=online.buzzPanel
end
if online and online.ShowInvite and online.ShowInvite~=online.buzzShowInvite then
    local show=online.ShowInvite
    online.buzzShowInvite=function(index,menu,other,accepted)
        if menu and not accepted and Network.HasReceivedBuddyInvite() then
            local from=Network.GetWhoInviteFrom()
            if from and IncludeScript('@buzz/party/in/'..from)==1 then
                while IncludeScript('@buzz/social/wait')==1 do coroutine.yield() end
                local yes=IncludeScript('@buzz/party/answer')==1
                if not Network.HasReceivedBuddyInvite() or Network.GetWhoInviteFrom()~=from then
                    return true,true
                end
                if not yes then
                    Network.DeclineJoinBuddyGame()
                    Network.CleanupBuddyInvite()
                    return true,true
                end
                accepted=true
            end
        end
        return show(index,menu,other,accepted)
    end
    online.ShowInvite=online.buzzShowInvite
end
)lua";
LuaChunk social_menu{social_menu_policy,sizeof(social_menu_policy)-1,"@buzz-port/rpcn-menu"};
LuaChunk social_boot{social_policy,sizeof(social_policy)-1,"@buzz-port/rpcn-sign-in"};
#endif
LuaChunk store{store_policy, sizeof(store_policy)-1, "@buzz-port/hide-psn-store"};
LuaChunk buzzer_test{buzzer_test_policy, sizeof(buzzer_test_policy)-1, "@buzz-port/buzzer-test-exit"};

bool option(const char* name){
    const auto value=getenv(name);
    if(!value)return true;
    if(!strcmp(value,"0"))return false;
    if(!strcmp(value,"1"))return true;
    fprintf(stderr,"[frontend] %s must be 0 or 1\n",name);std::exit(2);
}
void drain(ppu_context* c){while(g_trampoline_fn){auto fn=g_trampoline_fn;g_trampoline_fn=nullptr;fn(c);}}
void no_np_account(ppu_context* c){
    // Lua C ABI: one boolean result, not a fake successful PSN login.
    c->gpr[4]=0;func_0046B8F8(c);drain(c);c->gpr[3]=1;
    static bool logged=false;if(!logged){logged=true;fprintf(stderr,"[frontend] offline: Network.HasUserNpAccount=false (normal no-account boot path)\n");}
}

// Lua numbers in this title use a 32-bit float and tag 3. Reuse the
// argument slots for return values so the guest stack never needs growing.
struct RoundOptions { float flags, count; };
std::mutex plan_mutex;
std::map<std::string, RoundOptions> plans;
std::string active_game;
bool trace_rounds = false;
#ifdef BUZZ_REVIVAL
int sofa_seed = 0;
bool sofa_ready = false, sofa_preview = false, sofa_four = false;
#endif
// Shared across the frontend, round and results Lua VMs. Only pack
// membership survives a new game. No Lua string or guest pointer escapes.
std::map<std::string, unsigned> asked;
std::map<std::string, std::string> question_pools;

float number(uint32_t slot) {
    if (vm_read32(slot+4) != 3) return 0;
    auto bits = vm_read32(slot);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}
void result(uint32_t slot, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    vm_write32(slot, bits);
    vm_write32(slot+4, 3);
}
#ifdef BUZZ_REVIVAL
// The 1.02 Unity adapter sends the current Medius world in the original
// rematch notification. Reuse that same world via the paired RPCN channel.
bool rematch_supported() {
    // Disc 1.00 has a different layout. Qualify the 1.02 methods and
    // vtables separately from the generated Lua frontend bindings.
    return vm_read32(0x83907c)==0x846740 && vm_read32(0x846740)==0x34c9b4 &&
           vm_read32(0x836af8)==0x843170 && vm_read32(0x843170)==0x221700;
}

// EU 1.02 contestant setup. Saved profiles use 0..31, guests 32..39.
// Device types 16..23 are remote (the game's local check at 0x4a598).
unsigned character_taken(bool modal,bool retry) {
    if(vm_read32(0x8347c4)!=0x8410f8 || vm_read32(0x8410f8)!=0x174e40 ||
       vm_read32(0x834754)!=0x841180 || vm_read32(0x841180)!=0x176320)return false;
    auto valid=[](uint32_t a){return a>=0x10000 && a<0xbfff0000 && !(a&3);};
    auto manager=vm_read32(0x8a5d20),profiles=vm_read32(0x8a6998);
    if(!valid(manager) || !valid(profiles))return false;
    auto inputs=vm_read32(0xa38210);
    if(!valid(inputs))return 0;
    auto devices=vm_read32(inputs+0x94);
    if(!valid(devices))return 0;
    auto slots=vm_read32(manager+0x24);
    if(!valid(slots))return false;
    auto first=vm_read32(slots+4),end=vm_read32(slots+8);
    if(!valid(first) || !valid(end) || end-first>32)return false;
    // The native Ready/Edit handler tests the current menu index at
    // 0x6b1bc. Route a conflicting saved profile through Edit before
    // it can announce readiness. Never change the profile or its costume.
    struct Candidate { uint32_t seat, mask, state, input; };
    Candidate pending[8]{};
    unsigned count=0;
    uint32_t taken=0;
    for(auto at=first;at<end;at+=4){
        auto seat=vm_read32(at);
        if(!valid(seat) || !vm_base[seat+9])continue;
        auto device=vm_read32(seat+0x14),state=vm_read32(seat+0x54);
        if(device<1 || device>8)continue;
        auto input=vm_read32(seat+0x20);
        if(input>=8 || vm_read32(inputs+0x98)-devices<4*(input+1))continue;
        auto type=vm_read32(devices+4*input);
        if(type>24)continue;
        bool remote=type>=16 && type<24;
        if(!remote && state==10){
            auto cursor=vm_read32(seat);
            // Input slots include network players. Resolve the physical
            // handset, including the first player's combined menu device.
            auto handset=type==24 ? 0u : type-8;
            if(cursor<32 && handset<8)pending[count++]={seat,1u<<cursor,state,handset};
            continue;
        }
        auto index=vm_read32(profiles+0x30+4*(device-1));
        if(index>=40)continue;
        auto profile=profiles+0x50+0x394*index+0x58;
        if(!vm_read32(profile))continue;
        auto character=vm_read32(profile+0x30);
        if(character>=32)continue;
        if(!remote && ((state==4 && index<32) || state==15))
            pending[count++]={seat,1u<<character,state,input};
        if(remote && state==15)taken|=1u<<character;
    }
    unsigned blocked=0,conflict=0;
    for(unsigned i=0;i<count;++i){
        auto [seat,mask,state,input]=pending[i];
        if(!(mask & taken))continue;
        if(state==4){
            conflict|=1;
            if(vm_read32(seat)==0)vm_write32(seat,1);
        }else if(state==10){
            blocked|=1u<<input;
            conflict|=2;
        }else if(retry && rematch_supported() && valid(vm_read32(0x8a5d18))){
            // Remove just this seat's entering model before the native
            // Ready -> Edit transition. Leaving it alive hides the new
            // character on stage. Keep the profile, device and timer.
            uint64_t unused=0;
            if(!ppu_guest_call_ct_checked(0x7090c,0x855c28,seat,0,0,0,0,0,0,0,&unused)){
                conflict|=4;
                continue;
            }
            vm_base[manager+0x31]=0; // IsLocalComplete
            vm_base[seat+0x5c]=0; // completed seat
            vm_write32(seat+0x54,4);
            vm_write32(seat,1); // Edit
            vm_base[seat+0x19]=vm_base[seat+0xa]=0; // no fast path, forward
            vm_base[seat+8]=vm_base[seat+0x1c]=1; // consume on the next game tick
            conflict|=8;
        }else conflict|=4;
    }
    buzz_input::guard_characters(modal ? 0 : blocked);
    return conflict;
}

unsigned publish_rematch() {
    using namespace buzz_lobby;
    std::lock_guard lock(mutex);
    if(!hosting || rematch_peer.empty())return 0;
    auto unity=vm_read32(0xa75348);
    if(unity!=0xa7574c || vm_read32(unity)!=0x839040)return 0;
    auto id=vm_read32(unity+0x44);
    if(!id || id>=0x1000000)return 0;
    exchange(id);
    hosting=false;
    rematch_peer.clear();
    return id;
}

unsigned rematch_route(bool start) {
    // At end of game Unity leaves the old world (43), then creates a
    // private world (50). A guest already knows which world to join (49).
    static bool redirected=false;
    if(!start && !redirected)return 0;
    if(!rematch_supported())return 0;
    auto network=vm_read32(0x8a6b48);
    if(!network || network>=0xc0000000)return 0;
    auto leave=vm_read32(network+0xf4), create=vm_read32(network+0xf0), join=vm_read32(network+0xe8);
    if(!leave || !create || !join || (std::max)({leave,create,join})>=0xc0000000 ||
       vm_read32(leave)!=0x836a18 || vm_read32(create)!=0x836be8 || vm_read32(join)!=0x836ae0)return 0;
    auto machine=vm_read32(network+0x18);
    if(!machine || machine>=0xc0000000)return 0;
    auto active=vm_read32(machine+0x14);
    if(start){
        if(!active || active>=0xc0000000 || vm_read32(active+0x14)!=2 ||
           vm_read32(leave+4)!=create)return 0;
        vm_write32(leave+4,join);
        redirected=true;
    }else if(active!=leave){
        if(vm_read32(leave+4)==join)vm_write32(leave+4,create);
        redirected=false;
    }
    return 1;
}

#endif
BuzzFrontendInclude pack_message(const std::string& msg, uint32_t base, uint32_t top) {
    using Target = BuzzFrontendInclude;
    std::lock_guard lock(plan_mutex);
#ifdef BUZZ_REVIVAL
    if(msg=="rematch-reset"){
        rematch_route(false);
        result(base,0);
        return Target::one_result;
    }
    if(msg=="rematch-route" || msg=="rematch-publish"){
        result(base,float(msg=="rematch-route" ? rematch_route(true) : publish_rematch()));
        return Target::one_result;
    }
    if(msg.starts_with("party/")){
        auto op=std::string_view(msg).substr(6);
        int value=buzz_social::control(op);
        if(op=="tick" && !value)buzz_social::activity("menu");
        if(op=="failure")buzz_social::activity("menu");
        if(op=="waiting"){
            std::string slot;
            {std::lock_guard lock(buzz_social::party.mutex);slot=buzz_social::party.slot;}
            buzz_social::activity("lobby",slot);
        }
        result(base,float(value));
        return Target::one_result;
    }
    if(msg=="social/open" || msg=="social/wait"){
        if(msg=="social/open" && buzz_social::available && buzz_social::overlayReady)
            buzz_social::prompt=buzz_social::Requested;
        result(base,buzz_social::prompt!=buzz_social::Idle);
        return Target::one_result;
    }
    if (msg.starts_with("self/") || (buzz_social::available && msg.starts_with("lobby/rematch/"))) {
        auto id=buzz_social::player();
        for(char& c:id)if(c>='A' && c<='Z')c+='a'-'A';
        if(msg.starts_with("self/"))result(base,!id.empty() && id==msg.substr(5));
        else result(base,!id.empty() && rematch_supported()?float(buzz_lobby::command("rematch/"+id)):0);
        return Target::one_result;
    }
    if (msg.starts_with("lobby/")) {
        if(msg.starts_with("lobby/rematch/") && !rematch_supported()){
            result(base,0);
            return Target::one_result;
        }
        if(msg.starts_with("lobby/peer/") || msg.starts_with("lobby/mode/"))rematch_route(false);
        result(base, float(buzz_lobby::command(msg.substr(6))));
        return Target::one_result;
    }
    if(msg=="avatar" || msg=="avatar-modal" || msg=="avatar-retry"){
        unsigned conflict=character_taken(msg=="avatar-modal",msg=="avatar-retry");
        static unsigned previous=0;
        if(trace_rounds && conflict!=previous)fprintf(stderr,"[rounds] avatar conflict=%d\n",int(conflict));
        previous=conflict;
        result(base,conflict);
        return Target::one_result;
    }
    if(msg=="rpcn" || msg=="packdesign"){
        result(base,buzz_revival::attached() && (!buzz_social::available || !buzz_social::player().empty()) &&
                    (msg=="rpcn" || pack_slots()));
        return Target::one_result;
    }
    if (msg == "sofa" || msg == "sofa4" || msg == "online" || msg == "preview") {
        result(base, msg == "sofa" ? sofa_seed : msg == "sofa4" ? sofa_four :
                     sofa_ready && (msg == "online" || sofa_preview));
        return Target::one_result;
    }
    if (msg.starts_with("sofaready/") && sofa_seed) {
        sofa_ready = true;
        fprintf(stderr, "[rounds] Sofa seed %d: %s\n", sofa_seed, msg.c_str()+10);
        return Target::consumed;
    }
#endif
    if (msg == "narrator") {
        result(base, buzz_narrator::enabled() ? 1 : 0);
        return Target::one_result;
    }
    if (msg.compare(0,7,"silent/")==0) {
        static const auto silent=[]{
            std::set<std::string> ids;
            if (buzz_narrator::enabled()) {
                std::ifstream input(buzz_narrator::directory()/"silent.txt");
                std::string id;
                while (input >> id) ids.insert(id);
            }
            return ids;
        }();
        result(base, silent.count(msg.substr(7)) ? 1 : 0);
        return Target::one_result;
    }
    if (msg == "read") {
        buzz_narrator::present();
        return Target::consumed;
    }
    if (msg == "narrate" && top == base+16 && vm_read32(base+12)==4) {
        const auto ptr=vm_read32(base+8);
        const auto size=ptr ? vm_read32(ptr+12) : 0;
        buzz_narrator::submit(size && size<=2048 ?
            std::string(reinterpret_cast<const char*>(vm_base+ptr+16),size) : std::string{});
        return Target::consumed;
    }
    if (msg == "trace") {
        result(base, trace_rounds ? 1 : 0);
        return Target::one_result;
    }
    if (trace_rounds && (msg.compare(0, 4, "log/") == 0 || msg.compare(0, 6, "start/") == 0))
        fprintf(stderr, "[rounds] %s %s\n", active_game.c_str(), msg.c_str());
    if (msg.compare(0, 4, "add/") == 0 && top == base+24) {
        const float flags = number(base+8), count = number(base+16);
        if (flags >= 1 && flags <= 31 && count >= 0 && count <= 16777216)
            plans[msg.substr(4)] = {flags, count};
    } else if (msg.compare(0, 6, "start/") == 0) {
        buzz::studio_players.store(0);
        active_game = msg.substr(6);
        asked.clear();
    } else if (msg == "gameplay") {
        const auto count = top == base+16 ? number(base+8) : 0;
        buzz::studio_players.store(count >= 1 && count <= 8 ? unsigned(count) : 0);
    } else if (msg == "reset") {
        buzz_narrator::submit({});
        buzz::studio_players.store(0);
        asked.clear();
    } else if (msg.compare(0, 6, "round/") == 0 && top == base+16) {
#ifdef BUZZ_REVIVAL
        buzz_social::activity("match");
#endif
        const auto it = plans.find(active_game + "/" + msg.substr(6));
        if (trace_rounds)
            fprintf(stderr, "[rounds] %s %s flags=%g count=%g\n", active_game.c_str(), msg.c_str(),
                    it == plans.end() ? 0 : it->second.flags, it == plans.end() ? 0 : it->second.count);
        result(base, it == plans.end() ? 0 : it->second.flags);
        result(base+8, it == plans.end() ? 0 : it->second.count);
        return Target::two_results;
    } else if (msg.compare(0, 5, "pool/") == 0 && top == base+16 && vm_read32(base+12)==4) {
        const auto ptr = vm_read32(base+8);
        const auto size = ptr ? vm_read32(ptr+12) : 0;
        if (size && size <= 1000000 && size % 10 == 0 && msg.size() <= 32) {
            std::string ids(reinterpret_cast<const char*>(vm_base+ptr+16),size);
            if (ids.find_first_not_of("0123456789") == std::string::npos)
                question_pools[msg.substr(5)] = std::move(ids);
        }
    } else if (msg.compare(0, 8, "minimum/") == 0) {
        const auto it = question_pools.find(msg.substr(8));
        unsigned least = 0, size = 0;
        if (it != question_pools.end()) {
            const auto& ids = it->second;
            size = unsigned(ids.size()/10);
            least = 0xffffff;
            for (size_t i=0; i<ids.size() && least; i+=10) {
                const auto hit = asked.find(ids.substr(i,10));
                least = hit == asked.end() ? 0 : (std::min)(least, hit->second);
            }
        }
        result(base, float(least));
        result(base+8, float(size));
        return Target::two_results;
    } else if (msg.compare(0, 6, "plays/") == 0 || msg.compare(0, 5, "pick/") == 0) {
        const bool pick = msg.compare(0, 5, "pick/") == 0;
        const auto id = msg.substr(pick ? 5 : 6);
        unsigned count = 0;
        if (!active_game.empty() && id.size() == 10 && id.find_first_not_of("0123456789")==std::string::npos) {
            if (const auto it = asked.find(id); it != asked.end()) count = it->second;
            if (pick) {
                asked[id] = count+1;
                if (trace_rounds) fprintf(stderr, "[rounds] %s pick/%s pass=%u\n", active_game.c_str(), id.c_str(), count+1);
            }
        }
        result(base, float(count));
        return Target::one_result;
    } else if (msg.compare(0, 5, "seen/") == 0 && top == base+8) {
        result(base, !active_game.empty() && !asked.emplace(msg.substr(5), 1).second ? 1 : 0);
        return Target::one_result;
    }
    return Target::consumed;
}
}
// BCES00647 1.02: use the same texture lookup as the bumper at 0x8bfa0.
// Only borrow the FF face between Initialise and EndRoundBumpers. Never
// retain a guest address across scene changes or modify an on-disk asset.
static bool library_disc(ppu_context* call,unsigned kind){
    if(uint32_t(call->gpr[2])!=0x855c28 || vm_read32(0x840960)!=0x16892c)return false;
    constexpr uint32_t face=0x0bd9d0fe; // BZ9_RB_ROUNDICON_FF.GTF
    call->gpr[3]=face;call->gpr[4]=1;call->gpr[5]=0;
    func_002C51E0(call);drain(call);
    const uint32_t tex=uint32_t(call->gpr[3]);
    if(!tex || vm_read32(tex+4)!=face || vm_read32(tex+32)!=0x86010200 ||
       vm_read32(tex+40)!=0x02000200 || vm_read32(tex+44)!=0x00010000)return false;
    const auto offset=vm_read32(tex+52);
    if(!offset || offset>0x0ffe0000 || offset!=vm_read32(tex+16))return false;
    auto* data=vm_base+0xc0000000u+offset;
    static unsigned char original[131072],replacement[131072];
    static bool borrowed=false;
    const bool ours=borrowed && !memcmp(data,replacement,sizeof(replacement));
    if(!kind){
        if(ours)memcpy(data,original,sizeof(original));
        borrowed=false;
        return ours;
    }
    const auto id=buzz_mods::defaultLibrary();
    if(!buzz_mods::query(id,{}))return false;
    std::ifstream faces(buzz_mods::folder(id)/"discs.bc1",std::ios::binary);
    faces.seekg((kind-1)*sizeof(replacement));
    static unsigned char next[sizeof(replacement)];
    if(!faces.read(reinterpret_cast<char*>(next),sizeof(next)))return false;
    if(!ours)memcpy(original,data,sizeof(original));
    memcpy(replacement,next,sizeof(next));
    memcpy(data,replacement,sizeof(replacement));
    borrowed=true;
    return true;
}
static std::vector<LuaChunk> libraries;
static void run_policy(ppu_context* original,uint32_t L,const LuaChunk& chunk);
bool buzz_frontend_needs_include(){return script_memory!=0;}
bool buzz_frontend_route_call(ppu_context* c, uint32_t L, BuzzFrontendInclude target){
    if(target==BuzzFrontendInclude::builtin){
        // Old Studio launchers omitted the ID. Never execute unrelated libraries.
        const auto base=vm_read32(L+12), top=vm_read32(L+8);
        std::string id=buzz_mods::defaultLibrary();
        if(top!=base+8){
            if(top!=base+16 || vm_read32(base+12)!=4){c->gpr[3]=0;return true;}
            const auto ptr=vm_read32(base+8);
            if(!ptr || vm_read32(ptr+12)>60){c->gpr[3]=0;return true;}
            id.assign(reinterpret_cast<const char*>(vm_base+ptr+16),vm_read32(ptr+12));
        }
        for(auto& lib:libraries)if(id==lib.name){
            // The dev buffer is reserved once. Read a complete new script before
            // replacing it, only at the guest's next explicit library request.
            if(developmentLibrary(id)){
                std::ifstream in(buzz_mods::folder(id)/"rounds.lua",std::ios::binary|std::ios::ate);
                const auto n=in.tellg();
                if(n>0 && n<=256*1024){
                    std::string next(size_t(n),'\0');
                    if(in.seekg(0).read(next.data(),n)){
                        lib.length=uint32_t(n);
                        memcpy(vm_base+lib.address,next.data(),lib.length);
                        memcpy(vm_base+lib.address+lib.length,id.c_str(),id.size()+1);
                        fprintf(stderr,"[frontend] reloaded %s (%u bytes)\n",lib.name,lib.length);
                    }
                }
            }
            run_policy(c,L,lib);
            break;
        }
        c->gpr[3]=0;
        return true;
    }
    if(target==BuzzFrontendInclude::scene || target==BuzzFrontendInclude::audio ||
       target==BuzzFrontendInclude::reaction){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        auto text=[&](uint32_t slot)->std::string {
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto arg=vm_read32(slot);
            if(!arg || vm_read32(arg+12)>512)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
        };
        if(target==BuzzFrontendInclude::reaction){
            const auto event=text(base+16);
            const auto id=buzz_mods::defaultLibrary();
            if(!id.empty()){
                buzz_audio::play(id,"effect",event);
#ifdef BUZZ_ROUND_VOICES
                const auto& lib=buzz_mods::catalog.at(id);
                const auto it=std::find(lib.cues.begin(),lib.cues.end(),event);
                if(it!=lib.cues.end())buzz_round_voice(unsigned(1+lib.discs.size()+(it-lib.cues.begin())),text(base+8),{});
#endif
            }
            c->gpr[3]=0;
            return true;
        }
        const auto id=text(base+8), op=text(base+16);
        bool ok=false;
        if(target==BuzzFrontendInclude::audio){
            auto key=text(base+24);
            if(top==base+40){
                const auto* mesh=buzz_scene::model(text(base+32));
                const auto n=mesh?mesh->lookup(key):0;
                key=n?mesh->anchors.at(n).key:"";
            }
            ok=buzz_audio::play(id,op,key);
        }else if(op=="anchor" && top==base+32){
            const auto* mesh=buzz_scene::model(id);
            const auto n=mesh?mesh->lookup(text(base+24)):0;
            const auto p=n?mesh->anchors.at(n).pos:buzz_scene::Vec{};
            result(base,float(n));result(base+8,p.x);result(base+16,p.y);result(base+24,p.z);
            c->gpr[3]=4;return true;
        }else if(top>=base+24 && top<=base+152 && (buzz_caption::available || op=="hide")){
            buzz_scene::Command cmd{op};
            unsigned count=(top-base-24)/8;
            for(unsigned i=0;i<count;++i)cmd.args[i]=number(base+24+i*8);
            ok=buzz_scene::submit(id,std::move(cmd),count);
        }
        c->gpr[4]=ok;
        func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::caption){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        bool ok=false;
        if(top==base+24 && vm_read32(base+12)==4 && vm_read32(base+20)==3){
            const auto arg=vm_read32(base+8);
            const uint32_t bits=vm_read32(base+16);
            float seconds;
            memcpy(&seconds,&bits,sizeof(seconds));
            if(arg && vm_read32(arg+12)<=128u)
                ok=buzz_caption::update(reinterpret_cast<const char*>(vm_base+arg+16),seconds);
        }
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::disc){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        const auto slot=base+8;
        unsigned kind=0;
        if((top==base+16 || top==base+32) && vm_read32(slot+4)==4){
            const auto arg=vm_read32(slot);
            if(arg && vm_read32(arg+12)<=16){
                const auto* name=reinterpret_cast<const char*>(vm_base+arg+16);
                const auto id=buzz_mods::defaultLibrary();
                if(!id.empty()){
                    const auto& names=buzz_mods::catalog.at(id).discs;
                    auto it=std::find(names.begin(),names.end(),name);
                    if(it!=names.end())kind=unsigned(it-names.begin())+1;
                }
            }
        }
        auto call=*c;auto* prev=g_active_ctx;g_active_ctx=&call;
        buzz_caption::update("",0);
        const bool ok=library_disc(&call,kind);
#ifdef BUZZ_ROUND_VOICES
        if(!kind) buzz_round_voice(0,{}, {});
        else if(ok && top==base+32 && vm_read32(base+20)==4){
            auto text=[](uint32_t pos)->std::string{
                if(vm_read32(pos+4)!=4)return {};
                auto arg=vm_read32(pos);
                if(!arg || vm_read32(arg+12)>128)return {};
                return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
            };
            buzz_round_voice(kind,text(base+16),text(base+24));
        }
#endif
        g_active_ctx=prev;
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target!=BuzzFrontendInclude::remember && target!=BuzzFrontendInclude::recall)return false;
    const uint32_t base=vm_read32(L+12),top=vm_read32(L+8);
    const unsigned argc=target==BuzzFrontendInclude::remember?4:((top-base)/8);
    if(top<base || argc<3 || argc>67 || top-base!=argc*8){c->gpr[3]=0;return true;}
    auto arg=[&](unsigned index){
        std::string result;
        const uint32_t slot=base+8*index;
        if(slot>=top||vm_read32(slot+4)!=4)return result;
        const uint32_t ptr=vm_read32(slot);
        if(!ptr)return result;
        const auto size=vm_read32(ptr+12);
        if(size>64)return result;
        for(unsigned i=0;i<size;++i)result.push_back(char(vm_read8(ptr+16+i)));
        return result;
    };
    const auto key=arg(1);
    unsigned result=3; // third argument is the ordinary-round fallback
    if(target==BuzzFrontendInclude::remember){
        const auto kind=arg(2);
        std::lock_guard<std::mutex> lock(route_mutex);
        if(arg(3)=="first")active_round_pack=0;
        if(!kind.empty() && key.size()>9 && key.compare(0,4,"pack")==0 && key[8]=='/'){
            round_routes[key]=kind;
            active_round_pack=pack_number(key.c_str()+4);
        }
        else round_routes.erase(key);
        c->gpr[3]=0;
    }else{
        {
            std::lock_guard<std::mutex> lock(route_mutex);
            auto it=round_routes.find(key);
            if(it!=round_routes.end())
                for(unsigned i=3;i<argc;++i)if(arg(i)==it->second){result=i+1;break;}
        }
        // Return a string already owned by THIS Lua VM.
        c->gpr[4]=result<=argc?result:3;func_0046B3A0(c);drain(c);c->gpr[3]=1;
    }
    return true;
}
// The retail resolver excludes low-priority DLC mounts from a wildcard
// search between rounds. Its own manifest gives us the selected runtime
// mount ID. Only pin resources explicitly declared by active libraries.
static bool pinned_resource(const std::string& name){
    for(auto& id:buzz_mods::order){
        const auto& mod=buzz_mods::catalog.at(id);
        if(mod.active && mod.library && mod.pinned.count(name))return true;
    }
    return false;
}
void buzz_frontend_resolve_round_resource(ppu_context* c, void (*resolve)(ppu_context*)){
    const uint32_t h=uint32_t(c->gpr[3]);
    if(!script_memory || vm_read32(h+0x504)!=0xffff){
        resolve(c);return;
    }
    auto lower=[](uint8_t v){return char(v>='A'&&v<='Z'?v+('a'-'A'):v);};
    char name[64]{};
    name[0]=lower(vm_read8(h+0x400));

    for(unsigned i=1;i<sizeof(name)-1;++i){
        name[i]=lower(vm_read8(h+0x400+i));
        if(!name[i])break;
    }
    const bool pinned=pinned_resource(name);
    const bool media=pinned && !std::strstr(name,".clu");
    if(!media && vm_read32(h+0x508)!=6){resolve(c);return;}
    constexpr char prefix[]="generated/buzzroutes";
    unsigned manifest=0;
    if(!strncmp(name,prefix,sizeof(prefix)-1) &&
       !strcmp(name+sizeof(prefix)-1+4,".clu"))
        manifest=pack_number(name+sizeof(prefix)-1);
    if(!pinned && !manifest && strncmp(name,"buzzmod_",8)){resolve(c);return;}
    uint32_t mount=0xffff;
    {
        std::lock_guard<std::mutex> lock(route_mutex);
        auto it=round_mounts.find(manifest?manifest:active_round_pack);
        if(it!=round_mounts.end())mount=it->second;
    }
    if(mount!=0xffff)vm_write32(h+0x504,mount);
    resolve(c);
    if(!c->gpr[3]){
        if(mount!=0xffff)vm_write32(h+0x504,0xffff);
    }else if(manifest){
        const auto found=vm_read32(c->gpr[3]+0x1c);
        if(found && found!=0xffff){
            std::lock_guard<std::mutex> lock(route_mutex);
            round_mounts[manifest]=found;
        }
    }
}
BuzzFrontendInclude buzz_frontend_target_include(uint32_t L){
    using Target = BuzzFrontendInclude;
    if(!script_memory||!L)return Target::none;
    const auto base=vm_read32(L+12),top=vm_read32(L+8);
    if(top<base+8||vm_read32(base+4)!=4)return Target::none;
    const auto string=vm_read32(base);
    if(!string)return Target::none;
    char name[128]{};
    for(unsigned i=0;i<sizeof(name)-1;++i){const auto c=char(vm_read8(string+16+i));
        if(!c)break;name[i]=(c>='A'&&c<='Z')?char(c-'A'+'a'):c;}
#ifdef BUZZ_REVIVAL
    // Script names are case insensitive, but displayed titles and RPCN
    // names in the social callbacks must retain their original spelling.
    if(!strncmp(name,"@buzz/party/pack/",17) || !strncmp(name,"@buzz/party/in/",15)){
        unsigned first=!strncmp(name,"@buzz/party/in/",15)?15:17;
        if(first==17)while(name[first] && name[first]!='/')++first;
        for(unsigned i=first;i<sizeof(name)-1 && name[i];++i)name[i]=char(vm_read8(string+16+i));
    }
#endif
#if defined(BUZZ_EXPERIMENTAL_VULKAN) && !defined(__ANDROID__)
    if(!strcmp(name,"navislidermenu/menu_instance")) buzz::studio_menu_requested.store(true);
#endif
    const bool state=!strcmp(name,"@buzz-port/state");
    if(state || !strcmp(name,"@buzz-port/mod")){
        auto arg=[&](uint32_t slot)->std::string{
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto str=vm_read32(slot);
            if(!str || vm_read32(str+12)>60)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+str+16),vm_read32(str+12));
        };
        const auto key=arg(base+16);
        if(state && top==base+40 && arg(base+24)=="byte") {
            const auto id=arg(base+8);
            const auto index=number(base+32);
            unsigned byte=0;
            if(index>=1 && index<=60 && buzz_mods::query(id,"") &&
               buzz_mods::catalog.at(id).stateLabels.count(key)){
                const auto value=buzz_mods::stateChoice(id,key).current;
                if(index<=value.size())byte=uint8_t(value[size_t(index)-1]);
            }
            result(base,float(byte));
            vm_write32(L+8,base+8);
            return Target::one_result;
        }
        const bool enabled=state ?
            (top==base+40 && buzz_mods::stateAction(arg(base+8),key,arg(base+24),arg(base+32))) :
            (top==base+16 || (top==base+24 && !key.empty())) &&
            buzz_mods::query(arg(base+8),key);
        vm_write32(base,enabled ? 1 : 0);
        vm_write32(base+4,1); // Lua boolean
        vm_write32(L+8,base+8);
        return Target::one_result;
    }
    if(!strncmp(name,"@buzz/",6))return pack_message(name+6,base,top);
    if(!strcmp(name,"generated/roundsetup") || !strcmp(name,"generated/roundsetup.clu"))
        return Target::registration;
    const char* leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;
    if(!strcmp(name,"@buzz-port/caption"))return Target::caption;
    if(!strcmp(name,"@buzz-port/scene"))return Target::scene;
    if(!strcmp(name,"@buzz-port/reaction"))return Target::reaction;
    if(!strcmp(name,"@buzz-port/audio"))return Target::audio;
    if(!strcmp(name,"@buzz-port/rounds"))return Target::builtin;
    if(!strcmp(name,"@buzz-port/disc"))return Target::disc;
    if(!strcmp(name,"@buzz-port/remember-round"))return Target::remember;
    if(!strcmp(name,"@buzz-port/recall-round"))return Target::recall;
    if(!strcmp(leaf,"roundpackagefunctions")||!strcmp(leaf,"roundpackagefunctions.clu")||
       !strcmp(leaf,"quizsupportcode_roundchoice")||!strcmp(leaf,"quizsupportcode_roundchoice.clu"))return Target::round_packages;
    if(!strcmp(leaf,"buzzertest")||!strcmp(leaf,"buzzertest.clu"))return Target::buzzer_test;
    auto matches = [leaf](const char* stem) {
        const auto n = strlen(stem);
        return !strncmp(leaf, stem, n) && (!leaf[n] || !strcmp(leaf+n, ".clu"));
    };
    // Both LocaleMenu and FrontEnd1 include this after defining their
    // callbacks, before entering the flag selector or buzzer sequence.
#ifdef BUZZ_REVIVAL
    if(buzz_social::available && matches("menu_onlinesupport"))return Target::social;
    if((buzz_social::available || !frontend_hooks.empty()) && matches("initnetworkconnection"))return Target::frontend;
#else
    if(!frontend_hooks.empty() && matches("initnetworkconnection"))return Target::frontend;
#endif
    if(!gameplay_hooks.empty()){
        if(matches("quizsupportcode_piefight") || matches("piefightround") || matches("piefightroundstart"))
            return Target::pie;
        // EU 1.02 launches EliminatorRound directly. Its coroutine includes
        // QuizSupportCode_OverTheEdge after defining the judgement functions.
        if(matches("quizsupportcode_overtheedge") || matches("eliminatorround"))
            return Target::eliminator;
        if(matches("questiontabsupport") || matches("quizsupportcode_pointstealer") ||
           matches("quizsupportcode_passthebomb") || matches("quizsupportcode_host") ||
           matches("quizsupportcode_cameraangles") || matches("quizsupportcode_eightplayercameras") ||
           matches("passthebombround") || matches("pointstealermixround"))
            return Target::round_support;
    }
    if(!frontend_hooks.empty() && matches("menubranch_home"))return Target::home;
#ifdef BUZZ_REVIVAL
    if(buzz_revival::attached() && matches("contestantsetup")){
        buzz_social::activity("lobby");
        return Target::rounds;
    }

    if(buzz_revival::attached() && (matches("menubranch_online") || matches("menueog_root") || matches("splashscreen_eog") || matches("playersummary")))return Target::rounds;
    if((sofa_seed || pack_slots()) && matches("gameplans"))return Target::sofa;
#endif
    if(matches("menu_callbacks"))return Target::menu;
    if(matches("roundthemenames") || matches("answerbarsupport") || matches("menubranch_home"))return Target::rounds;
    if(matches("quizsupportcode_rounds") || matches("quizsupportcode_startend"))return Target::questions;
    return Target::none;
}

static void run_policy(ppu_context* original,uint32_t L,const LuaChunk& chunk){
    // Use the same guest Lua thread before registration or after script load.
    // Preserve the original PPU return context and restore the Lua stack
    // by logical index (GC may relocate it), including on a compile/run error.
    auto call=*original;auto* previous=g_active_ctx;g_active_ctx=&call;
    call.gpr[3]=L;func_0046B388(&call);drain(&call);const auto top=call.gpr[3];
    call.gpr[3]=L;call.gpr[4]=chunk.address;call.gpr[5]=chunk.length;
    call.gpr[6]=chunk.address+chunk.length;func_0047CD10(&call);drain(&call);
    int status=int(call.gpr[3]);
    if(!status){call.gpr[3]=L;call.gpr[4]=0;call.gpr[5]=0;call.gpr[6]=0;
        func_0046C3F0(&call);drain(&call);status=int(call.gpr[3]);}
    call.gpr[3]=L;call.gpr[4]=top;func_0046B3A0(&call);drain(&call);
    g_active_ctx=previous;
    fprintf(stderr,"[frontend] %s (Lua status=%d)\n",chunk.name,status);
}
void buzz_frontend_apply_policy(ppu_context* original,uint32_t L,BuzzFrontendInclude target){
    using Target = BuzzFrontendInclude;
    auto frontend=[&](LuaChunk& stage){
        if(frontend_hooks.empty())return;
        run_policy(original,L,front);
        for(const auto& hook:frontend_hooks)run_policy(original,L,hook);
        run_policy(original,L,stage);
    };
    switch(target){
    case Target::round_packages: run_policy(original,L,round_packages); break;
#ifdef BUZZ_REVIVAL
    case Target::social: run_policy(original,L,social_menu);break;
    case Target::frontend:
        if(buzz_social::available)run_policy(original,L,social_boot);
        frontend(early); break;
#else
    case Target::frontend: frontend(early); break;
#endif
    case Target::round_support:
    case Target::pie:
    case Target::eliminator:
        run_policy(original,L,api);
        for(const auto& hook:gameplay_hooks)run_policy(original,L,hook);
        run_policy(original,L,target==Target::pie ? pie : target==Target::eliminator ? eliminator : support);
        break;
    case Target::home:
        // menubranch_home also installs the 4P/8P selector for custom packs.
        run_policy(original,L,rounds);
        frontend(home_ready);
        break;
    case Target::menu:
        if(hide_store)run_policy(original,L,store);
        run_policy(original,L,rounds);
        for(const auto& hook:menu_hooks)run_policy(original,L,hook);
        frontend(menu_ready);
        break;
#ifdef BUZZ_REVIVAL
    case Target::sofa: run_policy(original,L,sofa); break;
#endif
    case Target::rounds: run_policy(original,L,rounds); break;
    case Target::questions: run_policy(original,L,questions); break;
    case Target::buzzer_test: run_policy(original,L,buzzer_test); break;
    case Target::registration:
        run_policy(original,L,rounds);
        run_policy(original,L,registration);
        break;
    default: break;
    }
}
void buzz_register_frontend_policy(){
    {std::lock_guard<std::mutex> lock(route_mutex);round_routes.clear();round_mounts.clear();active_round_pack=0;}
#ifdef BUZZ_REVIVAL
    sofa_ready = false;
    sofa_seed = 0;
#ifdef BUZZ_ONLINE_EXPERIMENTAL
    const bool experimental = buzz_revival::attached();
    if (const char* value = experimental ? getenv("BUZZ_SOFA_SEED") : nullptr) {
        const auto end = value + strlen(value);
        auto parsed = std::from_chars(value, end, sofa_seed);
        if (parsed.ec != std::errc{} || parsed.ptr != end || sofa_seed < 1 || sofa_seed > 65520) {
            sofa_seed = 0;
            fprintf(stderr, "[rounds] BUZZ_SOFA_SEED must be 1..65520. Using stock plans.\n");
        }
    }
    sofa_preview = experimental && getenv("BUZZ_SOFA_PREVIEW") && option("BUZZ_SOFA_PREVIEW");
    sofa_four = experimental && getenv("BUZZ_SOFA_FOUR") && option("BUZZ_SOFA_FOUR");
#endif
#endif
    trace_rounds = getenv("BUZZ_TRACE_ROUNDS") && option("BUZZ_TRACE_ROUNDS");
    offline=option("BUZZ_OFFLINE");hide_store=option("BUZZ_HIDE_PSN_STORE");
    script_memory=0;
    if (!buzz_mods::assetsResolved) buzz_mods::load();
    libraries.clear();
    menu_hooks.clear();
    gameplay_hooks.clear();
    frontend_hooks.clear();
    // The disc generator rebinds this version guard and the Lua API calls.
    if(vm_read32(0x833098)!=0x6e5980||vm_read32(0x83f008)!=0x12b760){
        fprintf(stderr,"[frontend] unsupported title bindings; policy disabled\n");offline=hide_store=false;return;
    }
    if(offline)ppu_register_function(0x12b760,no_np_account);
#ifdef BUZZ_REVIVAL
    static std::string routing, configured;
    const auto pair = paired_script();
    configured=pair+rounds_policy;
    rounds={configured.c_str(),uint32_t(configured.size()),"@buzz-port/rounds"};
#else
    static std::string routing;
#endif
    routing="BuzzRouteTypes={";
    unsigned count=0;
    for(const auto& id:buzz_mods::order){
        const auto& lib=buzz_mods::catalog.at(id);
        if(lib.library)for(const auto& type:lib.types)
            if(++count<=64)routing+="'"+type+"',";
    }
    routing+="}\n";
#ifdef BUZZ_REVIVAL
    routing+=pair;
#endif
    routing+=round_packages_policy;
    round_packages={routing.c_str(),uint32_t(routing.size()),"@buzz-port/round-packages"};
#ifdef BUZZ_REVIVAL
    const auto policies = {&social_menu, &social_boot, &store, &buzzer_test, &round_packages, &sofa, &rounds, &questions, &registration, &api, &pie, &eliminator, &support, &front, &early, &home_ready, &menu_ready};
#else
    const auto policies = {&store, &buzzer_test, &round_packages, &rounds, &questions, &registration, &api, &pie, &eliminator, &support, &front, &early, &home_ready, &menu_ready};
#endif
    uint32_t bytes = 0;
    for (auto chunk : policies) bytes += chunk->length + uint32_t(strlen(chunk->name)) + 1;
    script_memory=vm_stack_allocate(&g_vm_stack_alloc,bytes);
    if(!script_memory||vm_commit(script_memory,bytes)!=0){
        script_memory=0;
        hide_store=false;
        fprintf(stderr,"[frontend] script allocation failed\n");
    }else{
        for(const auto& id:buzz_mods::order){
            if(buzz_mods::catalog.at(id).library)load_hook(id,"rounds.lua",libraries);
            load_hook(id,"menu.lua",menu_hooks);
            load_hook(id,"frontend.lua",frontend_hooks);
            load_hook(id,"gameplay.lua",gameplay_hooks);
        }
        uint32_t address=script_memory;
        for(auto* chunk : policies){
            chunk->address=address;
            const auto name_size=strlen(chunk->name)+1;
            memcpy(vm_base+address,chunk->source,chunk->length);
            memcpy(vm_base+address+chunk->length,chunk->name,name_size);
            address+=chunk->length+uint32_t(name_size);
        }
    }
    fprintf(stderr,"[frontend] offline=%d hide-psn-store=%d; set each BUZZ_* option to 0 for original behavior\n",offline?1:0,hide_store?1:0);
}
