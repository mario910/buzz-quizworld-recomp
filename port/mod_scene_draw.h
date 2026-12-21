#pragma once
#include "mod_scene.h"
#include <imgui.h>

namespace buzz_scene {
inline ImU32 rgba(unsigned rgb,int alpha=255,int light=0){
    auto channel=[&](int shift){return std::clamp(int((rgb>>shift)&255)+light,0,255);};
    return IM_COL32(channel(16),channel(8),channel(0),std::clamp(alpha,0,255));
}
inline void draw(const std::shared_ptr<const Frame>& frame){
    if(!frame)return;
    const auto size=ImGui::GetIO().DisplaySize;
    const float s=std::min(size.x/1280,size.y/720);
    auto xy=[&](float x,float y){return ImVec2(size.x*.5f+x*s,size.y*.5f+y*s);};
    auto* out=ImGui::GetBackgroundDrawList();
    const auto* mesh=frame->mesh;
    std::map<unsigned,ImU32> tints;
    bool projected=false;
    unsigned rects=0;
    for(const auto& cmd:frame->commands){
        const auto& a=cmd.args;
        auto id=[](float v){return unsigned(std::max(0.f,v));};
        auto color=[&](int i){return rgba(id(a[i]),int(a[i+1]));};
        if(cmd.op=="shade"){
            auto y=xy(0,a[0]).y;
            auto shade=color(2);
            out->AddRectFilledMultiColor({0,y},{size.x,y+a[1]*s},0,0,shade,shade);
            out->AddRectFilled({0,y+a[1]*s},size,shade);
        }else if(cmd.op=="circle" && a[2]>0){
            auto p=xy(a[0],a[1]);
            int n=a[2]>40?100:32;
            if(a[5]>0)out->AddCircle(p,a[2]*s,color(3),n,a[5]*s);
            else out->AddCircleFilled(p,a[2]*s,color(3),n);
        }else if(cmd.op=="line" && a[6]>0){
            out->AddLine(xy(a[0],a[1]),xy(a[2],a[3]),color(4),a[6]*s);
        }else if(cmd.op=="triangle"){
            out->AddTriangleFilled(xy(a[0],a[1]),xy(a[2],a[3]),xy(a[4],a[5]),color(6));
        }else if(cmd.op=="tint"){
            tints[id(a[0])]=rgba(id(a[1]));
        }else if(cmd.op=="sprite" && mesh){
            auto it=mesh->sprites.find(id(a[0]));
            if(it==mesh->sprites.end())continue;
            auto pixel=[&](int x,int y){
                auto p=xy(a[1]+a[3]*x,a[2]+a[3]*y);
                return ImVec2(roundf(p.x),roundf(p.y));
            };
            for(auto& r:it->second){
                if(++rects>4096)break;
                out->AddRectFilled(pixel(r.x,r.y),pixel(r.x+r.w,r.y+r.h),rgba(r.rgb));
            }
        }else if(cmd.op=="mesh" && mesh && !projected){
            projected=true;
            const Vec right{a[3],a[4],a[5]}, up{a[6],a[7],a[8]}, front{a[9],a[10],a[11]}, sun{a[12],a[13],a[14]};
            auto project=[&](Vec v){return xy(a[0]+a[2]*right.dot(v),a[1]-a[2]*up.dot(v));};
            for(auto& line:mesh->lines)
                if(front.dot(line.a)>0 && front.dot(line.b)>0)
                    out->AddLine(project(line.a),project(line.b),rgba(line.rgb,line.alpha),s);
            struct Vertex {ImVec2 xy; float depth; int light;};
            static std::vector<Vertex> vertices;
            vertices.resize(mesh->vertices.size());
            for(size_t i=0;i<vertices.size();i++){
                auto v=mesh->vertices[i];
                vertices[i]={project(v),v.dot(front),int(std::clamp(a[15]*v.dot(sun),0.f,255.f))};
            }
            const auto uv=ImGui::GetFontTexUvWhitePixel();
            for(auto& f:mesh->faces){
                auto& p=vertices[f.a]; auto& q=vertices[f.b]; auto& r=vertices[f.c];
                if(p.depth+q.depth+r.depth<=0)continue;
                auto tint=tints.find(f.group);
                auto paint=[&](const Vertex& v){
                    out->PrimVtx(v.xy,uv,tint==tints.end()?rgba(f.rgb,255,v.light):tint->second);
                };
                out->PrimReserve(3,3);
                paint(p);paint(q);paint(r);
            }
        }
    }
}
}
