#pragma once
#include "globe.h"
#include "globe_locations.h"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>
#include <imgui.h>

namespace buzz_globe {
constexpr float pi=3.14159265f;
struct Vec {
    float x,y,z;
    Vec operator*(float s)const{return {x*s,y*s,z*s};}
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec cross(Vec b)const{return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    Vec unit()const{return *this*(1.f/sqrtf(std::max(dot(*this),1e-12f)));}
};
inline Vec sphere(float lon,float lat){
    lon*=pi/180; lat*=pi/180;
    return {sinf(lon)*cosf(lat),sinf(lat),cosf(lon)*cosf(lat)};
}
inline Vec point(int id){return sphere(atlas().places[id].lon,atlas().places[id].lat);}
inline float ease(float v){
    v=std::clamp(v,0.f,1.f);
    return v*v*(3-2*v);
}
struct Route {
    Vec start,tangent;
    float angle;
    Route(Vec a,Vec b):start(a){
        float cosine=std::clamp(a.dot(b),-1.f,1.f);
        angle=acosf(cosine);
        tangent=(b+a*(-cosine)).unit();
        if(tangent.dot(tangent)<.9f)tangent=a.cross({0,1,0}).unit();
    }
    Vec at(float t)const{return start*cosf(angle*t)+tangent*sinf(angle*t);}
};
inline void draw(const Frame& f){
    if(!f.active())return;
    const int dest=find(f.destination),source=find(f.source);
    const bool flying=f.seconds>=0,opening=f.source.empty(),picking=f.seconds==-2;
    const float t=f.seconds;
    const float progress=ease((t-.35f)/3.45f);
    const float expand=flying?ease(t/.45f)*(1-ease((t-(opening?1.9f:4.5f))/.6f)):0;
    const float clock=float(ImGui::GetTime());
    Vec end=dest>=0?point(dest):sphere(flying?0:clock*5,12);
    Vec start=source>=0?point(source):sphere(-85,20);
    Route route(start,end);
    Vec front=flying?route.at(opening?ease(t/1.9f):progress):end;
    Vec right=Vec{0,1,0}.cross(front).unit(),up=front.cross(right);
    auto size=ImGui::GetIO().DisplaySize;
    float s=std::min(size.x/1280,size.y/720);
    float radius=s*(151+expand*(79-26*sinf(pi*progress)));
    ImVec2 centre(size.x*.5f+22*s,size.y*.5f+(6+43*expand)*s);
    auto project=[&](Vec p){return ImVec2(centre.x+radius*right.dot(p),centre.y-radius*up.dot(p));};
    auto* out=ImGui::GetBackgroundDrawList();
    const auto uv=ImGui::GetFontTexUvWhitePixel();
    auto ring=[&](float r,ImU32 col,float w){out->AddCircle(centre,radius+r*s,col,128,w*s);};
    if(expand>0){
        float horizon=size.y*.5f-188*s;
        auto shade=IM_COL32(4,9,38,int(175*expand));
        out->AddRectFilledMultiColor({0,horizon},{size.x,horizon+90*s},0,0,shade,shade);
        out->AddRectFilled({0,horizon+90*s},size,shade);
    }
    for(int i=14;i>0;--i)ring(i*2.f,IM_COL32(43,182,255,(15-i)*3),3);
    out->AddCircleFilled(centre,radius+4*s,IM_COL32(6,27,84,255),128);
    // Concentric ocean shading, then graticules projected on the same sphere.
    for(int i=60;i>0;--i)
        out->AddCircleFilled(centre,radius*i/60,IM_COL32(8,51+i,136+i,255),100);
    auto line=[&](Vec a,Vec b){
        if(front.dot(a)>0 && front.dot(b)>0)
            out->AddLine(project(a),project(b),IM_COL32(104,217,255,86),s);
    };
    for(int i=-180;i<180;i+=15)
        for(int j=-90;j<90;j+=6)line(sphere(float(i),float(j)),sphere(float(i),float(j+6)));
    for(int j=-75;j<=75;j+=15)
        for(int i=-180;i<180;i+=6)line(sphere(float(i),float(j)),sphere(float(i+6),float(j)));
    struct Vertex {ImVec2 xy; float depth; int light;};
    static const auto earth=[]{
        std::vector<Vec> v;
        for(auto c:atlas().coords)v.push_back(sphere(c.lon*.01f,c.lat*.01f));
        return v;
    }();
    static std::vector<Vertex> projected(earth.size());
    const Vec sun=front*.6f+right*(-.35f)+up*.7f;
    for(size_t i=0;i<earth.size();++i){
        Vec v=earth[i];
        projected[i]={project(v),v.dot(front),int(53*std::max(0.f,v.dot(sun)))};
    }
    constexpr ImU32 colors[]={IM_COL32(45,133,255,255),IM_COL32(255,131,20,255),
                              IM_COL32(69,240,73,255),IM_COL32(255,221,42,255)};
    std::vector<int> slots(atlas().places.size());
    for(int i=0;i<4;i++){
        int id=find(f.options[i]);
        if(id>=0)slots[id]=i+1;
    }
    // Shared vertices would blend colours across a national border.
    for(auto face:atlas().faces){
        const auto &a=projected[face.a],&b=projected[face.b],&c=projected[face.c];
        if(a.depth+b.depth+c.depth<=0)continue;
        int slot=slots[face.country];
        auto tint=[&](int l)->ImU32{
            if(slot)return colors[slot-1];
            if(face.country==dest)return IM_COL32(255,202,45,255);
            l+=face.country%4*6;
            return IM_COL32(12+l,124+l,112+l,255);
        };
        out->PrimReserve(3,3);
        out->PrimVtx(a.xy,uv,tint(a.light));
        out->PrimVtx(b.xy,uv,tint(b.light));
        out->PrimVtx(c.xy,uv,tint(c.light));
    }
    ring(0,IM_COL32(153,248,255,255),2);
    ring(5,IM_COL32(44,186,255,200),2);
    auto beacon=[&](int id,ImU32 color){
        if(id<0 || point(id).dot(front)<.03f)return;
        auto p=project(point(id));
        float pulse=fmodf(clock,1.f);
        out->AddCircle(p,(8+16*pulse)*s,IM_COL32(255,255,255,int(218*(1-pulse))),32,2*s);
        out->AddCircleFilled(p,9*s,IM_COL32(9,24,71,255));
        out->AddCircleFilled(p,7*s,IM_COL32_WHITE);
        out->AddCircleFilled(p,5*s,color);
    };
    if(picking)for(int i=0;i<4;i++)beacon(find(f.options[i]),colors[i]);
    if(!flying || opening || progress>.87f)beacon(dest,IM_COL32(255,134,0,255));
    auto flag=[&](int id,float x,float y,float zoom){
        if(id<0 || atlas().flags[id]==atlas().flags[id+1] || zoom<.1f)return;
        float u=s*zoom;
        float left=centre.x+x*s-20*u,top=centre.y+y*s-15*u;
        auto xy=[&](float a,float b){return ImVec2(roundf(left+a*u),roundf(top+b*u));};
        out->AddRectFilled(xy(-3,-3),xy(43,34),IM_COL32(5,15,53,240),3*u);
        out->AddRectFilled(xy(-1,-1),xy(41,31),IM_COL32_WHITE,1.5f*u);
        for(unsigned i=atlas().flags[id];i<atlas().flags[id+1];i++){
            auto row=atlas().stripes[i];
            out->AddRectFilled(xy(row.x,row.y),xy(row.x+row.width,row.y+1),
                               IM_COL32(row.r,row.g,row.b,255));
        }
    };
    if(flying){
        flag(source,-350,76,expand*2.7f);
        flag(dest,350,76,expand*3.f);
    }else if(!picking)flag(dest,152,112,1.65f);
    if(!flying || opening)return;
    // Lift the aircraft above a great-circle track. Pan the camera with
    // it and bank the wings towards the direction of travel.
    float height=std::max(0.f,sinf(pi*progress));
    // Bend across the track rather than north, including on short hops.
    auto normal=route.start.cross(route.tangent);
    auto pos=[&](float u){
        auto p=project(route.at(u));
        float offset=s*std::min(52.f,route.angle*62)*sinf(pi*u);
        p.x+=offset*normal.dot(right);
        p.y-=offset*normal.dot(up);
        return p;
    };
    for(int i=0;i<60;i++){
        float u=i/60.f;
        if(route.at(u).dot(front)<0)continue;
        out->AddLine(pos(u),pos(u+.011f),u<progress?IM_COL32(255,235,123,255):IM_COL32(255,255,255,151),s*3);
    }
    if(t>=3.9f)return;
    auto p=pos(progress),q=pos(progress+.005f);
    float heading=atan2f(q.y-p.y,q.x-p.x);
    float k=s*(.76f+height*.48f)*(1-ease((t-3.55f)/.35f));
    auto local=[&](float x,float y){
        return ImVec2(p.x+k*(x*cosf(heading)-y*sinf(heading)),p.y+k*(x*sinf(heading)+y*cosf(heading)));
    };
    for(int side:{-1,1}){
        float w=side*(32-8*height);
        out->AddQuadFilled(local(13,0),local(-8,w),local(-14,w),local(-4,0),
                           side>0?IM_COL32(140,193,248,255):IM_COL32_WHITE);
        out->AddTriangleFilled(local(-12,0),local(-26,side*13.f),local(-24,0),IM_COL32(255,186,25,255));
    }
    out->AddLine(local(-22,0),local(23,0),IM_COL32(15,53,117,255),k*13);
    out->AddLine(local(-22,0),local(23,0),IM_COL32_WHITE,k*10);
    out->AddCircleFilled(local(18,0),k*4,IM_COL32(28,92,168,255));
}
}
