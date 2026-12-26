#include "editor_draft.hpp"
#include "history_paint.hpp"
#include "history_transform.hpp"
#include "save_slots.hpp"
#include <limits>
#include <locale>

namespace shipyard {
namespace {
constexpr size_t maxMetadata=2*1024*1024;
constexpr std::string_view signature="ED1 ";

bool validExtras(const sea::ShipConfig& plan) {
    // The yard presents cargo as a floating-point slider.
    return plan.cargoMass>=0 && plan.cargoMass<=std::numeric_limits<float>::max() &&
           plan.name.size()<=maxMetadata && std::none_of(plan.name.begin(),plan.name.end(),
               [](unsigned char c){return c<32 || c==127;});
}

template<int Rows>
bool validSelection(const sea::LayerStack<Rows>& stack) {
    const int count=int(stack.layers.size());
    if (count<1 || count>sea::maxLayers || stack.active<0 || stack.active>=count ||
        stack.focusGroup<0 || stack.focusGroup>sea::maxLayers) return false;
    if (stack.multi && ((stack.multi>>count) || !(stack.multi&(1u<<stack.active)))) return false;
    return !stack.focusGroup || (stack.containsGroup(stack.focusGroup,stack.selected().group) &&
                                 stack.mask()==stack.members(stack.focusGroup));
}

struct Limits {
    int mast,rib;
    explicit Limits(const sea::ShipConfig& plan)
        : mast(std::max(0,int(sea::mastLayout(plan).size())-1)),
          rib(int(sea::ribLayout(plan).size())-2) {}
    int sail(int index) const {return index==sea::jibIndex ? index : std::clamp(index,0,mast);}
};

bool validBuild(const Construction& build,int count) {
    if (build.order.empty()) return !build.placed && build.history.empty();
    if (build.total()!=count || build.placed<0 || build.placed>count) return false;
    std::vector<bool> seen(count);
    for (int index:build.order) {
        if (index<0 || index>=count || seen[index]) return false;
        seen[index]=true;
    }
    // Fitting mirrored planks and completing a step can skip several slots.
    int previous=-1;
    for (int index:build.history) {
        if (index<=previous || index>=build.placed) return false;
        previous=index;
    }
    return true;
}
} // namespace

std::string EditorDraft::encodeState() const {
    if (tool<0 || tool>4 || !validExtras(plan) || !sea::validMasts(plan)) return {};
    // Validate against the blueprint reader without decoding large paintings
    // again or generating a hull from invalid dimensions.
    auto shape=plan;
    shape.paint={};
    auto method=build.tradition;
    if (!readBlueprint(blueprint(shape,method),shape,method)) return {};
    bool starter=build.order.empty();
    if (starter) {
        if (build.placed || !build.history.empty()) return {};
    } else {
        const auto hull=sea::makeShipFromConfig(plan);
        if (!validBuild(build,int(hull.pieces.size()))) return {};
        starter=!build.placed && build.order==sea::buildOrder(hull,build.tradition);
    }
    auto body=blueprint(plan,build.tradition);
    if (body.empty()) return {};
    const Limits bounds(plan);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<signature<<body.size()<<' '<<planning<<' '<<flag<<' '<<sailDown<<' '<<flagDown<<' '<<closeView
       <<' '<<tool<<' '<<bounds.sail(sail)<<' '<<std::clamp(mast,0,bounds.mast)
       <<' '<<std::clamp(rib,1,bounds.rib)<<' '<<plan.hasHelm<<' '<<plan.hasSail
       <<' '<<std::setprecision(17)<<plan.cargoMass<<' '<<std::quoted(plan.name);
    auto selection=[&](const auto& stack) {
        if (!validSelection(stack)) return false;
        out<<' '<<stack.focusGroup<<' '<<stack.multi;
        return true;
    };
    for (const auto& stack:plan.paint.sails) if (!selection(stack)) return {};
    if (!selection(plan.paint.flag)) return {};
    // The untouched order can be regenerated. An undo may leave a custom
    // order even at zero progress, so only abbreviate the actual starter.
    out<<' '<<build.placed<<' '<<(starter ? 0 : build.total());
    if (!starter) for (int index:build.order) out<<' '<<index;
    out<<' '<<build.history.size();
    for (int index:build.history) out<<' '<<index;
    out<<'\n';
    if (!out || out.view().size()>maxMetadata) return {};
    body.insert(0,out.view());
    return body;
}

bool EditorDraft::decodeState(std::string_view bytes,bool historical) {
    if (!bytes.starts_with(signature) || bytes.size()>sea::maxPlanSize+maxMetadata) return false;
    const auto end=bytes.substr(0,maxMetadata).find('\n');
    if (end==bytes.npos || end<signature.size()) return false;
    std::istringstream in{std::string(bytes.substr(signature.size(),end-signature.size()))};
    in.imbue(std::locale::classic());
    const auto body=bytes.substr(end+1);
    EditorDraft next;
    auto& shape=next.plan;
    auto& progress=next.build;
    size_t size;
    bool helm,rig;
    if (!(in>>size>>next.planning>>next.flag>>next.sailDown>>next.flagDown>>next.closeView
            >>next.tool>>next.sail>>next.mast>>next.rib>>helm>>rig>>shape.cargoMass>>std::ws) ||
        size!=body.size() || next.tool<0 || next.tool>4 || in.peek()!='"' ||
        !(in>>std::quoted(shape.name)) || !validExtras(shape) ||
        !readBlueprint(body,shape,progress.tradition)) return false;
    shape.hasHelm=helm;
    shape.hasSail=rig;
    if (!sea::validMasts(shape)) return false;
    const Limits bounds(shape);
    if (next.mast<0 || next.mast>bounds.mast || next.sail!=bounds.sail(next.sail) ||
        next.rib<1 || next.rib>bounds.rib) return false;
    auto selection=[&](auto& stack) {
        int bits;
        if (!(in>>stack.focusGroup>>bits) || bits<0 || bits>=(1<<sea::maxLayers)) return false;
        stack.multi=uint16_t(bits);
        return validSelection(stack);
    };
    for (auto& stack:shape.paint.sails) if (!selection(stack)) return false;
    if (!selection(shape.paint.flag)) return false;

    // History entries contain only a design and the build method. Only
    // the current frame owns a construction order and an installation log.
    const auto hull=historical ? sea::Ship{} : sea::makeShipFromConfig(shape);
    const int count=int(hull.pieces.size());
    int slots,undos;
    if (!(in>>progress.placed>>slots) || (slots!=0 && slots!=count)) return false;
    progress.order.resize(slots);
    for (int& index:progress.order) if (!(in>>index)) return false;
    if (!(in>>undos) || undos<0 || undos>count) return false;
    progress.history.resize(undos);
    for (int& index:progress.history) if (!(in>>index)) return false;
    if (in.peek()!=std::char_traits<char>::eof() || !validBuild(progress,count)) return false;
    if (!historical && !slots) progress.start(hull,progress.tradition);
    *this=std::move(next);
    return true;
}

namespace {
// ED2 keeps a small ED1 geometry record per frame followed by one shared
// painting archive. Series are stored nearest edit first on both branches.
constexpr std::string_view historySignature="ED2 ";
// ED3 adds one painter session to the current frame.
constexpr std::string_view sessionSignature="ED3 ";
// ED4 attaches a sparse set of removed sails to the history. Their artwork
// still lives exclusively in the shared history paint archive.
constexpr std::string_view sailSignature="ED4 ";
constexpr size_t clothLimit=4*1024*1024+1024;
constexpr size_t sessionLimit=clothCount*clothLimit;

bool validTargets(const PaintSession& painter,const Limits& bounds) {
    for (int i=bounds.mast+1;i<sea::jibIndex;++i)
        if (!painter.parked[i].empty()) return false;
    return true;
}
constexpr size_t maxFrameSize=2*maxMetadata;

bool validBoard(const Board& b) {
    return b.bay>=0 && b.bay<19 && b.row>=0 && b.row<sea::strakeCount && (b.side==-1 || b.side==1);
}

bool validSelections(const sea::Paint& art) {
    for (const auto& stack:art.sails) if (!validSelection(stack)) return false;
    return validSelection(art.flag);
}

std::string_view line(std::string_view& bytes) {
    const auto n=bytes.substr(0,2048).find('\n');
    if (n==bytes.npos) return {};
    auto text=bytes.substr(0,n);
    bytes.remove_prefix(n+1);
    return text;
}

// Each branch starts at the open plan and runs nearest step first. Only
// sails present in the destination but absent from the preceding frame
// may have saved state. An insertion on one branch is a removal on the other.
template<class Draft,class Visit>
bool visitChanges(Draft& draft,Visit visit) {
    for (auto* branch:{&draft.undo,&draft.redo}) {
        auto current=sea::mastLayout(draft.plan);
        for (auto it=branch->rbegin();it!=branch->rend();++it) {
            auto next=sea::mastLayout(it->plan);
            if (std::max(current.size(),next.size())>sea::jibIndex ||
                !visit(*it,int(next.size())-int(current.size()))) return false;
            const int at=it->sails.at;
            if (at!=-1) {
                const auto& smaller=next.size()<current.size() ? next : current;
                const auto& larger=next.size()<current.size() ? current : next;
                if (at<0 || at>int(smaller.size()) || smaller.size()==larger.size()) return false;
                // Presets can add or drop several sails at the end. A gap in
                // the middle must agree with the surviving mast positions.
                if (at<int(smaller.size()) &&
                    (larger.size()!=smaller.size()+1 ||
                     !std::equal(smaller.begin(),smaller.begin()+at,larger.begin()) ||
                     !std::equal(smaller.begin()+at,smaller.end(),larger.begin()+at+1))) return false;
            }
            current=std::move(next);
        }
    }
    return true;
}

bool writeChanges(const EditorDraft& draft,std::string& result) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    bool any=false;
    if (!visitChanges(draft,[&](const EditorEdit& frame,int added) {
        const auto& change=frame.sails;
        any|=!change.empty();
        out<<change.at<<'\n';
        for (int i=0;i<sea::jibIndex;++i) {
            const auto& memory=change.removed[i];
            if (change.at<0 || i<change.at || i-change.at>=added) {
                if (memory) return false;
                continue;
            }
            if (!memory) { out<<"0\n"; continue; }
            const auto record=memory->encodeSail(frame.plan.paint,i);
            if (record.empty() || record.size()>clothLimit) return false;
            out<<record.size()<<'\n'<<record;
        }
        return out && out.view().size()<SaveSlots::maxPayload;
    })) return false;
    if (any) result=std::move(out).str();
    return true;
}

bool readChanges(EditorDraft& draft,std::string_view bytes) {
    auto number=[&](auto& value) {
        std::istringstream in{std::string(line(bytes))};
        in.imbue(std::locale::classic());
        return (in>>value) && in.eof();
    };
    bool any=false;
    return visitChanges(draft,[&](EditorEdit& frame,int added) {
        auto& change=frame.sails;
        if (!number(change.at) || change.at < -1 || change.at>=sea::jibIndex) return false;
        if (change.at==-1) return true;
        any=true;
        if (change.at+added>sea::jibIndex) return false;
        for (int i=change.at;i<change.at+added;++i) {
            size_t size;
            if (!number(size) || size>clothLimit || size>bytes.size()) return false;
            if (!size) continue;
            auto memory=std::make_shared<ClothMemory>();
            if (!memory->decodeSail(bytes.substr(0,size),frame.plan.paint,i)) return false;
            change.removed[i]=std::move(memory);
            bytes.remove_prefix(size);
        }
        return true;
    }) && any && bytes.empty();
}
} // namespace

std::string EditorDraft::encode() const {
    if (!painter && undo.empty() && redo.empty() && board==Board{} && !transform.active() && paintView==PaintView{})
        return encodeState();
    if (undo.size()+redo.size()>historyLimit || !paintView.valid()) return {};

    std::string changes;
    if (!writeChanges(*this,changes)) return {};
    std::ostringstream meta;
    meta.imbue(std::locale::classic());
    const auto& orbit=paintView.orbit;
    const auto format=!changes.empty() ? sailSignature : painter ? sessionSignature : historySignature;
    meta<<format<<undo.size()<<' '<<redo.size()<<' '<<std::setprecision(std::numeric_limits<float>::max_digits10)
        <<orbit.yaw<<' '<<orbit.elevation<<' '<<orbit.zoom<<' '<<orbit.manual
        <<' '<<paintView.panX<<' '<<paintView.panY;
    std::string session;
    if (painter) {
        const Limits bounds(plan);
        if (!validSelections(plan.paint) || !validTargets(*painter,bounds)) return {};
        session=painter->encode(plan.paint,flag,bounds.sail(sail));
        if (session.empty() || session.size()>sessionLimit) return {};
    }
    if (painter || !changes.empty()) meta<<' '<<session.size();
    if (!changes.empty()) meta<<' '<<changes.size();
    meta<<'\n'<<session<<changes;
    std::vector<const sea::Paint*> art;
    auto append=[&](const auto& frame) {
        if (!validBoard(frame.board) || !validSelections(frame.plan.paint)) return false;
        EditorDraft state;
        state.plan=frame.plan;
        state.plan.paint={};
        state.rib=frame.rib;
        state.mast=frame.mast;
        state.sail=frame.sail;
        state.flag=frame.flag;
        if constexpr (std::is_same_v<std::decay_t<decltype(frame)>,EditorDraft>) {
            state.planning=planning;
            state.tool=tool;
            state.sailDown=sailDown;
            state.flagDown=flagDown;
            state.closeView=closeView;
            state.build=build;
        } else state.build.tradition=frame.method;
        const auto body=state.encodeState();
        const auto controls=encodeHistoryTransform(frame.transform);
        if (body.empty() || body.size()>maxFrameSize || controls.empty()) return false;
        if (frame.transform.active()) {
            // Verify that the frame still owns the matching sources before
            // publishing controls that depend on their exact placement.
            LayerTransform restored;
            if (!decodeHistoryTransform(controls,frame.plan.paint,frame.flag,frame.sail,restored)) return false;
        }
        meta<<body.size()<<' '<<frame.board.bay<<' '<<frame.board.row<<' '<<frame.board.side
            <<' '<<controls<<'\n'<<body;
        art.push_back(&frame.plan.paint);
        return meta && meta.view().size()<SaveSlots::maxPayload;
    };
    if (!append(*this)) return {};
    for (const auto* branch:{&undo,&redo})
        for (auto i=branch->rbegin();i!=branch->rend();++i)
            if (!append(*i)) return {};
    auto pixels=encodeHistoryPaint(art,painter ? &painter->layerMemories : nullptr);
    if (pixels.empty() || pixels.size()+meta.view().size()>SaveSlots::maxPayload) return {};
    pixels.insert(0,meta.view());
    return pixels;
}

std::string EditorDraft::encodeRecovery(bool& shortened) const {
    shortened=false;
    auto bytes=encode();
    if (!bytes.empty() || (undo.empty() && redo.empty())) return bytes;
    // A very large history must not stop automatic recovery of new work.
    // Keep the nearest states on both sides and leave the live stacks intact.
    // Manual saves always require the entire history.
    auto recent=*this;
    while (!recent.undo.empty() || !recent.redo.empty()) {
        const size_t keep=std::max(recent.undo.size(),recent.redo.size())/2;
        for (auto* branch:{&recent.undo,&recent.redo})
            if (branch->size()>keep) branch->erase(branch->begin(),branch->end()-keep);
        bytes=recent.encode();
        if (!bytes.empty()) {
            shortened=true;
            return bytes;
        }
    }
    return {};
}

bool EditorDraft::decode(std::string_view bytes) {
    if (bytes.starts_with(signature)) return decodeState(bytes);
    const bool hasChanges=bytes.starts_with(sailSignature);
    const bool hasSession=bytes.starts_with(sessionSignature);
    if ((!hasChanges && !hasSession && !bytes.starts_with(historySignature)) ||
        bytes.size()>SaveSlots::maxPayload) return false;
    bytes.remove_prefix(historySignature.size());
    std::istringstream header{std::string(line(bytes))};
    header.imbue(std::locale::classic());
    size_t past,future,sessionSize=0,changeSize=0;
    PaintView view;
    auto& orbit=view.orbit;
    if (!(header>>past>>future>>orbit.yaw>>orbit.elevation>>orbit.zoom>>orbit.manual>>view.panX>>view.panY) ||
        !view.valid() || past>historyLimit || future>historyLimit-past) return false;
    if ((hasSession || hasChanges) && (!(header>>sessionSize) || (hasSession && !sessionSize) ||
        sessionSize>sessionLimit || sessionSize>bytes.size())) return false;
    if (hasChanges && (!(header>>changeSize) || !changeSize || changeSize>bytes.size()-sessionSize))
        return false;
    if (!header.eof()) return false;
    const auto session=bytes.substr(0,sessionSize);
    bytes.remove_prefix(sessionSize);
    const auto changes=bytes.substr(0,changeSize);
    bytes.remove_prefix(changeSize);

    EditorDraft next;
    std::vector<sea::Paint*> art;
    std::vector<std::string> controls;
    static const auto emptyPaint=" "+sea::encodePaint({});
    auto read=[&](EditorDraft& state,bool historical) {
        std::istringstream input{std::string(line(bytes))};
        input.imbue(std::locale::classic());
        size_t size;
        Board b;
        auto& token=controls.emplace_back();
        if (!(input>>size>>b.bay>>b.row>>b.side>>token) || !input.eof() ||
            !validBoard(b) || size>maxFrameSize || size>bytes.size()) return false;
        const auto body=bytes.substr(0,size);
        if (!body.ends_with(emptyPaint) || !state.decodeState(body,historical)) return false;
        bytes.remove_prefix(size);
        state.board=b;
        return true;
    };
    if (!read(next,false)) return false;
    next.paintView=view;
    art.push_back(&next.plan.paint);
    next.undo.resize(past);
    next.redo.resize(future);
    for (auto* branch:{&next.undo,&next.redo}) {
        for (auto i=branch->rbegin();i!=branch->rend();++i) {
            EditorDraft state;
            if (!read(state,true)) return false;
            *i={std::move(state.plan),state.build.tradition,state.rib,state.mast,state.board,state.sail,state.flag,{}};
            art.push_back(&i->plan.paint);
        }
    }
    LayerMemories layers;
    if (!decodeHistoryPaint(bytes,art,sessionSize ? &layers : nullptr)) return false;
    size_t index=0;
    auto restore=[&](auto& frame) {
        return validSelections(frame.plan.paint) &&
            decodeHistoryTransform(controls[index++],frame.plan.paint,frame.flag,frame.sail,frame.transform);
    };
    if (!restore(next)) return false;
    if (sessionSize && (!next.painter.emplace().decode(session,next.plan.paint,next.flag,next.sail) ||
                       !validTargets(*next.painter,Limits(next.plan)))) return false;
    if (next.painter) next.painter->layerMemories=std::move(layers);
    for (auto* branch:{&next.undo,&next.redo})
        for (auto i=branch->rbegin();i!=branch->rend();++i)
            if (!restore(*i)) return false;
    if (hasChanges && !readChanges(next,changes)) return false;
    *this=std::move(next);
    return true;
}

} // namespace shipyard
