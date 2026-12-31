#pragma once
#include "rpcn_social.h"
#include "rpcn_lobby.h"
#include "rpcn_strings.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <imgui.h>

namespace buzz_social {
struct Panel {
  struct Row {
    std::string id, kind;
    int state;
    std::string activity,count,pack;
  };
  std::vector<Row> rows, incoming;
  std::string account, saved, selected, action, who, toast;
  char id[17]{}, password[257]{}, token[17]{}, email[255]{}, repeat[257]{},
      target[17]{};
  std::string slot, launch;
  bool launchPending=false, inMenu=false;
  bool firstOpen = true;
  bool visible = false, signup = false, remember = false, busy = false,
       loaded = false, initialized = false;
  int message = -1, question = 0;
  uint64_t until = 0;
  const Labels *labels = &languages[0];
  const char *t(int i) const { return labels->text[i]; }
  template <class Buffer> static void clear(Buffer &b) {
    volatile char *p = b;
    for (size_t i = 0; i < sizeof b; ++i)
      p[i] = 0;
  }
  void wipe() {
    clear(password);
    clear(token);
    clear(repeat);
    clear(email);
  }
  void request(const char *op,
               std::initializer_list<const char *> fields = {}) {
    std::string data;
    data.reserve(1050);
    data = "BQS/";
    data += op;
    for (auto field : fields) {
      data += '\0';
      data += field;
    }
    busy = submit && submit(data);
    volatile char *p = data.data();
    for (size_t i = 0; i < data.size(); ++i)
      p[i] = 0;
    message = busy ? 22 : 26;
  }
  void open() {
    visible = true;
    {std::lock_guard lock(party.mutex);
      inMenu=milliseconds()-party.heartbeat<4000;
      if(!party.guest.empty()){selected=party.guest;action.clear();}
      else if(!party.host.empty())selected=party.host;
      else if(slot=="?")slot.clear();
    }
    if (!loaded && account.empty() && !busy)
      request("profile");
  }
  void close() {
    wipe();
    clear(target);
    visible = false;
    signup = false;
    action.clear();
  }
  void auth(const char *op) {
    if (strlen(id) < 3 || (!*password && (signup || saved != id)) ||
        (signup && (strcmp(password, repeat) || !strchr(email, '@'))) ||
        (!strcmp(op, "login") && *token && strlen(token) != 16)) {
      message = 23;
      return;
    }
    request(op, {id, password, token, email, remember ? "1" : "0"});
    wipe();
  }
  void ask(const char *op, int label, const std::string &peer) {
    action = op;
    question = label;
    who = peer;
  }
  void confirm() {
    auto op = action;
    action.clear();
    if (op == "create" || op == "resend")
      auth(op.c_str());
    else
      request(op.c_str(), {who.c_str()});
  }
  void notify(std::string text, uint64_t now) {
    toast = std::move(text);
    until = now + 4200;
  }
  void update(uint64_t now, const char *locale) {
    if (!available)
      return;
    if (strcmp(labels->locale, locale))
      for (auto &lang : languages)
        if (!strcmp(lang.locale, locale))
          labels = &lang;
    {
      std::lock_guard lock(party.mutex);
      if(!visible && !party.host.empty()){
        notify(std::string(t(39))+"   ·   "+party.host+"   /   F8",now);
      }
    }
    if(launchPending){
      launchPending=false;
      std::string mode;
      if(launch.size()>=4) mode=launch.substr(0,3)+"/"+launch.substr(3)+","+launch.substr(3);
      buzz_lobby::command("mode/"+mode);
      activity("lobby",launch);
    }
    for (auto &f : poll()) {
      auto &op = f[0];
      if (op == "begin") {
        incoming.clear();
        continue;
      }
      if (op == "row" && f.size() >= 4) {
        incoming.push_back({f[1], f[2], f[3] == "1" ? 1 : f[3] == "9" ? 9 : 0,
            f.size()==7?f[4]:"",f.size()==7?f[5]:"",f.size()==7?f[6]:"-"});
        continue;
      }
      if (op == "end") {
        for (auto &r : incoming) {
          auto old = std::find_if(rows.begin(), rows.end(),
                                  [&](auto &x) { return x.id == r.id; });
          if (r.kind == "incoming" && old == rows.end())
            notify(r.id + "   ·   " + t(13), now);
          else if (initialized && r.kind == "friend" &&
                   (old == rows.end() || old->state != r.state))
            notify(r.id + "   ·   " +
                       (r.state == 1 ? "Quiz World" : t(r.state ? 21 : 20)),
                   now);
        }
        rows.swap(incoming);
        initialized = true;
        continue;
      }
      if(op=="failed"){notify(t(40),now);continue;}
      if (op == "invite") {
        notify(std::string("Buzz!   ·   ") + t(41), now);
        continue;
      }
      busy = false;
      message = -1;
      if (op == "profile" && f.size() > 1) {
        loaded = true;
        saved = f[1];
        remember = !saved.empty();
        if (remember)
          std::snprintf(id, sizeof id, "%s", saved.c_str());
        if (visible && firstOpen && remember)
          auth("login");
        firstOpen = false;
      } else if (op == "login" && f.size() > 1) {
        firstOpen = false;
        account = f[1];
        message = 19;
        wipe();
        signup = false;
        loaded = false;
        notify(account + "   ·   " + t(19), now);
      } else if (op == "logout" || op == "lost") {
        account.clear();
        {std::lock_guard lock(party.mutex);party.reset();slot.clear();}
        selected.clear();
        incoming.clear();
        rows.clear();
        initialized = false;
        clear(target);
        clear(id);
        action.clear();
        saved.clear();
        remember = false;
        loaded = false;
        wipe();
        if (visible && op == "logout")
          request("profile");
        else
          message = op == "lost" ? 26 : 25;
        notify(t(op == "lost" ? 26 : 25), now);
      } else if (op == "created" || op == "resent") {
        signup = false;
        message = 24;
      } else if (op == "forgot") {
        saved.clear();
        remember = false;
        wipe();
        clear(id);
      } else if (op == "done") {
        clear(target);
        message = 19;
      } else if (op == "storage")
        message = 27;
      else
        message = account.empty() ? 26 : 28;
    }
  }

  void notification(uint64_t now) {
    if (now >= until || visible)
      return;
    auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({size.x - 22, 22}, ImGuiCond_Always, {1, 0});
    ImGui::SetNextWindowBgAlpha(.97f);
    ImGui::Begin("##RPCNtoast", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextColored({1, .79f, .25f, 1}, "RPCN");
    ImGui::PushTextWrapPos(450);
    ImGui::TextUnformatted(toast.c_str());
    ImGui::PopTextWrapPos();
    ImGui::End();
  }
  void draw(float u) {
    auto size = ImGui::GetIO().DisplaySize;
    float panelHeight = !action.empty()    ? 334
                        : !account.empty() ? (selected.empty() ? 536 : 632)
                        : signup           ? 524
                        : saved.empty()    ? 510
                                           : 564;
    float width = std::min(size.x - 24, 740 * u),
          height = std::min(size.y - 24, panelHeight * u);
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, size,
                                                  IM_COL32(6, 5, 28, 138));
    ImGui::SetNextWindowPos({size.x / 2, size.y / 2}, ImGuiCond_Always,
                            {.5f, .5f});
    ImGui::SetNextWindowSize({width, height});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .054f, .15f, .985f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(.145f, .13f, .26f, 1));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.25f, .18f, .45f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.48f, .25f, .81f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.56f, .3f, .94f, 1));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(1, .79f, .25f, 1));
    ImGui::Begin("##BuzzSocial", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float w = ImGui::GetContentRegionAvail().x, half = (w - gap) * .5f;
    auto button = [&](const char *label, float x, bool primary = false) {
      if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, .79f, .27f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, .89f, .52f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                              ImVec4(.97f, .65f, .2f, 1));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.09f, .055f, .16f, 1));
      }
      bool hit = ImGui::Button(label, {x, 45 * u});
      if (primary)
        ImGui::PopStyleColor(4);
      return hit;
    };
    auto origin = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor(
        origin, {origin.x + w, origin.y + 54 * u}, IM_COL32(122, 28, 234, 255),
        IM_COL32(64, 45, 171, 255), IM_COL32(46, 27, 127, 255),
        IM_COL32(92, 27, 200, 255));
    ImGui::SetCursorScreenPos({origin.x + 16 * u, origin.y + 14 * u});
    ImGui::TextUnformatted("BUZZ!    /    RPCN");
    ImGui::SetCursorScreenPos({origin.x + w - 55 * u, origin.y + 8 * u});
    if (ImGui::Button("×##exit", {46 * u, 38 * u}))
      close();
    ImGui::SetCursorScreenPos({origin.x, origin.y + 65 * u});
    ImGui::PushFont(nullptr, 31 * u / ImGui::GetStyle().FontScaleMain);
    ImGui::TextUnformatted(account.empty() ? t(signup ? 1 : 0) : t(10));
    ImGui::PopFont();
    if (!account.empty()) {
      ImGui::SameLine();
      ImGui::TextColored({.42f, 1, .85f, 1}, "   /   %s", account.c_str());
    }
    ImGui::Separator();
    ImGui::BeginDisabled(busy);
    if (!action.empty()) {
      ImGui::Spacing();
      ImGui::TextWrapped("%s   ·   %s?", t(question), who.c_str());
      ImGui::Spacing();
      if (button(t(question), half, true))
        confirm();
      ImGui::SameLine();
      if (button(t(29), half))
        action.clear();
    } else if (account.empty()) {
      auto field = [&](const char *label, auto &buf, bool mask = false) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(w * .39f);
        ImGui::SetNextItemWidth(-1);
        auto flags = ImGuiInputTextFlags_EnterReturnsTrue;
        int opts = flags | (mask ? ImGuiInputTextFlags_Password : 0);
        if (ImGui::InputTextWithHint(
                (std::string("##") + label).c_str(),
                mask && !signup && saved == id && !saved.empty() ? "********"
                                                                 : "",
                buf, sizeof buf, opts)) {
          if (signup)
            ask("create", 1, id);
          else
            auth("login");
        }
      };
      bool isSaved = !saved.empty() && id == saved;
      field("RPCN ID", id);
      if (isSaved && id != saved)
        remember = false;
      if (signup)
        field(t(8), email);
      field(t(2), password, true);
      if (signup)
        field(t(9), repeat, true);
      else {
        field(t(3), token, true);
        ImGui::Checkbox(t(4), &remember);
      }
      ImGui::Spacing();
      if (button(t(signup ? 1 : 0), w, true)) {
        if (signup)
          ask("create", 1, id);
        else
          auth("login");
      }
      if (button(t(signup ? 7 : 1), signup ? w : half)) {
        signup = !signup;
        wipe();
        message = -1;
      } else if (!signup) {
        ImGui::SameLine();
        if (button(t(6), half))
          ask("resend", 6, id);
        if (!saved.empty() && button(t(5), w))
          ask("forget", 5, saved);
      }
    } else {
      ImGui::SetNextItemWidth(w * .55f);
      ImGui::InputTextWithHint("##peer", "RPCN ID", target, sizeof target);
      ImGui::SameLine();
      if (button(t(11), -1)) {
        if (strlen(target) < 3)
          message = 28;
        else
          ask("add", 11, target);
      }
      std::lock_guard lock(party.mutex);
      int chosen = -1;
      ImGui::BeginChild("##friends", {0, 192 * u}, ImGuiChildFlags_Borders);
      for (size_t i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        auto pos = ImGui::GetCursorScreenPos();
        bool pending = r.kind != "friend";
        auto col = pending   ? IM_COL32(255, 208, 93, 255)
                   : r.state ? IM_COL32(93, 241, 199, 255)
                             : IM_COL32(165, 162, 200, 255);
        if (ImGui::Selectable(("   " + r.id).c_str(), selected == r.id, 0,
                              {0, 32 * u}))
          selected = r.id;
        ImGui::GetWindowDrawList()->AddCircleFilled(
            {pos.x + 4 * u, pos.y + 13 * u}, 4 * u, col);
        auto label=pending?t(r.kind=="incoming"?13:12):r.activity=="menu"?t(33):
          r.activity=="lobby"?t(34):r.activity=="match"?t(35):r.state==1?"Quiz World":t(r.state?21:20);
        ImGui::GetWindowDrawList()->AddText({pos.x+w*.38f,pos.y},col,label);
        if(!r.count.empty())ImGui::GetWindowDrawList()->AddText({pos.x+w*.72f,pos.y},col,
            (std::string(t(36))+"  "+r.count).c_str());
        if (selected == r.id)
          chosen = int(i);
      }
      ImGui::EndChild();
      if (chosen >= 0) {
        auto &kind = rows[chosen].kind;
        if (kind == "incoming") {
          if (button(t(14), half, true))
            ask("accept", 14, selected);
          ImGui::SameLine();
          if (button(t(15), half))
            ask("decline", 15, selected);
        } else if (kind=="friend") {
          auto& r=rows[chosen];
          const bool invited=!party.guest.empty() && party.guest==r.id;
          const bool ready=inMenu && party.host.empty() && party.guest.empty();
          std::string name=t(37);
          if(invited){
            slot=r.pack=="-"?"":r.pack;
            if(!slot.empty()){
              name=t(38);
              if(std::none_of(party.packs.begin(),party.packs.end(),[&](auto& p){return p.first==slot;}))slot="?";
            }
          }
          for(auto& p:party.packs)if(p.first==slot)name=p.second;
          if(invited){
            ImGui::TextColored({1,.82f,.24f,1},"%s   /   %s",t(41),name.c_str());
          }else if(!party.host.empty()){
            ImGui::TextColored({1,.82f,.24f,1},"%s   /   %s",t(39),party.host.c_str());
          }else if(!party.packs.empty() && ready){
            ImGui::TextUnformatted(t(36));ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if(ImGui::BeginCombo("##pack",name.c_str())){
              if(ImGui::Selectable(t(37),slot.empty()))slot.clear();
              for(auto& p:party.packs){
                ImGui::PushID(p.first.c_str());
                if(ImGui::Selectable(p.second.c_str(),slot==p.first))slot=p.first;
                ImGui::PopID();
              }
              ImGui::EndCombo();
            }
          }
          if(!party.host.empty()){
            if(button(t(29),w)){party.cancel=true;prompt=Showing;close();}
          }else{
            ImGui::BeginDisabled(invited ? slot=="?" : !ready || !r.state || r.activity=="match" || r.activity=="lobby");
            if(button(t(invited?32:31),half,true)){
              party.slot=slot;
              if(invited)party.accepted=true;
              else {party.host=r.id;party.cancel=false;prompt=Showing;}
              launch=slot;launchPending=true;
              close();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(invited){
              if(button(t(15),half))close();
            }else if(button(t(16),half))ask("remove",16,selected);
          }
        } else if(button(t(17),w))ask("cancel",17,selected);
      }
      if(party.guest.empty()){
        if (button(t(prompt == Showing ? 30 : 7), half, true))
          close();
        ImGui::SameLine();
        ImGui::BeginDisabled(!party.host.empty());
        if (button(t(18), half))
          ask("logout", 18, account);
        ImGui::EndDisabled();
      }
    }
    ImGui::EndDisabled();
    if (message >= 0 && (action.empty() || busy)) {
      ImGui::PushStyleColor(ImGuiCol_Text, message == 19
                                               ? ImVec4(.42f, 1, .85f, 1)
                                               : ImVec4(1, .8f, .42f, 1));
      ImGui::TextWrapped("%s", t(message));
      ImGui::PopStyleColor();
    }
    ImGui::End();
    ImGui::PopStyleColor(6);
  }
};
} // namespace buzz_social
