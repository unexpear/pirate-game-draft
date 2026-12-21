#include "layer_overhang.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };

    // Integrate the emitted triangles in original artwork coordinates. The
    // area must equal the fraction outside the hem with no double blending.
    auto preview=[&](LayerBox box,int width,int height,bool jib,double fraction) {
        LayerTransform edit;
        edit.box=box;
        double area=0;
        bool valid=true;
        layerOverhang(edit,width,height,jib,[&](const overhang::Polygon& tile) {
            for (int i=0;i<tile.size;++i) {
                const auto p=tile.points[i];
                const auto q=edit.point(2*p.s-1,2*p.t-1);
                valid &= p.s>=0 && p.s<=1 && p.t>=0 && p.t<=1 &&
                         std::abs(p.u*width-q.x)<.002f && std::abs(p.v*height-q.y)<.002f;
            }
            for (int i=2;i<tile.size;++i) {
                const auto a=tile.points[0],b=tile.points[i-1],c=tile.points[i];
                const float u=(a.u+b.u+c.u)/3,v=(a.v+b.v+c.v)/3;
                valid &= u<=0 || u>=1 || v<=0 || v>=1 || (jib && u>=v);
                area+=.5*std::abs((b.s-a.s)*(c.t-a.t)-(c.s-a.s)*(b.t-a.t));
            }
        });
        return valid && std::abs(area-fraction)<1e-5;
    };
    check(preview({256,256,512,512},512,512,false,0),"A layer touching the hems stays unchanged");
    check(preview({0,0,32,32},64,64,false,.75),"Pixel artwork at a corner fades once");
    check(preview({256,144,1024,576},512,288,false,.75),"A flag can overflow on all four sides");
    check(preview({200,288,171,99,.47f},512,288,false,.5),"A rotated flag layer straddles the foot");
    check(preview({-100,17,50,30,-1.1f},64,36,false,1),"A wholly off-flag layer retains the entire source");
    check(preview({256,256,512,512},512,512,true,.5),"Jib clips along the diagonal");
    check(preview({28,28,38,8,1.15f},64,64,true,.5),"Rotating on the jib diagonal preserves registration");
    check(preview({256,256,1024,1024},512,512,true,.875),"Oversized jib combines the diagonal and the outer edges");

    LayerTransform edit;
    edit.box={256,288,512,64};
    std::array<bool,flagStrips+1> knots{};
    layerOverhang(edit,512,288,false,[&](const overhang::Polygon& tile) {
        for (int i=0;i<tile.size;++i) {
            const auto p=tile.points[i];
            for (int j=0;j<=flagStrips;++j)
                if (p.v==1 && p.u==float(j)/flagStrips) knots[j]=true;
        }
    });
    check(std::all_of(knots.begin(),knots.end(),[](bool v){return v;}),
          "Preview follows every fold along the flag hem");
    return failed ? 1 : 0;
}
