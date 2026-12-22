#pragma once
#include "mod_catalog.h"
#include <array>
#include <chrono>
#include <cmath>
#include <memory>

namespace buzz_scene {
struct Vec {
    float x=0,y=0,z=0;
    float dot(Vec b) const {return x*b.x+y*b.y+z*b.z;}
};
struct Anchor {Vec pos; std::string key;};
struct Mesh {
    struct Segment {Vec a,b; unsigned rgb,alpha;};
    struct Face {unsigned a,b,c,group,rgb;};
    struct Rect {int x,y,w,h; unsigned rgb;};
    std::vector<Vec> vertices;
    std::vector<Segment> lines;
    std::vector<Face> faces;
    std::map<unsigned,std::vector<Rect>> sprites;
    std::map<unsigned,Anchor> anchors;
    std::map<std::string,unsigned> names;

    bool read(std::istream& in){
        in.imbue(std::locale::classic());
        auto vec=[&](Vec& v){
            return (in>>v.x>>v.y>>v.z) && v.dot(v)<=16;
        };
        auto color=[&](unsigned& rgb){return (in>>std::hex>>rgb>>std::dec) && rgb<=0xffffff;};
        std::string op;
        unsigned total=0;
        while(in>>op){
            if(++total>250000)return false;
            unsigned id;
            if(op=="v"){
                Vec v;
                if(vertices.size()>=65536 || !vec(v))return false;
                vertices.push_back(v);
            }else if(op=="f"){
                Face f;
                if(!(in>>f.a>>f.b>>f.c>>f.group) || !color(f.rgb) ||
                   std::max({f.a,f.b,f.c})>=vertices.size() || faces.size()>=16000)return false;
                faces.push_back(f);
            }else if(op=="l"){
                Segment line;
                if(!vec(line.a)||!vec(line.b)||!color(line.rgb)||!(in>>line.alpha)||
                   line.alpha>255 || lines.size()>=4096)return false;
                lines.push_back(line);
            }else if(op=="p"){
                Anchor a;
                if(!(in>>id)||!id||id>65535||!vec(a.pos)||!(in>>a.key)||a.key.size()>31||
                   !anchors.emplace(id,a).second)return false;
            }else if(op=="a"){
                std::string name;
                if(!(in>>id)||!anchors.count(id)||!std::getline(in>>std::ws,name)||name.size()>512)return false;
                if(!name.empty() && name.back()=='\r')name.pop_back();
                names[name]=id;
            }else if(op=="r"){
                Rect rect;
                if(!(in>>id>>rect.x>>rect.y>>rect.w>>rect.h)||!color(rect.rgb)||
                   rect.x < -4096||rect.x>4096||rect.y < -4096||rect.y>4096||
                   rect.w<1||rect.w>4096||rect.h<1||rect.h>4096||sprites[id].size()>=2048)return false;
                sprites[id].push_back(rect);
            }else return false;
        }
        return in.eof() && total;
    }
    unsigned lookup(const std::string& name)const{
        auto i=names.find(name);
        return i==names.end()?0:i->second;
    }
};
// Published meshes are immutable. Loading and command construction stay on
// the guest script thread. Only the completed frame crosses to the renderer.
inline const Mesh* model(const std::string& id){
    static std::map<std::string,std::unique_ptr<Mesh>> cache;
    if(!buzz_mods::query(id,{}))return nullptr;
    auto item=cache.try_emplace(id);
    if(item.second){
        auto path=buzz_mods::folder(id)/"scene.txt";
        std::error_code ec;
        if(std::filesystem::file_size(path,ec)<=8*1024*1024 && !ec){
            std::ifstream in(path);
            auto mesh=std::make_unique<Mesh>();
            if(mesh->read(in))item.first->second=std::move(mesh);
            else fprintf(stderr,"[mods] invalid scene: %s\n",id.c_str());
        }
    }
    return item.first->second.get();
}
struct Command {std::string op; std::array<float,16> args{};};
struct Frame {
    std::string owner;
    const Mesh* mesh=nullptr;
    std::vector<Command> commands;
};
inline std::mutex guard;
inline std::shared_ptr<const Frame> current;
inline std::chrono::steady_clock::time_point refreshed;
inline std::shared_ptr<const Frame> snapshot(){
    std::lock_guard<std::mutex> hold(guard);
    if(std::chrono::steady_clock::now()-refreshed>std::chrono::seconds(2))return {};
    return current;
}
inline bool submit(const std::string& id,Command cmd,unsigned count){
    static std::shared_ptr<Frame> pending;
    if(!buzz_mods::query(id,{}))return false;
    if(cmd.op=="hide"){
        std::lock_guard<std::mutex> hold(guard);
        if(current && current->owner==id)current.reset();
        if(pending && pending->owner==id)pending.reset();
        return true;
    }
    if(cmd.op=="begin"){
        pending=std::make_shared<Frame>();
        pending->owner=id;
        pending->mesh=model(id);
        return true;
    }
    if(!pending || pending->owner!=id)return false;
    if(cmd.op=="show"){
        std::lock_guard<std::mutex> hold(guard);
        current=std::move(pending);
        refreshed=std::chrono::steady_clock::now();
        return true;
    }
    static const std::map<std::string,unsigned> arity{
        {"shade",4},{"circle",6},{"line",7},{"triangle",8},{"sprite",4},{"tint",2},{"mesh",16}};
    auto expected=arity.find(cmd.op);
    if(expected==arity.end()||count!=expected->second||pending->commands.size()>=512)return false;
    for(float a:cmd.args)if(!std::isfinite(a)||std::abs(a)>16777215)return false;
    pending->commands.push_back(std::move(cmd));
    return true;
}
}
