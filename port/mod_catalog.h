#pragma once
#include "mod_version.h"
#include "mod_resources.h"
#include <cstdlib>
#include <mutex>
#include <set>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Studio validates the source manifests and publishes this compact index.
// Freeze activation at startup: never unload Lua halfway through a game.
namespace buzz_mods {
namespace fs = std::filesystem;
struct Setting {
  std::string key, label;
  bool value;
};
struct Patch {
  std::string archive, target, op, find, value;
  unsigned count = 0;
};
inline std::string fromHex(const std::string &hex) {
  std::string out;
  const std::string digits = "0123456789abcdef";
  if (hex.size() % 2) return {};
  for (size_t i = 0; i < hex.size(); i += 2) {
    auto a = digits.find(hex[i]), b = digits.find(hex[i+1]);
    if (a == digits.npos || b == digits.npos) return {};
    out += char(16*a + b);
  }
  return out;
}
struct Mod {
  ResourceSet resources;
  std::vector<Patch> patches;
  std::vector<std::string> after, hooks;
  std::vector<std::string> events;
  bool api4 = false, studioOnly = false;
  int priority = 0;
  std::string name, version, reason, description, descriptionPl;
  std::vector<std::string> deps;
  std::map<std::string, std::string> minimums;
  std::vector<Setting> settings;
  std::map<std::string,std::string> stateLabels;
  std::map<std::pair<std::string,std::string>,std::string> translations;
  std::string localized(const std::string& code, const std::string& key, const std::string& fallback) const {
    const auto it = translations.find({code,key});
    return it == translations.end() ? fallback : it->second;
  }
  std::vector<std::string> types, discs, cues;
  std::set<std::string> pinned;
  bool legacyDefault = false;
  bool library = false;
  bool enabled = false, active = false, visited = false;
};
inline std::map<std::string, Mod> catalog;
inline std::vector<std::string> order;
inline bool assetsResolved = false;
inline bool valid(const std::string &id) {
  return !id.empty() && id.size() <= 60 && id[0] >= 'a' && id[0] <= 'z' &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.") ==
             std::string::npos &&
         id.find("..") == std::string::npos;
}
inline fs::path folder(const std::string &id) { return fs::path("mods") / id; }
inline bool activate(const std::string &id, size_t depth) {
  auto it = catalog.find(id);
  if (it == catalog.end() || !it->second.enabled || depth > 64)
    return false;
  auto &mod = it->second;
  if (mod.visited)
    return mod.active;
  mod.visited = true;
  for (const auto &dep : mod.deps) {
    if (!activate(dep, depth + 1)) {
      mod.reason = "Missing, disabled or circular dependency: " + dep;
      return false;
    }
    auto min = mod.minimums.find(dep);
    if (min != mod.minimums.end() && !versionAtLeast(catalog.at(dep).version, min->second)) {
      mod.reason = "Requires " + dep + " >= " + min->second + " (installed " + catalog.at(dep).version + ")";
      return false;
    }
  }
  order.push_back(id);
  return mod.active = true;
}
// Topological sort. Optional edges never force an absent mod to load.
inline void schedule() {
  // Preserve the legacy dependency walk for ties. IDs alone would change
  // which API 2 provider claims an event when another mod depends on it.
  const auto legacy = order;
  std::map<std::string, size_t> rank;
  for (size_t i = 0; i < legacy.size(); ++i) rank.emplace(legacy[i], i);
  using Ready = std::pair<int, size_t>;
  std::set<Ready> ready;
  std::map<std::string, std::vector<std::string>> followers, replacements;
  std::map<std::string, size_t> pending;
  for (const auto &id : order) {
    auto &m = catalog.at(id);
    std::set<std::string> edges(m.deps.begin(), m.deps.end());
    for (const auto &dep : m.after)
      if (catalog.count(dep) && catalog.at(dep).active) edges.insert(dep);
    for (const auto &dep : edges) followers[dep].push_back(id);
    pending[id] = edges.size();
    if (edges.empty()) ready.emplace(m.priority, rank.at(id));
  }
  order.clear();
  while (!ready.empty()) {
    const auto &id = legacy[ready.begin()->second];
    ready.erase(ready.begin());
    order.push_back(id);
    for (const auto &hook : catalog.at(id).hooks)
      if (hook.compare(0,8,"replace:")==0) replacements[hook].push_back(id);
    for (const auto &next : followers[id])
      if (!--pending[next]) ready.emplace(catalog.at(next).priority, rank.at(next));
  }
  for (const auto &[id, count] : pending)
    if (count) {
      catalog.at(id).active = false;
      catalog.at(id).reason = "Load order cycle or blocked by cycle";
    }
  // Old providers keep their first-successful-entry policy. API 4 bundles
  // are atomic, so a collision must block all of that bundle's callbacks.
  std::map<std::string, std::vector<std::string>> claims;
  for (const auto &id : order) {
    const auto &m = catalog.at(id);
    for (const auto &event : m.events)
      if (event.rfind("frontend.", 0) != 0) claims[event].push_back(id);
  }
  for (const auto &[target, ids] : replacements) {
    if (ids.size() < 2) continue;
    std::string reason = "Conflicting " + target;
    for (const auto &id : ids) reason += " " + id;
    for (const auto &id : ids) {
      catalog.at(id).active = false;
      catalog.at(id).reason = reason;
    }
  }
  for (const auto &[event, ids] : claims) {
    if (ids.size() < 2) continue;
    std::string reason = "Conflicting event " + event;
    for (const auto &id : ids) reason += " " + id;
    for (const auto &id : ids) {
      auto &m = catalog.at(id);
      if (m.api4) { m.active = false; m.reason = reason; }
    }
  }
  for (const auto &id : order) {
    auto &m = catalog.at(id);
    for (const auto &dep : m.deps)
      if (!catalog.at(dep).active && m.active) {
        m.active = false;
        m.reason = "Blocked dependency: " + dep;
      }
  }
  order.erase(std::remove_if(order.begin(), order.end(), [](const auto &id) {
    return !catalog.at(id).active;
  }), order.end());
}
// The guest and desktop menu can access these concurrently. Only declared
// keys have storage. Choice values are discovered afresh for each disc.
struct Choice {
  std::string current;
  std::vector<std::string> values;
};
inline std::mutex stateMutex;
inline std::map<std::pair<std::string,std::string>,Choice> states;
inline bool validToken(const std::string &value) {
  return value.size() <= 60 &&
      value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") == value.npos;
}
inline std::string readToken(const fs::path &file) {
  std::error_code ec;
  if (!fs::is_regular_file(fs::symlink_status(file,ec))) return {};
  std::ifstream in(file, std::ios::binary);
  char bytes[61];
  in.read(bytes, sizeof(bytes));
  if (!in.eof() || in.bad()) return {};
  std::string value(bytes, size_t(in.gcount()));
  return validToken(value) ? value : std::string{};
}
inline void load() {
  std::lock_guard lock(stateMutex);
  states.clear();
  assetsResolved = false;
  catalog.clear();
  order.clear();
  std::error_code ec;
  for (fs::directory_iterator it("mods", ec), end; !ec && it != end;
       it.increment(ec)) {
    const auto utf = it->path().filename().u8string();
    const std::string id(utf.begin(), utf.end());
    if (!valid(id) || it->is_symlink(ec) || !it->is_directory(ec))
      continue;
    std::ifstream in(it->path() / "info");
    Mod m;
    std::string row;
    if (!std::getline(in, m.name) || !std::getline(in, m.version) ||
        !std::getline(in, row))
      continue;
    std::istringstream deps(row);
    while (std::getline(deps, row, ','))
      m.deps.push_back(row);
    m.enabled = !fs::exists(folder(id) / "disabled", ec) && !ec;
    while (std::getline(in, row)) {
      if (row.rfind("@resources ",0)==0) {
        m.resources.verify(folder(id),row.substr(11));
        if (!m.resources.issue.empty()) {
          m.reason=m.resources.issue;
          m.enabled=false;
        }
        continue;
      }
      if (row.rfind("@locale ", 0) == 0) {
        std::istringstream fields(row.substr(8));
        std::string code, key, text;
        if (std::getline(fields,code,'\t') && std::getline(fields,key,'\t') && std::getline(fields,text) &&
            valid(code) && valid(key) && !text.empty() && text.size() <= 480)
          m.translations.emplace(std::make_pair(code=="pt-br" ? "pt-BR" : code,key),text);
        continue;
      }
      if (row.rfind("@descriptionPl ", 0) == 0) { m.descriptionPl=row.substr(15); continue; }
      if (row.rfind("@description ", 0) == 0) { m.description=row.substr(13); continue; }
      if (row == "@default-library") { m.legacyDefault=true; continue; }
      if (row.compare(0,5,"@pin ")==0) { m.pinned.insert(row.substr(5)); continue; }
      if (row.compare(0,6,"@type ")==0 || row.compare(0,6,"@disc ")==0 || row.compare(0,5,"@cue ")==0){
        auto name=row.substr(row.find(' ')+1);
        auto& list=row[1]=='t'?m.types:row[1]=='d'?m.discs:m.cues;
        if(!name.empty() && name.size()<=32 && list.size()<255 &&
           name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")==name.npos)
          list.push_back(name);
        continue;
      }
      if (row == "@library") {
        const auto size = fs::file_size(folder(id)/"rounds.lua",ec);
        m.library = !ec && size > 0 && size <= 256*1024;
        if (!m.library) m.enabled = false;
        continue;
      }
      if (row.compare(0, 7, "@state ") == 0) {
        const auto tab = row.find('\t');
        const auto key = row.substr(7, tab-7);
        if (tab != row.npos && valid(key)) {
          m.stateLabels.emplace(key,row.substr(tab+1));
          states[{id,key}].current = readToken(folder(id) / ("state-" + key));
        }
        continue;
      }
      if (row.compare(0, 5, "@min ") == 0) {
        std::istringstream fields(row.substr(5));
        std::string dep, version;
        fields >> dep >> version;
        m.minimums[dep] = version;
        continue;
      }
      if (row.compare(0, 6, "@hook ") == 0) {
        auto hook = row.substr(6);
        const auto colon = hook.find(':');
        if (colon != std::string::npos)
          while (hook.compare(colon + 1, 3, "_G.") == 0) hook.erase(colon + 1, 3);
        m.hooks.push_back(hook);
        continue;
      }
      if (row == "@studio-only") { m.studioOnly = true; continue; }
      if (row == "@api 4" || row == "@api 5" || row == "@api 6") { m.api4 = true; continue; }
      if (row.compare(0, 7, "@event ") == 0) { m.events.push_back(row.substr(7)); continue; }
      if (row.compare(0, 7, "@after ") == 0) { m.after.push_back(row.substr(7)); continue; }
      if (row.compare(0, 10, "@priority ") == 0) {
        std::istringstream(row.substr(10)) >> m.priority;
        continue;
      }
      if (row.compare(0, 7, "@patch ") == 0) {
        std::istringstream fields(row.substr(7));
        Patch p;
        std::string target, find, value;
        fields >> p.archive >> target >> p.op >> p.count >> find >> value;
        p.target = fromHex(target);
        p.find = fromHex(find);
        p.value = fromHex(value);
        if ((p.archive != "GLOBALSCRIPTS.PAK" && p.archive != "GLOBAL.PAK") ||
            p.target.empty() || !p.count || p.count > 1024 || p.find.empty() ||
            (p.op != "remove" && p.value.empty())) {
          m.reason = "Invalid patch index";
          m.enabled = false;
        } else m.patches.push_back(p);
        continue;
      }
      auto tab = row.find('\t');
      if (tab == std::string::npos || tab + 3 >= row.size())
        continue;
      auto key = row.substr(0, tab);
      if (!valid(key))
        continue;
      bool value = row[tab + 1] == '1';
      std::ifstream setting(folder(id) / ("setting-" + key));
      if (setting)
        value = setting.get() == '1';
      m.settings.push_back({key, row.substr(tab + 3), value});
    }
    // An older index lacks routing metadata and may invoke retired host APIs.
    // Keep dependent packs hidden until Studio republishes the library.
    if (m.library && m.types.empty()) m.enabled = false;
    if (m.studioOnly) continue;
    catalog.emplace(id, std::move(m));
  }
  const auto *safe = std::getenv("BUZZ_NO_MODS");
  if (!safe || std::string(safe) != "1")
    for (auto &it : catalog)
      activate(it.first, 0);
  schedule();
}
inline std::string defaultLibrary() {
  for (const auto& id : order) {
    const auto& mod=catalog.at(id);
    if(mod.active && mod.library && mod.legacyDefault)return id;
  }
  return {};
}
inline bool query(const std::string &id, const std::string &key) {
  auto it = catalog.find(id);
  if (it == catalog.end() || !it->second.active)
    return false;
  if (key.empty())
    return true;
  for (auto &setting : it->second.settings)
    if (setting.key == key)
      return setting.value;
  return false;
}
inline bool stateAction(const std::string &id, const std::string &key,
                        const std::string &action, const std::string &value) {
  if (!query(id,"") || !catalog.at(id).stateLabels.count(key) ||
      !validToken(value))
    return false;
  std::lock_guard lock(stateMutex);
  auto &state=states[{id,key}];
  const auto file=folder(id)/("state-"+key);
  std::error_code ec;
  if (fs::is_symlink(fs::symlink_status(file,ec))) return false;
  if (action=="choice" && !value.empty()) {
    if (std::find(state.values.begin(),state.values.end(),value)==state.values.end()) {
      if (state.values.size()>=64) return false;
      state.values.push_back(value);
    }
    return true;
  }
  if (action=="is" && !value.empty()) {
    state.current = readToken(file);
    return state.current == value;
  }
  if (action!="save" && action!="reset") return false;
  if (action=="reset") {
    fs::remove(file,ec);
    if (ec) return false;
    state.current.clear();
  } else {
    if (value.empty()) return false;
    std::ofstream out(file,std::ios::trunc);
    out << value;
    out.close();
    if (!out) return false;
    state.current=value;
  }
  return true;
}
inline Choice stateChoice(const std::string &id,const std::string &key) {
  std::lock_guard lock(stateMutex);
  return states[{id,key}];
}
} // namespace buzz_mods
