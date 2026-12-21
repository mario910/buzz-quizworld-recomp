#pragma once
#include <algorithm>
#include "mod_catalog.h"
#include <vector>
#include <locale>
#include <string_view>
namespace buzz_globe {
struct Place { std::string code; float lon,lat; };
struct Coords { short lon,lat; };
struct Face { unsigned short a,b,c; unsigned char country; };
struct Alias { std::string name; int index; };
struct Stripe { unsigned char x,y,width,r,g,b; };
struct Atlas {
    std::vector<Place> places;
    std::vector<Coords> coords;
    std::vector<Face> faces;
    std::vector<unsigned> flags;
    std::vector<Stripe> stripes;
    std::vector<Alias> aliases;

    bool read(std::istream& in) {
        in.imbue(std::locale::classic());
        auto count=[&](auto& rows, unsigned limit) {
            unsigned n;
            if (!(in>>n) || !n || n>limit) return false;
            rows.resize(n);
            return true;
        };
        if(!count(places,255))return false;
        for(auto& p:places)
            if(!(in>>p.code>>p.lon>>p.lat) || !(p.lon>=-180 && p.lon<=180 && p.lat>=-90 && p.lat<=90))return false;
        if(!count(coords,65536))return false;
        for(auto& c:coords)if(!(in>>c.lon>>c.lat))return false;
        if(!count(faces,200000))return false;
        for(auto& f:faces){
            unsigned id;
            if(!(in>>f.a>>f.b>>f.c>>id) || id>=places.size() ||
               std::max({f.a,f.b,f.c})>=coords.size())return false;
            f.country=static_cast<unsigned char>(id);
        }
        if(!count(flags,256) || flags.size()!=places.size()+1)return false;
        for(auto& x:flags)if(!(in>>x))return false;
        if(!count(stripes,500000) || !std::is_sorted(flags.begin(),flags.end()) ||
           flags.back()!=stripes.size())return false;
        for(auto& s:stripes){
            for(auto field:{&s.x,&s.y,&s.width,&s.r,&s.g,&s.b}){
                unsigned n;
                if(!(in>>n) || n>255)return false;
                *field=static_cast<unsigned char>(n);
            }
        }
        if(!count(aliases,50000))return false;
        for(auto& a:aliases){
            if(!std::getline(in>>std::ws,a.name))return false;
            auto split=a.name.rfind(' ');
            if(split==std::string::npos || !(std::istringstream(a.name.substr(split+1))>>a.index) ||
               a.index<0 || size_t(a.index)>=places.size())return false;
            a.name.resize(split);
        }
        return true;
    }
};
inline const Atlas& atlas(){
    static const Atlas data=[]{
        Atlas result;
        const std::string id="buzz.classic-expansion";
        if(buzz_mods::query(id,{})){
            std::ifstream in(buzz_mods::folder(id)/"globe.txt");
            if(result.read(in))return result;
        }
        return Atlas{};
    }();
    return data;
}

inline int find(std::string_view name) {
    const auto& aliases=atlas().aliases;
    auto it=std::lower_bound(std::begin(aliases),std::end(aliases),name,
        [](const Alias& a,std::string_view b){ return a.name<b; });
    return it!=std::end(aliases) && name==it->name ? it->index : -1;
}

}
