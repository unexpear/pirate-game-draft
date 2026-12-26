// Close-up paint camera. Keep the editor's screen-space navigation independent
// of the cloth, so a zoom never moves the eye through a sail or a mast.
#pragma once

#include "controls.hpp"

namespace shipyard {

struct PaintViewport {
    float width,height,cx,cy;

    // The yard passes the difference between its left and right panel widths.
    // Hiding the panels gives the entire window back to the painter.
    PaintViewport(int w,int h,float panelWidth) {
        windowWidth=float(std::max(1,w));
        height=float(std::max(1,h));
        const bool panels=std::isfinite(panelWidth) && panelWidth>0;
        const float right=panels && w>=1060 && h>=500 ? 303.f : 0.f;
        const float left=panels ? std::min(panelWidth+right,windowWidth-right-1) : 0.f;
        width=windowWidth-left-right;
        cx=left+width*.5f;
        cy=height*.5f;
    }

    void apply(float* projection,float zoom,float panX,float panY) const;
private:
    float windowWidth;
};

struct PaintView {
    // Orbit stores inverse magnification. Four wheel steps double the size.
    static constexpr float minZoom=1.f/16, maxZoom=2;
    sea::Orbit orbit;
    float panX=0,panY=0; // Fractions of the unobstructed view, positive right and down.

    void pan(float dx,float dy,int width,int height,float panelWidth) {
        if (width<=0 || height<=0 || !std::isfinite(dx) || !std::isfinite(dy)) return;
        const PaintViewport frame(width,height,panelWidth);
        panX=bounded(panX+dx/frame.width,orbit.zoom);
        panY=bounded(panY+dy/frame.height,orbit.zoom);
    }

    void scroll(float amount,float x,float y,int width,int height,float panelWidth) {
        if (width<=0 || height<=0 || !std::isfinite(amount) || !std::isfinite(x) || !std::isfinite(y)) return;
        const float next=std::clamp(orbit.zoom*std::exp2(std::clamp(-amount*.25f,-5.f,5.f)),minZoom,maxZoom);
        if (next==orbit.zoom) return;
        const PaintViewport frame(width,height,panelWidth);
        // Scale the displacement from the pointer to the cloth centre.
        // This holds the same projected point fixed even on a billowing sail.
        const float ratio=orbit.zoom/next;
        const float u=(x-frame.cx)/frame.width,v=(y-frame.cy)/frame.height;
        panX=bounded(u+(panX-u)*ratio,next);
        panY=bounded(v+(panY-v)*ratio,next);
        orbit.zoom=next;
    }

    bool valid() const {
        return std::abs(orbit.yaw)<=std::numbers::pi_v<float> &&
               orbit.elevation>=-.27f && orbit.elevation<=1.15f &&
               orbit.zoom>=minZoom && orbit.zoom<=maxZoom &&
               panX==bounded(panX,orbit.zoom) && panY==bounded(panY,orbit.zoom);
    }
    bool operator==(const PaintView& other) const {
        return orbit.yaw==other.orbit.yaw && orbit.elevation==other.orbit.elevation &&
               orbit.zoom==other.orbit.zoom && orbit.manual==other.orbit.manual &&
               panX==other.panX && panY==other.panY;
    }

    static float bounded(float offset,float zoom) {
        // Keep panning available beyond the hems for overhanging layers.
        const float limit=.5f+1.f/zoom;
        return std::clamp(offset,-limit,limit);
    }
};

inline void PaintViewport::apply(float* projection,float zoom,float panX,float panY) const {
    zoom=std::isfinite(zoom) ? std::clamp(zoom,PaintView::minZoom,PaintView::maxZoom) : 1.f;
    panX=std::isfinite(panX) ? PaintView::bounded(panX,zoom) : 0.f;
    panY=std::isfinite(panY) ? PaintView::bounded(panY,zoom) : 0.f;
    // Scale only the focal lengths. Clip W, depth and perspective interpolation
    // stay identical, and picking uses this exact same projection.
    projection[0]/=zoom;
    projection[5]/=zoom;
    projection[8]+=(2*(cx+panX*width)-windowWidth)/windowWidth;
    projection[9]-=2*panY;
}

} // namespace shipyard
