// Each grid cell names a real plank between two frames. The drawing and
// the open joints on the stocks share one selection and bend operation.
#include "yard_ui.hpp"
#include <imgui.h>
#include <cstdio>

namespace shipyard {
namespace {
constexpr auto brass=IM_COL32(255,207,125,255), seafoam=IM_COL32(132,229,209,255);
constexpr auto ink=IM_COL32(7,44,57,255), warning=IM_COL32(255,134,99,255);
constexpr double bendIncrements[]={.01,.02,.05,0};

sea::PlankBend selected(const Workbench& y) {
    return sea::plankBend(y.refit.shape,y.board.bay,y.board.row,y.board.side);
}

int openSlot(const Workbench& y, Board board) {
    const auto& work=y.build;
    const int last=work.placed+work.choices(y.refit.hull);
    for (int i=work.placed;i<last;++i)
        if (board.matches(work.piece(y.refit.hull,i))) return i;
    return -1;
}

void setCurve(Workbench& yard,sea::PlankBend b) {
    b.bow=std::clamp(b.bow,-sea::maxBow,sea::maxBow);
    b.twist=std::clamp(b.twist,-sea::maxTwist,sea::maxTwist);
    // Never re-bend a board already fastened on the opposite side.
    const bool paired=yard.mirror && (yard.planning ||
        openSlot(yard,{b.bay,b.strake,-b.side})>=0);
    sea::setPlankBend(yard.refit.shape,b,paired);
}

void boardMap(Workbench& y,const std::vector<sea::Rib>& ribs) {
    const auto& shape=y.refit.shape;
    const auto pos=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x, h=y.planning?146:115;
    ImGui::InvisibleButton("##shell",{w,h});
    const auto mouse=ImGui::GetIO().MousePos;
    auto* d=ImGui::GetWindowDrawList();
    auto x=[&](double u) {return pos.x+9+float(u)*(w-18);};
    auto edge=[&](double u,int row) {
        const float rise=float(2*u-1);
        return pos.y+h-9-row*(h-45)/4-rise*rise*10;
    };
    d->AddRectFilled(pos,{pos.x+w,pos.y+h},ink,5);
    d->AddText({pos.x+8,pos.y+4},brass,"STERN");
    d->AddText({pos.x+w-36,pos.y+4},brass,"BOW");
    d->AddText({pos.x+w/2-36,pos.y+4},seafoam,"1 m grid");
    for (int i=0;i<=int(shape.length);++i) {
        const float at=x(i/shape.length);
        d->AddLine({at,pos.y+21},{at,pos.y+h-3},IM_COL32(200,235,229,70),i%5?1:2);
    }
    for (int bay=0;bay+1<int(ribs.size());++bay) {
        const auto a=ribs[bay].u,b=ribs[bay+1].u;
        const float left=x(a),right=x(b);
        for (int row=0;row<sea::strakeCount;++row) {
            Board here{bay,row,y.board.side};
            const bool open=y.planning || openSlot(y,here)>=0;
            const double u=std::clamp(double((mouse.x-x(0))/(w-18)),a,b);
            const bool hover=ImGui::IsItemHovered() && mouse.x>=left && mouse.x<right &&
                mouse.y>edge(u,row+1) && mouse.y<=edge(u,row);
            if (hover) {
                if (!open) ImGui::SetTooltip("Fit an open plank on the highlighted course.");
                else {
                    ImGui::SetTooltip("Bay %d   Row %d   %.2f m between frames",bay+1,row+1,(b-a)*shape.length);
                    if (ImGui::IsMouseClicked(0)) y.board=here;
                }
            }
            const auto bend=sea::plankBend(shape,bay,row,here.side);
            const bool adjusted=bend.bow || bend.twist;
            const bool bad=!shape.bends.empty() && sea::plankFit(y.refit.hull,bend).strain>.1;
            const bool focus=y.board.bay==bay && y.board.row==row;
            const ImVec2 p0{left+1,edge(a,row+1)+1}, p1{right-1,edge(b,row+1)+1};
            const ImVec2 p2{right-1,edge(b,row)-1},p3{left+1,edge(a,row)-1};
            auto fill=adjusted ? IM_COL32(118,89,49,240) : IM_COL32(42,109,117,175);
            if (bad) fill=IM_COL32(152,65,46,232);
            if (!open) fill=IM_COL32(35,65,74,162);
            d->AddQuadFilled(p0,p1,p2,p3,fill);
            d->AddQuad(p0,p1,p2,p3,focus?brass:bad?warning:open?seafoam:IM_COL32(60,90,102,255),focus?2.7f:1);
            if (focus || adjusted || (hover&&open))
                d->AddCircleFilled({(left+right)/2,(p0.y+p2.y)/2},focus?4:2.5f,focus?brass:bad?warning:seafoam);
        }
    }
}
} // namespace

int Workbench::nextSlot() const {
    if (planning || build.complete()) return build.placed;
    const int slot=openSlot(*this,board);
    return slot<0?build.placed:slot;
}

void Workbench::plankPanel() {
    auto& plan=refit.shape;
    const auto ribs=sea::ribLayout(plan);
    board.bay=std::clamp(board.bay,0,int(ribs.size())-2);
    if (!planning && openSlot(*this,board)<0) {
        const auto& p=build.piece(refit.hull,build.placed);
        board={p.bay,p.strake,p.position.x<0?-1:1};
    }
    for (int side : {-1,1}) {
        if (side==1) ImGui::SameLine();
        const bool active=side==board.side;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.11f,.47f,.46f,1));
        int available=board.bay;
        if (!planning && openSlot(*this,{available,board.row,side})<0) {
            available=-1;
            for (int b=0;b<int(ribs.size())-1;++b)
                if (openSlot(*this,{b,board.row,side})>=0) { available=b; break; }
        }
        ImGui::BeginDisabled(available<0);
        if (ImGui::Button(side<0?"Port":"Starboard")) { board.side=side; board.bay=available; }
        ImGui::EndDisabled();
        if (active) ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Mirror",&mirror);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy bends and placement to the opposite side.");
    ImGui::SameLine();
    if (planning) ImGui::Checkbox("Isolate",&isolate);
    else {
        ImGui::SetNextItemWidth(92);
        ImGui::Combo("##snap",&bendPitch,"1 cm\0" "2 cm\0" "5 cm\0Free\0");
    }
    if (planning) ImGui::TextUnformatted("Select a plank. The ends stay on the ribs.");
    boardMap(*this,ribs);
    auto b=selected(*this);
    const auto f=sea::plankFit(refit.hull,b);
    ImGui::Text("Bay %02d   Row %d   %.2f m   Gap %.1f cm",board.bay+1,board.row+1,f.length,100*f.gap);
    auto slider=[&](const char* label,double& value,float limit) {
        float cm=float(100*value);
        ImGui::SetNextItemWidth(-83);
        if (ImGui::SliderFloat(label,&cm,-limit,limit,"%+.1f cm",ImGuiSliderFlags_AlwaysClamp)) {
            value=snap(cm/100.,bendIncrements[bendPitch]);
            setCurve(*this,b);
        }
    };
    slider("Bend",b.bow,20);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Push the middle out or in relative to the smooth hull.");
    slider("Twist",b.twist,10);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Move the upper edge out and the lower edge in, or reverse.");
    if (ImGui::Button("Fit to ribs")) setCurve(*this,{b.bay,b.strake,b.side});
    ImGui::SameLine();
    if (ImGui::Button("Match seams")) {
        const auto lower=sea::plankBend(plan,b.bay,b.strake-1,b.side);
        const auto upper=sea::plankBend(plan,b.bay,b.strake+1,b.side);
        const double lo=lower.bow+lower.twist, hi=upper.bow-upper.twist;
        b.bow=(lo+hi)/2;
        b.twist=(hi-lo)/2;
        setCurve(*this,b);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match the edges to neighbouring boards within bending limits.");
    if (planning) {
        ImGui::SameLine();
        ImGui::BeginDisabled(plan.bends.empty());
        if (ImGui::Button("Fair all")) plan.bends.clear();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Steam all boards to the smooth rib curves.");
    }
}

// Show edge offsets from the fair surface. Endpoints are constrained to
// the frames. The gold and teal handles control the two seams independently.
void Workbench::bendingForm() {
    auto b=selected(*this);
    auto f=sea::plankFit(refit.hull,b);
    ImGui::TextColored({1,.8f,.48f,1},"BAY %02d   /   ROW %d",board.bay+1,board.row+1);
    ImGui::TextDisabled("Drag either edge at centre");
    const auto a=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x,h=172,scale=175;
    auto* d=ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("##bendForm",{w,h});
    d->AddRectFilled(a,{a.x+w,a.y+h},ink,5);
    const float x=a.x+w/2, y=a.y+h/2;
    for (int j=-7;j<=7;++j) {
        const float at=y+j*scale*.05f;
        d->AddLine({a.x+6,at},{a.x+w-6,at},IM_COL32(167,231,221,j?42:116));
    }
    for (int side : {-1,1}) {
        const float at=x+side*(w/2-16);
        d->AddLine({at,a.y+8},{at,a.y+h-8},IM_COL32(194,151,97,185),6);
    }
    auto pt=[&](double t,int edge) {
        const double arch=4*t*(1-t);
        return ImVec2(a.x+16+float(t)*(w-32),y-24*edge-scale*float((b.bow+edge*b.twist)*arch*arch));
    };
    auto mouse=ImGui::GetIO().MousePos;
    if (ImGui::IsItemActivated()) {
        dragEdge=std::abs(mouse.y-pt(.5,1).y)<std::abs(mouse.y-pt(.5,-1).y);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0,1)) {
        int edge=dragEdge?1:-1;
        const double keep=b.bow-edge*b.twist;
        const double offset=snap((y-24*edge-mouse.y)/scale,bendIncrements[bendPitch]);
        b.bow=(offset+keep)/2;
        b.twist=edge*(offset-keep)/2;
        setCurve(*this,b);
        b=selected(*this);
    }
    for (int j=0;j<sea::plankSections;++j) {
        const double l=double(j)/sea::plankSections, r=double(j+1)/sea::plankSections;
        d->AddQuadFilled(pt(l,1),pt(r,1),pt(r,-1),pt(l,-1),IM_COL32(198,139,75,110));
        for (int edge : {-1,1}) d->AddLine(pt(l,edge),pt(r,edge),edge>0?brass:seafoam,2);
    }
    for (int edge : {-1,1}) {
        const auto p=pt(.5,edge);
        d->AddCircleFilled(p,6,ink);
        d->AddCircle(p,6,edge>0?brass:seafoam,20,2.5f);
    }
    d->AddText({a.x+28,a.y+5},seafoam,"OUT");
    d->AddText({a.x+28,a.y+h-21},seafoam,"IN");
    ImGui::Text("Fair bend  %+.1f cm",100*f.nominal);
    ImGui::Text("Seam gap   %.1f cm",100*f.gap);
    ImGui::TextColored(f.strain>.1?ImVec4(1,.5f,.4f,1):ImVec4(.5f,.92f,.8f,1),
                       "Fitting strain   %.0f%%",100*f.strain);
}
} // namespace shipyard
