// Lettering is rasterized onto the cloth at its working resolution.
// The painted name travels with the ship without a font dependency.
#pragma once

#include "paint_tools.hpp"

namespace shipyard {
namespace lettering {

// Seven rows per glyph, top first. The high bit of each five-bit row
// is the leftmost pixel. Lowercase input uses the matching capital.
using Glyph = std::array<uint8_t,7>;
constexpr Glyph glyph(char c) {
    if (c>='a' && c<='z') c=char(c-'a'+'A');
    switch (c) {
    case 'A': return {14,17,17,31,17,17,17};
    case 'B': return {30,17,17,30,17,17,30};
    case 'C': return {15,16,16,16,16,16,15};
    case 'D': return {28,18,17,17,17,18,28};
    case 'E': return {31,16,16,30,16,16,31};
    case 'F': return {31,16,16,30,16,16,16};
    case 'G': return {15,16,16,23,17,17,15};
    case 'H': return {17,17,17,31,17,17,17};
    case 'I': return {14,4,4,4,4,4,14};
    case 'J': return {7,2,2,2,2,18,12};
    case 'K': return {17,18,20,24,20,18,17};
    case 'L': return {16,16,16,16,16,16,31};
    case 'M': return {17,27,21,21,17,17,17};
    case 'N': return {17,17,25,21,19,17,17};
    case 'O': return {14,17,17,17,17,17,14};
    case 'P': return {30,17,17,30,16,16,16};
    case 'Q': return {14,17,17,17,21,18,13};
    case 'R': return {30,17,17,30,20,18,17};
    case 'S': return {15,16,16,14,1,1,30};
    case 'T': return {31,4,4,4,4,4,4};
    case 'U': return {17,17,17,17,17,17,14};
    case 'V': return {17,17,17,17,17,10,4};
    case 'W': return {17,17,17,21,21,21,10};
    case 'X': return {17,17,10,4,10,17,17};
    case 'Y': return {17,17,10,4,4,4,4};
    case 'Z': return {31,1,2,4,8,16,31};
    case '0': return {14,17,19,21,25,17,14};
    case '1': return {4,12,4,4,4,4,14};
    case '2': return {14,17,1,2,4,8,31};
    case '3': return {30,1,1,14,1,1,30};
    case '4': return {2,6,10,18,31,2,2};
    case '5': return {31,16,16,30,1,1,30};
    case '6': return {7,8,16,30,17,17,14};
    case '7': return {31,1,2,4,8,8,8};
    case '8': return {14,17,17,14,17,17,14};
    case '9': return {14,17,17,15,1,2,28};
    case '!': return {4,4,4,4,4,0,4};
    case '"': return {10,10,10,0,0,0,0};
    case '#': return {10,10,31,10,31,10,10};
    case '$': return {4,15,20,14,5,30,4};
    case '%': return {24,25,2,4,8,19,3};
    case '&': return {12,18,20,8,21,18,13};
    case '\'': return {4,4,8,0,0,0,0};
    case '(': return {2,4,8,8,8,4,2};
    case ')': return {8,4,2,2,2,4,8};
    case '*': return {0,4,21,14,21,4,0};
    case '+': return {0,4,4,31,4,4,0};
    case ',': return {0,0,0,0,0,4,8};
    case '-': return {0,0,0,31,0,0,0};
    case '.': return {0,0,0,0,0,6,6};
    case '/': return {1,1,2,4,8,16,16};
    case ':': return {0,6,6,0,6,6,0};
    case ';': return {0,6,6,0,6,4,8};
    case '<': return {1,2,4,8,4,2,1};
    case '=': return {0,0,31,0,31,0,0};
    case '>': return {16,8,4,2,4,8,16};
    case '?': return {14,17,1,2,4,0,4};
    case '@': return {14,17,23,21,23,16,14};
    case '[': return {14,8,8,8,8,8,14};
    case '\\': return {16,16,8,4,2,1,1};
    case ']': return {14,2,2,2,2,2,14};
    case '^': return {4,10,17,0,0,0,0};
    case '_': return {0,0,0,0,0,0,31};
    case '`': return {8,4,0,0,0,0,0};
    case '{': return {3,4,4,8,4,4,3};
    case '|': return {4,4,4,4,4,4,4};
    case '}': return {24,4,4,2,4,4,24};
    case '~': return {0,0,8,21,2,0,0};
    default: return {};
    }
}

// Original sign lettering. Coordinates are in pen units, with a 16-unit
// cap height. The same paths take a round nib or a contrasting broad nib.
enum class Face { Serif, Round, Italic };

constexpr char capital(char c) { return c>='a' && c<='z' ? char(c-'a'+'A') : c; }

inline int advance(char c) {
    switch (capital(c)) {
    case 'I': case '!': case '|': case ':': case ';': case '.': case ',':
    case '\'': case '`': case ' ': return 9;
    case '(': case ')': case '[': case ']': case '{': case '}': case '"': case '1': return 12;
    case 'M': case 'W': return 21;
    default: return 18;
    }
}

// A mask makes a curve one coat of ink, including joins and crossings.
// Rasterize just the swept bounds of each short segment.
struct Sign {
    int width, height;
    Face face;
    std::vector<float> mask;
    float origin=0;
    Sign(int w,int h,Face f) : width(w),height(h),face(f),mask(w*h) {}

    float thickness(float dx,float dy) const {
        const float length=std::hypot(dx,dy);
        const float contrast=length>0 ? std::abs(dy)/length : 1;
        return face==Face::Round ? 1.04f : .60f+.58f*contrast;
    }
    void sweep(float x,float y,float u,float v,float start,float end) {
        const float s=height/20.f;
        const float radius=std::max(start,end)*s;
        const float slant=face==Face::Italic ? .20f : 0;
        x=(x+origin+(8-y)*slant)*s; y=(y+1.7f)*s;
        u=(u+origin+(8-v)*slant)*s; v=(v+1.7f)*s;
        const float a=u-x,b=v-y,inv=1/std::max(.0001f,a*a+b*b);
        const int left=std::max(0,int(std::min(x,u)-radius-1));
        const int top=std::max(0,int(std::min(y,v)-radius-1));
        const int right=std::min(width,int(std::max(x,u)+radius+1));
        const int bottom=std::min(height,int(std::max(y,v)+radius+1));
        for (int j=top;j<bottom;++j) for (int i=left;i<right;++i) {
            const float px=i+.5f-x,py=j+.5f-y;
            const float t=std::clamp((px*a+py*b)*inv,0.f,1.f);
            const float rx=px-a*t,ry=py-b*t;
            auto& alpha=mask[j*width+i];
            const float r=(start+t*(end-start))*s;
            alpha=std::max(alpha,std::min(1.f,r+.5f-std::sqrt(rx*rx+ry*ry)));
        }
    }
    void line(float x,float y,float u,float v,float weight=1) {
        const float radius=weight*thickness(u-x,v-y);
        sweep(x,y,u,v,radius,radius);
    }
    void curve(float x,float y,float a,float b,float c,float d,float u,float v,float weight=1) {
        const int n=std::clamp(height/3,18,64);
        float px=x,py=y,previous=weight*thickness(a-x,b-y);
        for (int i=1;i<=n;++i) {
            const float t=float(i)/n,r=1-t;
            const float nx=r*r*r*x+3*r*r*t*a+3*r*t*t*c+t*t*t*u;
            const float ny=r*r*r*y+3*r*r*t*b+3*r*t*t*d+t*t*t*v;
            // Vary the pen continuously along the cubic tangent.
            const float dx=r*r*(a-x)+2*r*t*(c-a)+t*t*(u-c);
            const float dy=r*r*(b-y)+2*r*t*(d-b)+t*t*(v-d);
            const float current=weight*thickness(dx,dy);
            sweep(px,py,nx,ny,previous,current);
            px=nx; py=ny; previous=current;
        }
    }
    void oval(float x,float y,float w,float h,float weight=1) {
        const float cx=x+w*.5f,cy=y+h*.5f;
        const float a=.276f*w,b=.276f*h;
        curve(x,cy,x,cy-b,cx-a,y,cx,y,weight);
        curve(cx,y,cx+a,y,x+w,cy-b,x+w,cy,weight);
        curve(x+w,cy,x+w,cy+b,cx+a,y+h,cx,y+h,weight);
        curve(cx,y+h,cx-a,y+h,x,cy+b,x,cy,weight);
    }
    void foot(float x,float y) {
        if (face!=Face::Round) line(x-1.8f,y,x+1.8f,y,.8f);
    }
    void stem(float x) {
        const float inset=face==Face::Round ? 0 : .8f;
        line(x,inset,x,16-inset);
        foot(x,0); foot(x,16);
    }
    void dot(float x,float y) { line(x,y,x,y,1.27f); }
    void draw(char ch) {
        switch (capital(ch)) {
        case 'A':
            line(0,16,6,0,.80f); line(6,0,12,16); line(2,11,10,11);
            foot(0,16); foot(12,16); break;
        case 'B':
            stem(0); line(0,0,5,0); curve(5,0,13,0,13,7.6f,5,7.6f); line(5,7.6f,0,7.6f);
            curve(5,7.6f,14,7.6f,14,16,5,16); line(5,16,0,16); break;
        case 'C': case 'G':
            curve(11,2,7,-2,0,0,0,8); curve(0,8,0,16,7,18,11,14);
            if (capital(ch)=='G') { line(11,14,11,9); line(7,9,12,9); }
            break;
        case 'D':
            stem(0); line(0,0,4,0); curve(4,0,14,0,14,16,4,16); line(4,16,0,16); break;
        case 'E': case 'F':
            stem(0); line(0,0,11,0); line(0,8,8,8);
            if (capital(ch)=='E') line(0,16,11,16);
            if (face!=Face::Round) {
                line(11,0,11.5f,2,.65f);
                line(8,6.5f,8,9.5f,.60f);
                if (capital(ch)=='E') line(11,16,11.5f,14,.65f);
            }
            break;
        case 'H': stem(0); stem(11); line(0,8,11,8); break;
        case 'I': stem(1.5f); break;
        case 'J': line(10,0,10,11); curve(10,11,10,18,0,17,0,12); foot(10,0); break;
        case 'K': stem(0); line(0,9,11,0,.8f); line(5,5,11,16); foot(11,0); foot(11,16); break;
        case 'L': stem(0); line(0,16,11,16); if (face!=Face::Round) line(11,16,12,13,.6f); break;
        case 'M': stem(0); stem(15); line(0,0,7.5f,14); line(7.5f,14,15,0,.78f); break;
        case 'N': line(0,16,0,0,.75f); line(0,0,11,16); line(11,16,11,0,.75f);
                  foot(0,16); foot(11,0); break;
        case 'O': case 'Q': case '0':
            oval(0,0,12,16);
            if (capital(ch)=='Q') curve(6,12,8,12,10,17,13,17,.85f);
            if (ch=='0') line(2,14,10,2,.62f);
            break;
        case 'P': case 'R':
            stem(0); line(0,0,5,0); curve(5,0,13,0,13,8.5f,5,8.5f); line(5,8.5f,0,8.5f);
            if (capital(ch)=='R') curve(5,8.5f,9,9,8,16,13,16);
            break;
        case 'S':
            curve(11,2,8,-1.5f,1,-.5f,1,4); curve(1,4,1,9,11,7,11,12,1.2f);
            curve(11,12,11,16.5f,4,18,0,14); break;
        case 'T':
            line(0,0,12,0); stem(6);
            if (face!=Face::Round) { line(0,0,-.5f,2,.65f); line(12,0,12.5f,2,.65f); }
            break;
        case 'U': line(0,0,0,10); curve(0,10,0,18,11,18,11,10); line(11,10,11,0,.8f);
                  foot(0,0); foot(11,0); break;
        case 'V': line(0,0,6,16); line(6,16,12,0,.8f); foot(0,0); foot(12,0); break;
        case 'W': line(0,0,4,16); line(4,16,7.5f,3,.8f); line(7.5f,3,11,16);
                  line(11,16,15,0,.8f); foot(0,0); foot(15,0); break;
        case 'X': line(0,0,11,16); line(0,16,11,0,.82f);
                  foot(0,0); foot(11,0); foot(0,16); foot(11,16); break;
        case 'Y': line(0,0,6,9); line(6,9,12,0,.8f); line(6,9,6,16);
                  foot(0,0); foot(12,0); foot(6,16); break;
        case 'Z': line(0,0,11,0); line(11,0,0,16); line(0,16,11,16); break;
        case '1': line(0,3,4,0); line(4,0,4,16); line(0,16,7,16); break;
        case '2': curve(1,4,2,-2,11,-1,11,4); curve(11,4,11,8,4,11,1,16); line(1,16,12,16); break;
        case '3': curve(1,2,9,-4,16,7,5,7.5f); curve(5,7.5f,16,7,11,20,0,14); break;
        case '4': line(9,16,9,0); line(9,0,0,11,.8f); line(0,11,12,11); foot(9,16); break;
        case '5': line(11,0,2,0); line(2,0,1,7); curve(1,7,13,2,15,21,0,15); break;
        case '6': curve(10,0,5,0,1,4,1,11); oval(1,6,10,10); break;
        case '7': line(0,0,11,0); curve(11,0,6,6,4,10,4,16); break;
        case '8': oval(1,0,10,7.5f); oval(.5f,7.5f,11,8.5f); break;
        case '9': oval(1,0,10,10); curve(11,5,11,12,7,16,2,16); break;
        case '!': line(1,0,1,10); dot(1,15); break;
        case '"': line(0,0,0,4); line(5,0,5,4); break;
        case '#': line(5,0,2,16); line(10,0,7,16); line(0,5,12,5); line(0,11,12,11); break;
        case '$': draw('S'); line(6,0,6,16,.55f); break;
        case '%': oval(0,0,5,6,.7f); oval(7,10,5,6,.7f); line(0,16,12,0,.75f); break;
        case '&': curve(12,16,-8,0,12,-4,8,4); curve(8,4,7,8,-2,8,1,14);
                  curve(1,14,3,18,10,16,12,8); break;
        case '\'': line(2,0,1,4); break;
        case '(': curve(5,0,-1,4,-1,12,5,16); break;
        case ')': curve(0,0,6,4,6,12,0,16); break;
        case '*': line(6,2,6,14); line(0,5,12,11); line(0,11,12,5); break;
        case '+': line(6,2,6,14); line(0,8,12,8); break;
        case ',': dot(2,14); line(2,14,0,17,.65f); break;
        case '-': line(0,8,12,8); break;
        case '.': dot(1,15); break;
        case '/': line(0,16,12,0,.8f); break;
        case ':': dot(1,4); dot(1,13); break;
        case ';': dot(1,4); draw(','); break;
        case '<': line(11,1,0,8); line(0,8,11,15); break;
        case '=': line(0,5,12,5); line(0,11,12,11); break;
        case '>': line(0,1,11,8); line(11,8,0,15); break;
        case '?': curve(0,4,0,-2,11,-1,11,4); curve(11,4,11,8,6,7,6,10); dot(6,15); break;
        case '@': oval(3,5,6,6,.65f); line(9,5,9,11,.65f); curve(9,11,16,12,13,0,6,0,.7f);
                  curve(6,0,-4,0,-2,19,11,15,.7f); break;
        case '[': case ']': {
            const int x=ch=='[' ? 0 : 5;
            line(x,0,x,16); line(0,0,5,0); line(0,16,5,16); break;
        }
        case '\\': line(0,0,12,16,.8f); break;
        case '^': line(0,9,6,1); line(6,1,12,9); break;
        case '_': line(0,16,12,16); break;
        case '`': line(0,0,3,3); break;
        case '{': case '}': {
            const int s=ch=='{' ? 1 : -1;
            curve(3+3*s,0,3-3*s,0,3+3*s,8,3-3*s,8);
            curve(3-3*s,8,3+3*s,8,3-3*s,16,3+3*s,16); break;
        }
        case '|': line(1,0,1,16); break;
        case '~': curve(0,8,4,1,8,15,12,8); break;
        }
    }
};

} // namespace lettering

struct Lettering {
    char text[11]="AHOY";
    int scale=2;
    lettering::Face face=lettering::Face::Serif;
    int height=104;

    bool operator==(const Lettering&) const=default;
    void panel(sea::PaintStyle style);
    bool blank() const { return std::string_view(text).find_first_not_of(' ')==std::string_view::npos; }
    int width() const { return std::max(0,int(std::string_view(text).size())*6-1); }
    int maxScale() const { return std::min(5,sea::paintColumns/std::max(1,width())); }
    int units() const {
        int sum=2;
        for (char c : std::string_view(text)) sum+=lettering::advance(c);
        return sum;
    }
    int maxHeight() const {
        constexpr int factor=sea::paintScale(sea::PaintStyle::Ink);
        return std::min(36*factor,sea::paintColumns*factor*20/units());
    }

    // Anchor on the clicked pixel and keep the entire word on the fabric.
    // Draw the ink only, leaving counters and inter-letter spacing clear.
    template<int Rows>
    void stamp(sea::Painting<Rows>& cloth,int x,int y,uint32_t rgb) const {
        static_assert(Rows>=35);
        const int w=cloth.width(),h=cloth.height();
        if (blank() || x<0 || y<0 || x>=w || y>=h) return;
        if (!cloth.painted()) cloth=picture(cloth);
        auto& pixels=cloth.edit();
        if (cloth.style!=sea::PaintStyle::Pixel) {
            const int rows=std::clamp(height,16,std::min(h,maxHeight()));
            const int span=(units()*rows+19)/20;
            const int left=std::clamp(x-span/2,0,w-span);
            const int top=std::clamp(y-rows/2,0,h-rows);
            lettering::Sign sign(span,rows,face);
            sign.origin=4;
            for (char c : std::string_view(text)) {
                sign.draw(c);
                sign.origin+=lettering::advance(c);
            }
            for (int j=0;j<rows;++j) for (int i=0;i<span;++i) {
                const float alpha=sign.mask[j*span+i];
                if (alpha>0) {
                    auto& dst=pixels[(top+j)*w+left+i];
                    dst=overDye(dst,rgb,alpha);
                }
            }
            return;
        }
        const int size=std::clamp(scale,1,maxScale());
        const int span=width()*size, rows=7*size;
        int left=std::clamp(x-span/2,0,w-span);
        const int top=std::clamp(y-rows/2,0,h-rows);
        for (char c : std::string_view(text)) {
            const auto glyph=lettering::glyph(c);
            for (int row=0; row<7; ++row) for (int col=0; col<5; ++col) {
                if ((glyph[row] & (16>>col))==0) continue;
                for (int dy=0;dy<size;++dy) {
                    const int start=(top+row*size+dy)*w+left+col*size;
                    std::fill_n(pixels.begin()+start,size,rgb);
                }
            }
            left+=6*size;
        }
    }
};

} // namespace shipyard
