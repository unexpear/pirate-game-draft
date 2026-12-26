#include "yard_ui.hpp"
#include "voyage.hpp"
#include "stability.hpp"
#include "ship_mesh.h"

#include "editor_path.hpp"
#include "design_io.hpp"
#include <bx/math.h>
#include <imgui.h>
#include <cstring>
#include <unordered_set>

namespace shipyard {
namespace {

const ImVec4 brass(0.98f, 0.79f, 0.45f, 1), mint(0.5f, 0.93f, 0.79f, 1), coral(1, 0.55f, 0.43f, 1);
constexpr ImU32 gold = IM_COL32(250, 203, 122, 255);
constexpr ImU32 chalk = IM_COL32(146, 237, 221, 255);
constexpr ImU32 navy = IM_COL32(12, 39, 49, 255);
constexpr double pitches[] = {0.1, 0.25, 0.5, 0};

bool planFile(bool save, sea::ShipConfig& shape, sea::BuildTradition& tradition) {
    const auto path=editorPath("shipyard.plan");
    if (save) return design_io::write(path,blueprint(shape,tradition),true,sea::maxPlanSize,true);
    std::string bytes;
    return design_io::read(path,bytes,sea::maxPlanSize) && readBlueprint(bytes,shape,tradition);
}

// Lofting table. Station handles on either side edit one shared half-breadth.
// Use the same metres-per-pixel in both directions, even for a beamy hull.
bool loft(sea::ShipConfig& cfg, double pitch, int& grip) {
    const auto pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 146;
    ImGui::InvisibleButton("##loft", ImVec2(w, h));
    auto* d = ImGui::GetWindowDrawList();
    const auto x = pos.x + w / 2, y = pos.y + h / 2;
    const float scale = std::max(1.0f,std::min((w - 52) / float(cfg.length), (h - 26) / float(cfg.width)));
    auto at = [&](double u, double beam) {
        return ImVec2(x + float(u - 0.5) * scale * float(cfg.length), y - float(beam) * scale);
    };
    d->AddRectFilled(pos, {pos.x+w,pos.y+h}, IM_COL32(8,48,62,255), 5);
    d->PushClipRect(pos, {pos.x+w,pos.y+h}, true);
    for (int i = -int(w / (2*scale)); i <= int(w / (2*scale)); ++i) {
        ImU32 c = IM_COL32(135,197,208, i % 5 ? 29 : 65);
        float a = i * scale;
        d->AddLine({x+a,pos.y},{x+a,pos.y+h}, c);
        d->AddLine({pos.x,y+a},{pos.x+w,y+a}, c);
    }
    const auto mouse = ImGui::GetIO().MousePos;
    if (ImGui::IsItemActivated()) {
        grip = -1;
        float best = 18;
        for (int i = 0; i < 3; ++i) {
            const float gap = std::abs(mouse.x - at(sea::stationU[i],0).x);
            if (gap < best) { grip = i; best = gap; }
        }
    }
    const bool editing = ImGui::IsItemActive() && grip >= 0;
    if (editing) setHalfBeam(cfg, grip, (mouse.y-y)/scale, pitch);
    if (!ImGui::IsItemActive()) grip = -1;
    for (int k = 0; k < 60; ++k) {
        const double u = k/60.0, v = (k+1)/60.0;
        const double a = sea::halfBeamAt(cfg,u), b = sea::halfBeamAt(cfg,v);
        d->AddQuadFilled(at(u,a),at(v,b),at(v,-b),at(u,-a), IM_COL32(41,104,111,128));
        for (int side : {-1,1}) d->AddLine(at(u,side*a),at(v,side*b), chalk, 2);
    }
    d->AddLine(at(0,0),at(1,0),gold,1.6f);
    for (int i=0; i<3; ++i) {
        double u = sea::stationU[i], b = sea::halfBeamAt(cfg,u);
        d->AddLine(at(u,b),at(u,-b),IM_COL32(235,225,187,190),1.3f);
        for (int side : {-1,1}) {
            const auto point = at(u,b*side);
            d->AddCircleFilled(point,7,navy);
            d->AddCircle(point,6,gold,20,2);
            if (i==grip) d->AddCircleFilled(point,3,chalk);
        }
    }
    d->AddText({pos.x+8,pos.y+4},gold,"STERN");
    d->AddText({pos.x+w-37,pos.y+4},gold,"BOW");
    d->AddText({pos.x+8,pos.y+h-21},chalk,"1 m grid");
    d->PopClipRect();
    if (editing) ImGui::SetTooltip("Beam %.2f m", 2*sea::halfBeamAt(cfg, sea::stationU[grip]));
    return editing;
}

// The same plan is used for moving stations and stepping spars. Keep the
// origin at the stern, so snap distances match the numeric readouts.
void stationTable(Workbench& yard) {
    auto& plan = yard.refit.shape;
    const bool rig = yard.tool==Tool::Masts;
    const float width = ImGui::GetContentRegionAvail().x, height = 156;
    const auto pos = ImGui::GetCursorScreenPos();
    const float scale = std::min((width-32)/float(plan.length),(height-34)/float(plan.width));
    const float cx = pos.x+width/2, cy = pos.y+height/2;
    const float run = scale*float(plan.length), stern = cx-run/2;
    const auto pitch = pitches[yard.pitch];
    auto pt = [&](double u,double b=0.0) {
        return ImVec2(stern+float(u)*run,cy-float(b)*scale);
    };
    auto* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("##stations",{width,height});
    const auto mouse = ImGui::GetIO().MousePos;
    const double x = (mouse.x-stern)/scale;
    const double y = (cy-mouse.y)/scale;
    const bool hover = ImGui::IsItemHovered();
    auto ribs = sea::ribLayout(plan);
    auto masts = sea::mastLayout(plan);
    int nearest = -1;
    float best = 12;
    if (rig) {
        for (int i=0;i<int(masts.size());++i) {
            const float gap = std::abs(mouse.x-pt(masts[i].u).x);
            if (gap<best) { nearest=i; best=gap; }
        }
    } else {
        for (int i=1;i+1<int(ribs.size());++i) {
            const float gap = std::abs(mouse.x-pt(ribs[i].u).x);
            if (gap<best) { nearest=i; best=gap; }
        }
    }
    if (ImGui::IsItemActivated()) {
        yard.grip = -1;
        if (yard.placing) {
            const int index = rig ? placeMast(plan,-1,x,pitch,yard.magnetic) : insertRib(plan,x,pitch);
            if (index>=0) {
                (rig ? yard.mast : yard.rib) = index;
                yard.placing = false;
                yard.message = "";
            } else yard.message = rig ? "Keep clear of the wheel and other masts." : "Leave 35 cm between frames.";
        } else if (nearest>=0) {
            yard.grip = nearest;
            if (rig) yard.mast=nearest;
            else {
                yard.rib=nearest;
                yard.dragEdge = std::abs(std::abs(y)-sea::halfBeamAt(plan,ribs[nearest].u))*scale < 10;
            }
        }
    }
    if (!ImGui::IsItemActive()) yard.grip = -1;
    if (yard.grip>=0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left,2)) {
        if (rig) {
            const int next = placeMast(plan,yard.mast,x,pitch,yard.magnetic);
            if (next>=0) yard.grip=yard.mast=next;
        } else if (yard.dragEdge) shapeRib(plan,yard.rib,y,pitch);
        else moveRib(plan,yard.rib,x,pitch);
    }
    ribs = sea::ribLayout(plan);
    masts = sea::mastLayout(plan);
    d->AddRectFilled(pos,{pos.x+width,pos.y+height},IM_COL32(7,44,57,255),5);
    d->PushClipRect(pos,{pos.x+width,pos.y+height},true);
    for (int i=-int(width/scale);i<=int(width/scale);++i) {
        const auto ink = IM_COL32(154,218,226,i%5 ? 31:72);
        d->AddLine({stern+i*scale,pos.y},{stern+i*scale,pos.y+height},ink);
        d->AddLine({pos.x,cy+i*scale},{pos.x+width,cy+i*scale},ink);
    }
    for (int k=0;k<96;++k) {
        const double u=k/96.0, v=(k+1)/96.0;
        const double a=sea::halfBeamAt(plan,u), b=sea::halfBeamAt(plan,v);
        d->AddQuadFilled(pt(u,a),pt(v,b),pt(v,-b),pt(u,-a),IM_COL32(56,126,133,130));
        for (int side : {-1,1}) d->AddLine(pt(u,side*a),pt(v,side*b),chalk,1.8f);
    }
    const auto& profile=yard.refit.profile;
    const int bay=profile.weakBay;
    if (!rig && !profile.weakSide && profile.frameStrain>0.10 && bay>=0 && bay+1<int(ribs.size())) {
        const auto a=pt(ribs[bay].u), b=pt(ribs[bay+1].u);
        const auto alert=IM_COL32(255,133,100,255);
        d->AddRectFilled({a.x,pos.y+3},{b.x,pos.y+height-3},IM_COL32(255,98,62,58),3);
        if (profile.sharpBend)
            d->AddLine({a.x,pos.y+8},{a.x,pos.y+height-8},alert,6);
        d->AddLine({a.x,pos.y+height-6},{b.x,pos.y+height-6},alert,3);
    }
    if (rig) {
        const float start = pos.y+height-14;
        for (int i=0;i<int(run);++i) {
            const double u=i/run;
            const bool ok = clearStep(plan,masts,yard.placing ? -1 : yard.mast,u);
            d->AddLine({stern+i,start},{stern+i,start+5},ok ? chalk : IM_COL32(215,111,87,180));
        }
    }
    d->AddLine(pt(0),pt(1),IM_COL32(243,195,113,190),1.5f);
    for (int i=1;i+1<int(ribs.size());++i) {
        const auto u=ribs[i].u;
        const auto half=sea::halfBeamAt(plan,u);
        const bool focus=!rig && i==yard.rib;
        const auto line=focus ? gold : IM_COL32(197,230,224,rig?95:172);
        d->AddLine(pt(u,half),pt(u,-half),line,focus?3:1.4f);
        if (rig) continue;
        d->AddRectFilled({pt(u).x-3,cy-3},{pt(u).x+3,cy+3},focus?gold:chalk);
        for (int side : {-1,1}) {
            const auto p=pt(u,side*half);
            d->AddCircleFilled(p,focus?7:4.5f,navy);
            d->AddCircle(p,focus?6:3.5f,focus?gold:chalk,16,1.8f);
            if (focus) d->AddCircleFilled(p,2.5f,gold);
        }
    }
    if (rig) {
        const auto helm=pt(0.25);
        d->AddCircle(helm,6,IM_COL32(255,137,96,255),16,2);
        for (int sign : {-1,1})
            d->AddLine({helm.x-5,cy+sign*5},{helm.x+5,cy-sign*5},IM_COL32(255,137,96,255),2);
        for (int i=0;i<int(masts.size());++i) {
            const auto u=masts[i].u;
            const auto color=i==yard.mast ? gold:chalk;
            const float half=std::min(float(masts[i].width/2)*scale, height/2-22);
            d->AddLine({pt(u).x,cy-half},{pt(u).x,cy+half},color,2);
            d->AddCircleFilled(pt(u),11,navy);
            d->AddCircle(pt(u),10,color,24,2);
            const char mark[2]={char('1'+i),0};
            d->AddText({pt(u).x-4,cy-8},color,mark);
        }
    }
    d->AddText({pos.x+8,pos.y+4},gold,"STERN");
    d->AddText({pos.x+width-38,pos.y+4},gold,"BOW");
    if (!rig) d->AddText({pos.x+8,pos.y+height-20},chalk,"1 m grid");
    if (hover && yard.placing) {
        std::optional<double> spot;
        if (rig) spot = mastSpot(plan,-1,x,pitch,yard.magnetic);
        else {
            auto trial = plan;
            const int index = insertRib(trial,x,pitch);
            if (index>=0) spot = trial.ribs[index].u;
        }
        const float at = spot ? pt(*spot).x : mouse.x;
        d->AddLine({at,pos.y+12},{at,pos.y+height-10},spot?gold:IM_COL32(255,113,94,255),2.5f);
        if (spot) ImGui::SetTooltip("Fit at %.2f m from stern",*spot*plan.length);
        else ImGui::SetTooltip("%s",rig ? "Leave 1.10 m between masts and 0.85 m at the wheel." :
                                           "Leave at least 35 cm between frames.");
    }
    d->PopClipRect();
    if (hover && !yard.placing && nearest>=0 && !ImGui::IsMouseDragging(0)) {
        if (rig && nearest<int(masts.size())) ImGui::SetTooltip("Mast %d   %.2f m from stern",nearest+1,masts[nearest].u*plan.length);
        else if (!rig && nearest<int(ribs.size())) ImGui::SetTooltip("Rib %d   %.2f m from stern",nearest,ribs[nearest].u*plan.length);
    }
}

void stationControls(Workbench& yard,bool& keepSailOrder) {
    auto& plan=yard.refit.shape;
    const bool rig=yard.tool==Tool::Masts;
    auto& index = rig ? yard.mast : yard.rib;
    const int first=rig?0:1;
    const int count=rig ? int(sea::mastLayout(plan).size()) : int(sea::ribLayout(plan).size())-2;
    index=std::clamp(index,first,first+count-1);
    if (ImGui::ArrowButton("##before",ImGuiDir_Left)) index = index==first ? first+count-1 : index-1;
    ImGui::SameLine();
    ImGui::TextColored(brass,"%s %02d / %02d",rig?"Mast":"Rib",index+1-first,count);
    ImGui::SameLine();
    if (ImGui::ArrowButton("##after",ImGuiDir_Right)) index = index==first+count-1 ? first : index+1;
    ImGui::SameLine();
    ImGui::BeginDisabled(count >= (rig?4:18));
    if (ImGui::Button(yard.placing ? "Cancel" : rig ? "+ Mast" : "+ Rib")) {
        yard.placing=!yard.placing;
        yard.message="";
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(count <= (rig?1:3));
    if (ImGui::Button("Remove")) {
        if (rig) {
            plan.masts=sea::mastLayout(plan);
            plan.paint.removeSail(index,int(plan.masts.size()));
            plan.masts.erase(plan.masts.begin()+index);
        } else {
            plan.ribs=sea::ribLayout(plan);
            plan.ribs.erase(plan.ribs.begin()+index);
        }
        index=std::min(index,first+count-2);
        yard.placing=false;
    }
    ImGui::EndDisabled();
    const double pitch=pitches[yard.pitch];
    auto slider=[](const char* label,double v,double lo,double hi,const char* fmt,auto fn) {
        float val=float(v);
        ImGui::SetNextItemWidth(-116);
        if (ImGui::SliderFloat(label,&val,float(lo),float(hi),fmt,ImGuiSliderFlags_AlwaysClamp))
            fn(double(val));
    };
    if (rig) {
        const auto mast=sea::mastLayout(plan)[index];
        slider("From stern",mast.u*plan.length,0.20*plan.length,0.78*plan.length,"%.2f m",[&](double x) {
            const int n=placeMast(plan,index,x,pitch,yard.magnetic);
            if (n>=0) index=n;
        });
        slider("Height",mast.height,4,14,"%.2f m",[&](double h) {
            plan.masts=sea::mastLayout(plan);
            plan.masts[index].height=std::clamp(snap(h,pitch),4.0,14.0);
        });
        slider("Sail width",mast.width,1.5,10,"%.2f m",[&](double w) {
            plan.masts=sea::mastLayout(plan);
            plan.masts[index].width=std::clamp(snap(w,pitch),1.5,10.0);
        });
        if (ImGui::Button("Balance rig")) {
            keepSailOrder=balanceRig(plan,pitch);
            yard.message = keepSailOrder ? "Rig shifted" : "No better shift";
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Move the whole rig to reduce steering pull. Preserve spacing and sail sizes.");
        ImGui::SameLine();
        ImGui::Checkbox("Snap to ribs",&yard.magnetic);
        ImGui::SameLine();
        ImGui::Checkbox("Canvas",&yard.canvas);
    } else {
        const auto ribs = sea::ribLayout(plan);
        const auto& r=ribs[index];
        slider("From stern",r.u*plan.length,0,plan.length,"%.2f m",[&](double x) { moveRib(plan,index,x,pitch); });
        slider("Rib width",2*sea::halfBeamAt(plan,r.u),0.2,0.94*plan.width,"%.2f m",[&](double w) { shapeRib(plan,index,w/2,pitch); });
        slider("Bilge",r.bilge*100,35,80,"%.0f%%",[&](double value) {
            plan.ribs=ribs;
            plan.ribs[index].bilge=std::clamp(value/100,0.35,0.80);
        });
        if (ImGui::Button("Fair rib")) fairRib(plan,index);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Smooth the selected rib to match its neighbours.");
        ImGui::SameLine();
        if (ImGui::Button("Space evenly")) spaceRibs(plan);
        ImGui::SameLine();
        ImGui::Checkbox("Frames only",&yard.skeleton);
        const auto& p=yard.refit.profile;
        if (p.frameStrain>0.10 && !p.weakSide) {
            if (!p.sharpBend && count==18) {
                ImGui::TextColored(coral,"Move a rib into the marked gap.");
            } else {
                if (ImGui::Button(p.sharpBend ? "Fair marked rib" : "Reinforce gap")) {
                    const int fitted=reinforce(plan,p,pitch);
                    if (fitted>=0) {
                        yard.rib=fitted;
                        yard.placing=false;
                        yard.message=p.sharpBend ? "Rib smoothed" : "Rib inserted";
                    }
                }
                ImGui::SameLine();
                ImGui::TextColored(coral,"Bay %d under strain",p.weakBay+1);
            }
        }
    }
}

void section(Workbench& yard) {
    auto& refit = yard.refit;
    const bool individual = yard.tool==Tool::Ribs || !refit.shape.ribs.empty();
    const auto ribs=sea::ribLayout(refit.shape);
    const double u = individual ? ribs[yard.rib].u : sea::stationU[1];
    if (individual) ImGui::TextColored(brass,"RIB %02d   %.2f m",yard.rib,u*refit.shape.length);
    else ImGui::TextColored(brass,"MIDSHIP FRAME");
    ImGui::SameLine();
    ImGui::TextDisabled("Drag bilge");
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 136;
    ImGui::InvisibleButton("##midship",{w,h});
    const auto& ship = refit.hull;
    const float x = a.x+w/2, bottom = a.y+h-13;
    const float scale = std::min((w-24)/float(ship.bounds.width), (h-22)/float(ship.bounds.depth*0.98));

    const double keel = sea::strakeEdge(ship,u,0,1).y - 0.09;
    auto seam = [&](int edge, int side) {
        const auto v = sea::strakeEdge(ship,u,edge,side);
        return ImVec2(x + float(v.x)*scale, bottom - float(v.y-keel)*scale);
    };
    auto* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(a,{a.x+w,a.y+h},IM_COL32(8,48,62,255),5);
    const float water = bottom - float(refit.profile.draft - refit.profile.trim*(u-0.5)*ship.bounds.length)*scale;
    d->AddRectFilled({a.x,water},{a.x+w,a.y+h},IM_COL32(41,138,159,135),4);
    for (float dx = 0; dx < w/2; dx += scale) {
        for (int sign : {-1,1}) d->AddLine({x+sign*dx,a.y},{x+sign*dx,a.y+h},IM_COL32(183,222,214,55));
    }
    for (float y = bottom; y > a.y; y -= scale)
        d->AddLine({a.x,y},{a.x+w,y},IM_COL32(183,222,214,55));
    d->AddLine({a.x,water},{a.x+w,water},chalk,1.6f);
    const auto deck = bottom-float(refit.profile.draft+refit.profile.freeboard)*scale;
    d->AddLine({seam(3,-1).x,deck},{seam(3,1).x,deck},gold,2.5f);
    d->AddRectFilled({x-4,bottom-5},{x+4,bottom},gold);
    for (int side : {-1,1}) {
        for (int i=0; i<sea::strakeCount; ++i) {
            d->AddLine(seam(i,side),seam(i+1,side),navy,6);
            d->AddLine(seam(i,side),seam(i+1,side),IM_COL32(242,222,186,255),3);
        }
        auto p = seam(1,side);
        d->AddCircleFilled(p,7,navy);
        d->AddCircle(p,6,gold,20,2.5f);
    }
    const bool active = ImGui::IsItemActive();
    if (active) {
        const double half = (ImGui::GetIO().MousePos.x-x)/scale;
        if (individual) shapeBilge(refit.shape,yard.rib,half,pitches[yard.pitch]);
        else setBilge(refit.shape,half,pitches[yard.pitch]);
    }
    ImGui::TextColored(mint,"Waterline   %.2f x %.2f m",refit.profile.waterlineLength,refit.profile.waterlineBeam);
    ImGui::Text("Freeboard   %.2f m",refit.profile.freeboard);
}

void sailPlan(Workbench& yard) {
    auto& plan = yard.refit.shape;
    auto masts = sea::mastLayout(plan);
    const auto& profile = yard.refit.profile;
    ImGui::TextColored(brass,"RIG PROFILE");
    ImGui::SameLine();
    ImGui::TextDisabled("Drag mastheads");
    const auto a=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x,h=158,deck=a.y+h-31;
    const float scale=(deck-a.y-12)/14;
    auto x=[&](double u){return a.x+12+float(u)*(w-24);};
    ImGui::InvisibleButton("##elevation",{w,h});
    auto* d=ImGui::GetWindowDrawList();
    d->AddRectFilled(a,{a.x+w,a.y+h},IM_COL32(8,48,62,255),4);
    for (int i=0;i<15;i+=2) {
        const float y=deck-i*scale;
        d->AddLine({a.x,y},{a.x+w,y},IM_COL32(160,201,202,50));
    }
    auto mouse=ImGui::GetIO().MousePos;
    if (ImGui::IsItemActivated()) {
        float best=16;
        for (int i=0;i<int(masts.size());++i) {
            const float gap=std::abs(mouse.x-x(masts[i].u));
            if (gap<best) { best=gap; yard.mast=i; }
        }
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0,2)) {
        masts[yard.mast].height=std::clamp(snap((deck-mouse.y)/scale,pitches[yard.pitch]),4.0,14.0);
        plan.masts=masts;
    }
    d->AddQuadFilled({x(0),deck},{x(1),deck},{x(0.87),deck+15},{x(0.09),deck+15},IM_COL32(154,106,72,255));
    const float water = deck+7;
    d->AddLine({x(0),water},{x(1),water},chalk,1);
    for (int i=0;i<int(masts.size());++i) {
        const auto& m=masts[i];
        float at=x(m.u), top=deck-scale*float(m.height), half=float(m.width)*scale/2;
        const auto c=i==yard.mast ? gold:chalk;
        d->AddLine({at,top},{at,deck},c,2);
        d->AddQuadFilled({at-half,top+7},{at+half,top+7},{at+half*0.78f,deck-8},{at-half*0.78f,deck-8},
                         i==yard.mast?IM_COL32(255,207,125,150):IM_COL32(192,232,214,95));
        d->AddLine({at-half,top+7},{at+half,top+7},c,2);
        d->AddCircleFilled({at,top},5,c);
    }
    const float effort=x(profile.sailCentre/plan.length), resistance=x(profile.lateralCentre/plan.length);
    d->AddTriangleFilled({effort,deck},{effort-5,deck-9},{effort+5,deck-9},gold);
    d->AddTriangleFilled({resistance,deck+12},{resistance-5,deck+21},{resistance+5,deck+21},chalk);
    ImGui::TextColored(brass,"Sail effort   %5.2f m",profile.sailCentre);
    ImGui::TextColored(mint, "Resistance    %5.2f m",profile.lateralCentre);
    ImGui::TextDisabled("Measured from stern");
}

void advice(const sea::HullProfile& p) {
    auto tip=[](const char* s) {
        ImGui::PushStyleColor(ImGuiCol_Text,coral);
        ImGui::TextWrapped("%s",s);
        ImGui::PopStyleColor();
    };
    ImGui::TextColored(brass,"SEA TRIAL");
    ImGui::Text("Canvas %.1f m2   Draw %.0f%%",p.sailArea,100*p.driveEfficiency);
    ImGui::Text("Longest bay  %.2f m",p.maxSpan);
    ImGui::Text("Trim  %.1f deg %s",std::abs(p.trim)*57.29578,std::abs(p.trim)<0.002?"":p.trim>0?"bow up":"bow down");
    const bool pull = std::abs(p.helmBias)>0.08;
    if (pull) ImGui::TextColored(coral,"%s helm   %.0f%%",p.helmBias>0?"Lee":"Weather",std::abs(p.helmBias)*100);
    else ImGui::TextColored(mint,"Balanced helm");
    if (pull) tip(p.helmBias>0?"Bow bears away. Move sail aft.":"Bow turns into wind. Move sail forward.");
    if (p.driveEfficiency<0.95) tip("Sails shelter each other. Spread the masts or narrow the sails.");
    const auto stability=sea::stabilityReport(p);
    ImGui::Text("Deck edge   %.0f deg heel",stability.deckAngle*57.29578);
    if (stability.capsizeRisk)
        tip(stability.reefSafe ? "Capsize risk. Reef in a beam wind." : "Capsize risk. Lower the rig or widen the hull.");
    if (p.leakArea>0) tip("Open seam below water. Fair the planks before launch.");
    if (p.weakSide && p.frameStrain>0.10) {
        ImGui::TextColored(coral,"%s   Bay %d   Row %d",p.weakSide<0?"Port":"Starboard",p.weakBay+1,p.weakStrake+1);
        tip("Stressed board. Use Fit to ribs in Planks.");
    } else if (p.frameStrain>0.10) {
        ImGui::TextColored(coral,"Bay %d may leak under load",p.weakBay+1);
        if (p.sharpBend) ImGui::TextColored(coral,"Fair rib %d to ease the bend.",p.weakBay);
        else tip("Add a rib in the marked gap.");
    }
    if (p.overload>0.15) tip("Excess heel costs speed. Shorten spars or reduce sail width.");
    if (std::abs(p.trim)>0.035) tip(p.trim>0?"Stern sits low. Shift weight forward.":"Bow sits low. Move weight aft.");
    if (p.gm<=0) tip("Unstable. Widen the hull or fill out the bilge.");
    else if (p.gm<0.1) tip("Tender hull. Increase the beam for more stability.");
}

} // namespace

sea::Ship Workbench::display() const {
    if (!planning) return build.assembled(refit.hull);
    if (painting()) {
        auto shown=refit.hull;
        for (auto& p:shown.pieces) if (p.type=="mast") p.damage=0;
        return shown;
    }
    if (tool==Tool::Planks) {
        auto shown=refit.hull;
        std::erase_if(shown.pieces,[&](const sea::Piece& p) {
            if (p.type=="plank") return isolate && !board.matches(p);
            return p.type!="keel" && p.type!="stem" && p.type!="sternpost" && p.type!="rib";
        });
        shown.systems={};
        return shown;
    }
    if (tool!=Tool::Ribs || !skeleton) return refit.hull;
    auto shown=refit.hull;
    std::erase_if(shown.pieces,[](const sea::Piece& p) {
        return p.type!="keel" && p.type!="stem" && p.type!="sternpost" && p.type!="rib";
    });
    shown.systems = {};
    return shown;
}

void Workbench::remember(const Edit& before) {
    const bool dropping=undo.size()>=EditorDraft::historyLimit;
    const bool prune=dropping || !redo.empty();
    if (dropping) undo.erase(undo.begin());
    undo.push_back(before);
    redo.clear();
    ++historyRevision;
    // Deleting or replacing a row can retain a full-size floating patch.
    // Release it as soon as its last undo or redo step is discarded.
    if (!prune || brushes.layerMemories.empty()) return;
    std::unordered_set<uint64_t> live;
    auto collect=[&](const sea::Paint& art) {
        for (const auto& sail:art.sails)
            for (const auto& row:sail.layers) live.insert(row.editorId);
        for (const auto& row:art.flag.layers) live.insert(row.editorId);
    };
    collect(refit.shape.paint);
    for (const auto& frame:undo) collect(frame.plan.paint);
    std::erase_if(brushes.layerMemories,[&](const auto& item){return !live.contains(item.first);});
}

void Workbench::begin(const sea::ShipConfig& cfg, const sea::Ship& ship) {
    refit.begin(cfg, ship);
    build.start(ship, build.tradition);
    planning = true;
    walk = placing = draggingEdit = false;
    grip=-1;
    rib=int(sea::ribLayout(cfg).size())/2;
    mast=0;
    board={};
    files={};
    brushes.resetCloths();
    ship_mesh::clearPaint();
    historyRequest=0;
    historyRevision=0;
    undo.clear();
    redo.clear();
    message="";
    walker={};
    drafts.begin(*this);
}

void Workbench::fit(int slot) {
    if (!planning && !walk) build.fit(refit.hull,slot,mirror);
}

Action Workbench::panel(const sea::ShipConfig& cfg, const sea::Ship& ship, bool& visible, int width, int height) {
    Action result = Action::Stay;
    draftLoaded=false;
    const bool wide = sideDrawing(width,height);
    auto& plan = refit.shape;
    Edit before{plan,build.tradition,rib,mast,board,brushes.sail,brushes.flag,brushes.transform};
    bool restored=false,planLoaded=false,keepSailOrder=false;
    const bool wasNaming=brushes.naming;
    brushes.naming=false;
    const bool shaping=!planning && !walk && !build.complete() && build.piece(refit.hull,build.placed).type=="plank";
    auto resetBrush=[&] { brushes.cancel(); ship_mesh::clearPaint(); };
    auto pausePaint=[&] { brushes.pause(); files.cancelImport(); ship_mesh::clearPaint(); };
    auto switchCloth=[&](int target) {
        if (!brushes.switchCloth(target)) return;
        ship_mesh::clearPaint();
        if (flat()) closeView=true;
    };
    // Reproject the same selection and clone anchor when the cloth moves.
    auto changeView=[&] { brushes.release(); ship_mesh::clearPaint(); };
    auto zoomControls=[&] {
        auto& paintView=brushes.view;
        const auto offset=panelOffset(width,height);
        const PaintViewport frame(width,height,offset);
        auto zoom=[&](const char* text,float step) {
            const float limit=step>0 ? PaintView::minZoom : PaintView::maxZoom;
            ImGui::BeginDisabled(paintView.orbit.zoom==limit);
            if (ImGui::Button(text,{33,0})) {
                paintView.scroll(step,frame.cx,frame.cy,width,height,offset);
                ship_mesh::clearPaint();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
        };
        zoom("-##zoom",-1);
        ImGui::Text("%4.0f%%",100.f/paintView.orbit.zoom);
        ImGui::SameLine();
        zoom("+##zoom",1);
        if (ImGui::Button("Fit  [F]",{-1,0})) {
            paintView={};
            ship_mesh::clearPaint();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset the view for this cloth only.");
        ImGui::TextDisabled("Wheel zoom   Middle drag pan");
    };
    ImGui::SetNextWindowPos({14,14});
    ImGui::SetNextWindowSize({438,std::min(814.0f,height-28.0f)});
    ImGui::Begin("Shipwright    [Tab]", &visible, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,5});
    if (planning) {
        const float button=(ImGui::GetContentRegionAvail().x-28)/5;
        const char* tabs[]={"Hull","Ribs","Planks","Masts","Paint"};
        for (auto tab : {Tool::Hull,Tool::Ribs,Tool::Planks,Tool::Masts,Tool::Paint}) {
            if (tab!=Tool::Hull) ImGui::SameLine();
            if (tool==tab) ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(0.11f,0.47f,0.46f,1));
            const bool choose = ImGui::Button(tabs[int(tab)],{button,30});
            if (tool==tab) ImGui::PopStyleColor();
            if (choose && (tab!=tool || tab!=Tool::Paint)) {
                if (painting()) pausePaint();
                if (tab==Tool::Paint && tool==Tool::Masts) switchCloth(mast);
                tool=tab;
                placing=false;
                grip=-1;
                message="";
            }
        }
        if (painting()) {
            for (bool flag : {false,true}) {
                if (flag) ImGui::SameLine();
                const bool active=brushes.flag==flag;
                if (active) ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.11f,.47f,.46f,1));
                if (ImGui::Button(flag?"Flag":"Sails",{70,0})) switchCloth(flag ? flagIndex : brushes.sail);
                if (active) ImGui::PopStyleColor();
            }
        } else {
            ImGui::SetNextItemWidth(106);
            if (tool==Tool::Planks) ImGui::Combo("Snap",&bendPitch,"1 cm\0" "2 cm\0" "5 cm\0Free\0");
            else ImGui::Combo("Snap",&pitch,"10 cm\0" "25 cm\0" "50 cm\0Free\0");
        }
        auto history = [&](const char* label,auto& previous,auto& following,int direction) {
            ImGui::SameLine();
            ImGui::BeginDisabled(previous.empty());
            if ((ImGui::Button(label) || historyRequest==direction) && !previous.empty()) {
                following.push_back(before);
                auto state=std::move(previous.back());
                previous.pop_back();
                ++historyRevision;
                const bool sameStations=mast==state.mast && plan.masts.size()==state.plan.masts.size();
                following.back().sails=brushes.reconcile(plan,state.plan,
                    sameStations && plan.paint==state.plan.paint,state.sails);
                plan=std::move(state.plan);
                build.tradition=state.method;
                rib=state.rib;
                mast=state.mast;
                board=state.board;
                switchCloth(state.flag ? flagIndex : state.sail);
                if (state.flag) brushes.sail=state.sail;
                if (flat()) closeView=true;
                placing=false;
                restored=true;
                message="";
                files.cancelImport();
                ship_mesh::clearPaint();
                if (painting() && state.transform.active()) {
                    brushes.pause();
                    brushes.switchMode(PaintMode::Draw);
                    brushes.transform=std::move(state.transform);
                    brushes.transform.dragging=false;
                }
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%zu step%s available   %s",previous.size(),previous.size()==1 ? "" : "s",
                                  direction<0 ? "Ctrl+Z" : "Ctrl+Y");
        };
        history("Undo",undo,redo,-1);
        history("Redo",redo,undo,1);
        historyRequest=0;
        ImGui::SameLine();
        if (painting()) {
            ImGui::BeginDisabled(flat());
            if (ImGui::Checkbox("Close up",&closeView)) {
                changeView();
            }
            ImGui::EndDisabled();
        } else ImGui::Checkbox("Guides",&grid);

    }
    // Restoring a draft installs its own history and assembly order. Don't
    // run this frame's edit comparison against the previous ship.
    if (drafts.panel(*this,cfg,ship)) {
        draftLoaded=true;
        ImGui::PopStyleVar();
        ImGui::End();
        return Action::Stay;
    }
    if (planning) {
        if (painting()) {
            const auto rig=sea::mastLayout(plan);
            if (brushes.sail!=sea::jibIndex && brushes.sail>=int(rig.size())) {
                if (brushes.flag) brushes.sail=0;
                else switchCloth(0);
            }
            const bool flag=brushes.flag;
            auto& down=flag ? flagDown : sailDown;
            if (ImGui::Button(down ? (flag?"Rehang flag":"Rehang sail") :
                                  (flag?"Take down flag":"Take down sail"))) {
                down=!down;
                closeView=true;
                changeView();
            }
            ImGui::SameLine();
            if (flag) ImGui::TextDisabled("Masthead flag");
            else {
                ImGui::SetNextItemWidth(117);
                if (ImGui::BeginCombo("##sail",PaintTools::sailName(brushes.sail))) {
                    for (int i=0;i<=int(rig.size());++i) {
                        const int id=i==int(rig.size()) ? sea::jibIndex : i;
                        if (ImGui::Selectable(PaintTools::sailName(id),id==brushes.sail)) switchCloth(id);
                    }
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sails are numbered from stern to bow.\n"
                    "Each cloth remembers its view, selection and clone source.");
                ImGui::SameLine();
                int lockedTargets=0;
                for (int i=0;i<=int(rig.size());++i) {
                    const int id=i==int(rig.size()) ? sea::jibIndex : i;
                    if (id!=brushes.sail && plan.paint.sails[id].hasLocks()) ++lockedTargets;
                }
                const bool allLocked=lockedTargets==int(rig.size());
                ImGui::BeginDisabled(allLocked);
                if (ImGui::Button("Copy to all",{-1,0})) {
                    brushes.copyToSails(plan.paint,int(rig.size()));
                    ship_mesh::clearPaint();
                    message=lockedTargets ? "Copied to unlocked sails only" : "Copied to all sails";
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    if (allLocked) ImGui::SetTooltip("Unlock all layers on another sail to copy artwork to it.");
                    else ImGui::SetTooltip("Copy all layers to the other sails, including the jib.\n"
                                           "Skip any sail with a locked layer. The flag stays separate.\n"
                                           "Ctrl+Z undoes the copy.");
                }
            }
            if (designs.panel(brushes,plan.paint,int(rig.size())) && flat()) closeView=true;
            if (!wide) {
                if (closeView) zoomControls();
                if (ImGui::Button("Layers & transform",{-1,0})) ImGui::OpenPopup("Layer controls");
                ImGui::SetNextWindowSize({289,0});
                ImGui::SetNextWindowSizeConstraints({289,0},{289,height-28.f});
                if (ImGui::BeginPopup("Layer controls")) {
                    const bool transforming=brushes.transform.active();
                    brushes.layers(plan.paint,int(rig.size()));
                    if (!transforming && brushes.transform.active()) ImGui::CloseCurrentPopup();
                    if (flat()) closeView=true;
                    if (ImGui::Button("Done",{-1,0}) ||
                        (!wasNaming && ImGui::IsKeyPressed(ImGuiKey_Escape,false)))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
            if (brushes.sail!=sea::jibIndex) mast=brushes.sail;
            brushes.panel(plan.paint);
            if (files.panel(plan.paint,brushes.flag,brushes.sail)) resetBrush();
        } else if (tool==Tool::Planks) plankPanel();
        else if (tool==Tool::Hull) {
            const char* methods[] = {"Roman  /  shell first", "Viking  /  shell first", "English  /  frames first"};
            int t=int(build.tradition);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::Combo("##method",&t,methods,3)) build.tradition=sea::BuildTradition(t);
            if (plan.ribs.empty()) {
                ImGui::TextUnformatted("Drag the three pairs for a starter hull.");
                loft(plan,pitches[pitch],grip);
            } else {
                ImGui::TextColored(mint,"%d individually drawn ribs",int(plan.ribs.size())-2);
                ImGui::TextWrapped("Changing the keel or beam scales these ribs together. Edit a single frame in Ribs.");
            }
            auto dimension=[&](const char* label,double& value,double lo,double hi) {
                float v=float(value);
                ImGui::SetNextItemWidth(-95);
                if (ImGui::SliderFloat(label,&v,float(lo),float(hi),"%.2f m",ImGuiSliderFlags_AlwaysClamp))
                    value=std::clamp(snap(v,pitches[pitch]),lo,hi);
            };
            dimension("Keel",plan.length,shortestKeel(plan),24);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Minimum length preserves clearance at the wheel, masts and ribs.");
            dimension("Beam",plan.width,3,9);
            dimension("Depth",plan.depth,2,3.6);
            if (!wide && plan.ribs.empty()) {
                float bilge=float(plan.bilge);
                if (ImGui::SliderFloat("Bilge",&bilge,0.35f,0.80f,"%.2f",ImGuiSliderFlags_AlwaysClamp))
                    plan.bilge=std::clamp(double(bilge),0.35,0.80);
            }
            const char* wood[]={"oak","pine","teak"};
            int material=plan.material=="oak"?0:plan.material=="pine"?1:2;
            ImGui::SetNextItemWidth(95);
            if (ImGui::Combo("Wood",&material,"Oak\0Pine\0Teak\0")) plan.material=wood[material];
            ImGui::SameLine();
            int guns=plan.cannonCount/2-1;
            ImGui::SetNextItemWidth(71);
            if (ImGui::Combo("Guns per side",&guns,"2\0" "4\0" "6\0")) plan.cannonCount=2*(guns+1);
            if (plan.ribs.empty()) {
                if (ImGui::Button("Reset curves")) { plan.beamStations=sea::defaultStations; plan.bilge=0.67; }
            } else if (ImGui::Button("Use starter curves")) plan.ribs.clear();
            ImGui::SameLine();
            if (ImGui::Button("Try 16 m / 3 masts")) {
                threeMaster(plan);
                keepSailOrder=true;
                rib=6;
                mast=1;
                tool=Tool::Masts;
                canvas=true;
                message="Sample loaded";
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Replace hull and rig with an editable example. Undo restores your drawing.");
        } else {
            if (placing) ImGui::TextColored(brass,"Click a free position on the grid.");
            else if (tool==Tool::Ribs) ImGui::TextUnformatted("Drag a rib to move it. Pull ends to shape.");
            else ImGui::TextUnformatted("Drag a mast. Teal marks free deck space.");
            stationTable(*this);
            stationControls(*this,keepSailOrder);
        }
        ImGui::Separator();
        if (ImGui::Button("Save plan")) message=planFile(true,plan,build.tradition) ? "Saved locally" : "Save failed";
        ImGui::SameLine();
        if (ImGui::Button("Load plan")) {
            planLoaded=planFile(false,plan,build.tradition);
            message=planLoaded ? "Plan loaded" : "No usable plan";
            if (planLoaded) {
                brushes.resetCloths();
                files.cancelImport();
                ship_mesh::clearPaint();
                placing=false;
                mast=0;
                rib=int(sea::ribLayout(plan).size())/2;
            }
        }
        if (message[0]) {
            if (std::strlen(message)<21) ImGui::SameLine();
            ImGui::TextColored(brass,"%s",message);
        } else {
            ImGui::SameLine();
            ImGui::TextDisabled(painting() && flat() ? "Right drag to pan" : "Right drag to orbit");
        }
    } else {
        ImGui::TextColored(brass,"ON THE STOCKS");
        const int step = sea::buildStep(refit.hull,build.tradition,build.placed);
        const auto steps = sea::buildSequence(build.tradition);
        ImGui::Text("%d of %d pieces  /  %s",build.placed,build.total(),sea::isFrameFirst(build.tradition)?"Frame first":"Shell first");
        ImGui::ProgressBar(float(build.placed)/build.total(), {-1,6}, "");
        if (shaping) {
            ImGui::TextColored(brass,"Choose an open bay, bend it and fit it.");
            plankPanel();
        } else if (step >= 0) {
            const auto& next = build.piece(refit.hull,build.placed);
            ImGui::TextColored(brass,"Next   %s", next.id.c_str());
            ImGui::Text("%s   %.1f kg",next.material.c_str(),next.mass);
            ImGui::TextWrapped("%s",steps[step].c_str());
            ImGui::TextWrapped("Click a marked joint or press Space to fit the highlighted piece.");
        } else ImGui::TextColored(mint,"All timbers fitted");
        ImGui::BeginDisabled(walk || build.complete());
        if (ImGui::Button(shaping ? "Fit plank" : "Fit next")) fit(nextSlot());
        ImGui::SameLine();
        if (ImGui::Button("Finish step")) build.finishStep(refit.hull);
        ImGui::SameLine();
        if (ImGui::Button("Build all")) build.finish();
        ImGui::EndDisabled();
        ImGui::BeginDisabled(walk || !build.placed);
        if (ImGui::Button("Undo")) build.undo();
        ImGui::SameLine();
        if (ImGui::Button("Clear stocks")) build.start(refit.hull,build.tradition);
        ImGui::EndDisabled();
        if (!shaping) {
            ImGui::SameLine();
            ImGui::Checkbox("Mirror planks",&mirror);
        }
        ImGui::Separator();
        if (ImGui::Checkbox("Walk the yard",&walk) && !walk) walker = {};
        if (walk) {
            const bool deckReady = hasDeck(build.assembled(refit.hull));
            ImGui::BeginDisabled(!deckReady || walker.crossing());
            ImGui::SameLine();
            if (ImGui::Button(walker.onDeck() ? "Go ashore [B]" : "Board ship [B]")) walker.cross();
            ImGui::EndDisabled();
            ImGui::TextDisabled(deckReady ? "W/S walk    A/D turn    Tab hide panel" : "Lay the deck to board.");
        }
        if (ImGui::CollapsingHeader("Build sequence"))
            for (int i=0; i<int(steps.size()); ++i) {
                ImGui::PushStyleColor(ImGuiCol_Text, i==step ? brass : i<step || step<0 ? mint : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%d. %s",i+1,steps[i].c_str());
                ImGui::PopStyleColor();
            }
    }
    if (!painting()) {
        ImGui::Separator();
        float cargo = float(plan.cargoMass);
        const float limit = std::max(cargo,6000.0f);
        ImGui::SetNextItemWidth(-87);
        if (ImGui::SliderFloat("Cargo",&cargo,0,limit,"%.0f kg",ImGuiSliderFlags_AlwaysClamp))
            refit.setLoad(std::round(cargo));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Load low in the hold. C / V adjust by 200 kg. Launch applies this load.");
    }
    rib=std::clamp(rib,1,int(sea::ribLayout(plan).size())-2);
    mast=std::clamp(mast,0,std::max(0,int(sea::mastLayout(plan).size())-1));
    if (planning && wide) {
        ImGui::SetNextWindowPos({width-303.0f,14});
        ImGui::SetNextWindowSizeConstraints({289,0},{289,height-28.0f});
        // The sidebar reappears one frame after loading. Taking focus here
        // would close a color picker just restored over the main toolbox.
        ImGui::Begin("Drawing",nullptr,ImGuiWindowFlags_NoFocusOnAppearing |
                                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        if (painting()) {
            brushes.layers(plan.paint,int(sea::mastLayout(plan).size()));
            if (brushes.sail!=sea::jibIndex) mast=brushes.sail;
            if (flat()) closeView=true;
            ImGui::Separator();
            if (closeView) zoomControls();
            else ImGui::TextDisabled("Wheel  Zoom    F  Reset");
            ImGui::TextDisabled("Right drag to %s",flat()?"pan":"orbit");
            if (brushes.transform.active()) ImGui::TextDisabled("Shift + move   Lock axis");
            else if ((brushes.flag ? plan.paint.flag.count() : plan.paint.sails[brushes.sail].count())>1)
                ImGui::TextDisabled("Ctrl+G  Group   Ctrl+T  Move");
            else if (brushes.mode==PaintMode::Draw && brushes.tool==Brush::Retouch &&
                     brushes.retouchKind==RetouchKind::Clone)
                ImGui::TextDisabled("Alt + click   Clone source");
            else ImGui::TextDisabled("Alt + click   Sample color");
            if (brushes.selection.active()) ImGui::TextDisabled("Ctrl+D   Deselect");
            ImGui::TextDisabled("Ctrl+Z  Undo   Ctrl+Y  Redo");
            if (brushes.mode==PaintMode::Select) {
                ImGui::TextDisabled("Ctrl+C  Copy   Ctrl+V  Paste");
                ImGui::TextDisabled("Ctrl+A  All    Ctrl+X  Cut");
            }
        } else {
            if (tool==Tool::Masts) sailPlan(*this);
            else if (tool==Tool::Planks) bendingForm();
            else section(*this);
            ImGui::Separator();
            advice(refit.profile);
        }
        ImGui::End();
    }
    // Save one change for the entire drag. Construction undo has its own
    // history, so merely inspecting a station keeps the work on the stocks.
    if (!restored && !planLoaded && plan.masts!=before.plan.masts)
        before.sails=brushes.reconcile(before.plan,plan,keepSailOrder);
    if (!restored && !plan.bends.empty() && plan.bends==before.plan.bends &&
        (plan.length!=before.plan.length || plan.ribs.size()!=before.plan.ribs.size()))
        sea::remapBends(plan,before.plan);
    const bool changed = plan!=before.plan || build.tradition!=before.method;
    // Group all keystrokes in the same layer name into one undo step.
    if (wasNaming && !brushes.naming) draggingEdit=false;
    const bool drawing=ImGui::IsMouseDown(0) || ImGui::IsMouseDown(1) || brushes.naming;
    if (planning && changed) {
        if (!restored && !draggingEdit) {
            remember(before);
        }
        draggingEdit=drawing;
        auto old=before.plan;
        old.cargoMass=plan.cargoMass;
        old.paint=plan.paint;
        old.bends=plan.bends;
        if (old!=plan || before.method!=build.tradition) {
            refit.reshape(cfg,ship,build.placed);
            build.start(refit.hull,build.tradition);
        } else if (before.plan.bends!=plan.bends) {
            refit.reshape(cfg,ship,build.placed);
        } else {
            // A coat of paint must never repair damage or undo assembly.
            refit.hull.paint=plan.paint;
            if (before.plan.cargoMass!=plan.cargoMass) refit.setLoad(plan.cargoMass);
        }
    } else if (shaping && plan.bends!=before.plan.bends) {
        refit.reshape(cfg,ship,build.placed);
    }
    if (!drawing) draggingEdit=false;
    if (painting()) {
        const ImVec2 applySize{ImGui::GetContentRegionAvail().x-150,30};
        if (refit.changed(cfg) || plan.cargoMass!=ship.systems.cargo_mass) {
            if (ImGui::Button("Return to build",applySize)) { pausePaint(); tool=Tool::Hull; }
        } else if (ImGui::Button("Apply paint",applySize)) result=Action::ApplyPaint;
        ImGui::SameLine();
        if (ImGui::Button("Cancel refit",{-1,30})) result=Action::Cancel;
        ImGui::PopStyleVar();
        ImGui::End();
        return result;
    }
    const auto& p = refit.profile;
    const auto report = sea::validateShip(refit.hull);
    ImGui::Text("Loaded %.2f t    Draft %.2f m", report.stats.mass/1000,p.draft);
    ImGui::TextColored(p.gm<=0 ? coral:mint,"Stability  %+.2f m GM   %s",p.gm,
        p.gm<=0 ? "Unstable" : p.gm<0.1 ? "Tender" : p.gm<0.6 ? "Balanced":"Stiff");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lower GM means less resistance to heel. Negative GM means the ship is unstable upright.");
    ImGui::Text("Reach %.1f kn   Turn %.0f%%   Accel %.0f%%",1.94384*sea::reachSpeed(p),100*p.turnFactor,100*p.accelFactor);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Full sail on a broad reach. Turn and acceleration compare to the starting sloop.");
    ImGui::TextColored(report.valid ? mint:coral,"Reserve to deck   %+.2f t",report.stats.floatMargin/1000);
    if (!report.valid) ImGui::TextWrapped("%s",report.errors.front().message.c_str());
    if (!planning || !wide) advice(p);
    if (planning && p.gm<0.1) {
        if (ImGui::Button("Widen to steady")) {
            if (widenForStability(plan,report.stats.cargoMass,pitches[pitch])) {
                remember(before);
                refit.reshape(cfg,ship,build.placed);
                build.start(refit.hull,build.tradition);
            } else message="Try fuller bilges";
        }
        ImGui::SameLine();
        ImGui::TextDisabled("or shorten the masts");
    }
    if (planning) {
        ImGui::BeginDisabled(!report.valid);
        const bool shortcut=tool==Tool::Planks && !build.placed;
        if (shortcut) {
            if (ImGui::Button("Start planking",{153,32})) {
                while (!build.complete() && build.piece(refit.hull,build.placed).type!="plank")
                    build.finishStep(refit.hull);
                planning=false;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fit the backbone and any required frames first.");
            ImGui::SameLine();
        }
        if (ImGui::Button(build.placed ? "Resume construction" : "Start construction",{-1,32})) {
            planning=false;
            placing=false;
        }
        ImGui::EndDisabled();
    } else {
        ImGui::Checkbox("Grid and guides",&grid);
        ImGui::SameLine();
        ImGui::TextDisabled("Right drag to orbit");
        ImGui::BeginDisabled(!build.complete() || !report.valid || walker.crossing());
        if (ImGui::Button("Launch ship",{-1,32})) result=Action::Launch;
        ImGui::EndDisabled();
        if (ImGui::Button("Edit plan")) { message="Edits clear stocks"; planning=true; walk=false; walker={}; }
        ImGui::SameLine();
    }
    if (ImGui::Button("Cancel refit")) result=Action::Cancel;
    ImGui::PopStyleVar();
    ImGui::End();
    return result;
}

// Project the same joints and seams used to draw the timbers. Markers are
// visible through the shoring so either side can be fitted from one view.
void Workbench::guides(const float* vp, int width, int height, bool visible) {
    if (!visible) return;
    if (painting()) {
        brushes.drawTransform(refit.shape.paint,452,sideDrawing(width,height) ? width-303 : width);
        return;
    }
    if (!grid || walk || (planning ? tool==Tool::Hull : build.complete())) return;
    const auto& hull = refit.hull;
    auto* draw = ImGui::GetBackgroundDrawList();
    const double lift = onBlocks(hull,buildBlockTop).heaveY;
    auto screen = [&](sea::Vec3 v) {
        auto clip = [&](int i) { return float(v.x*vp[i] + (v.y+lift)*vp[i+4] + v.z*vp[i+8] + vp[i+12]); };
        const float w = clip(3);
        if (w < 0.1f) return ImVec2(-500,-500);
        return ImVec2((1 + clip(0)/w)*width*0.5f, (1 - clip(1)/w)*height*0.5f);
    };
    if (planning) {
        auto highlight = [&](sea::Vec3 a, sea::Vec3 b) {
            draw->AddLine(screen(a),screen(b),navy,5);
            draw->AddLine(screen(a),screen(b),gold,2.2f);
        };
        if (tool==Tool::Planks) {
            for (const auto& p : hull.pieces) if (board.matches(p)) {
                for (int i=0;i<sea::plankSections;++i) {
                    const auto q=sea::plankCorners(hull,p,i);
                    draw->AddQuadFilled(screen(q[0]),screen(q[1]),screen(q[2]),screen(q[3]),IM_COL32(255,190,98,140));
                    highlight(q[0],q[1]);
                    highlight(q[2],q[3]);
                    if (!i) highlight(q[3],q[0]);
                    if (i==sea::plankSections-1) highlight(q[1],q[2]);
                }
                break;
            }
        } else if (tool==Tool::Ribs) {
            const auto ribs=sea::ribLayout(refit.shape);
            const double u=ribs[rib].u;
            for (int side : {-1,1}) {
                for (int i=0; i<sea::strakeCount; ++i)
                    highlight(sea::strakeEdge(hull,u,i,side),sea::strakeEdge(hull,u,i+1,side));
                const auto edge=screen(sea::strakeEdge(hull,u,sea::strakeCount,side));
                draw->AddCircleFilled(edge,5,navy);
                draw->AddCircle(edge,5,gold,16,2);
            }
        } else {
            const auto m=sea::mastLayout(refit.shape)[mast];
            const double z=(m.u-0.5)*hull.bounds.length, y=hull.bounds.depth*0.03;
            highlight({0,y,z},{0,y+m.height,z});
            for (double h : {y,y+m.height}) {
                const auto a=screen({0,h,z});
                draw->AddCircleFilled(a,6,navy);
                draw->AddCircle(a,6,gold,20,2);
            }
        }
        return;
    }
    const int end = build.placed + build.choices(hull);
    const auto& io = ImGui::GetIO();
    float best = 15;
    int hover = -1;
    for (int i = build.placed; i < end; ++i) {
        const auto a = screen(build.piece(hull,i).position);
        const float gap = std::hypot(a.x - io.MousePos.x, a.y - io.MousePos.y);
        if (gap < best && !io.WantCaptureMouse) { hover = i; best = gap; }
    }
    const int selected = hover >= 0 ? hover : nextSlot();
    auto line = [&](sea::Vec3 a, sea::Vec3 b) {
        draw->AddLine(screen(a),screen(b),navy,4);
        draw->AddLine(screen(a),screen(b),gold,2);
    };
    const auto& p = build.piece(hull, selected);
    if (p.type == "plank") {
        for (int i=0; i<sea::plankSections; ++i) {
            const auto q = sea::plankCorners(hull,p,i);
            draw->AddQuadFilled(screen(q[0]),screen(q[1]),screen(q[2]),screen(q[3]),IM_COL32(255,204,116,105));
            for (int j=0; j<4; ++j) line(q[j],q[(j+1)%4]);
        }
    } else if (p.type == "rib") {
        const double u = p.position.z / hull.bounds.length + 0.5;
        for (int side : {-1,1})
            for (int j=0; j<sea::strakeCount; ++j)
                line(sea::strakeEdge(hull,u,j,side),sea::strakeEdge(hull,u,j+1,side));
    } else {
        float m[16];
        bx::mtxSRT(m, float(p.bounds.x),float(p.bounds.y),float(p.bounds.z),
                   float(p.rotation.x),float(p.rotation.y),float(p.rotation.z),
                   float(p.position.x),float(p.position.y),float(p.position.z));
        auto vertex = [&](int n) {
            auto at = [&](int i) { return (n&1 ? 0.5 : -0.5)*m[i] + (n&2 ? 0.5 : -0.5)*m[i+4]
                                       + (n&4 ? 0.5 : -0.5)*m[i+8] + m[i+12]; };
            return sea::Vec3{at(0),at(1),at(2)};
        };
        for (int i=0; i<8; ++i)
            for (int bit : {1,2,4}) if (!(i&bit)) line(vertex(i),vertex(i|bit));
    }
    for (int i=build.placed; i<end; ++i) {
        const auto a = screen(build.piece(hull,i).position);
        const float r = selected==i ? 9 : 5;
        draw->AddCircleFilled(a,r+2,navy);
        draw->AddCircle(a,r,selected==i ? gold : chalk,24,2);
        if (selected==i) draw->AddCircleFilled(a,3,gold);
    }
    if (hover >= 0) {
        ImGui::SetTooltip("Fit %s  /  %.1f kg",p.id.c_str(),p.mass);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) fit(hover);
    }
}

} // namespace shipyard
