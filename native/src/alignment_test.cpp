#include "layer_alignment.hpp"
#include <cstdio>

namespace {
template<int Rows>
void rectangle(sea::Layer<Rows>& layer,int x,int y,int w,int h) {
    layer.image.solid(sea::clearDye);
    auto& pixels=layer.image.edit();
    for (int row=y;row<y+h;++row)
        std::fill_n(pixels.begin()+row*layer.image.width()+x,w,0x156785);
}
}

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    const auto near=[](float a,float b){return std::abs(a-b)<.001f;};
    LayerAlignment guides;
    LayerTransform edit;
    auto begin=[&](const auto& stack,bool jib=false) {
        edit.open(stack.selected());
        guides.begin(edit,stack,jib);
        edit.grab({},edit.point(0,0));
    };
    auto move=[&](float x,float y,bool shift=false,bool snap=true,LayerPoint tolerance={7,7}) {
        guides.drag(edit,{x,y},shift,snap,tolerance);
    };
    auto at=[&](float x,float y){return near(edit.box.x,x) && near(edit.box.y,y);};
    auto aligned=[&](int layer,float x,float y) {
        return guides.x && guides.y && guides.x->layer==layer && guides.y->layer==layer &&
               near(guides.x->at,x) && near(guides.y->at,y);
    };
    auto noGuides=[&]{return !guides.x && !guides.y;};

    sea::LayerStack<64> sail;
    rectangle(sail.selected(),232,242,40,24);
    begin(sail);
    move(252,254);
    check(edit.box==edit.initial && noGuides(),"Pressing near the cloth centre leaves the artwork in place");
    move(22,9,false,false);
    check(at(22,9) && noGuides(),"With snapping off a near miss stays clear of the hems");
    move(22,9);
    check(at(20,12) && aligned(-1,0,0),"The left and top hems meet the moving edges");
    move(489,496);
    check(at(492,500) && aligned(-1,512,512),"The right and bottom hems meet the moving edges");
    move(252.3f,259.7f);
    check(at(256,256) && aligned(-1,256,256),"Both axes snap to the sail centre");
    move(252.3f,259.7f,false,false);
    check(at(252,260) && noGuides(),"Bypassing a snap immediately restores the unsnapped movement");
    move(252.3f,259.7f,false,true,{3,7});
    check(at(252,256) && !guides.x && guides.y,"Snap distances are independent on the two axes");
    move(21,255,true);
    check(at(20,254) && guides.x && !guides.y,"Shift keeps the starting height even near a horizontal guide");
    move(253,498,true);
    check(at(252,500) && !guides.x && guides.y,"Shift keeps the starting X position on a vertical drag");
    for (int i=0;i<12;++i) {
        move(21.4f,9.6f);
        move(116.6f,321.4f);
    }
    check(at(117,321) && noGuides(),"Repeated snaps and fractional movements never accumulate rounding");
    move(252,254);
    check(edit.box==edit.initial && noGuides(),"Returning to the press point removes all snap corrections");

    rectangle(sail.selected(),104,156,80,60);
    if (!sail.add()) return 1;
    rectangle(sail.selected(),340,330,40,24);
    begin(sail);
    move(362,345);
    check(at(362,345) && noGuides(),"The moving layer cannot attract itself");
    move(142,189);
    check(at(144,186) && aligned(0,144,186),"Transparent margins do not affect another layer's centre");
    move(127,166);
    check(at(124,168) && aligned(0,104,156),"Left and top edges match a reference layer");
    move(162,202);
    check(at(164,204) && aligned(0,184,216),"Right and bottom edges match a reference layer");
    move(82,142);
    check(at(84,144) && aligned(0,104,156),"Right and bottom edges can also meet the opposite edges");
    move(206,230);
    check(at(204,228) && aligned(0,184,216),"Left and top edges can meet the opposite edges");

    auto& reference=sail.layers.front();
    reference.group=1;
    sail.groups[1].locked=true;
    begin(sail);
    move(142,189);
    check(aligned(0,144,186),"A locked group still provides reference points");
    sail.groups[1].visible=false;
    begin(sail);
    move(142,189);
    check(at(142,189) && noGuides(),"The group eye also hides its snap targets");
    reference.group=0;
    sail.groups[1]={};
    LayerRaster ink;
    ink.capture(reference.image);
    reference.place(ink,{144,186,80,60,LayerTransform::pi/2});
    begin(sail);
    move(131,155);
    check(at(134,158) && aligned(0,114,146),"Reference guides follow the rotated footprint");
    reference.visible=false;
    begin(sail);
    move(142,189);
    check(at(142,189) && noGuides(),"Hidden layers do not supply guides");
    reference.visible=true;
    reference.opacity=0;
    begin(sail);
    move(142,189);
    check(at(142,189) && noGuides(),"A fully transparent layer does not attract the moving artwork");
    reference.opacity=100;
    reference.place(ink,{144,-90,80,60,0});
    begin(sail);
    move(142,189);
    check(at(142,189) && noGuides(),"A retained layer entirely above the hem does not supply a vertical guide");
    reference.place(ink,{342,152,80,60,0});
    begin(sail,true);
    move(339,400);
    check(at(339,400) && noGuides(),"A layer entirely beyond the diagonal of the jib provides no guides");
    reference.placement.reset();
    reference.image.solid(sea::clearDye);
    begin(sail);
    move(142,189);
    check(at(142,189) && noGuides(),"Clearing a reference layer removes its guides");

    sail.selected().place(ink,{180,200,40,30,std::atan2(3.f,4.f)});
    begin(sail);
    move(27,21);
    check(at(25,24) && aligned(-1,0,0),"A moving rotated box snaps at its outermost corners");
    auto matchesCenter=[&](auto& stack,bool jib) {
        rectangle(stack.selected(),4,6,13,9);
        begin(stack,jib);
        auto expected=edit;
        expected.center(stack.current().width(),stack.current().height(),jib,false);
        move(expected.box.x+2,expected.box.y-2);
        return at(expected.box.x,expected.box.y) && guides.x && guides.y &&
               guides.x->layer==-1 && guides.y->layer==-1;
    };
    sea::Paint art;
    check(matchesCenter(art.sails[0],false),"Odd artwork snaps to the same texels as Center");
    check(matchesCenter(art.sails[sea::jibIndex],true),"Jib snapping uses the triangular cloth centre");
    auto& jib=art.sails[sea::jibIndex];
    rectangle(jib.selected(),100,270,40,20);
    begin(jib,true);
    move(300,334);
    check(at(302,332) && guides.diagonal && !edit.clipped(512,512,true),
          "The outer corner lands on the diagonal without crossing the hem");
    move(300,334,false,false);
    check(at(300,334) && !guides.diagonal,"Free movement also bypasses the jib diagonal");
    move(247,281,true);
    check(at(250,280) && guides.diagonal,"The diagonal honors a horizontal axis lock");
    move(455,55);
    check(at(455,55) && noGuides() && !guides.diagonal,
          "Artwork can move completely beyond the jib and return");
    art.flag.setStyle(sea::PaintStyle::Pixel);
    check(matchesCenter(art.flag,false),"Flag snapping matches Center at Pixel resolution");
    return failed ? 1 : 0;
}
