// Exercise the same plan edits, blueprint file contents and construction
// sequence as the workbench, without requiring SDL or a graphics device.
#include "lofting.hpp"
#include "paint_tools.hpp"
#include "layer_raster.hpp"

#include <bit>
#include <cstdio>
#include <limits>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL", name);
        if (!ok) ++failed;
    };
    auto near = [](double a,double b) {return std::abs(a-b)<1e-8;};
    ShipConfig plan;
    auto measure = [&] {return bakeHullProfile(makeShipFromConfig(plan));};
    moveRib(plan,0,1,0.25);
    shapeRib(plan,8,2,0.25);
    check(insertRib(plan,1.7,0.25)<0 && plan.ribs.empty(), "Posts stay fixed and a bad click leaves the starter intact");
    plan.ribs = ribLayout(plan);
    const int rib = insertRib(plan,5.19,0.25);
    if (rib!=4 || plan.ribs.size()!=10) return 1;
    auto original = plan.ribs;
    shapeRib(plan,rib,-1.14,0.25);
    shapeBilge(plan,rib,0.64,0.1);
    const double u = plan.ribs[rib].u;
    check(near(u*12,5.25) && near(halfBeamAt(plan,u),1.25) &&
          near(0.06+bilgeAt(plan,u)*(1.25-0.06),0.60) && plan.ribs[rib-1]==original[rib-1],
          "One paired frame snaps in length, half-breadth and bilge independently");
    shapeRib(plan,rib,0.25,0);
    auto weak = measure();
    check(weak.sharpBend && weak.weakBay==rib && reinforce(plan,weak,0.25)==rib &&
          measure().frameStrain<weak.frameStrain &&
          near(plan.ribs[rib].breadth,original[rib].breadth), "Fairing a marked bend restores its neighbours' curve");
    moveRib(plan,rib,11,0.25);
    check(near((plan.ribs[rib+1].u-plan.ribs[rib].u)*12,0.35) && validRibs(plan) &&
          near(shortestKeel(plan),12),"Dragging cannot pass another frame or leave too little room to resize");
    spaceRibs(plan);
    check(near(plan.ribs[rib].u,4.0/9) && validRibs(plan),"Respacing leaves even bays between posts");
    plan.ribs.erase(plan.ribs.begin()+rib);
    weak=measure();
    check(!weak.sharpBend && reinforce(plan,weak,0.25)==rib && measure().frameStrain<weak.frameStrain &&
          near(plan.ribs[rib].u*12,5.25),"The gap helper adds one frame on the grid in the weakest bay");

    plan = {};
    check(placeMast(plan,-1,3,0.25,false)<0 && placeMast(plan,-1,5.6,0.25,false)<0 &&
          plan.masts.empty(),"An obstructed step leaves the starting rig untouched");
    check(placeMast(plan,-1,7.61,0,true)==1 && near(plan.masts[1].u*12,7.5),"Step on a nearby frame even with free pitch");
    if (plan.masts.size()!=2) return 1;
    const auto spar = plan.masts[0];
    check(placeMast(plan,0,9.09,0.25,false)==1 && near(plan.masts[1].u,0.75) &&
          plan.masts[1].width==spar.width && plan.masts[1].height==spar.height,
          "Carrying a mast across another keeps its yard and height");
    const double pull=measure().helmBias;
    check(balanceRig(plan,0.25) && validMasts(plan) && std::abs(measure().helmBias)<std::abs(pull) &&
          near((plan.masts[1].u-plan.masts[0].u)*12,1.5) && plan.masts[1].height==spar.height,
          "Balancing reduces helm pull without changing spacing or spar size");
    plan.length=shortestKeel(plan);
    check(validMasts(plan),"A shorter keel still leaves room at the wheel and between spars");

    plan = {};
    plan.width=9;
    check(placeMast(plan,-1,8.25,0.25,false)==1 && validMasts(plan),"The widest starter can accept custom masts");
    plan.length=24;
    plan.ribs=ribLayout(plan);
    for (double x : {0.75,2.25,3.75}) insertRib(plan,x,0.25);
    placeMast(plan,-1,8,0.25,false);
    placeMast(plan,-1,18,0.25,false);
    auto full = makeShipFromConfig(plan);
    check(plan.ribs.size()==20 && plan.masts.size()==4 && validateShip(full).valid &&
          insertRib(plan,5.25,0.25)<0 && placeMast(plan,-1,14,0.25,false)<0,
          "Maximum custom layout fits the piece budget and stops at both editor limits");

    BuildTradition method=BuildTradition::English;
    ShipConfig loaded;
    loaded.cargoMass=350;
    loaded.name="Heron";
    const auto text=blueprint(plan,BuildTradition::Viking);
    check(text.size()<4096 && readBlueprint(text,loaded,method) && loaded.name=="Heron" && loaded.cargoMass==350 &&
          blueprint(loaded,method)==text, "The complete plan round trips without replacing cargo or ship name");
    const auto save=loaded;
    ShipConfig sample;
    threeMaster(sample);
    auto example=makeShipFromConfig(sample);
    auto profile=bakeHullProfile(example);
    check(validateShip(example).valid && example.masts.size()==3 && profile.frameStrain<=0.10 &&
          std::abs(profile.helmBias)<=0.08 && profile.gm>=0.1 && profile.driveEfficiency>=0.95,
          "The three-mast example launches balanced without overstressing the plank seams");
    auto bad=plan;
    bad.ribs[1].u=bad.ribs[2].u;
    auto clash=plan;
    clash.masts[0].u=0.25;
    check(!readBlueprint(text+" junk",loaded,method) && !readBlueprint(text.substr(0,text.size()-5),loaded,method) &&
          !readBlueprint(blueprint(bad,BuildTradition::Roman),loaded,method) &&
          !readBlueprint(blueprint(clash,BuildTradition::Roman),loaded,method) &&
          loaded==save && method==BuildTradition::Viking, "Bad files leave the active design and method intact");
    check(readBlueprint("ST1 12 4 2.8 oak 2 0 0.72 1 0.65",loaded,method) && loaded.ribs.empty() &&
          loaded.masts.empty() && loaded.bilge==0.67 &&
          readBlueprint("ST2 12 4 2.8 oak 2 1 0.72 1 0.65 0.5",loaded,method) && loaded.bilge==0.5,
          "Earlier starter plans are still editable");

    ShipConfig current;
    auto ship=makeShipFromConfig(current);
    Refit refit;
    Construction build;
    refit.begin(current,ship);
    refit.shape=save;
    refit.reshape(current,ship,build.placed);
    build.start(refit.hull,BuildTradition::English);
    while (!build.complete() && build.piece(refit.hull,build.placed).type!="mast") build.finishStep(refit.hull);
    if (build.choices(refit.hull)!=4) return 1;
    int start=build.placed;
    check(build.fit(refit.hull,start+3) && build.assembled(refit.hull).pieces.back().id=="mast_004" &&
          build.choices(refit.hull)==3, "Any of four mast steps can be fitted first");
    build.undo();
    check(build.placed==start && build.choices(refit.hull)==4 && ship.masts.empty(),"Undo reopens all mast steps and keeps the active ship");
    build.finish();
    HullProfile handling;
    check(refit.launch(current,ship,handling) && current.masts==save.masts && current.ribs==save.ribs &&
          current.cargoMass==0 && ship.systems.cargo_mass==350 &&
          near(handling.sailArea,bakeHullProfile(full).sailArea),"Launch transfers the fitted design and loaded handling profile");
    auto restored=configFromShip(deserialize(serialize(ship)));
    check(restored.masts==save.masts && restored.ribs==save.ribs,"Ship serialization preserves frame and rig stations");
    check(readBlueprint("ST3 12 4 2.8 oak 2 2 0.72 1 0.61 0.67 0 0",loaded,method) &&
          loaded.paint==Paint{} && loaded.bends.empty(),"Legacy ST3 plans use the original cloth and fair shell");
    auto painted=save;
    painted.paint.sails[0].current()=stencil<64>(Pattern::Skull,PaintStyle::Pixel);
    painted.paint.flag.current()=stencil<36>(Pattern::Sunset,PaintStyle::Pixel);
    for (int bay=0;bay<19;++bay) for (int row=0;row<strakeCount;++row)
        setPlankBend(painted,{bay,row,-1,0.015,0.002},true);
    const auto pixelPlan=blueprint(painted,BuildTradition::Roman);
    check(pixelPlan.size()<65536 && readBlueprint(pixelPlan,loaded,method) && blueprint(loaded,method)==pixelPlan &&
          loaded.bends.size()==152 && loaded.paint==painted.paint,"A maximum-size Pixel plan keeps both drawings and all custom boards");
    // Build old RGB fields independently of the new encoder to exercise
    // migration from actual ST4 and ST5 layouts.
    auto oldRgb=[](const auto& cloth) {
        constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        std::string field;
        for (auto c:cloth.pixels())
            for (int bit:{18,12,6,0}) field+=alphabet[(c>>bit)&63];
        return field;
    };
    const auto oldHull=pixelPlan.substr(3,pixelPlan.rfind(' ')-2);
    const auto legacy="ST4"+oldHull+oldRgb(painted.paint.sails[0].current())+"."+oldRgb(painted.paint.flag.current());
    check(readBlueprint(legacy,loaded,method) && loaded.bends==painted.bends &&
          loaded.paint.sails[0].current().style==PaintStyle::Pixel && loaded.paint.flag.current().style==PaintStyle::Pixel &&
          loaded.paint.sails[0].current().pixels()==painted.paint.sails[0].current().pixels() && loaded.paint.flag.current().pixels()==painted.paint.flag.current().pixels(),
          "ST4 plans recover the original sail and flag at Pixel resolution");
    changeStyle(loaded.paint.sails[0].current(),PaintStyle::Ink);
    check(loaded.paint.sails[0].current()==stencil<64>(Pattern::Skull,PaintStyle::Ink),
          "Switching a recognised ST4 skull to Ink restores its smooth curves");
    const auto upgraded=blueprint(loaded,method);
    ShipConfig mixed;
    check(readBlueprint(upgraded,mixed,method) && mixed.paint==loaded.paint &&
          mixed.paint.sails[0].current().width()==512 && mixed.paint.flag.current().width()==64,
          "An upgraded ST7 plan keeps an Ink sail and Pixel flag at independent resolutions");
    // Four I digits encode 0x208208. This also checks a legacy first pixel
    // beginning with the Ink style letter, without a metadata prefix.
    const auto custom=std::string("ST4 12 4 2.8 oak 2 2 0.72 1 0.61 0.67 0 0 0 ")+std::string(64*64*4,'I')+".-";
    check(readBlueprint(custom,loaded,method) && loaded.paint.sails[0].current().style==PaintStyle::Pixel &&
          loaded.paint.sails[0].current().painted() && loaded.paint.sails[0].current().pixels().front()==0x208208 &&
          !loaded.paint.flag.current().painted() && loaded.paint.flag.current().style==PaintStyle::Pixel,
          "Legacy custom sail data remains unambiguous even when starting with a medium letter");
    painted.paint.sails[0].current()=stencil<64>(Pattern::Kraken,PaintStyle::Bristle);
    painted.paint.flag.current()=stencil<36>(Pattern::Sunset,PaintStyle::Wash);
    painted.paint.flag.current().edit().back()=0x7dfd23;
    const auto st5="ST5"+oldHull+"B5:"+oldRgb(painted.paint.sails[0].current())+".W0:"+oldRgb(painted.paint.flag.current());
    check(readBlueprint(st5,loaded,method) && loaded.paint.flag==painted.paint.flag &&
          loaded.paint.sails[jibIndex]==Paint{}.sails[jibIndex] &&
          std::all_of(loaded.paint.sails.begin(),loaded.paint.sails.begin()+jibIndex,
              [&](const auto& stack){return stack==painted.paint.sails[0];}),
          "ST5 maps a Bristle stencil to four square sails, preserves the Wash flag and leaves the jib plain");
    check(loaded.paint.sails[0].selected().editorId!=loaded.paint.sails[1].selected().editorId,
          "Sails migrated from shared artwork have independent editor identities");
    loaded.paint.sails[2].current().edit().front()=0xa3c9ef;
    check(loaded.paint.sails[2]!=loaded.paint.sails[0] && loaded.paint.sails[0]==painted.paint.sails[0],
          "Editing one migrated sail leaves the other three unchanged");
    auto& sails=painted.paint.sails;
    sails[1].current().style=PaintStyle::Pixel;
    sails[1].current().solid(0xffffff);
    auto& stack=sails[2];
    stack.layers.resize(maxLayers);
    stack.active=maxLayers-1;
    for (int i=0;i<maxLayers;++i) {
        auto& layer=stack.layers[i];
        layer.name=i==0 ? "" : "Rope & sail #"+std::to_string(i);
        layer.visible=i%2!=0;
        layer.opacity=i*9;
        layer.image.solid(clearDye);
        layer.image.edit().back()=0x80000000u+i;
    }
    sails[jibIndex].current().solid(0xffffffff);
    sails[jibIndex].layers[0].name=std::string(24,'~');
    painted.paint.flag.layers.emplace_back();
    painted.paint.flag.layers[1].image.style=PaintStyle::Wash;
    painted.paint.flag.layers[1].image.solid(clearDye);
    painted.paint.flag.layers[1].image.edit()[8]=0x7eddaabb;
    const auto data=blueprint(painted,BuildTradition::Roman);
    check(data.starts_with("ST7 ") && data.size()<maxPlanSize && readBlueprint(data+"\r\n",loaded,method) &&
          blueprint(loaded,method)==data && loaded.bends.size()==152 && loaded.paint==painted.paint &&
          loaded.paint.sails[2].active==maxLayers-1,
          "ST7 round trips independent sails, the jib, multiple flag layers and all 152 plank bends");
    auto st6=data;
    st6[2]='6';
    check(!readBlueprint(st6,loaded,method),"A plan with a mismatched paint version is rejected");
    st6[st6.rfind(' ')+1]='6';
    check(readBlueprint(st6,loaded,method) && loaded.paint==painted.paint && blueprint(loaded,method)==data,
          "ST6 layered artwork loads unmodified and saves as ST7");
    Paint runs;
    runs.sails[0].current().solid(0xffffffff);
    const auto compact=encodePaint(runs);
    Paint restoredPaint;
    check(compact.size()<256 && decodePaint(compact,restoredPaint) && restoredPaint==runs,
          "A full 512 by 512 layer of identical 32-bit pixels fits a single run");
    const auto run=compact.find('.');
    if (run==std::string::npos) return 1;
    auto corrupt=[&](size_t offset,std::string_view value) {
        auto bad=compact;
        bad.replace(offset,value.size(),value);
        return !decodePaint(bad,restoredPaint) && restoredPaint==runs;
    };
    check(corrupt(run+1,"AAA") && corrupt(run+1,"}}}") && corrupt(run+4,"}}}}}") &&
          corrupt(3,"A") && corrupt(3,"N") && corrupt(4,"B") && corrupt(6,"C") &&
          corrupt(7,"CC") && corrupt(9,"Z") && corrupt(10,"AA"),
          "Corrupt lengths, colors, layer counts, indices, visibility, opacity and names leave old paint intact");
    runs.sails[0].layers.emplace_back();
    runs.sails[0].layers.back().image.style=PaintStyle::Pixel;
    check(encodePaint(runs).empty(),"Mixed resolutions in a single stack cannot be saved");
    const auto fullLoad=loaded;
    check(!readBlueprint(data.substr(0,data.size()-1),loaded,method) && loaded==fullLoad,
          "A truncated flag leaves the prior plan intact");
    auto invalid=data;
    invalid[invalid.rfind(' ')+3]='?';
    check(!readBlueprint(invalid,loaded,method) && loaded==fullLoad,
          "Unknown paint media cannot replace a valid plan");
    changeStyle(loaded.paint.sails[0].current(),PaintStyle::Ink);
    changeStyle(loaded.paint.flag.current(),PaintStyle::Ink);
    check(loaded.paint.sails[0].current()==stencil<64>(Pattern::Kraken,PaintStyle::Ink) &&
          loaded.paint.flag.current().pixels()==painted.paint.flag.current().pixels(),
          "After loading, only the untouched stencil is recut when both media change");
    const auto retained=configFromShip(deserialize(serialize(makeShipFromConfig(painted))));
    check(retained.paint==painted.paint && retained.bends==painted.bends,
          "Ship serialization preserves the bent boards, sail and flag");

    // A small Pixel flag moved completely beyond the edge of an Ink sail
    // still has a colored source, even if the preview is entirely clear.
    Painting<36> mark;
    mark.style=PaintStyle::Pixel;
    mark.solid(clearDye);
    mark.edit().front()=0x963420;
    mark.edit().back()=0x8020bfa2;
    LayerRaster source;
    source.capture(mark);
    ShipConfig beyond;
    const LayerBox off{-371.25f,-117.125f,48.5f,21.75f,-.7f};
    beyond.paint.sails[0].selected().place(source,off);
    const auto hidden=blueprint(beyond,BuildTradition::Roman);
    ShipConfig back;
    check(readBlueprint(hidden,back,method) && back.paint==beyond.paint &&
          back.paint.sails[0].selected().placement && blueprint(back,method)==hidden,
          "A fully off-cloth layer keeps its original resolution, flag aspect and precise transform");
    const auto saved=back.paint.sails[0].selected().placement;
    if (!saved) return 1;
    Painting<36> revealed;
    revealed.style=PaintStyle::Pixel;
    saved->source.render(revealed,saved->source.bounds);
    check(revealed==mark,"Moving a saved layer back recovers every original texel");
    auto downgrade=hidden;
    downgrade[2]=downgrade[downgrade.rfind(' ')+1]='6';
    check(!readBlueprint(downgrade,back,method) && back.paint==beyond.paint,
          "ST6 rejects retained placements without replacing the existing plan");

    // Extend a mark across the origin in its reference frame. Keep only
    // the tight 7 x 2 source, including colors no longer on the cloth.
    source.bounds={-2.5f,1.25f,7,2,0};
    auto extended=std::make_shared<std::vector<uint32_t>>(14,clearDye);
    extended->front()=0x97e52361;
    extended->back()=0x916ae3;
    source.expanded=extended;
    beyond.paint.sails[0].selected().place(source,{-3,73,14,4,.25f});
    const auto cropped=encodePaint(beyond.paint);
    check(decodePaint(cropped,back.paint) && back.paint==beyond.paint && encodePaint(back.paint)==cropped,
          "An expanded source survives a round trip with negative fractional crop coordinates");
    const auto recovered=back.paint.sails[0].selected().placement;
    check(recovered && recovered->source.width==64 && recovered->source.height==36 &&
          recovered->source.expanded && *recovered->source.expanded==*extended &&
          !std::get<Painting<36>>(recovered->source.original).painted(),
          "The expanded layer retains its reference cloth without duplicating discarded source pixels");

    // Each retained box has five base-85 IEEE float fields, x, y, w, h, angle.
    const auto fields=cropped.find("EFP");
    if (fields==std::string::npos) return 1;
    auto badField=[&](int index,float value) {
        constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_#$%&()*+,/;<=>?@[]^{}";
        auto bits=std::bit_cast<uint32_t>(value);
        auto bad=cropped;
        for (int j=4;j>=0;--j) {
            bad[fields+3+5*index+j]=alphabet[bits%85];
            bits/=85;
        }
        return !decodePaint(bad,back.paint) && back.paint==beyond.paint;
    };
    check(badField(0,std::numeric_limits<float>::infinity()) && badField(2,-1) &&
          badField(3,0) && badField(4,std::numeric_limits<float>::quiet_NaN()) && badField(5,65537) &&
          badField(7,7.5f) && badField(8,8193) && badField(9,.25f),
          "Invalid transforms and oversized or fractional crop dimensions leave the existing painting intact");
    auto& editable=back.paint.sails[0].selected();
    const auto preview=editable.image;
    editable.image.edit()[84*512+12]=0x375ef0;
    Paint revised;
    check(editable.updateInk(preview) && editable.placement && editable.placement->source.expanded &&
          editable.placement->source.expanded->size()>extended->size() &&
          decodePaint(encodePaint(back.paint),revised) && revised==back.paint,
          "New paint beyond a restored crop expands and saves alongside previously hidden marks");
    source.bounds={0,0,1024,768,0};
    source.expanded=std::make_shared<std::vector<uint32_t>>(1024*768,0x81c01d24);
    beyond.paint.sails[0].selected().place(source,off);
    const auto longRun=encodePaint(beyond.paint);
    check(!longRun.empty() && longRun.size()<512 && decodePaint(longRun,back.paint) && back.paint==beyond.paint,
          "Uniform expanded artwork spanning multiple run packets reloads intact");

    auto damaged=makeShipFromConfig(current);
    damaged.pieces.front().damage=.33;
    refit.begin(current,damaged);
    refit.shape.paint=painted.paint;
    refit.reshape(current,damaged,build.placed);
    check(refit.hull.paint==painted.paint && refit.hull.pieces.front().damage==.33,
          "Editing artwork does not repair a damaged hull");
    Painting<36> canvas;
    canvas.style=PaintStyle::Pixel;
    canvas.solid(0);
    paintStroke(canvas,Brush::Fill,1,1,1,1,3,0xffffff,true,false,0,50);
    check(std::all_of(canvas.pixels().begin(),canvas.pixels().end(),[](auto c){return c==0x808080;}),
          "A mirrored bucket blends a connected region once");
    std::vector<Painting<36>> marks;
    for (int tip=0;tip<int(std::size(brushTips));++tip) {
        canvas.solid(0);
        paintStroke(canvas,Brush::Paint,6,5,14,29,4,0xffffff,true,false,tip,80);
        marks.push_back(canvas);
    }
    bool distinct=true, symmetric=true;
    for (size_t i=0;i<marks.size();++i) {
        for (size_t j=0;j<i;++j) distinct &= marks[i]!=marks[j];
        for (int y=0;y<36;++y) for (int x=0;x<32;++x)
            symmetric &= marks[i].pixels()[y*64+x]==marks[i].pixels()[y*64+63-x];
    }
    check(distinct && symmetric,"Round and eight MyPaint tips have distinct footprints and mirror accurately");
    return failed==0 ? 0 : 1;
}
