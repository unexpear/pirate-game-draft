#include "lofting.hpp"
#include "paint_tools.hpp"
#include "paint_projection.hpp"
#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failures=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",name);
        if (!ok) ++failures;
    };
    Paint art;
    auto& sail=art.sails[0];
    auto& flag=art.flag;
    check(!sail.move(-1) && !flag.remove() && !sail.mergeDown() &&
          art.sails[jibIndex].composite().pixels().front()==bareCloth,
          "One layer is always available, with a plain jib");
    sail.setStyle(PaintStyle::Pixel);
    sail.current().solid(0x0000ff);
    check(sail.add() && sail.current().width()==64 && sail.current().pixels()[0]==clearDye &&
          sail.composite().pixels()[0]==0x0000ff,"Clear additions preserve the design and its resolution");
    auto& top=sail.layers[1];
    top.name="Anchor";
    top.image.edit()[0]=0xff0000;
    top.opacity=50;
    check(sail.composite().pixels()[0]==0x800080 && sail.composite().pixels()[1]==0x0000ff,
          "Layer opacity blends over the visible art");
    top.visible=false;
    check(!sail.editable() && !sail.mergeDown() && sail.composite().pixels()[0]==0x0000ff,
          "Hidden layers do not affect the cloth or merge by accident");
    top.visible=true;
    top.opacity=100;
    const auto snapshot=art;
    paintStroke(sail.current(),Brush::Erase,0,0,0,0,0,0,false,false);
    check(sail.composite().pixels()[0]==0x0000ff && snapshot.sails[0].composite().pixels()[0]==0xff0000,
          "Erasing reveals the paint below and leaves undo history intact");
    sail=snapshot.sails[0];
    check(sail.move(-1) && sail.composite().pixels()[0]==0x0000ff && sail.move(1) &&
          sail.composite().pixels()[0]==0xff0000,"Stack order controls compositing");
    check(sail.add(true) && sail.layers.size()==3,"Duplicate creates another layer");
    sail.clear();
    sail.current().edit()[1]=0x7f00ff00;
    const auto visible=sail.composite();
    check(sail.mergeDown() && sail.composite()==visible && sail.current().pixels()[2]==clearDye,
          "Merge down preserves transparency above independent lower layers");
    sail.setStyle(PaintStyle::Ink);
    check(sail.current().pixels()[9]==0x7f00ff00 && sail.layers[0].image.width()==512,
          "Resolution changes keep all layers aligned");
    flag.add();
    flag.current().edit()[31]=0x804040ff;
    flag.layers[1].opacity=77;
    flag.layers[0].visible=false;
    flag.active=0;
    auto history=art;
    art.copyToAll(0,3);
    check(art.sails[1]==sail && art.sails[2]==sail && art.sails[jibIndex]==sail &&
          art.sails[3]==history.sails[3] && art.flag==history.flag,
          "Copy distributes the full stack to fitted sails only, including the jib");
    art.sails[1].current().edit()[0]=42;
    art.sails[1].layers[0].name="Sea";
    check(art.sails[1]!=sail && art.sails[2]==sail && sail==history.sails[0],
          "Changing a copy leaves the source and other copies alone");
    art.sails[jibIndex].layers[0].visible=false;
    art.sails[jibIndex].active=0;
    Paint restored;
    check(decodePaint(encodePaint(art),restored) && restored==art &&
          restored.sails[jibIndex].active==0 && restored.sails[1].active==1 && restored.flag.active==0,
          "Save retains names, order, visibility, opacity, active layer and transparent ink per cloth");
    art.copyToAll(jibIndex,2);
    check(art.sails[1]==art.sails[jibIndex] && art.flag==history.flag,"The jib can also be the source");
    for (int i=2;i<maxLayers;++i) flag.add();
    check(int(flag.layers.size())==maxLayers && !flag.add() && !flag.add(true),"Both add modes honor the layer limit");

    ShipConfig plan;
    threeMaster(plan);
    plan.paint.sails[0]=sail;
    check(placeMast(plan,0,12,.25,false)==2 && plan.paint.sails[2]==sail,
          "Sail art follows a mast past its neighbours");
    check(placeMast(plan,-1,5,.25,false)==0 && plan.paint.sails[3]==sail &&
          plan.paint.sails[0]==LayerStack<64>{},"New mast receives fresh canvas");
    plan.paint.removeSail(1,4);
    check(plan.paint.sails[2]==sail && plan.paint.sails[3]==LayerStack<64>{},
          "Removing an earlier mast shifts the artwork with the remaining rig");
    PaintProjection screen;
    screen.triangles.push_back({{0,0,1,0,0},{64,0,1,1,0},{0,64,1,0,1},0,false});
    screen.triangles.push_back({{0,0,2,0,0},{64,0,2,1,0},{0,64,2,0,1},2,false});
    check(screen.hit(10,10,false,8,0).surface==-1 && screen.hit(10,10,false,8,2).surface==2,
          "Painting cannot pass through another sail");
    return failures ? 1 : 0;
}
