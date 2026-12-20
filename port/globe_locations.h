#pragma once
#include <algorithm>
#include <iterator>
#include <string_view>
namespace buzz_globe {
struct Place { const char* code; float lon,lat; };
struct Coords { short lon,lat; };
struct Face { unsigned short a,b,c; unsigned char country; };
struct Alias { const char* name; int index; };
struct Stripe { unsigned char x,y,width,r,g,b; };
#include "globe_data.inc"

inline int find(std::string_view name) {
    auto it=std::lower_bound(std::begin(aliases),std::end(aliases),name,
        [](const Alias& a,std::string_view b){ return a.name<b; });
    return it!=std::end(aliases) && name==it->name ? it->index : -1;
}

}
