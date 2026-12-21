#include "layer_transform.hpp"
#include "layer_clipboard.hpp"
#include "paint_projection.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    const auto near=[](float a,float b) {return std::abs(a-b)<.001f;};
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    sea::Paint art;
    auto& source=art.sails[1];
    source.add();
    auto& pixels=source.current().edit();
    for (int y=180;y<280;++y) for (int x=140;x<340;++x) pixels[y*512+x]=0xee5544;
    LayerClipboard clipboard;
    clipboard.copy(source);
    const auto original=art;
    auto& flag=art.flag;
    LayerBox placement;
    if (!clipboard.paste(flag,false,placement)) return 1;
    LayerTransform edit;
    edit.begin(clipboard.raster,placement);
    check(edit.active() && edit.contains({256,144}) && !edit.contains({0,0}),
          "Pasted artwork has a selectable box in flag texels");
    edit.grab({},edit.point(0,0));
    edit.drag({261,146},true,2048);
    check(edit.box.x==261 && edit.box.y==144,"Shift moves along one axis");
    edit.drag({302,108},false,2048);
    check(edit.box.x==302 && edit.box.y==108,"Dragging only uses the displacement since the initial press");
    edit.grab({0,0,true},edit.point(0,-1));
    edit.drag({401,110},true,2048);
    check(near(edit.box.angle,edit.pi/2) && edit.contains({302,199}) && !edit.contains({393,108}),
          "The rotation grip snaps around the artwork centre and turns the hit area");
    auto anchor=edit.point(-1,-1);
    edit.grab({1,1},edit.point(1,1));
    edit.drag(edit.press+LayerPoint{-20,40},false,2048);
    auto fixed=edit.point(-1,-1);
    check(near(edit.box.w,240) && near(edit.box.h,120) && near(fixed.x,anchor.x) && near(fixed.y,anchor.y),
          "A rotated corner keeps its opposite fixed and scales proportionally");
    edit.grab({-1,0},edit.point(-1,0));
    edit.drag(edit.press+LayerPoint{-14,30},false,2048);
    check(near(edit.box.w,210) && near(edit.box.h,120),"A side grip stretches only one local dimension");
    edit.grab({1,1},edit.point(1,1));
    edit.drag(edit.press+LayerPoint{30,0},true,2048);
    check(near(edit.box.w,210) && near(edit.box.h,90),"Shift temporarily unlocks a corner");
    edit.turn(.32f);
    edit.center(512,512,true,true);
    check(!edit.clipped(512,512,true),"Fit places the rotated artwork inside the triangular jib");
    edit.center(512,288,false,true);
    check(!edit.clipped(512,288,false) && near(edit.box.x,256) && near(edit.box.y,144),
          "Fit on the flag accounts for rotation and different aspect ratio");
    edit.box.x=-15;
    check(edit.clipped(512,288,false),"A layer extending past a hem gives a warning");
    edit.source.render(flag.current(),edit.box);
    edit.source.render(flag.current(),edit.initial);
    check(flag.current().pixels()[144*512+255]==0xee5544 && art.sails==original.sails &&
          flag.layers.front()==original.flag.layers.front(),"Reset recovers paint outside the cloth without touching other layers");

    PaintProjection surface;
    surface.triangles.push_back({{50,30,1,0,0},{460,55,.7f,1,0},{25,256,.65f,0,1},0,true});
    auto point=surface.project(.25f,.4f,true,0);
    if (!point) return 1;
    auto start=surface.unproject(point->x,point->y,true,0);
    auto end=surface.unproject(point->x+30,point->y-10,true,0);
    if (!start || !end) return 1;
    edit.box=edit.initial;
    edit.grab({},{start->u*512,start->v*288});
    edit.drag({end->u*512,end->v*288},false,2048);
    const auto held=surface.project(start->u+(edit.box.x-edit.initial.x)/512,
                                    start->v+(edit.box.y-edit.initial.y)/288,true,0);
    check(held && std::abs(held->x-point->x-30)<1 && std::abs(held->y-point->y+10)<1,
          "A point grabbed on oblique flag cloth tracks the pointer to the nearest texel");
    return failed ? 1 : 0;
}
