// The lettering tool uses the regular paint pixels, including save/load.
#include "lettering.hpp"

#include <cstdio>

int main() {
    using namespace shipyard;
    constexpr uint32_t ink=0xa42329, background=0xffc85d;
    int failed=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",name);
        if (!ok) ++failed;
    };
    auto count=[&](const auto& cloth) {
        return std::count(cloth.pixels().begin(),cloth.pixels().end(),ink);
    };
    bool readable=true;
    for (char c='!'; c<='~'; ++c) {
        auto glyph=lettering::glyph(c);
        readable &= glyph!=lettering::Glyph{} && *std::max_element(glyph.begin(),glyph.end())<32;
        if (c>='a' && c<='z') readable &= glyph==lettering::glyph(char(c-'a'+'A'));
    }
    check(readable && lettering::glyph(' ')==lettering::Glyph{},"Printable ASCII fits five columns and lowercase uses capitals");

    sea::Paint art;
    art.flag.current().style=art.sails[0].current().style=sea::PaintStyle::Pixel;
    const auto untouched=art;
    Lettering{"   "}.stamp(art.sails[0].current(),32,32,ink);
    Lettering{}.stamp(art.flag.current(),64,0,ink);
    check(art==untouched,"Empty or off-cloth clicks leave procedural artwork intact");
    Lettering one{"A",1};
    one.stamp(art.flag.current(),32,18,ink);
    auto original=stencil<36>(Pattern::Original,sea::PaintStyle::Pixel);
    check(!art.sails[0].current().painted() && art.flag.current().painted() && count(art.flag.current())==18 &&
          art.flag.current().pixels()[15*64+31]==ink && art.flag.current().pixels()[16*64+32]==original.pixels()[16*64+32],
          "The click centres the letters and leaves the original cloth visible through them");
    const auto flag=art.flag.current();
    Lettering shortName{"A A",2};
    art.sails[0].current().solid(background);
    shortName.stamp(art.sails[0].current(),0,0,ink);
    check(count(art.sails[0].current())==2*4*18 && art.sails[0].current().pixels()[6*64]==ink &&
          art.sails[0].current().pixels()[6*64+24]==ink && art.sails[0].current().pixels()[6*64+16]==background && art.flag.current()==flag,
          "Spacing, twofold scale and the untouched flag survive stamping on a sail");

    Lettering longName{"DUSK7 STAR",5};
    longName.stamp(art.flag.current(),63,35,ink);
    sea::Painting<36> centred;
    centred.style=sea::PaintStyle::Pixel;
    longName.stamp(centred,32,18,ink);
    auto atEdge=original;
    longName.stamp(atEdge,63,35,ink);
    check(longName.width()==59 && longName.maxScale()==1 && count(centred)==count(atEdge) &&
          atEdge.pixels()[29*64+5]==ink && atEdge.pixels()[35*64+63]==ink,
          "Ten characters shrink to fit and stay intact at the bottom right of a flag");
    Lettering giant{"8!",5};
    art.flag.current().solid(background);
    giant.stamp(art.flag.current(),0,35,ink);
    check(count(art.flag.current())==(17+6)*25 && art.flag.current().pixels()[1*64+5]==ink && art.flag.current().pixels()[35*64+40]==ink,
          "A fivefold stamp fits all 35 rows on a flag");
    sea::Paint restored;
    check(sea::decodePaint(sea::encodePaint(art),restored) && restored==art,
          "Paint serialization retains lettering on both cloths");

    sea::Paint canvas;
    canvas.flag.current().solid(background);
    const auto previous=canvas.flag.current();
    Lettering title{"AHOY"};
    title.stamp(canvas.flag.current(),256,144,ink);
    check(std::any_of(canvas.flag.current().pixels().begin(),canvas.flag.current().pixels().end(),[&](auto c) {
        return c!=ink && c!=background;
    }) && count(previous)==0 && count(canvas.flag.current())>500,
        "Vector strokes antialias over the painted cloth and preserve the undo snapshot");
    auto round=previous;
    title.face=lettering::Face::Round;
    title.stamp(round,256,144,ink);
    auto italic=previous;
    title.face=lettering::Face::Italic;
    title.stamp(italic,256,144,ink);
    check(round!=italic && canvas.flag.current()!=round && canvas.flag.current()!=italic,"All three sign lettering faces are distinct");

    bool fits=true;
    for (auto style : {sea::PaintStyle::Ink,sea::PaintStyle::Wash,sea::PaintStyle::Bristle}) {
        sea::Painting<36> middle,corner;
        middle.style=corner.style=style;
        middle.solid(background);
        corner.solid(background);
        Lettering wide{"WWWWWWWWWW"};
        wide.height=300;
        wide.stamp(middle,256,144,ink);
        wide.stamp(corner,511,287,ink);
        fits &= count(corner)>500 && count(corner)==count(middle);
    }
    check(fits,"Ten wide letters keep every stroke even in the last corner of the flag");
    bool symbols=true;
    for (char c='!'; c<='~'; ++c) {
        lettering::Sign sign(80,60,lettering::Face::Italic);
        sign.origin=4;
        sign.draw(c);
        symbols &= *std::max_element(sign.mask.begin(),sign.mask.end())==1;
    }
    check(symbols,"All printable non-space characters have vector strokes");
    title.stamp(canvas.sails[0].current(),500,492,ink);
    check(sea::decodePaint(sea::encodePaint(canvas),restored) && restored==canvas,
          "Antialiased lettering survives a plan round trip");
    return failed ? 1 : 0;
}
