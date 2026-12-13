#pragma once
#include "pc_system_font.h"
#include "../ps3recomp/libs/font/stb_truetype.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace buzz_caption {
struct Point {float x,y;};
struct Edge {
    Point a,b;
    float at(float y)const{return a.x+(b.x-a.x)*(y-a.y)/(b.y-a.y);}
};
struct Face {Point a,b,c,d;};
struct Mesh {
    std::vector<Edge> outline;
    std::vector<Face> front;
    float width=0, height=0, top=0;

    // Slice each glyph at its contour vertices. Even/odd pairs preserve
    // counters and disconnected accents without bridging adjacent letters.
    void glyph(const stbtt_fontinfo& font,int id){
        const auto first=outline.size();
        std::vector<float> rows;
        stbtt_vertex* path=nullptr;
        int n=stbtt_GetGlyphShape(&font,id,&path);
        Point p{};
        auto line=[&](Point q){
            outline.push_back({p,q});
            rows.push_back(q.y);
            top=(std::min)(top,q.y);
            height=(std::max)(height,q.y);
            p=q;
        };
        for(int i=0;i<n;++i){
            const auto& v=path[i];
            Point q{width+v.x,-float(v.y)};
            if(v.type==STBTT_vmove){p=q;continue;}
            if(v.type==STBTT_vcurve || v.type==STBTT_vcubic){
                const Point start=p;
                for(int j=1;j<6;++j){
                    float t=j/6.f,u=1-t;
                    auto curve=[&](float a,float b,float c,float d){
                        if(v.type==STBTT_vcurve)return u*u*a+2*u*t*b+t*t*d;
                        return u*u*u*a+3*u*t*(u*b+t*c)+t*t*t*d;
                    };
                    line({curve(start.x,width+v.cx,width+v.cx1,q.x),curve(start.y,-v.cy,-v.cy1,q.y)});
                }
            }
            line(q);
        }
        stbtt_FreeShape(&font,path);
        std::sort(rows.begin(),rows.end());
        std::vector<Edge> active;
        for(size_t i=1;i<rows.size();++i){
            float a=rows[i-1],b=rows[i],mid=(a+b)*.5f;
            if(a==b)continue;
            active.clear();
            for(size_t j=first;j<outline.size();++j){
                auto e=outline[j];
                if((e.a.y>mid)!=(e.b.y>mid))active.push_back(e);
            }
            std::sort(active.begin(),active.end(),[mid](Edge x,Edge y){return x.at(mid)<y.at(mid);});
            for(size_t j=1;j<active.size();j+=2){
                auto l=active[j-1],r=active[j];
                front.push_back({{l.at(a),a},{r.at(a),a},{r.at(b),b},{l.at(b),b}});
            }
        }
        int advance;
        stbtt_GetGlyphHMetrics(&font,id,&advance,nullptr);
        width+=advance;
    }
    bool build(const std::string& title){
        *this={};
        std::vector<unsigned> chars;
        for(auto c=reinterpret_cast<const unsigned char*>(title.c_str());*c;){
            unsigned cp=*c++;
            if(cp>=128){
                if(cp<194 || cp>244)return false;
                int more=cp<224?1:cp<240?2:3;
                cp&=63>>more;
                while(more--){
                    if((*c&192)!=128)return false;
                    cp=(cp<<6)|(*c++&63);
                }
                if(cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return false;
            }
            chars.push_back(cp);
        }
        // Choose a face covering the entire title, including collection fonts.
        // Avoid mixing coordinate systems from different fonts in one mesh.
        const char* files[]={
#ifdef _WIN32
            "C:/Windows/Fonts/arialbd.ttf",buzz_system_ui_font(),
            "C:/Windows/Fonts/YuGothB.ttc","C:/Windows/Fonts/msyhbd.ttc",
            "C:/Windows/Fonts/malgunbd.ttf","C:/Windows/Fonts/msgothic.ttc",
#else
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",buzz_system_ui_font(),
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
#endif
        };
        for(auto file:files){
            if(!file)continue;
            std::ifstream input(file,std::ios::binary);
            if(!input)continue;
            std::vector<unsigned char> data(std::istreambuf_iterator<char>(input),{});
            if(data.empty())continue;
            const int count=stbtt_GetNumberOfFonts(data.data());
            for(int i=0;i<count;++i){
                stbtt_fontinfo font{};
                int offset=stbtt_GetFontOffsetForIndex(data.data(),i);
                if(offset<0 || !stbtt_InitFont(&font,data.data(),offset))continue;
                if(!std::all_of(chars.begin(),chars.end(),[&](unsigned cp){
                    return stbtt_FindGlyphIndex(&font,int(cp))!=0;
                }))continue;
                for(auto cp:chars)glyph(font,stbtt_FindGlyphIndex(&font,int(cp)));
                break;
            }
            if(!front.empty())break;
        }
        height-=top;
        return width>0 && height>0 && !front.empty();
    }
};
}
