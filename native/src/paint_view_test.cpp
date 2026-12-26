#include "paint_view.hpp"
#include "paint_projection.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failed;
    };
    auto near=[](float a,float b) { return std::abs(a-b)<.002f; };
    const PaintViewport wide(1600,900,149),narrow(640,400,452),hidden(1600,900,0);
    check(wide.width==845 && wide.cx==874.5f && wide.cy==450 &&
          narrow.width==188 && narrow.cx==546 && narrow.cy==200 &&
          hidden.width==1600 && hidden.cx==800,"Zoom centres account for both, one or neither tool panel");

    auto pick=[&](int width,int height,float panels,bool flat,bool flag,int density) {
        const PaintViewport frame(width,height,panels);
        PaintView view;
        if (!flat) view.orbit.drag(50,20);
        // Project a triangle with the same perspective divide used by the mesh.
        // The three different depths exercise the hanging fabric's UV correction.
        auto scene=[&] {
            float p[16]{};
            p[0]=1.92f*height/width;
            p[5]=1.92f;
            p[11]=1;
            frame.apply(p,view.orbit.zoom,view.panX,view.panY);
            auto vertex=[&](float u,float v,float depth) {
                const float z=flat ? 3.f : depth;
                const float q=1/(p[11]*z);
                const float x=(u-.5f)*.72f*p[0]+z*p[8];
                const float y=(.5f-v)*.56f*p[5]+z*p[9];
                return ClothPoint{(1+x*q)*width*.5f,(1-y*q)*height*.5f,q,u,v};
            };
            PaintProjection scene;
            scene.triangles.push_back({vertex(0,0,2),vertex(1,0,3),vertex(0,1,4),1,flag});
            return scene;
        };
        const float u=.312f,v=.235f;
        const auto before=scene();
        const auto cursor=before.project(u,v,flag,1);
        if (!cursor) return false;
        const auto initial=before.hit(cursor->x,cursor->y,flag,density,1);
        if (initial.surface!=1) return false;
        const auto moved=[&](float dx,float dy,float magnification) {
            const auto current=scene();
            const auto marker=current.project(u,v,flag,1);
            const float x=cursor->x+dx,y=cursor->y+dy;
            const auto hit=current.hit(x,y,flag,density,1);
            return marker && near(marker->x,x) && near(marker->y,y) && near(marker->invW,cursor->invW) &&
                   hit.surface==1 && hit.x==initial.x && hit.y==initial.y &&
                   near(hit.fx,initial.fx) && near(hit.fy,initial.fy) &&
                   near(hit.scale,initial.scale*magnification) && current.hit(x,y,!flag,density,1).surface<0;
        };
        view.scroll(4,cursor->x,cursor->y,width,height,panels);
        if (!moved(0,0,2)) return false;
        view.pan(34,-21,width,height,panels);
        if (!moved(34,-21,2)) return false;
        view.scroll(100,cursor->x+34,cursor->y-21,width,height,panels);
        if (!moved(34,-21,16)) return false;
        view.scroll(-100,cursor->x+34,cursor->y-21,width,height,panels);
        return moved(34,-21,.5f) && view.valid();
    };
    check(pick(1600,900,149,false,false,8),"Zooming an oblique sail holds its brush hit and transform handle steady");
    check(pick(640,400,452,true,true,8),"Flat flag panning follows the pointer on the smallest window");
    check(pick(1200,720,0,false,true,1),"Pixel picking on a hanging flag tracks the camera with panels hidden");
    check(pick(1060,500,149,true,false,1),"Flat Pixel sails stay aligned at the split panel threshold");

    PaintView view;
    view.pan(47,-100,640,400,452);
    check(view.panX==.25f && view.panY==-.25f,"Pan is stored as a fraction of the usable canvas");
    float p[16]{};
    wide.apply(p,view.orbit.zoom,view.panX,view.panY);
    check(near((1+p[8])*800,wide.cx+wide.width*.25f) && near((1-p[9])*450,225),
          "Resizing keeps the same fractional position across different layouts");
    view={};
    for (int i=0;i<50;++i) {
        view.scroll(.25f,520,275,640,400,452);
        view.scroll(-.25f,520,275,640,400,452);
    }
    check(view.valid() && near(view.orbit.zoom,1) && near(view.panX,0) && near(view.panY,0),
          "Fractional wheel moves reverse without visible drift");
    view.scroll(500,1050,380,1600,900,149);
    auto limit=view;
    view.scroll(1,720,660,1600,900,149);
    check(view==limit && view.orbit.zoom==PaintView::minZoom,"Scrolling at maximum magnification leaves pan unchanged");
    view.pan(1e30f,-1e30f,640,400,452);
    check(view.valid(),"Extreme drag input stays bounded");
    const auto previous=view;
    view.scroll(1,0,0,0,0,452);
    view.pan(1,1,0,0,452);
    view.scroll(NAN,1,1,640,400,452);
    view.pan(INFINITY,1,640,400,452);
    check(view==previous,"A minimized window or nonfinite event cannot corrupt the camera");
    PaintView invalid;
    invalid.orbit.zoom=0;
    check(!invalid.valid(),"A saved view must have a usable magnification");
    invalid={};
    invalid.panY=NAN;
    check(!invalid.valid(),"A saved view cannot contain a nonfinite pan");
    view={};
    check(view.valid() && view==PaintView{},"Reset returns to a centred 100 percent view");
    return failed ? 1 : 0;
}
