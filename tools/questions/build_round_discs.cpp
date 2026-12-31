// Run from the repository root to regenerate Classic Rounds artwork.
#include <algorithm>
#include <cmath>
#include <fstream>
// The buzzer material uses a 512x512 BC1 face. Only the artwork changes,
// the game's bumper owns the bevel, lights, particles and camera.
static bool disc_pixel(unsigned kind,int x,int y){
    const int r=x*x+y*y;
    if(kind==10){ // A pulsing waveform
        const int bar=(std::abs(x)+18)/36, heights[]={124,63,102,46,22};
        return bar<5 && std::abs(std::abs(x)-bar*36)<12 && std::abs(y)<heights[bar];
    }
    if(kind==11) // A play button inside a widescreen frame
        return (std::abs(x)<142 && std::abs(y)<103 && (std::abs(x)>121 || std::abs(y)>82)) ||
               (x>=-38 && x<62 && std::abs(y)*5<(62-x)*3);
    if(kind==12){ // Paired notes
        const int u=x+75, v=y-89;
        return (x>=-75 && x<=96 && y>=-102-x/5 && y<=-65-x/5) ||
               (std::abs(x+64)<12 && y>=-80 && y<87) || (std::abs(x-85)<12 && y>=-112 && y<56) ||
               (u+18)*(u+18)+v*v<40*40 || (u-132)*(u-132)+(v+31)*(v+31)<40*40;
    }
    if(kind==13){ // Tilted microphone
        const int u=x+y, v=y-x;
        return (u*u+(v+94)*(v+94)<89*89 && std::abs(v+94)>8) ||
               (v>6 && v<179 && std::abs(u)<58-v/5);
    }
    if(kind==6) return r<132*132 && (r>116*116 || std::abs(y)<8 || std::abs(std::abs(y)-64)<7 ||
                           std::abs(x)<7 || std::abs(3*x*x+y*y-14600)<2000);
    if(kind==7) return (std::abs(x)<115 && y>20 && y<117 && (y-20)%36<25) ||
                         (r+120*y+3600<68*68 && (r+120*y+3600>51*51 || std::abs(x)<9 || std::abs(y+60)<9));
    if(kind==8) return (r<81*81 && (x+28)*(x+28)+(y+19)*(y+19)>17*17 &&
                        (x-25)*(x-25)+(y-26)*(y-26)>21*21) ||
                        (r<131*131 && (std::min)({std::abs(x),std::abs(y),std::abs(std::abs(x)-std::abs(y))})<(r>111*111?19:10));
    if(kind==9) return std::abs(x)<146 && std::abs(y)<110 && (x+146)%74<64 && (y+110)%74<64 &&
                         !(x>76 && y<-40);
    if(kind==1){
        const int ax=std::abs(x);
        return (ax<39 && y>=-115 && y<=100) ||
               (ax>=51 && ax<=129 && y>=(x<0?-50:0) && y<=100);
    }
    if(kind==2){
        if(x>0) return std::abs(y)<72 && std::abs(x-85)<72 &&
                       std::abs(std::abs(x-85)-std::abs(y))<25;
        return x>=-167 && x<-4 && std::abs(y-(x<-99?x+148:-1.35*(x+99)+49))<28;
    }
    if(kind==4){ // Two checked answers.
        const int row=y+(y<0?72:-72);
        const bool tick=x>=-147 && x<=-32 && std::abs(row-(x<-107?x+139:-1.05*(x+107)+32))<20;
        return tick || (x>=-2 && x<=147 && std::abs(row)<16);
    }
    if(kind==5){ // A point token moving from one player to the other.
        const int r=(x-52)*(x-52)+y*y;
        return (r>=94*94 && r<=124*124) ||
               (std::abs(x-52)<56 && std::abs(y)<17) ||
               (std::abs(x-52)<17 && std::abs(y)<56) ||
               (x<=-94 && x>=(std::abs(y)<15?-178:-150) &&
                (std::abs(y)<15 || std::abs(std::abs(y)-58)<14));
    }
    if(x>0){x=-x;y=-y;}
    const int dx=std::abs(x+85);
    return (dx<29 && y>=-55 && y<=113) || (y>=-122 && y<-28 && dx<(y+122)*.8);
}
static void draw_disc(unsigned kind,unsigned char* dst){
    const int rgb[][3]={{0,0,0},{15,99,220},{152,41,194},{14,168,88},{236,86,10},{12,138,182},{0,144,167},{245,151,9},{99,178,35},{124,60,208},
                        {215,38,124},{23,101,192},{2,155,132},{211,72,29}};
    for(int y=-256;y<256;y+=4)for(int x=-256;x<256;x+=4){
        const int edge=(x*x+y*y)/470;
        const int glow=(std::max)(0,100-((x+44)*(x+44)+(y+127)*(y+127))/195);
        auto channel=[&](int i){return (std::min)(255,rgb[kind][i]*(280-edge)/256+glow);};
        const unsigned color=(channel(0)>>3)<<11 | (channel(1)>>2)<<5 | (channel(2)>>3);
        *dst++=255;*dst++=255;*dst++=static_cast<unsigned char>(color);*dst++=static_cast<unsigned char>(color>>8);
        for(int j=0;j<4;j++){
            unsigned mask=0;
            for(int i=0;i<4;i++)
                if(!disc_pixel(kind,x+i,y+j))mask|=1u<<(2*i);
            *dst++=static_cast<unsigned char>(mask);
        }
    }
}

int main(){
    std::ofstream out("mods/classic-rounds/discs.bc1",std::ios::binary);
    unsigned char face[131072];
    for(unsigned i=1;i<=13;++i){
        draw_disc(i,face);
        out.write(reinterpret_cast<const char*>(face),sizeof(face));
    }
    out.close();
    return out ? 0 : 1;
}
