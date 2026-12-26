#include "selection.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    auto restore=[](Selection& next,const Selection& from,const auto& cloth,bool jib=false) {
        const auto bytes=from.encodeState(cloth.width(),cloth.height(),jib);
        return !bytes.empty() && next.decodeState(bytes,cloth.width(),cloth.height(),jib) &&
               next.encodeState(cloth.width(),cloth.height(),jib)==bytes;
    };
    constexpr uint32_t blue=0x183266,red=0xc42a11,gold=0xe2b810;
    Painting<64> sail;
    sail.style=PaintStyle::Pixel;
    sail.solid(blue);
    Selection s,loaded;
    s.dismiss();
    s.freeze();
    check(s.stamp()==Selection::Stamp{} && restore(loaded,s,sail) && loaded.stamp()==s.stamp(),
          "An empty selection stays clean through redundant releases and recovery");
    s.shape=SelectionShape::Lasso;
    s.tolerance=255;
    s.contiguous=false;
    s.transparent=true;
    check(s.stamp()!=Selection::Stamp{} && restore(loaded,s,sail) && loaded.stamp()==s.stamp(),
          "Idle selection preferences survive without an outline");

    s.press(sail,4,6);
    s.drag(sail,13,6);
    s.drag(sail,13,9);
    s.drag(sail,8,9);
    s.drag(sail,8,15);
    s.drag(sail,4,15);
    check(restore(loaded,s,sail) && loaded.mask()==s.mask() && loaded.contains(5,14) && !loaded.contains(13,14),
          "A live concave lasso persists its exact coverage");
    auto before=loaded.stamp();
    loaded.drag(sail,31,31);
    check(loaded.stamp()==before && !loaded.contains(31,31),"A restored lasso waits for a fresh press");

    s.dismiss();
    s.shape=SelectionShape::Wand;
    s.tolerance=0;
    for (int y=10;y<17;++y) for (int x=10;x<17;++x)
        if (x==10 || y==10 || x==16 || y==16) sail.edit()[y*64+x]=red;
    sail.edit()[18*64+10]=red;
    s.press(sail,10,10);
    s.apply(sail,SelectAction::Copy);
    before=s.stamp();
    s.apply(sail,SelectAction::Copy);
    check(s.stamp()!=before,"Copying over an existing clipboard updates the autosave stamp");
    s.press(sail,10,10);
    s.drag(sail,28,22);
    s.resize(sail,1,1);
    auto resumed=sail;
    check(restore(loaded,s,sail) && loaded.clipboard.mask==s.clipboard.mask &&
          loaded.clipboard.pixels==s.clipboard.pixels && loaded.clipboardScale==1,
          "A reduced wand selection keeps its high-resolution source and clipboard");
    auto enlarge=[](Selection& area,auto& cloth) {
        area.resize(cloth,7,9);
        area.press(cloth,area.x,area.y);
        area.drag(cloth,35,33);
    };
    enlarge(s,sail);
    enlarge(loaded,resumed);
    check(resumed==sail && loaded.mask()==s.mask() && loaded.contains(35,41) && !loaded.contains(38,36) &&
          sail.pixels()[33*64+35]==red && sail.pixels()[10*64+10]==clearDye && sail.pixels()[22*64+28]==blue,
          "Enlarging and moving after a restart restores the original holes, detail and backing");
    check(restore(loaded,s,sail),"A snapshot taken during a move can be restored");
    loaded.drag(resumed,8,4);
    check(resumed==sail && loaded.x==35 && loaded.y==33,"A move resumes released with no stale drag anchor");
    before=loaded.stamp();
    loaded.freeze();
    check(loaded.stamp()!=before && loaded.active(),"Freezing a floating patch counts as an edit");
    before=loaded.stamp();
    loaded.freeze();
    check(before==loaded.stamp() && restore(s,loaded,resumed),"Freezing twice leaves the outline unchanged");
    s.apply(sail,SelectAction::Cut);
    before=s.stamp();
    s.dismiss();
    check(s.stamp()==before && !s.active() && !s.clipboard.empty(),"An idle dismiss preserves a cut clipboard and its stamp");

    Painting<36> flag;
    flag.solid(gold);
    check(restore(loaded,s,flag) && !loaded.active() && loaded.clipboardScale==1,
          "The clipboard survives moving from a pixel sail to a smooth flag");
    loaded.apply(flag,SelectAction::Paste);
    check(loaded.w==56 && loaded.h==72 && restore(s,loaded,flag),
          "A cross-resolution paste reopens at its destination size");
    const auto flagResumed=flag;
    s.apply(flag,SelectAction::Rotate);
    s.apply(flag,SelectAction::Delete);
    check(std::all_of(flag.pixels().begin(),flag.pixels().end(),[](auto c){return c==gold;}),
          "Turning then deleting a restored paste exposes the untouched background");
    flag=flagResumed;
    loaded.apply(flag,SelectAction::Copy);
    loaded.dismiss();
    sail.solid(blue);
    check(restore(s,loaded,sail,true) && s.clipboardScale==8,"A smooth clipboard can be restored on a pixel jib");
    s.apply(sail,SelectAction::Paste,true);
    check(s.w==7 && s.h==9 && restore(loaded,s,sail,true),"The pasted source can be larger than the target cloth");
    resumed=sail;
    s.resize(sail,32,40);
    loaded.resize(resumed,32,40);
    bool clipped=true;
    for (int j=0;j<64;++j) for (int i=j+1;i<64;++i)
        clipped&=!loaded.contains(i,j) && resumed.pixels()[64*j+i]==blue;
    check(sail==resumed && clipped && loaded.mask()==s.mask(),
          "Restored resizes respect the sloping hem and leave hidden pixels intact");

    s.dismiss();
    sail.solid(bareCloth);
    s.apply(sail,SelectAction::All,true);
    s.apply(sail,SelectAction::Cut,true);
    sail.solid(gold);
    s.apply(sail,SelectAction::Paste,true);
    check(restore(loaded,s,sail,true) && loaded.transparent && sail.pixels()[0]==gold &&
          loaded.w==64 && loaded.h==64 && !loaded.contains(63,62),
          "A full triangular bare-cloth paste retains the transparent option");
    before=loaded.stamp();
    loaded.setTransparent(sail,false);
    check(loaded.stamp()!=before && sail.pixels()[0]==bareCloth && sail.pixels()[1]==gold,
          "The retained source reappears when transparency is disabled");

    Selection live,parked;
    Painting<64> jib;
    jib.style=PaintStyle::Pixel;
    jib.solid(bareCloth);
    jib.edit()[19*64+7]=red;
    live.shape=SelectionShape::Ellipse;
    live.tolerance=24;
    live.contiguous=false;
    live.transparent=true;
    live.press(jib,2,14,true);
    live.drag(jib,12,24);
    live.apply(jib,SelectAction::Copy,true);
    live.dismiss();
    jib.solid(blue);
    live.apply(jib,SelectAction::Paste,true);
    live.resize(jib,7,7);
    live.press(jib,live.x+3,live.y+3,true);
    before=live.stamp();
    const auto* outline=live.mask().data();
    const auto* copied=live.clipboard.pixels.data();
    live.swapRegion(parked);
    check(!live.active() && !live.transparent && live.shape==SelectionShape::Ellipse &&
          live.tolerance==24 && !live.contiguous && live.clipboard.pixels.data()==copied &&
          live.clipboardScale==1 && live.stamp().clipboard==before.clipboard,
          "Parking a jib keeps the selection tools and the pixel clipboard available on the flag");
    check(parked.active() && parked.transparent && !parked.mask().empty() && parked.mask().data()==outline &&
          parked.clipboard.empty() && parked.shape==SelectionShape::Rectangle && restore(loaded,parked,jib,true),
          "The parked region takes ownership of the mask and can be saved independently");

    flag.solid(gold);
    live.apply(flag,SelectAction::Paste);
    live.apply(flag,SelectAction::Copy);
    live.shape=SelectionShape::Lasso;
    live.tolerance=17;
    live.contiguous=true;
    live.press(flag,live.x+44,live.y+44);
    before=live.stamp();
    const auto flagBytes=live.encodeState(512,288,false);
    live.swapRegion(parked);
    check(live.shape==SelectionShape::Lasso && live.tolerance==17 && live.contiguous &&
          live.clipboardScale==8 && live.clipboard.w==88 && live.stamp().clipboard==before.clipboard &&
          live.transparent && !parked.transparent && parked.clipboard.empty(),
          "The latest smooth copy stays shared while each paste keeps its transparency");
    const auto jibStamp=live.stamp(),flagStamp=parked.stamp();
    live.drag(jib,15,32);
    parked.drag(flag,130,80);
    check(live.stamp()==jibStamp && parked.stamp()==flagStamp && live.mask().data()==outline,
          "Both regions return with pointer gestures released");
    live.resize(jib,11,11);
    check(jib.pixels()[(live.y+5)*64+live.x+5]==red && jib.pixels()[(live.y+4)*64+live.x+5]==blue,
          "Reopening the reduced jib patch restores native detail and skips bare cloth");
    live.resize(jib,64,64);
    check(live.w<64 && !live.encodeState(64,64,true).empty(),"The parked jib remembers its triangular boundary");
    live.apply(jib,SelectAction::Delete,true);
    live.swapRegion(parked);
    check(!flagBytes.empty() && live.encodeState(512,288,false)==flagBytes,
          "Returning to the flag restores its exact floating source, mask and backing");
    live.apply(flag,SelectAction::Delete);
    check(std::all_of(flag.pixels().begin(),flag.pixels().end(),[](auto c){return c==gold;}) &&
          std::all_of(jib.pixels().begin(),jib.pixels().end(),[](auto c){return c==blue;}),
          "Deleting both pastes restores each original cloth independently");

    Selection first,second;
    second.shape=SelectionShape::Ellipse;
    for (auto* area:{&first,&second}) {
        area->press(0,0);
        area->drag(sail,8,8);
    }
    before=first.stamp();
    first.swapRegion(second);
    check(first.stamp()!=before && !first.contains(0,0) && second.contains(0,0),
          "Swapping different masks with identical bounds and counters invalidates the stamp");

    Selection detail;
    Painting<64> full;
    auto& pixels=full.edit();
    for (size_t i=0;i<pixels.size();++i) pixels[i]=uint32_t(i)*0x65dfa833u;
    detail.apply(full,SelectAction::All);
    detail.apply(full,SelectAction::Copy);
    detail.apply(full,SelectAction::Paste);
    const auto large=detail.encodeState(512,512,false);
    check(large.size()>3*1024*1024 && large.size()<4*1024*1024 && loaded.decodeState(large,512,512,false) &&
          loaded.encodeState(512,512,false)==large,"Three full-resolution RGBA images fit in a bounded record");
    loaded.apply(full,SelectAction::Delete);
    check(full.pixels()==detail.clipboard.pixels,"The full-resolution background survives an exact round trip");
    full.solid(red);
    detail.apply(full,SelectAction::All);
    detail.apply(full,SelectAction::Copy);
    detail.apply(full,SelectAction::Paste);
    check(detail.encodeState(512,512,false).size()<256 && restore(loaded,detail,full),
          "Long runs of flat color take only a few bytes");

    Selection sample;
    sample.shape=SelectionShape::Ellipse;
    sample.press(sail,5,9,true);
    sample.drag(sail,9,13);
    sample.apply(sail,SelectAction::Copy,true);
    const auto bytes=sample.encodeState(64,64,true);
    if (bytes.size()<=32) return 1;
    const auto saved=loaded.stamp();
    bool rejected=true;
    for (size_t n=0;n<bytes.size();++n)
        rejected&=!loaded.decodeState(std::string_view(bytes).substr(0,n),64,64,true);
    check(rejected && !loaded.decodeState(bytes+"!",64,64,true) && loaded.stamp()==saved,
          "Every truncation and trailing garbage leave the prior selection unchanged");
    check(!loaded.decodeState(bytes,64,64,false) && !loaded.decodeState(bytes,512,512,true) &&
          !loaded.decodeState(bytes,64,36,true) && !loaded.decodeState(std::string(4*1024*1024+1,'x'),64,64,true),
          "Reject mismatched cloth, resolution, impossible jib and oversized input");
    auto bad=[&](size_t offset,unsigned char value) {
        auto corrupt=bytes;
        corrupt[offset]=char(value);
        return !loaded.decodeState(corrupt,64,64,true);
    };
    check(bad(0,0) && bad(8,0xff) && bad(9,4) && bad(11,0) && bad(12,13) && bad(17,0xff) &&
          bad(20,2) && bad(24,0x80) && bad(26,0xff) && loaded.stamp()==saved,
          "Reject invalid flags, shape, scale, hem, dimensions, mask padding and patch bounds");
    check(bad(21,0xff) && bad(34,0) && bad(35,255) && loaded.stamp()==saved,
          "Reject a mismatched floating outline and malformed pixel runs");
    sample.clipboard.mask[0]=2;
    check(sample.encodeState(64,64,true).empty(),"Only binary masks may be saved");
    sample.clipboard.mask[0]=0;
    sample.clipboard.pixels.pop_back();
    check(sample.encodeState(64,64,true).empty(),"Truncated clipboard storage fails before encoding");
    Selection invalid;
    invalid.tolerance=-1;
    check(invalid.encodeState(64,64,false).empty() && Selection{}.encodeState(4096,4096,false).empty(),
          "Invalid settings and unsupported cloth sizes produce no bytes");
    return failed ? 1 : 0;
}
