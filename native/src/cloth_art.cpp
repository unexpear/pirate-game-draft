#include "cloth_art.hpp"

#include <initializer_list>
#include <numbers>
#include <utility>

namespace shipyard {
namespace {
using Color=uint32_t;
struct Point { float x,y; };
struct Arc { float x1,y1,x2,y2,x,y; };
constexpr float pi=std::numbers::pi_v<float>;
Point radial(float a,float r) {return {r*std::sin(a),-r*std::cos(a)};}

Color mix(Color a,Color b,float amount) {
    const unsigned int t=unsigned(std::clamp(amount,0.f,1.f)*256);
    const auto channel=[&](unsigned mask) {
        return (((a&mask)*(256-t)+(b&mask)*t)>>8)&mask;
    };
    return channel(0xff00ff)|channel(0xff00);
}

// Draw in a 100-unit-high frame centred on the cloth. The wider flag
// gets extra scenery at its edges. Cubic paths use even-odd filling.
struct Canvas {
    int w,h;
    float half;
    bool flip=false;
    std::vector<Color> rgb;
    explicit Canvas(int width,int height)
        : w(width),h(height),half(50.f*w/h),rgb(w*h) {}
    void background(Color top,Color bottom) {
        for (int y=0;y<h;++y)
            std::fill_n(rgb.begin()+y*w,w,mix(top,bottom,float(y)/h));
    }
    void band(Color c,float top,float bottom) {
        auto row=[&](float y){return std::clamp(int((50+y)*h/100),0,h);};
        std::fill(rgb.begin()+row(top)*w,rgb.begin()+row(bottom)*w,c);
    }
    void shape(Color c,std::vector<Point> points) {
        float low=float(h), high=0;
        for (auto& p:points) {
            p.x=w*.5f+(flip ? -1 : 1)*p.x*h/100;
            p.y=h*(.5f+p.y/100);
            low=std::min(low,p.y);
            high=std::max(high,p.y);
        }
        std::vector<float> spans;
        spans.reserve(points.size());
        for (int y=std::max(0,int(low)); y<h && y+.5f<high; ++y) {
            spans.clear();
            Point a=points.back();
            for (Point b:points) {
                if ((a.y<=y+.5f)!=(b.y<=y+.5f))
                    spans.push_back(a.x+(y+.5f-a.y)*(b.x-a.x)/(b.y-a.y));
                a=b;
            }
            std::sort(spans.begin(),spans.end());
            for (size_t k=1;k<spans.size();k+=2) {
                auto x=[&](size_t i){return std::clamp(int(spans[i]+.5f),0,w);};
                const auto row=rgb.begin()+y*w;
                std::fill(row+x(k-1),row+x(k),c);
            }
        }
    }
    void curve(Color c,Point a,std::initializer_list<Arc> arcs) {
        std::vector<Point> points{a};
        for (auto [x1,y1,x2,y2,x,y]:arcs) {
            for (int i=1;i<=20;++i) {
                const float t=i/20.f,s=1-t;
                auto f=[=](float start,float u,float v,float end) {
                    return s*s*s*start+3*s*s*t*u+3*s*t*t*v+t*t*t*end;
                };
                points.push_back({f(a.x,x1,x2,x),f(a.y,y1,y2,y)});
            }
            a={x,y};
        }
        shape(c,std::move(points));
    }
    void dot(Color c,float x,float y,float r,float ry=0) {
        const float scale=h*.01f;
        x=w*.5f+(flip ? -x : x)*scale;
        y=h*.5f+y*scale;
        ry=(ry>0 ? ry : r)*scale;
        r*=scale;
        for (int j=std::max(0,int(y-ry));j<h && j+.5f<y+ry;++j) {
            const float dy=(j+.5f-y)/ry;
            const float dx=r*std::sqrt(std::max(0.f,1-dy*dy));
            const auto row=rgb.begin()+j*w;
            std::fill(row+std::clamp(int(x-dx+.5f),0,w),row+std::clamp(int(x+dx+.5f),0,w),c);
        }
    }
    void star(Color c,float x,float y,float r) {
        shape(c,{{x,y-r},{x+r*.2f,y-r*.18f},{x+r*.8f,y},{x+r*.2f,y+r*.18f},
                 {x,y+r},{x-r*.2f,y+r*.18f},{x-r*.8f,y},{x-r*.2f,y-r*.18f}});
    }
};

void compass(Canvas& a) {
    constexpr Color sea=0x0b4146,light=0x31958c,gold=0xd6943b,paper=sea::bareCloth;
    a.background(paper,paper);
    for (float side:{-1.f,1.f}) {
        a.band(sea,side*45-2,side*45+2);
        a.band(gold,side*41-.5f,side*41+.5f);
        a.star(sea,side*(a.half+35)/2,0,4);
    }
    a.dot(sea,0,0,31); a.dot(paper,0,0,29);
    a.dot(gold,0,0,24); a.dot(paper,0,0,23);
    for (int i=0;i<72;++i) {
        const float t=pi*i/36,r=i%3==0?25:27;
        a.shape(sea,{radial(t-.015f,30),radial(t+.015f,30),radial(t+.015f,r),radial(t-.015f,r)});
    }
    for (int i=0;i<8;++i) {
        const float t=pi*i/4;
        const Point tip=radial(t,i%2?26:39);
        a.shape(i%2?gold:sea,{tip,radial(t-.7854f,9),{0,0}});
        a.shape(i%2?0xf0b54f:light,{tip,radial(t+.7854f,9),{0,0}});
    }
    a.dot(paper,0,0,6); a.dot(sea,0,0,4.5); a.dot(gold,0,0,2);
}

void kraken(Canvas& a) {
    constexpr Color navy=0x10213f,deep=0x0b4d6a,mint=0x65e5ce,teal=0x17a4a6,sun=0xffc752;
    a.background(0x10162d,0x163657);
    a.dot(0xf0504a,0,-10,32); a.dot(0xff8551,0,-12,28);
    for (bool side:{false,true}) {
        a.flip=side;
        a.star(sun,37,-24,3); a.star(mint,25,-39,2); a.star(sun,10,-46,1.5);
        a.dot(sun,44,-15,1); a.star(mint,43,26,3);
        a.star(sun,57,-10,5); a.star(mint,72,16,3); a.star(mint,60,32,1.5);
        a.dot(mint,35,33,1); a.dot(mint,24,43,.8);
    }
    // Four curling arms per side. Dark underpainting makes a silhouette
    // that stays readable from the other end of a harbour.
    a.dot(deep,0,20,8,9);
    for (bool side:{false,true}) {
        a.flip=side;
        a.curve(navy,{2,8},{{31,15,21,-24,41,-12},{56,-3,36,24,19,22},{14,29,3,25,2,8}});
        a.curve(teal,{6,12},{{32,11,26,-20,42,-8},{47,-3,42,4,38,2},
            {45,-7,34,-9,33,4},{32,22,17,25,6,20}});
        a.curve(mint,{19,10},{{34,4,29,-17,42,-8},{33,-11,36,9,19,10}});
        a.curve(deep,{2,9},{{22,3,24,25,39,13},{53,2,46,30,30,26},
            {18,22,17,20,10,22}});
        a.curve(mint,{8,9},{{20,1,33,28,44,7},{45,36,15,15,8,21}});
        a.curve(teal,{2,14},{{32,5,25,35,39,28},{25,49,21,17,4,31}});
        a.curve(deep,{3,21},{{20,6,32,38,17,38},{10,38,12,28,17,32},
            {19,26,10,26,9,33},{9,39,14,41,15,46},{0,43,-1,31,3,21}});
        a.curve(mint,{6,18},{{24,11,29,43,15,34},{23,36,20,18,9,28},
            {3,35,8,41,14,45},{-1,42,-3,24,6,18}});
        a.dot(sun,30,22,1.5); a.dot(sun,35,22,1.2); a.dot(sun,39,20,.9);
        a.dot(sun,23,27,1.2); a.dot(sun,24,31,.9);
    }
    a.flip=false;
    a.dot(navy,0,-9,20.5,27);
    a.dot(teal,0,-10,18,24);
    a.curve(mint,{-16,-10},{{-16,-38,8,-40,14,-23},{2,-32,-11,-25,-16,-10}});
    a.dot(mint,-9,-19,2); a.dot(mint,-12,-14,1);
    for (bool side:{false,true}) {
        a.flip=side;
        a.curve(navy,{0,5},{{6,-2,12,-2,18,-8},{18,6,10,14,0,15}});
        a.curve(sun,{3,6},{{6,2,12,1,15,-2},{15,5,11,10,3,6}});
        a.dot(navy,10,4,1.4,3.5);
    }
    a.shape(sun,{{-3,12},{0,10},{3,12},{0,18}});
}

void sunset(Canvas& a) {
    constexpr Color night=0x1c1741,foam=0xffb662;
    a.background(0x492368,0xec416b);
    a.band(0xde4967,-22,8); a.band(0xf56b55,-12,8); a.band(0xff9549,-4,7);
    a.dot(0xffdf79,5,-5,23);
    a.band(0xff8d44,1,2);
    a.band(0x462670,6,50); a.band(0x30215a,18,50); a.band(night,34,50);
    for (int i=0;i<16;++i) {
        const float x=5+std::sin(i*7.2f)*4;
        a.dot(i>9 ? 0xf66265:foam,x,7.5f+2.5f*i,20-i,1.1f-i*.032f);
        a.dot(0xc44874,32+18*std::sin(float(i)),10+2.7f*i,7,.45);
        a.dot(0xc44874,-28+12*std::cos(2.2f*i),9+2.5f*i,5,.45);
    }
    a.curve(0x5e2b61,{17,7},{{45,2,39,-18,59,-6},{70,-7,80,-15,92,-12},{94,-9,98,5,94,7}});
    a.curve(night,{-94,-7},{{-68,3,-45,-13,-10,11},{-49,7,-53,22,-94,26}});
    a.curve(night,{-46,9},{{-37,3,-32,-12,-31,-25},{-28,-21,-30,-4,-39,10}});
    for (bool side:{false,true}) {
        const float x=side?30:-30;
        a.flip=side;
        const float y=side?-22:-23;
        a.curve(night,{x,y},{{x+4,y-11,x+15,y-12,x+20,y-7},{x+9,y-8,x+10,y-5,x,y+1}});
        a.curve(night,{x,y},{{x+10,y-6,x+15,y-3,x+20,y+6},{x+11,y,x+7,y+4,x,y+1}});
        a.curve(night,{x,y},{{x+6,y+1,x+10,y+7,x+8,y+15},{x+5,y+5,x+2,y+10,x,y}});
        a.curve(night,{x,y},{{x+1,y-10,x+4,y-15,x+10,y-17},{x+4,y-10,x+5,y-6,x,y}});
    }
    a.flip=false;
    for (Point bird: {Point{19,-29},Point{32,-36},Point{36,-23}}) {
        const auto [x,y]=bird;
        a.curve(night,{x-6,y},{{x-3,y-1,x-1,y,x,y+1},{x+2,y-2,x+4,y-2,x+6,y-2},
                               {x+3,y-1,x+1,y+2,x,y+4},{x-1,y+2,x-3,y,x-6,y}});
    }
    a.star(foam,-2,-40,1.8f); a.star(foam,41,-41,1.1f);
    for (float side:{-1.f,1.f}) {
        a.dot(0xc44874,side*72,19,11,.5f); a.dot(0xc44874,side*65,27,9,.65f);
        a.dot(0xc44874,side*59,37,10,.5f); a.star(foam,side*69,-30,2);
    }
}

void skull(Canvas& a) {
    constexpr Color dark=0x15142a,ivory=0xffedc5,red=0xdc3246,gold=0xffae39;
    a.background(dark,dark);
    for (bool side:{false,true}) {
        a.flip=side;
        a.shape(ivory,{{-37,-31},{-33,-36},{37,31},{33,36}});
        for (float d:{-1.f,1.f}) {
            a.dot(ivory,39,31*d,5.2f); a.dot(ivory,33,37*d,5.2f);
        }
        a.star(gold,41,0,4); a.star(gold,61,0,2.5); a.star(gold,75,0,1.5);
    }
    a.flip=false;
    a.dot(dark,0,-4,30,33); a.dot(dark,0,16,20,20);
    a.dot(ivory,0,-6,26,25);
    a.dot(ivory,0,11,24,10);
    a.shape(ivory,{{-16,12},{16,12},{13,32},{-13,32}});
    for (int i=-2;i<=2;++i) {
        a.shape(dark,{{i*5.f-1.4f,33},{i*5.f,22},{i*5.f+1.4f,33}});
    }
    for (bool side:{false,true}) {
        a.flip=side;
        a.curve(dark,{3,1},{{5,-1,15,-8,20,-7},{26,13,6,18,3,1}});
    }
    a.flip=false;
    a.shape(dark,{{0,9},{5,19},{0,17},{-5,19}});
    a.curve(red,{-28,-12},{{-25,-42,20,-45,28,-10},{4,-14,-1,-6,-28,-12}});
    a.curve(0xff6750,{-22,-20},{{-12,-31,11,-29,18,-24},{-4,-27,0,-19,-22,-20}});
    a.curve(red,{20,-14},{{30,-23,39,-11,37,-4},{30,-10,20,-5,20,-14}});
    a.curve(red,{21,-14},{{27,-15,36,-8,31,4},{25,0,29,-5,21,-14}});
    a.dot(0xfa594b,24,-14,5);
    a.dot(gold,-23,19,5); a.dot(dark,-23,19,3); a.dot(gold,-22,15,2);
    a.star(ivory,-8,-19,4);
}

void wave(Canvas& a) {
    constexpr Color ink=0x143660,sea=0x11799f,blue=0x1ebfbf,foam=0xfff5d9;
    a.background(0xe8bb7e,0xffebc6);
    a.dot(0xee5543,26,-15,17);
    a.dot(foam,40,-17,16,.7f); a.dot(foam,12,-9,14,.55f);
    a.band(sea,17,50);
    a.curve(ink,{-95,4},{{-30,36,-39,-58,3,-36},{31,-22,-4,-32,-6,-8},
        {-8,19,26,32,94,-1},{94,20,91,53,91,55},{0,55,-50,55,-95,55}});
    a.curve(sea,{-95,29},{{-31,38,-40,-36,-6,-36},{-33,-28,-27,14,-44,19},
        {-26,15,-30,-28,-8,-27},{-34,-17,-19,39,28,32},{-15,53,-22,12,-95,45}});
    a.curve(blue,{-54,34},{{-20,23,-22,-2,-17,-14},{-22,12,-22,25,-54,34}});
    a.curve(foam,{-52,15},{{-28,4,-39,-38,-11,-38},{6,-43,18,-31,14,-19},
        {9,-25,9,-27,5,-26},{8,-20,3,-16,2,-16},{3,-25,-7,-18,-10,-12},
        {-14,-20,-14,-23,-9,-27},{-28,-18,-20,6,-52,15}});
    for (Point p: {Point{-34,-20},Point{-30,-24},Point{-27,-30},Point{-20,-35},
                  Point{-13,-38},Point{-5,-38},Point{3,-36},Point{10,-32}})
        a.dot(foam,p.x,p.y,4);
    a.curve(blue,{-90,50},{{-53,14,7,61,46,18},{58,8,79,6,90,-12},{92,-1,92,35,92,50}});
    a.curve(foam,{-65,49},{{-26,13,-6,64,43,19},{12,56,-31,27,-65,49}});
    a.curve(sea,{-25,50},{{28,41,50,24,90,5},{90,25,90,44,90,50}});
    for (int i=0;i<35;++i) {
        const float theta=i*1.45f;
        a.dot(foam,-8+(22+i%8)*std::cos(theta),-19+(18+i%9)*std::sin(theta),.55f+(i%3)*.5f);
    }
}

void rose(Canvas& a) {
    constexpr Color red=0xe53351,deep=0x950e41,ink=0x271831,gold=0xe6a44b,pink=0xff9176;
    a.background(0x111929,ink);
    a.dot(gold,0,0,39); a.dot(ink,0,0,38);
    for (bool side:{true,false}) {
        a.flip=side;
        a.curve(0x277675,{8,12},{{14,35,38,27,42,39},{44,22,31,4,8,12}});
        a.curve(0x79b796,{18,22},{{28,17,38,28,42,39},{38,34,31,26,18,22}});
        a.curve(0x277675,{12,-7},{{32,-4,31,-29,43,-31},{22,-41,18,-19,12,-7}});
        a.curve(0x79b796,{16,-14},{{27,-33,37,-32,43,-31},{31,-28,28,-26,16,-14}});
        a.star(gold,44,0,5); a.star(gold,60,0,3); a.star(gold,72,0,1.5);
    }
    a.star(gold,0,40,7); a.star(gold,0,-40,7);
    a.flip=false;
    // Spiral of folded petals, opening outwards from a tight centre.
    for (int i=12;i>=0;--i) {
        const float t=i*2.4f,scale=4+i*2.5f;
        const auto map=[=](float x,float y) {
            return Point{scale*(x*std::cos(t)-y*std::sin(t)),scale*(x*std::sin(t)+y*std::cos(t))};
        };
        auto arc=[&](Point p,Point q,Point r){return Arc{p.x,p.y,q.x,q.y,r.x,r.y};};
        a.curve(deep,map(-.85f,.12f),{arc(map(-.7f,-1.2f),map(.57f,-1.3f),map(.83f,-.43f)),
            arc(map(.64f,-.2f),map(.37f,.33f),map(-.85f,.12f))});
        a.curve(red,map(-.83f,.06f),{arc(map(-.83f,-.8f),map(-.1f,-1.35f),map(.79f,-.45f)),
            arc(map(.09f,-.71f),map(-.32f,-.56f),map(-.83f,.06f))});
        a.curve(pink,map(-.79f,-.29f),{arc(map(-.48f,-1.04f),map(.25f,-.97f),map(.79f,-.45f)),
            arc(map(.13f,-.84f),map(-.27f,-.89f),map(-.79f,-.29f))});
    }
}

// Deterministic dye variation keeps saved stencils identical on reload.
float randomAt(int x,int y) {
    uint32_t seed=x*9737333u+y*81373511u;
    seed=(seed^(seed>>16))*0x45d9f3bu;
    seed=(seed^(seed>>16))*0x45d9f3bu;
    return (seed&65535u)/65535.f;
}

float cloud(float x,float y) {
    const int i=int(x),j=int(y);
    return std::lerp(std::lerp(randomAt(i,j),randomAt(i+1,j),x-i),
                     std::lerp(randomAt(i,j+1),randomAt(i+1,j+1),x-i),y-j);
}

Color finish(const Canvas& a,int x,int y,sea::PaintStyle style) {
    const float tooth=randomAt(x,y);
    float dye=0;
    int u=2*x,v=2*y;
    if (style==sea::PaintStyle::Wash) {
        float bloom=cloud(x*.029f,y*.029f);
        u+=int(4*(cloud(x*.1f,y*.1f)-.5f)+2*tooth-1);
        v+=int(4*(cloud(y*.1f,x*.1f)-.5f)+2*tooth-1);
        dye=.05f+.3f*bloom+.12f*tooth+.11f*cloud(x*.17f,y*.17f);
    } else if (style==sea::PaintStyle::Bristle) {
        float fiber=cloud((x+.25f*y)*.012f,(y+.14f*x)*.8f);
        u+=int((fiber-.5f)*10);
        dye=.1f*tooth+std::max(0.f,fiber-.45f)*.46f;
        if (fiber+.22f*tooth>.96f) dye=.65f;
    }
    const int i=std::clamp(v,0,a.h-2)*a.w+std::clamp(u,0,a.w-2);
    const auto& p=a.rgb;
    Color c=mix(mix(p[i],p[i+1],.5f),mix(p[i+a.w],p[i+a.w+1],.5f),.5f);
    return mix(c,sea::bareCloth,dye);
}
} // namespace

void drawMotif(std::vector<uint32_t>& rgb,int width,int height,Motif motif,sea::PaintStyle style) {
    if (width<=0 || height<=0) { rgb.clear(); return; }
    Canvas a(width*2,height*2);
    switch (motif) {
    case Motif::Compass: compass(a); break;
    case Motif::Kraken: kraken(a); break;
    case Motif::Sunset: sunset(a); break;
    case Motif::Skull: skull(a); break;
    case Motif::Wave: wave(a); break;
    case Motif::Rose: rose(a); break;
    case Motif::Cross: {
        for (int y=0;y<a.h;++y) for (int x=0;x<a.w;++x) {
            const int d=std::min(std::abs(2*x+1-a.w),std::abs(2*y+1-a.h));
            a.rgb[y*a.w+x]=d<a.w/8 ? 0xc22c32 : d<3*a.w/16 ? sea::bareCloth : 0x162952;
        }
        break;
    }
    }
    rgb.resize(width*height);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x)
        rgb[y*width+x]=finish(a,x,y,style);
}
} // namespace shipyard
