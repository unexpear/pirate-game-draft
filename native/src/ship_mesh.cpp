// Sea Trial — lit ship meshes (Milestone 0+1). Public domain (Unlicense).
#include "ship_mesh.h"

#include "ship_model.hpp"
#include "paint_tools.hpp"
#include "paint_projection.hpp"
#include "layer_raster.hpp"
#include "shipyard.hpp"
#include "town.hpp"
#include "shadow_gpu.h"

#include <bgfx/bgfx.h>
#include <bx/math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>

#include "shader_program.h"
#include "vs_mesh.sc.bin.h"
#include "fs_mesh.sc.bin.h"
#include "vs_paint.sc.bin.h"
#include "fs_paint.sc.bin.h"
#include "vs_town.sc.bin.h"
#include "vs_town_shadow.sc.bin.h"
#include "fs_shadow.sc.bin.h"

namespace {

struct MeshVertex { float x, y, z, nx, ny, nz; };

// Unit cube [-0.5, 0.5], 4 verts per face with the face normal (flat shading).
const MeshVertex kCube[24] = {
    // +X
    { 0.5f,-0.5f,-0.5f, 1,0,0}, { 0.5f, 0.5f,-0.5f, 1,0,0}, { 0.5f, 0.5f, 0.5f, 1,0,0}, { 0.5f,-0.5f, 0.5f, 1,0,0},
    // -X
    {-0.5f,-0.5f, 0.5f,-1,0,0}, {-0.5f, 0.5f, 0.5f,-1,0,0}, {-0.5f, 0.5f,-0.5f,-1,0,0}, {-0.5f,-0.5f,-0.5f,-1,0,0},
    // +Y
    {-0.5f, 0.5f,-0.5f, 0,1,0}, {-0.5f, 0.5f, 0.5f, 0,1,0}, { 0.5f, 0.5f, 0.5f, 0,1,0}, { 0.5f, 0.5f,-0.5f, 0,1,0},
    // -Y
    {-0.5f,-0.5f, 0.5f, 0,-1,0},{-0.5f,-0.5f,-0.5f, 0,-1,0},{ 0.5f,-0.5f,-0.5f, 0,-1,0},{ 0.5f,-0.5f, 0.5f, 0,-1,0},
    // +Z
    {-0.5f,-0.5f, 0.5f, 0,0,1}, { 0.5f,-0.5f, 0.5f, 0,0,1}, { 0.5f, 0.5f, 0.5f, 0,0,1}, {-0.5f, 0.5f, 0.5f, 0,0,1},
    // -Z
    { 0.5f,-0.5f,-0.5f, 0,0,-1},{-0.5f,-0.5f,-0.5f, 0,0,-1},{-0.5f, 0.5f,-0.5f, 0,0,-1},{ 0.5f, 0.5f,-0.5f, 0,0,-1},
};
const uint16_t kIdx[36] = {
    0,1,2, 0,2,3,      4,5,6, 4,6,7,
    8,9,10, 8,10,11,   12,13,14, 12,14,15,
    16,17,18, 16,18,19, 20,21,22, 20,22,23,
};

bgfx::VertexLayout s_layout;
bgfx::VertexBufferHandle s_vbh = BGFX_INVALID_HANDLE;
bgfx::IndexBufferHandle s_ibh = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle s_prog = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_color = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_lightDir = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_mat = BGFX_INVALID_HANDLE;

bgfx::ProgramHandle s_townProgram = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle s_townShadow = BGFX_INVALID_HANDLE;
bgfx::VertexBufferHandle s_instances = BGFX_INVALID_HANDLE;

bool s_depthPass = false;
constexpr uint64_t kTwoSided = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                             | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA;

// Both passes use the exact same model matrices, including sail animation.
// Thin panels cast from both sides. Only lit draws sample the shadow map.
void submitMesh(uint16_t viewId, const float* model, const float* color, float mat,
                uint64_t litState, float aspect = 1) {
    bgfx::setTransform(model);
    if (s_depthPass) {
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
        bgfx::submit(viewId, shadow::program());
        return;
    }
    const float light[4] = { 0.42f, 0.68f, -0.55f, 0.0f };
    const float material[4] = { mat, 0, 1, aspect };
    bgfx::setUniform(u_lightDir, light);
    bgfx::setUniform(u_color, color);
    bgfx::setUniform(u_mat, material);
    shadow::bindRead(4);
    bgfx::setState(litState);
    bgfx::submit(viewId, s_prog);
}

void submitBox(uint16_t viewId, const float* model, const float* color, float mat,
               uint64_t litState = kTwoSided | BGFX_STATE_CULL_CCW) {
    bgfx::setVertexBuffer(0, s_vbh);
    bgfx::setIndexBuffer(s_ibh);
    submitMesh(viewId, model, color, mat, litState);
}

// A common dynamic triangle stream for the fitted planks and sails.
// Keep winding outward even on the mirrored port side.
struct Surface {
    std::vector<MeshVertex> vertices;
    void triangle(bx::Vec3 a, bx::Vec3 b, bx::Vec3 c, bx::Vec3 outward) {
        auto n = bx::cross(bx::sub(b, a), bx::sub(c, a));
        if (bx::dot(n, n) < 1e-12f) return;
        n = bx::normalize(n);
        if (bx::dot(n, outward) < 0) {
            std::swap(b, c);
            n = bx::mul(n, -1.0f);
        }
        for (const auto& v : {a, b, c}) vertices.push_back({v.x, v.y, v.z, n.x, n.y, n.z});
    }
    void quad(bx::Vec3 a, bx::Vec3 b, bx::Vec3 c, bx::Vec3 d, bx::Vec3 outward) {
        triangle(a, b, c, outward);
        triangle(a, c, d, outward);
    }
    void draw(uint16_t viewId, const float* root, uint32_t rgb, float material = 1, float aspect = 1) const {
        const uint32_t count = uint32_t(vertices.size());
        if (!count || bgfx::getAvailTransientVertexBuffer(count, s_layout) < count) return;
        bgfx::TransientVertexBuffer buffer;
        bgfx::allocTransientVertexBuffer(&buffer, count, s_layout);
        std::memcpy(buffer.data, vertices.data(), vertices.size() * sizeof(MeshVertex));
        bgfx::setVertexBuffer(0, &buffer);
        const float color[4] = {float(rgb >> 16) / 255, float((rgb >> 8) & 255) / 255,
                                float(rgb & 255) / 255, 1};
        const auto state = material == 1 ? kTwoSided | BGFX_STATE_CULL_CCW : kTwoSided;
        submitMesh(viewId, root, color, material, state, aspect);
    }
};

// Which procedural surface a hull piece wears: rope/blocks stay flat, the rest
// is planked timber.
float pieceMat(const sea::Piece& p) {
    if (p.type == "line" || p.type == "block") return 0.0f;
    return 1.0f;
}

void pieceColor(const sea::Piece& p, float out[4]) {
    auto set = [&](float r, float g, float b) { out[0] = r; out[1] = g; out[2] = b; out[3] = 1.0f; };
    if (p.damage >= 1.0) set(0.11f, 0.11f, 0.13f);          // destroyed
    else if (p.damage > 0.0) set(0.67f, 0.22f, 0.18f);      // damaged
    else if (p.type == "stem" || p.type == "sternpost") set(0.48f, 0.33f, 0.19f); // backbone posts
    else if (p.type == "mast" || p.type == "bowsprit") set(0.62f, 0.49f, 0.32f);  // pine spars
    else if (p.type == "line") set(0.16f, 0.12f, 0.09f);    // rope / rigging
    else if (p.type == "block") set(0.24f, 0.18f, 0.12f);  // blocks / pulleys
    else if (p.type == "helm" || p.type == "capstan") set(0.44f, 0.32f, 0.20f);   // fittings
    else if (p.type == "keel" || p.type == "rib") set(0.50f, 0.34f, 0.20f); // structural
    else if (p.type == "deck") set(0.66f, 0.48f, 0.29f);    // deck
    else set(0.66f, 0.47f, 0.28f);                          // plank (warm oak, lifted off near-black)
}

void submitInstances(uint16_t viewId) {
    if (s_depthPass) {
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
        bgfx::submit(viewId, s_townShadow);
    } else {
        const float light[4] = { 0.42f, 0.68f, -0.55f, 0.0f };
        bgfx::setUniform(u_lightDir, light);
        shadow::bindRead(4);
        bgfx::setState(kTwoSided | BGFX_STATE_CULL_CCW);
        bgfx::submit(viewId, s_townProgram);
    }
}

// Small moving assemblies use the same instancing shader as the town. All
// transforms here include the parent rotation so the normals rotate too.
class Parts {
    std::vector<town::Box> boxes;
    const float* root;

public:
    explicit Parts(const float* matrix) : root(matrix) { boxes.reserve(96); }

    void add(uint32_t color, float x, float y, float z, float w, float h, float d,
             float rx = 0, float ry = 0, float rz = 0, float mat = 0) {
        float local[16];
        bx::mtxSRT(local, w, h, d, rx, ry, rz, x, y, z);
        auto& part = boxes.emplace_back();
        bx::mtxMul(part.transform.data(), local, root);
        part.r = float((color >> 16) & 255) / 255;
        part.g = float((color >> 8) & 255) / 255;
        part.b = float(color & 255) / 255;
        part.mat = mat;
    }

    void beam(uint32_t color, bx::Vec3 a, bx::Vec3 b, float width, float height) {
        const auto mid = bx::mul(bx::add(a, b), 0.5f);
        const auto axis = bx::sub(b, a);
        const float length = bx::length(axis);
        if (length < 0.001f) return;
        add(color, mid.x, mid.y, mid.z, width, height, length + 0.018f,
            std::atan2(axis.y, axis.z), std::atan2(-axis.x, std::hypot(axis.y, axis.z)));
    }

    void draw(uint16_t viewId) const {
        const uint32_t count = uint32_t(boxes.size());
        if (!count) return;
        constexpr uint16_t stride = sizeof(town::Box);
        if (bgfx::getAvailInstanceDataBuffer(count, stride) < count) {
            for (const auto& p : boxes)
                ship_mesh::renderBoxTransform(viewId, p.transform.data(), p.r, p.g, p.b, p.mat);
            return;
        }
        bgfx::InstanceDataBuffer data;
        bgfx::allocInstanceDataBuffer(&data, count, stride);
        std::memcpy(data.data, boxes.data(), count * stride);
        float identity[16];
        bx::mtxIdentity(identity);
        bgfx::setTransform(identity);
        bgfx::setVertexBuffer(0, s_vbh);
        bgfx::setIndexBuffer(s_ibh);
        bgfx::setInstanceDataBuffer(&data);
        submitInstances(viewId);
    }
};

bx::Vec3 vertex(sea::Vec3 p) { return {float(p.x), float(p.y), float(p.z)}; }

// The plank edges share normals at each chine. Offsetting both neighbours
// by the same amount closes the seam on both faces of the 10 cm shell.
bx::Vec3 shellNormal(int edge, int side) {
    constexpr float across[] = {0.20f, 0.46f, 0.84f, 1.0f, 1.0f};
    static_assert(sea::strakeCount == 4);
    const float x = across[edge];
    return {side * x, -std::sqrt(1 - x*x), 0};
}

void plank(Surface& oak, Parts& fittings, const sea::Ship& ship, const sea::Piece& p, int row) {
    const int side = p.position.x < 0 ? -1 : 1;
    const auto normal = shellNormal(row, side);
    for (int section = 0; section < sea::plankSections; ++section) {
        const auto corners = sea::plankCorners(ship, p, section);
        const std::array center{vertex(corners[0]), vertex(corners[1]), vertex(corners[2]), vertex(corners[3])};
        auto outside = center, inside = center;
        for (int j = 0; j < 4; ++j) {
            const auto offset = bx::mul(shellNormal(row + (j >= 2), side), 0.05f);
            outside[j] = bx::add(center[j], offset);
            inside[j] = bx::sub(center[j], offset);
        }
        oak.quad(outside[0], outside[1], outside[2], outside[3], normal);
        oak.quad(inside[0], inside[1], inside[2], inside[3], bx::mul(normal, -1.0f));
        oak.quad(inside[0], outside[0], outside[1], inside[1], {0,-1,0});
        oak.quad(inside[3], outside[3], outside[2], inside[2], {0,1,0});
        if (section == 0)
            oak.quad(inside[0], outside[0], outside[3], inside[3], {0,0,-1});
        if (section + 1 == sea::plankSections)
            oak.quad(inside[1], outside[1], outside[2], inside[2], {0,0,1});
        if (row == sea::strakeCount - 1) {
            // Capping rail above the bulwarks and a rubbing strake below.
            fittings.beam(0x754422, vertex(corners[3]), vertex(corners[2]), 0.17f, 0.09f);
            fittings.beam(0x462b20, outside[0], outside[1], 0.082f, 0.076f);
        }
    }
}

void frame(Parts& parts, const sea::Ship& ship, const sea::Piece& rib, const sea::Piece* deck) {
    const double u = std::clamp(rib.position.z / ship.bounds.length + 0.5, 0.0, 1.0);
    const uint32_t timber = rib.damage > 0 ? 0x993829 : rib.material == "pine" ? 0xb18348
                          : rib.material == "teak" ? 0x5b3323 : 0x84502c;
    const float deckBase = float(ship.bounds.depth * 0.03 - 0.04);
    for (int side : {-1, 1}) {
        // Floor timber to lower futtock to top timber. The frame follows
        // the inside of the hull through the bend of the bilge.
        auto at = [&](int edge) {
            auto p = vertex(sea::strakeEdge(ship, u, edge, side));
            p = bx::sub(p, bx::mul(shellNormal(edge, side), 0.109f));
            if (edge == 0) p.x = 0;
            return p;
        };
        auto start = at(0);
        for (int i = 1; i <= sea::strakeCount; ++i) {
            auto end = at(i);
            if (i == sea::strakeCount) end.y -= 0.065f;
            parts.beam(timber, start, end, 0.125f, 0.13f);
            start = end;
        }
        const auto sidePoint = at(sea::strakeCount - 1);
        const float span = std::abs(sidePoint.x);
        if (span < 0.36f) continue;
        const float knee = std::min(0.45f, span * 0.43f);
        const float z = float(rib.position.z);
        parts.beam(timber, {sidePoint.x, deckBase - knee, z},
                   {sidePoint.x - side * knee, deckBase - 0.07f, z}, 0.12f, 0.12f);
        if (deck && std::abs(z - deck->position.z) < deck->bounds.z / 2)
            parts.add(timber, sidePoint.x * 0.5f, deckBase - 0.075f, z, span, 0.15f, 0.15f);
    }
}

// The hinges follow the rake of the sternpost. Positive helm sends
// the blade to starboard and swings the tiller in the opposite direction.
void rudderAssembly(uint16_t viewId, const float* root, const sea::Piece& post,
                    float rudder, float length, float depth) {
    float rake[16], turn[16], hinge[16], mounted[16];
    bx::mtxSRT(rake, 1, 1, 1, float(post.rotation.x), 0, 0, 0, float(post.position.y), float(post.position.z));
    bx::mtxSRT(turn, 1, 1, 1, 0, std::clamp(rudder, -1.0f, 1.0f) * 0.57f, 0, 0, 0, -0.275f);
    bx::mtxMul(hinge, turn, rake);
    bx::mtxMul(mounted, hinge, root);
    Parts blade(mounted);
    const float h = float(post.bounds.y), chord = depth * 0.23f;
    constexpr uint32_t iron = 0x303638, oak = 0x89512c;
    blade.add(0x63391f, 0, 0.05f*h, 0, 0.15f, h, 0.16f);
    blade.add(oak, 0, -0.19f*h, -chord/2, 0.115f, 0.54f*h, chord);
    for (float y : {-0.32f, 0.02f}) {
        blade.add(iron, 0, y*h, -chord * 0.38f, 0.16f, 0.09f, chord * 0.86f);
        blade.add(iron, 0, y*h, 0, 0.21f, 0.134f, 0.23f);
    }
    const float tiller = std::min(1.1f, 0.11f * length);
    blade.add(oak, 0, h*0.55f, tiller/2, 0.12f, 0.12f, tiller);
    blade.add(0xc68e39, 0, h*0.55f, 0, 0.18f, 0.15f, 0.18f);
    blade.draw(viewId);
}

// Stow the anchor outside the port bow, just forward of the last gun.
void bowAnchor(Parts& parts, const sea::Ship& ship) {
    const auto rail = vertex(sea::strakeEdge(ship, 0.86, sea::strakeCount, -1));
    const auto aft = vertex(sea::strakeEdge(ship, 0.84, sea::strakeCount, -1));
    const auto along = bx::normalize(bx::Vec3{rail.x-aft.x, 0, rail.z-aft.z});
    const bx::Vec3 out{-along.z, 0, along.x};
    const auto eye = bx::add(rail, bx::mul(out, 0.26f));
    auto point = [&](float x, float y) { return bx::add(bx::add(eye, bx::mul(along, x)), {0, y, 0}); };
    constexpr uint32_t iron = 0x2a3438;
    parts.beam(0x694123, rail, eye, 0.12f, 0.135f);
    parts.beam(iron, point(0, 0.07f), point(0, -0.92f), 0.079f, 0.079f);
    parts.beam(0xc59351, point(-0.27f, -0.14f), point(0.27f, -0.14f), 0.085f, 0.085f);
    for (float side : {-1.0f, 1.0f}) {
        const auto arm = point(side*0.27f, -0.775f);
        parts.beam(iron, point(0, -0.905f), arm, 0.088f, 0.088f);
        parts.beam(iron, arm, point(side*0.325f, -0.61f), 0.115f, 0.115f);
    }
}

// Each piece of cloth owns a texture. A drag on one mast must never
// overwrite another texture queued for drawing in the same GPU frame.
struct ClothVertex { MeshVertex vertex; float u,v; };
bgfx::ProgramHandle s_paintProgram=BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_paintSampler=BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_paintGrid=BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_selection=BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_maskSampler=BGFX_INVALID_HANDLE;
bgfx::TextureHandle s_maskTexture=BGFX_INVALID_HANDLE;
constexpr int maskSize=sea::paintColumns*sea::paintScale(sea::PaintStyle::Ink);
std::vector<uint8_t> s_lastMask;
int s_maskWidth=0,s_maskHeight=0;
bgfx::VertexLayout s_clothLayout;

template<int Rows>
struct PaintedTexture {
    bgfx::TextureHandle handle=BGFX_INVALID_HANDLE;
    sea::Painting<Rows> last;
    // Build mode constructs a temporary ship each frame. Retain the layer
    // snapshot here so unchanged sails do not need another full composite.
    std::vector<sea::Layer<Rows>> layers;
    uint16_t hidden=0;
    bgfx::TextureHandle update(const sea::LayerStack<Rows>& stack,bool jib=false) {
        const auto hiddenNow=stack.hiddenGroups();
        if (bgfx::isValid(handle) && hidden==hiddenNow && layers==stack.layers) return handle;
        const auto texture=update(stack.composite(),jib);
        layers=stack.layers;
        hidden=hiddenNow;
        return texture;
    }
    bgfx::TextureHandle update(const sea::Painting<Rows>& source,bool jib=false) {
        const auto& design=shipyard::picture(source);
        if (bgfx::isValid(handle) && last==design) return handle;
        int w=design.width(),h=design.height();
        const bool smooth=design.style!=sea::PaintStyle::Pixel;
        if (bgfx::isValid(handle) && last.width()!=w) destroy();
        if (!bgfx::isValid(handle))
            handle=bgfx::createTexture2D(w,h,smooth,1,bgfx::TextureFormat::RGBA8,
                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | (smooth ? 0 : BGFX_SAMPLER_MAG_POINT));
        // Average smaller versions once per edit. At sea this keeps fine
        // ink strokes and lettering steady as a sail turns into the wind.
        auto* data=bgfx::alloc(w*h*4);
        auto* p=data->data;
        // The jib occupies the lower-left triangle. The lit fabric shader
        // reads RGB, while the thumbnail uses alpha to show the sail cut.
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const auto rgb=design.pixels()[y*w+x];
            *p++=uint8_t(rgb>>16); *p++=uint8_t(rgb>>8); *p++=uint8_t(rgb);
            *p++=jib && x>y ? 0 : 255;
        }
        for (uint8_t level=0;;++level) {
            const int nw=std::max(w/2,1),nh=std::max(h/2,1);
            const bgfx::Memory* next=nullptr;
            if (smooth && (w>1 || h>1)) {
                next=bgfx::alloc(nw*nh*4);
                for (int y=0;y<nh;++y) for (int x=0;x<nw;++x) {
                    const auto* q=data->data+4*(2*y*w+2*x);
                    const int dx=w>1 ? 4 : 0, dy=h>1 ? 4*w : 0;
                    for (int i=0;i<4;++i)
                        next->data[4*(y*nw+x)+i]=uint8_t((q[i]+q[dx+i]+q[dy+i]+q[dx+dy+i]+2)/4);
                }
            }
            bgfx::updateTexture2D(handle,0,level,0,0,w,h,data);
            if (!next) break;
            data=next;
            w=nw;
            h=nh;
        }
        last=design;
        return handle;
    }
    void destroy() {
        if (bgfx::isValid(handle)) bgfx::destroy(handle);
        handle=BGFX_INVALID_HANDLE;
        last={};
        layers.clear();
    }
};
std::array<PaintedTexture<64>,sea::jibIndex+1> s_sails;
PaintedTexture<36> s_flag;
// Library previews must not overwrite the live sail texture or its cut.
PaintedTexture<36> s_designFlag;
PaintedTexture<64> s_designSail,s_designJib;
std::array<PaintedTexture<64>,size_t(sea::Stencil::Plain)+1> s_motifs;

// Keep layer thumbnails small, with straight alpha for ImGui. Weight RGB
// by coverage when reducing fine marks so transparent areas leave no halo.
template<int Rows>
struct LayerThumbnail {
    bgfx::TextureHandle handle=BGFX_INVALID_HANDLE;
    sea::Painting<Rows> last;
    std::optional<shipyard::LayerRaster> artwork;

    // A layer remains identifiable in the list even when every painted
    // pixel has moved beyond the hem. The cloth previews stay masked.
    uint16_t update(const sea::Layer<Rows>& layer) {
        if (!layer.placement) {
            artwork.reset();
            return upload(layer.image);
        }
        const auto& source=layer.placement->source;
        if (artwork && *artwork==source && bgfx::isValid(handle)) return handle.idx;
        sea::Painting<Rows> thumb;
        const auto& b=source.bounds;
        const float scale=std::min(thumb.width()/b.w,thumb.height()/b.h);
        source.render(thumb,{thumb.width()*.5f,thumb.height()*.5f,b.w*scale,b.h*scale});
        artwork=source;
        return upload(thumb);
    }
    uint16_t upload(const sea::Painting<Rows>& image) {
        const auto& source=shipyard::picture(image);
        if (bgfx::isValid(handle) && last==source) return handle.idx;
        constexpr int cols=sea::paintColumns;
        if (!bgfx::isValid(handle))
            handle=bgfx::createTexture2D(cols,Rows,false,1,bgfx::TextureFormat::RGBA8,
                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        auto* data=bgfx::alloc(cols*Rows*4);
        auto* dst=data->data;
        const auto& src=source.pixels();
        const int step=source.scale(), area=step*step;
        for (int y=0;y<Rows;++y) for (int x=0;x<cols;++x) {
            int r=0,g=0,b=0,total=0;
            for (int j=0;j<step;++j) for (int i=0;i<step;++i) {
                const auto color=src[(y*step+j)*source.width()+x*step+i];
                const int a=255-int(color>>24);
                total+=a;
                r+=a*((color>>16)&255);
                g+=a*((color>>8)&255);
                b+=a*(color&255);
            }
            for (int value : {r,g,b}) *dst++=uint8_t((value+total/2)/std::max(1,total));
            *dst++=uint8_t((total+area/2)/area);
        }
        bgfx::updateTexture2D(handle,0,0,0,0,cols,Rows,data);
        last=source;
        return handle.idx;
    }
    void destroy() {
        if (bgfx::isValid(handle)) bgfx::destroy(handle);
        handle=BGFX_INVALID_HANDLE;
        last={};
        artwork.reset();
    }
};
std::array<std::array<LayerThumbnail<64>,sea::maxLayers>,sea::jibIndex+1> s_sailLayers;
std::array<LayerThumbnail<36>,sea::maxLayers> s_flagLayers;

// The transform overlay follows the unmasked ink. Moving the box does
// not change the source, so even large off-cloth layers upload just once.
struct LayerPreview {
    bgfx::TextureHandle handle=BGFX_INVALID_HANDLE;
    std::optional<shipyard::LayerRaster> last;
    int width=0,height=0;
    bool point=false;

    uint16_t update(const shipyard::LayerRaster& source,bool pixel) {
        if (bgfx::isValid(handle) && point==pixel && last && *last==source) return handle.idx;
        auto [src,stride]=source.sourceView();
        if (!src) return UINT16_MAX;
        int w=int(source.bounds.w),h=int(source.bounds.h);

        // Reuse one scratch buffer for all smaller levels. Accumulate
        // coverage separately from color, including odd final rows/columns.
        std::vector<uint32_t> scratch;
        auto reduce=[&](int nw,int nh) {
            if (scratch.empty()) scratch.resize(nw*nh);
            for (int y=0;y<nh;++y) for (int x=0;x<nw;++x) {
                auto& dst=scratch[y*nw+x];
                if (pixel) {
                    dst=src[((2*y+1)*h/(2*nh))*stride+(2*x+1)*w/(2*nw)];
                    continue;
                }
                // Compute overlap in integer units of 1/nw by 1/nh.
                // Odd extents split a texel between its two neighbours.
                const int x0=x*w,x1=x0+w,y0=y*h,y1=y0+h;
                shipyard::DyeAverage color;
                for (int j=y0/nh;j*nh<y1;++j) {
                    const int dy=std::min(y1,(j+1)*nh)-std::max(y0,j*nh);
                    for (int i=x0/nw;i*nw<x1;++i) {
                        const int dx=std::min(x1,(i+1)*nw)-std::max(x0,i*nw);
                        color.add(src[j*stride+i],dx*dy);
                    }
                }
                dst=color.result();
            }
            src=scratch.data();
            stride=w=nw;
            h=nh;
        };
        const int limit=int(bgfx::getCaps()->limits.maxTextureSize);
        if (w>limit || h>limit) reduce(std::min(w,limit),std::min(h,limit));
        if (bgfx::isValid(handle) && (point!=pixel || width!=w || height!=h)) destroy();
        if (!bgfx::isValid(handle)) {
            handle=bgfx::createTexture2D(w,h,!pixel,1,bgfx::TextureFormat::RGBA8,
                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | (pixel ? BGFX_SAMPLER_POINT : 0));
            if (!bgfx::isValid(handle)) return handle.idx;
            point=pixel;
            width=w;
            height=h;
        }
        for (uint8_t level=0;;++level) {
            auto* data=bgfx::alloc(w*h*4);
            auto* dst=data->data;
            for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
                const auto* p=src+y*stride+x;
                const uint8_t alpha=uint8_t(255-(*p>>24));
                // ImGui blends straight RGBA. Extend edge color by one
                // clear texel to avoid a dark fringe from linear filtering.
                if (!pixel && !alpha) {
                    if (x && (p[-1]>>24)!=255) --p;
                    else if (x+1<w && (p[1]>>24)!=255) ++p;
                    else if (y && (p[-stride]>>24)!=255) p-=stride;
                    else if (y+1<h && (p[stride]>>24)!=255) p+=stride;
                }
                *dst++=uint8_t(*p>>16); *dst++=uint8_t(*p>>8); *dst++=uint8_t(*p); *dst++=alpha;
            }
            bgfx::updateTexture2D(handle,0,level,0,0,w,h,data);
            if (pixel || (w==1 && h==1)) break;
            reduce(std::max(1,w/2),std::max(1,h/2));
        }
        last=source;
        return handle.idx;
    }
    void destroy() {
        if (bgfx::isValid(handle)) bgfx::destroy(handle);
        handle=BGFX_INVALID_HANDLE;
        last.reset();
    }
};
// Each member has its own texture until ImGui submits the whole group.
std::array<LayerPreview,sea::maxLayers> s_layerPreviews;

struct ClothView {
    bool active=false, flat=false, flag=false, grid=false;
    float focusZ=999;
    std::array<float,4> selection{};
    int sail=0;
    std::optional<sea::Paint> preview;
    struct Sheet {
        std::vector<ClothVertex> mesh;
        std::array<float,16> model;
        bool flag;
        int sail;
    };
    std::vector<Sheet> sheets;
    shipyard::PaintProjection projection;
} s_cloth;

template<int Rows>
void drawPaint(uint16_t viewId,const float* model,const std::vector<ClothVertex>& mesh,
               const sea::LayerStack<Rows>& stack,PaintedTexture<Rows>& texture,int sail) {
    const uint32_t count=uint32_t(mesh.size());
    if (!count || bgfx::getAvailTransientVertexBuffer(count,s_clothLayout)<count) return;
    bgfx::TransientVertexBuffer buffer;
    bgfx::allocTransientVertexBuffer(&buffer,count,s_clothLayout);
    std::memcpy(buffer.data,mesh.data(),mesh.size()*sizeof(ClothVertex));
    bgfx::setVertexBuffer(0,&buffer);
    bgfx::setTransform(model);
    bgfx::setState(kTwoSided);
    if (s_depthPass) {
        bgfx::submit(viewId,shadow::program());
        return;
    }
    if (s_cloth.active) {
        auto& sheet=s_cloth.sheets.emplace_back();
        sheet.mesh=mesh;
        std::copy_n(model,16,sheet.model.begin());
        sheet.flag=Rows==36;
        sheet.sail=sail;
    }
    const bool selected=s_cloth.active && s_cloth.flag==(Rows==36) && (Rows==36 || s_cloth.sail==sail);
    const auto* shown=&stack;
    if (selected && s_cloth.preview) {
        if constexpr (Rows==36) shown=&s_cloth.preview->flag;
        else shown=&s_cloth.preview->sails[sail];
    }
    const auto& design=shown->current();
    const float grid[4]={selected && s_cloth.grid ? 1.f : 0.f,Rows/8.f,float(design.width()),float(design.height())};
    bgfx::setUniform(u_paintGrid,grid);
    constexpr std::array<float,4> none{};
    bgfx::setUniform(u_selection,selected ? s_cloth.selection.data() : none.data());
    bgfx::setTexture(0,s_paintSampler,texture.update(*shown,sail==sea::jibIndex));
    bgfx::setTexture(1,s_maskSampler,s_maskTexture);
    bgfx::submit(viewId,s_paintProgram);
}

// Interpolate the three corners in material space. The UVs remain fixed
// while the sail reefs towards its tack and the clew bows to leeward.
void renderJib(uint16_t viewId,const float* root,const sea::Ship& ship,
               float fullness,float lee,float flap,bool patrol) {
    const auto cut=ship_mesh::jibCut(ship,s_cloth.flat);
    if (cut.tackZ<=cut.headZ) return;
    const float width=float(ship.bounds.width);
    const bx::Vec3 tack{0,cut.tackY,cut.tackZ};
    const bx::Vec3 head{0,cut.headY,cut.headZ};
    const bx::Vec3 clew{s_cloth.flat ? 0 : (lee*.38f+flap*.23f)*width,cut.clewY,cut.clewZ};
    const auto luff=bx::sub(head,tack),foot=bx::sub(clew,tack);
    const float areaScale=std::sqrt(fullness);
    const float belly=s_cloth.flat ? 0 : lee*width*.38f*fullness;
    constexpr int steps=shipyard::jibDivisions;
    auto point=[&](int i,int j) {
        const float a=float(i)/steps,b=float(j)/steps;
        const auto shape=bx::add(bx::mul(luff,a),bx::mul(foot,b));
        auto p=bx::add(tack,bx::mul(shape,areaScale));
        p.x+=belly*b*(1-b);
        auto along=bx::mul(foot,areaScale);
        along.x+=belly*(1-2*b);
        const auto n=bx::normalize(bx::cross(luff,along));
        return ClothVertex{{p.x,p.y,p.z,n.x,n.y,n.z},float(steps-i-j)/steps,1-a};
    };
    std::vector<ClothVertex> cloth;
    cloth.reserve(3*steps*steps);
    for (int i=0;i<steps;++i) for (int j=0;j<steps-i;++j) {
        const auto p=point(i+1,j),q=point(i,j+1);
        cloth.insert(cloth.end(),{point(i,j),p,q});
        if (i+j+1<steps) cloth.insert(cloth.end(),{q,p,point(i+1,j+1)});
    }
    if (patrol) {
        Surface plain;
        plain.vertices.reserve(cloth.size());
        for (const auto& v:cloth) plain.vertices.push_back(v.vertex);
        plain.draw(viewId,root,0xf7ebca,0);
    } else drawPaint(viewId,root,cloth,ship.paint.sails[sea::jibIndex],s_sails[sea::jibIndex],sea::jibIndex);
}

// A continuous double-sided cloth attached to the mast along the hoist.
// Vertex UVs follow the streaming fabric as wind and time change.
void renderFlag(uint16_t viewId,const float* root,float top,float mastZ,float wind,
                float time,const sea::LayerStack<36>& flag) {
    constexpr int steps=shipyard::flagStrips;
    std::vector<ClothVertex> cloth;
    cloth.reserve(steps*6);
    float x=ship_mesh::staffRadius*std::sin(wind),z=mastZ+ship_mesh::staffRadius*std::cos(wind);
    ClothVertex prevA{},prevB{};
    for (int i=0; i<=steps; ++i) {
        const float u=float(i)/steps;
        const float angle=s_cloth.flat ? wind : wind+0.32f*std::sin(6*time-5*u);
        const float dx=std::sin(angle), dz=std::cos(angle);
        if (i>0) { x+=dx*ship_mesh::flagWidth/steps; z+=dz*ship_mesh::flagWidth/steps; }
        const float y=s_cloth.flat ? top : top+u*0.10f*std::sin(4*time-6*u);
        const ClothVertex a{{x,y,z,dz,0,-dx},u,0};
        const ClothVertex b{{x,y-ship_mesh::flagHeight,z,dz,0,-dx},u,1};
        if (i) cloth.insert(cloth.end(),{prevA,prevB,b,prevA,b,a});
        prevA=a;
        prevB=b;
    }
    drawPaint(viewId,root,cloth,flag,s_flag,sea::jibIndex+1);
}

// The same rig geometry locates the canvas, the sheets and the yard, both
// during a refit and under sail. The canvas reefs independently on each mast.
struct SquareRig {
    float z, top, yardTop, width, height, fullness;
    bool lost;
    int slot;
};

void renderSquare(uint16_t viewId, const float* shipRoot, const SquareRig& sail,
                  float trim, bool luffing, float room, bool patrol, const sea::LayerStack<64>& paint) {
    const float w = sail.width, h = sail.height;
    float sailRoot[16], sailModel[16];
    // Local XY doubles as sail UV. The billow in Z is in metres.
    bx::mtxSRT(sailRoot, w, h, 1.0f, 0, trim, 0, 0, sail.yardTop - h * 0.5f, sail.z);
    bx::mtxMul(sailModel, sailRoot, shipRoot);
    // The head stays fast to the yard. The two clews stay on the sheets.
    const float belly = s_cloth.flat ? 0.0f : std::min({0.16f * w * sail.fullness, h * 0.26f, room}) * (luffing ? 0.35f : 1.0f);
    constexpr int cols=shipyard::sailColumns, rows=shipyard::sailRows;
    auto point = [&](int column, int row) {
        const float x = 2.0f * column / cols - 1, t = float(row) / rows;
        const float arc = 1 - x*x, fill = t * (2 - t);
        // Surface derivatives corrected for the shader scaling normals by XY.
        return MeshVertex{x * 0.5f, 0.5f - t, belly * arc * fill,
                          4 * belly * x * fill / (w*w), 2 * belly * arc * (1 - t) / (h*h), 1};
    };
    Surface cloth;
    cloth.vertices.reserve(6 * cols * rows);
    for (int row = 0; row < rows; ++row) for (int col = 0; col < cols; ++col) {
        const auto a = point(col,row), b = point(col,row+1);
        const auto c = point(col+1,row+1), d = point(col+1,row);
        cloth.vertices.insert(cloth.vertices.end(), {a,b,c, a,c,d});
    }
    if (!patrol) {
        std::vector<ClothVertex> painted;
        painted.reserve(cloth.vertices.size());
        for (const auto& v : cloth.vertices) painted.push_back({v,0.5f-v.x,0.5f-v.y});
        drawPaint(viewId,sailModel,painted,paint,s_sails[sail.slot],sail.slot);
    } else cloth.draw(viewId,sailModel,0xf2e6c2,4,w/h);
}

void figure(uint16_t viewId, float x, float y, float z, float heading, float phase,
            int style, const float* parent, bool steering);

} // namespace

namespace ship_mesh {

JibCut jibCut(const sea::Ship& ship,bool flat) {
    const auto stay=std::find_if(ship.pieces.begin(),ship.pieces.end(),
                                 [](const auto& p){return p.id=="forestay";});
    const auto* floor=shipyard::deck(ship);
    if (stay==ship.pieces.end() || !floor) return {};
    const float half=float(stay->bounds.y)*.5f;
    const float dz=std::sin(float(stay->rotation.x))*half;
    const float dy=std::cos(float(stay->rotation.x))*half;
    const float y=float(stay->position.y),z=float(stay->position.z);
    const float deckY=float(floor->position.y+floor->bounds.y*.5);
    JibCut cut{y+.54f*dy,z-.54f*dz,y-.90f*dy,z+.90f*dz,deckY+1.75f,z-.52f*dz};
    if (flat) {
        cut.tackY=cut.clewY=std::min(cut.tackY,cut.clewY);
        cut.clewZ=cut.headZ;
    }
    return cut;
}

void beginPaint(float focusZ,bool laidFlat,bool flag,int sail) {
    s_cloth.sail=sail;
    s_cloth.active=true;
    s_cloth.flat=laidFlat;
    s_cloth.flag=flag;
    s_cloth.focusZ=focusZ;
    s_cloth.sheets.clear();
}

void paintGrid(bool show) { s_cloth.grid=show; }

// Reuse one small mask for all selection shapes. Its origin follows the
// cloth in the shader, so moving the selection needs no texture upload.
void paintSelection(int x,int y,int w,int h,std::span<const uint8_t> mask) {
    if (w<1 || h<1 || w>maskSize || h>maskSize || (!mask.empty() && mask.size()!=size_t(w*h))) return;
    s_cloth.selection={float(x),float(y),float(w),float(h)};
    if (w==s_maskWidth && h==s_maskHeight && std::equal(mask.begin(),mask.end(),s_lastMask.begin(),s_lastMask.end())) return;
    s_maskWidth=w;
    s_maskHeight=h;
    s_lastMask.assign(mask.begin(),mask.end());
    auto* data=bgfx::alloc(w*h);
    if (mask.empty()) std::memset(data->data,255,w*h);
    else std::transform(mask.begin(),mask.end(),data->data,[](uint8_t bit){return bit ? 255 : 0;});
    bgfx::updateTexture2D(s_maskTexture,0,0,0,0,w,h,data);
}

void paintPreview(sea::Paint image) { s_cloth.preview=std::move(image); }

void clearPaint() {
    s_cloth={};
}

uint16_t clothThumbnail(const sea::Paint& art,bool flag,int sail) {
    const auto& preview=s_cloth.preview;
    if (flag) {
        const auto& stack=preview && preview->flag.current().painted() ? preview->flag : art.flag;
        return s_flag.update(stack).idx;
    }
    const auto& stack=preview && preview->sails[sail].current().painted() ? preview->sails[sail] : art.sails[sail];
    return s_sails[sail].update(stack,sail==sea::jibIndex).idx;
}

uint16_t designThumbnail(const sea::Paint& art,bool flag,int sail) {
    if (flag) return s_designFlag.update(art.flag).idx;
    const bool jib=sail==sea::jibIndex;
    return (jib ? s_designJib : s_designSail).update(art.sails[sail],jib).idx;
}

uint16_t layerThumbnail(const sea::Paint& art,bool flag,int sail,int layer) {
    if (flag) return s_flagLayers.at(layer).update(art.flag.layers.at(layer));
    return s_sailLayers.at(sail).at(layer).update(art.sails.at(sail).layers.at(layer));
}

uint16_t layerPreviewTexture(const shipyard::LayerRaster& source,bool pixel,int index) {
    return s_layerPreviews.at(index).update(source,pixel);
}

uint16_t motifThumbnail(sea::Stencil pattern,sea::PaintStyle style) {
    static std::array<sea::PaintStyle,std::size(s_motifs)> media{};
    const auto index=size_t(pattern);
    auto& entry=s_motifs.at(index);
    if (!bgfx::isValid(entry.handle) || media[index]!=style) {
        entry.update(shipyard::stencil<64>(pattern,style,true));
        media[index]=style;
    }
    return entry.handle.idx;
}

shipyard::PaintHit paintHit(float mouseX,float mouseY,bool flag,int density,int sail) {
    return s_cloth.projection.hit(mouseX,mouseY,flag,density,sail);
}

const shipyard::PaintProjection& paintProjection() { return s_cloth.projection; }

void endPaint(const float* vp,int width,int height) {
    s_cloth.projection.triangles.clear();
    for (const auto& sheet : s_cloth.sheets) {
        float m[16];
        bx::mtxMul(m,sheet.model.data(),vp);
        auto project=[&](const ClothVertex& v) {
            const auto& p=v.vertex;
            auto clip=[&](int i) { return p.x*m[i]+p.y*m[i+4]+p.z*m[i+8]+m[i+12]; };
            const float q=clip(3)>0.01f ? 1/clip(3) : 0;
            return shipyard::ClothPoint{(1+clip(0)*q)*width*0.5f,(1-clip(1)*q)*height*0.5f,q,v.u,v.v};
        };
        for (size_t i=0; i<sheet.mesh.size(); i+=3) {
            const auto a=project(sheet.mesh[i]),b=project(sheet.mesh[i+1]),c=project(sheet.mesh[i+2]);
            if (a.invW && b.invW && c.invW)
                s_cloth.projection.triangles.push_back({a,b,c,sheet.sail,sheet.flag});
        }
    }
    s_cloth.sheets.clear();
    s_cloth.active=s_cloth.flat=s_cloth.grid=false;
    s_cloth.selection={};
    s_cloth.preview={};
    s_cloth.focusZ=999;
}

void init() {
    s_clothLayout.begin()
        .add(bgfx::Attrib::Position,3,bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal,3,bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0,2,bgfx::AttribType::Float)
        .end();
    s_paintProgram=SEA_PROGRAM(paint);
    s_paintSampler=bgfx::createUniform("s_paint",bgfx::UniformType::Sampler);
    u_paintGrid=bgfx::createUniform("u_paintGrid",bgfx::UniformType::Vec4);
    u_selection=bgfx::createUniform("u_selection",bgfx::UniformType::Vec4);
    s_maskSampler=bgfx::createUniform("s_selectionMask",bgfx::UniformType::Sampler);
    s_maskTexture=bgfx::createTexture2D(maskSize,maskSize,false,1,bgfx::TextureFormat::R8,
        BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT);
    s_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .end();
    s_vbh = bgfx::createVertexBuffer(bgfx::copy(kCube, sizeof(kCube)), s_layout);
    s_ibh = bgfx::createIndexBuffer(bgfx::copy(kIdx, sizeof(kIdx)));
    s_prog = SEA_PROGRAM(mesh);
    s_townProgram = SEA_SHADER_PAIR(town, mesh);
    s_townShadow = SEA_SHADER_PAIR(town_shadow, shadow);
    u_color = bgfx::createUniform("u_color", bgfx::UniformType::Vec4);
    u_lightDir = bgfx::createUniform("u_lightDir", bgfx::UniformType::Vec4);
    u_mat = bgfx::createUniform("u_mat", bgfx::UniformType::Vec4);
}

void invalidateTown() {
    if (bgfx::isValid(s_instances)) bgfx::destroy(s_instances);
    s_instances = BGFX_INVALID_HANDLE;
}

void renderTown(uint16_t viewId, std::span<const town::Box> boxes, float x, float z) {
    if (boxes.empty()) return;
    if (!bgfx::isValid(s_instances)) {
        // Four transform columns and one RGB/material vector per instance.
        static_assert(sizeof(town::Box) == 20 * sizeof(float));
        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord5, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord4, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord3, 4, bgfx::AttribType::Float)
            .end();
        s_instances = bgfx::createVertexBuffer(bgfx::copy(boxes.data(), uint32_t(boxes.size_bytes())), layout);
    }
    float model[16];
    bx::mtxTranslate(model, x, 0, z);
    bgfx::setTransform(model);
    bgfx::setVertexBuffer(0, s_vbh);
    bgfx::setIndexBuffer(s_ibh);
    bgfx::setInstanceDataBuffer(s_instances, 0, uint32_t(boxes.size()));
    submitInstances(viewId);
}

void shutdown() {
    clearPaint();
    for (auto& preview:s_layerPreviews) preview.destroy();
    for (auto& sail : s_sails) sail.destroy();
    for (auto& layers : s_sailLayers) for (auto& layer : layers) layer.destroy();
    for (auto& layer : s_flagLayers) layer.destroy();
    s_flag.destroy();
    s_designFlag.destroy();
    s_designSail.destroy();
    s_designJib.destroy();
    for (auto& entry:s_motifs) entry.destroy();
    if (bgfx::isValid(s_paintProgram)) bgfx::destroy(s_paintProgram);
    if (bgfx::isValid(s_paintSampler)) bgfx::destroy(s_paintSampler);
    s_paintProgram=BGFX_INVALID_HANDLE;
    s_paintSampler=BGFX_INVALID_HANDLE;
    if (bgfx::isValid(u_paintGrid)) bgfx::destroy(u_paintGrid);
    u_paintGrid=BGFX_INVALID_HANDLE;
    if (bgfx::isValid(u_selection)) bgfx::destroy(u_selection);
    u_selection=BGFX_INVALID_HANDLE;
    if (bgfx::isValid(s_maskSampler)) bgfx::destroy(s_maskSampler);
    if (bgfx::isValid(s_maskTexture)) bgfx::destroy(s_maskTexture);
    s_maskSampler=BGFX_INVALID_HANDLE;
    s_maskTexture=BGFX_INVALID_HANDLE;
    s_lastMask.clear();
    s_maskWidth=s_maskHeight=0;
    invalidateTown();
    if (bgfx::isValid(s_townShadow)) bgfx::destroy(s_townShadow);
    if (bgfx::isValid(s_townProgram)) bgfx::destroy(s_townProgram);
    if (bgfx::isValid(u_mat)) bgfx::destroy(u_mat);
    if (bgfx::isValid(u_lightDir)) bgfx::destroy(u_lightDir);
    if (bgfx::isValid(u_color)) bgfx::destroy(u_color);
    if (bgfx::isValid(s_prog)) bgfx::destroy(s_prog);
    if (bgfx::isValid(s_ibh)) bgfx::destroy(s_ibh);
    if (bgfx::isValid(s_vbh)) bgfx::destroy(s_vbh);
    u_mat = BGFX_INVALID_HANDLE;
    u_lightDir = BGFX_INVALID_HANDLE;
    u_color = BGFX_INVALID_HANDLE;
    s_prog = BGFX_INVALID_HANDLE;
    s_ibh = BGFX_INVALID_HANDLE;
    s_vbh = BGFX_INVALID_HANDLE;
}

struct SailTrim { float awa, lee, power; };

static SailTrim placeShip(float* shipRoot, const sea::Ship& ship, const sea::FloatPose& pose,
                          float heading, float windDir, float sailFullness, float posX, float posZ,
                          float heelScale) {
    // Real sailing visuals: the wind angle off the bow drives sail trim, luffing,
    // and how far the hull heels to leeward under sail pressure.
    const float integrity = float(sea::rigIntegrity(ship));
    sailFullness *= integrity;
    const float align = std::cos(heading - windDir);
    const float awa = std::acos(std::max(-1.0f, std::min(1.0f, -align))); // 0=in irons .. pi=astern
    const float lee = (std::sin(windDir - heading) >= 0.0f) ? 1.0f : -1.0f; // leeward side
    const float power = float(sea::sailPower(double(awa) * 57.2957795));
    const float windHeel = lee * 0.34f * power * std::sin(awa) * sailFullness * heelScale; // lean to leeward

    // Rock about the hull's own axes, then face its bow along (sin h, cos h).
    // bx's positive Y rotation sends local +Z toward -X, hence -heading.
    float tilt[16], placement[16];
    bx::mtxSRT(tilt, 1.0f, 1.0f, 1.0f, float(pose.pitch), 0.0f, float(pose.heel) + windHeel,
               0.0f, 0.0f, 0.0f);
    bx::mtxSRT(placement, 1.0f, 1.0f, 1.0f, 0.0f, -heading, 0.0f, posX, float(pose.heaveY), posZ);
    bx::mtxMul(shipRoot, tilt, placement);
    return {awa, lee, power};
}

void shipTransform(float* matrix, const sea::Ship& ship, const sea::FloatPose& pose,
                   float heading, float windDir, float sailFullness, float /*timeSec*/,
                   float posX, float posZ, float heelScale) {
    placeShip(matrix, ship, pose, heading, windDir, sailFullness, posX, posZ, heelScale);
}

void render(uint16_t viewId, const sea::Ship& ship, const sea::FloatPose& pose,
            float heading, float windDir, float sailFullness, float timeSec,
            float posX, float posZ, float heelScale, Colors colors, bool helmsman, float rudder) {
    float shipRoot[16];
    const auto [awa, lee, power] = placeShip(shipRoot, ship, pose, heading,
                                           windDir, sailFullness, posX, posZ, heelScale);
    Parts fittings(shipRoot);
    // The wood selected in the yard remains visible on the finished ship.
    constexpr uint32_t timber[][6] = {
        {0x734125, 0x92562f, 0xaa6b38, 0xc28a51, 0xa73929, 0x2b2323}, // oak
        {0x996634, 0xb48347, 0xc89758, 0xe3b779, 0xa73929, 0x2b2323}, // pine
        {0x50291a, 0x693622, 0x824329, 0x945331, 0xa73929, 0x2b2323}, // teak
    };
    const auto keel = std::find_if(ship.pieces.begin(), ship.pieces.end(),
                                   [](const auto& p) { return p.type == "keel"; });
    const int wood = keel == ship.pieces.end() ? 0 : keel->material == "pine" ? 1 : keel->material == "teak" ? 2 : 0;
    Surface shell[std::size(timber[0])];
    const auto* floor = shipyard::deck(ship);
    const float depth = float(ship.bounds.depth);
    const float len = float(ship.bounds.length);
    // Trim: the sail sets from athwartships (running) toward fore-and-aft
    // (close-hauled). In the no-go zone it luffs — shivers and goes slack.
    const bool luffing = awa < 0.75f || power < 0.08f; // ~43 deg no-go
    const float flap = luffing ? std::sin(timeSec * 20.0f) * 0.30f : 0.0f;
    const float trim = ship.systems.sail_count > 0 && sailFullness > 0.02f
        ? std::clamp(-lee * (1.57079633f - awa * 0.5f) + flap,-1.23f,1.23f) : 0.0f;
    std::vector<SquareRig> sails;
    sails.reserve(std::max<size_t>(1,ship.masts.size()));
    for (const auto& piece : ship.pieces) {
        if (piece.type != "mast") continue;
        // Partial builds keep just the stepped masts, possibly out of order.
        const float z = float(piece.position.z), h = float(piece.bounds.y);
        const float top = float(piece.position.y)+h*0.5f;
        float width = float(sea::starterSailWidth(ship.bounds.width));
        int slot=0;
        for (size_t i=0;i<ship.masts.size() && i<sea::jibIndex;++i) {
            const auto& mast=ship.masts[i];
            if (std::abs((mast.u-0.5)*len-z) < 0.001) {
                width=float(mast.width);
                slot=int(i);
                break;
            }
        }
        const float fullness = ship.systems.sail_count ? sailFullness * (1.0f-float(piece.damage)) : 0;
        const float height = h*0.76f*fullness*(luffing ? 0.85f : 1.0f);
        sails.push_back({z,top,top-h*0.1f,width,height,fullness,piece.damage>=1,slot});
    }
    std::sort(sails.begin(),sails.end(),[](auto a,auto b){return a.z<b.z;});
    auto focused=[](const SquareRig& sail) {
        return s_cloth.focusZ>=999 || (!s_cloth.flag && sail.slot==s_cloth.sail);
    };
    const auto main = std::max_element(sails.begin(),sails.end(),[](auto a,auto b){
        return (a.lost ? 0 : a.top)<(b.lost ? 0 : b.top);
    });
    const bool jib=(!s_cloth.flag && s_cloth.sail==sea::jibIndex);
    auto drawJib=[&] {
        if (!sails.empty() && sails.back().fullness>0.02f)
            renderJib(viewId,shipRoot,ship,sails.back().fullness,lee,flap,colors==Colors::Patrol);
    };
    if (s_cloth.flat) {
        if (s_cloth.flag) {
            if (main!=sails.end() && !main->lost)
                renderFlag(viewId,shipRoot,main->top+flagHoist,main->z,windDir-heading,timeSec,ship.paint.flag);
            return;
        }
        if (jib) { drawJib(); return; }
        for (const auto& sail : sails) if (sail.fullness>0.02f && focused(sail))
            renderSquare(viewId,shipRoot,sail,trim,false,0,false,ship.paint.sails[sail.slot]);
        return;
    }
    const sea::Piece* stern = nullptr;
    bool hasWheel = false;
    const float deckY = floor ? float(floor->position.y + floor->bounds.y / 2) : 0;

    for (const auto& p : ship.pieces) {
        if (p.type == "rib") {
            frame(fittings, ship, p, floor);
            continue;
        }
        if (p.type == "plank") {
            const int row = sea::strakeIndex(p);
            if (row >= 0 && row < sea::strakeCount) {
                const int finish = p.damage >= 1 ? 5 : p.damage > 0 ? 4 : row;
                plank(shell[finish], fittings, ship, p, row);
                continue;
            }
        }
        // Hide obstructions only in the close-up paint view. The full-ship
        // preview and the voyage retain every stay, sheet and running block.
        if (s_cloth.focusZ<999 && (p.type=="line" || p.type=="block" ||
            (p.type=="mast" && std::abs(p.position.z-s_cloth.focusZ)>0.01))) continue;
        if (p.type == "sternpost") stern = &p;
        if (p.type == "capstan" && floor) {
            bowAnchor(fittings, ship);
            const float size = float(p.bounds.x), z = float(p.position.z);
            fittings.add(0x5c361f, 0, deckY + 0.08f, z, size, 0.16f, size);
            fittings.add(0x986335, 0, deckY + 0.5f, z, size*0.59f, 0.75f, size*0.59f);
            for (float y : {0.24f, 0.70f})
                fittings.add(0x263237, 0, deckY + y, z, size*0.65f, 0.064f, size*0.65f);
            fittings.add(0x704429, 0, deckY + 0.88f, z, size, 0.16f, size);
            fittings.add(0xc89445, 0, deckY + 0.98f, z, size*0.31f, 0.05f, size*0.31f);
            continue;
        }
        if (p.id == "backstay" && !sails.empty()) {
            // A bridle to both quarters keeps the centreline clear at the wheel.
            const auto& aft = sails.front();
            const auto top = bx::Vec3{0, aft.top, aft.z};
            const auto join = bx::Vec3{0, 0.64f*aft.top, std::lerp(aft.z,-0.36f*len,0.42f)};
            const uint32_t rope = p.damage > 0 ? 0x9b3929 : 0x36261b;
            fittings.beam(rope, top, join, 0.05f, 0.05f);
            for (int side : {-1, 1}) {
                const auto rail = vertex(sea::strakeEdge(ship, 0.14, sea::strakeCount, side));
                fittings.beam(rope, join, rail, 0.043f, 0.043f);
            }
            continue;
        }
        if (p.id.starts_with("sheet_") && !sails.empty()) {
            // Recover the deck and mast ends of the fitted line. The mast
            // end follows its moving clew or is belayed when canvas is furled.
            const float side = p.position.x < 0 ? -1.0f : 1.0f;
            const float dz = float(-std::sin(p.rotation.x) * p.bounds.y / 2);
            const float z = float(p.position.z) + dz;
            const auto& sail = *std::min_element(sails.begin(),sails.end(),[z](auto a,auto b){
                return std::abs(a.z-z)<std::abs(b.z-z);
            });
            const bx::Vec3 anchor = {float(p.position.x),deckY+0.16f,z-2*dz};
            const float half = side * sail.width * 0.5f;
            const auto clew = sail.fullness > 0.02f
                ? bx::Vec3{half*std::cos(trim), sail.yardTop-sail.height, sail.z+half*std::sin(trim)}
                : bx::Vec3{0, deckY+0.62f, sail.z};
            fittings.beam(p.damage > 0 ? 0x9b3929 : 0x36261b, anchor, clew, 0.034f, 0.034f);
            continue;
        }
        if (p.type == "deck") {
            // Clip each board to both ends of its station. The tiny overlap
            // under the rails closes seams even on the widest stern shape.
            const int boards = std::clamp(int(p.bounds.z / 0.38), 20, 32);
            const float step = float(p.bounds.z / boards);
            for (int i = 0; i < boards; ++i) {
                const float z = float(p.position.z - p.bounds.z / 2) + (i + 0.5f) * step;
                const float beam = std::min(shipyard::halfBeam(ship, z - step / 2),
                                            shipyard::halfBeam(ship, z + step / 2));
                const float width = std::min(float(p.bounds.x), 2 * beam);
                if (width <= 0) continue;
                const uint32_t board = p.damage > 0 ? 0xa0392c : timber[wood][2 + i % 2];
                fittings.add(board, 0, float(p.position.y), z, width, float(p.bounds.y), step + 0.006f, 0, 0, 0, 1);
            }
            continue;
        }
        if (p.type == "helm" && floor) {
            hasWheel = true;
            const float z = float(p.position.z), hub = deckY + 0.94f;
            fittings.add(0x593721, 0, deckY + 0.46f, z + 0.08f, 0.17f, 0.92f, 0.14f);
            for (int i = 0; i < 8; ++i) {
                const float a = 0.78539816f * i;
                const float sx = std::sin(a), cy = std::cos(a);
                fittings.add(0x713f1d, 0.22f*sx, hub + 0.22f*cy, z, 0.04f, 0.46f, 0.05f, 0, 0, a);
                fittings.add(0xa56b32, 0.35f*sx, hub + 0.35f*cy, z, 0.30f, 0.055f, 0.06f, 0, 0, a);
                fittings.add(0xe6ad4d, 0.45f*sx, hub + 0.45f*cy, z, 0.06f, 0.08f, 0.065f, 0, 0, a);
            }
            fittings.add(0xda9a36, 0, hub, z, 0.17f, 0.17f, 0.18f);
            if (helmsman)
                figure(viewId, 0, deckY, z - 0.43f, 0, 0, colors == Colors::Player ? 0 : 3, shipRoot, true);
            continue;
        }
        float local[16];
        bx::mtxSRT(local,
            float(p.bounds.x), float(p.bounds.y), float(p.bounds.z),
            float(p.rotation.x), float(p.rotation.y), float(p.rotation.z),
            float(p.position.x), float(p.position.y), float(p.position.z));
        float model[16];
        bx::mtxMul(model, local, shipRoot); // world = local composed under ship root

        float col[4];
        pieceColor(p, col);
        submitBox(viewId, model, col, pieceMat(p));
    }

    for (size_t i = 0; i < std::size(shell); ++i)
        shell[i].draw(viewId, shipRoot, timber[wood][i]);
    // A stepped spar carries its yard even when the sail is rolled up.
    // Bind the bundle to the spar at regular intervals on the stocks.
    for (const auto& sail : sails) {
        if (sail.lost || !focused(sail)) continue;
        fittings.add(0x503223,0,sail.yardTop,sail.z,sail.width+0.66f,0.118f,0.118f,0,trim);
        fittings.add(0xc3914e,0,sail.top-0.04f,sail.z,0.36f,0.12f,0.36f);
        if (sail.fullness <= 0.02f) {
            fittings.add(0xe6d6b0,0,sail.yardTop-0.135f,sail.z,sail.width,0.21f,0.21f,0,trim);
            const int knots = std::max(2,int(sail.width));
            for (int i=0; i<knots; ++i) {
                const float x = sail.width*((i+0.5f)/knots-0.5f);
                fittings.add(0x684329,x*std::cos(trim),sail.yardTop-0.09f,sail.z+x*std::sin(trim),
                             0.046f,0.34f,0.23f,0,trim);
            }
        }
    }
    const bool flyFlag=(s_cloth.focusZ>=999 || s_cloth.flag) && ship.systems.sail_count &&
                       main!=sails.end() && !main->lost;
    if (flyFlag && colors==Colors::Player) {
        fittings.add(0x704027,0,main->top+flagHoist/2,main->z,2*staffRadius,flagHoist,2*staffRadius);
        fittings.add(0xe6ad4d,0,main->top+flagHoist+.06f,main->z,.17f,.12f,.17f);
    }
    fittings.draw(viewId);
    if (hasWheel && stern) rudderAssembly(viewId, shipRoot, *stern, rudder, len, depth);

    // Show the broadside stations on a fitted ship. Keep barrels against
    // the actual tapered planks even on narrow or long custom hulls.
    if (ship.systems.helm_count && shipyard::hasDeck(ship) && ship.systems.sail_count) {
        const int guns = ship.systems.cannon_count;
        const float iron[4] = {0.13f, 0.16f, 0.17f, 1};
        const float brass[4] = {0.67f, 0.43f, 0.16f, 1};
        for (int i = 0; i < guns; ++i) {
            const float z = guns == 1 ? 0 : len * 0.55f * (float(i) / (guns - 1) - 0.5f);
            const float beam = shipyard::halfBeam(ship, z);
            for (float side : {-1.0f, 1.0f}) {
                auto gun = [&](float x, float length, float bore, const float* color) {
                    float local[16], model[16];
                    bx::mtxSRT(local, length, bore, bore, 0, 0, -side * 0.14f,
                               side * (beam + x), depth * 0.15f + x * 0.14f, z);
                    bx::mtxMul(model, local, shipRoot);
                    submitBox(viewId, model, color, 0);
                };
                gun(0.04f, 0.18f, 0.47f, iron);
                gun(0.23f, 0.76f, 0.24f, iron);
                gun(0.51f, 0.08f, 0.28f, brass);
            }
        }
    }

    // Fly the colours from the highest intact mast.
    if (flyFlag && (colors == Colors::Player || sailFullness > 0)) {
        const float top = main->top;
        if (colors==Colors::Player) {
            renderFlag(viewId,shipRoot,top+flagHoist,main->z,windDir-heading,timeSec,ship.paint.flag);
        } else {
            const float dye[4]={0.71f,0.09f,0.06f,1};
            float x = 0, z = main->z;
            for (int i = 0; i < 6; ++i) {
                const float angle = windDir - heading + 0.27f * std::sin(7 * timeSec - i * 0.9f);
                const float dx = std::sin(angle) * 0.29f, dz = std::cos(angle) * 0.29f;
                float local[16], model[16];
                bx::mtxSRT(local, 0.045f, 0.54f - 0.07f * i, 0.31f, 0, -angle, 0,
                           x + dx / 2, top - 0.25f, z + dz / 2);
                bx::mtxMul(model, local, shipRoot);
                submitBox(viewId, model, dye, 0);
                x += dx;
                z += dz;
            }
        }
    }
    if (s_cloth.focusZ>=999 || jib) drawJib();
    for (size_t i=0; i<sails.size(); ++i) {
        const auto& sail = sails[i];
        if (sail.fullness <= 0.02f || !focused(sail)) continue;
        // Parallel, trimmed yards leave less room between close-set sails.
        const float room = i+1<sails.size() ? 0.65f*(sails[i+1].z-sail.z)*std::cos(trim) : sail.width;
        renderSquare(viewId,shipRoot,sail,trim,luffing,room,colors==Colors::Patrol,ship.paint.sails[sail.slot]);
    }
}

void renderBoxTransform(uint16_t viewId, const float* model, float r, float g, float b, float mat) {
    const float color[4] = { r, g, b, 1.0f };
    submitBox(viewId, model, color, mat);
}

void renderBoxSized(uint16_t viewId, float x, float y, float z,
                    float sx, float sy, float sz, float r, float g, float b,
                    float mat) {
    float m[16];
    bx::mtxSRT(m, sx, sy, sz, 0.0f, 0.0f, 0.0f, x, y, z);
    renderBoxTransform(viewId, m, r, g, b, mat);
}

void renderBox(uint16_t viewId, float x, float y, float z, float size,
               float r, float g, float b) {
    renderBoxSized(viewId, x, y, z, size, size, size, r, g, b, 0.0f); // markers: flat
}

void renderShadow(uint16_t viewId, float x, float y, float z, float sx, float sz, float alpha) {
    if (s_depthPass) return;
    float m[16];
    bx::mtxSRT(m, sx, 0.2f, sz, 0.0f, 0.0f, 0.0f, x, y, z);
    const float color[4] = { 0.03f, 0.05f, 0.08f, alpha };
    // Alpha-blended, no depth write, so it darkens the surface without occluding.
    submitBox(viewId, m, color, 0.0f, BGFX_STATE_WRITE_RGB | BGFX_STATE_DEPTH_TEST_LESS
              | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
}

void renderCharacter(uint16_t viewId, float x, float y, float z, float heading, float walkPhase,
                     int style, const float* parent) {
    figure(viewId, x, y, z, heading, walkPhase, style, parent, false);
}

void setDepthPass(bool on) { s_depthPass = on; }
bool depthPass() { return s_depthPass; }

} // namespace ship_mesh

namespace {
void figure(uint16_t viewId, float x, float y, float z, float heading, float walkPhase,
            int style, const float* parent, bool steering) {
    const bool captain = (style == 0);
    const bool walking = walkPhase != 0 && !steering;
    const float swing = std::sin(walkPhase);
    const float bob = -0.035f * swing * swing;
    float local[16], mounted[16];
    bx::mtxSRT(local, 1, 1, 1, 0, -heading, 0, x, y, z);
    if (parent) bx::mtxMul(mounted, local, parent);
    Parts parts(parent ? mounted : local);

    // Local +Z is forward. The captain, dockworker, merchant and naval
    // officer share a skeleton but have different clothes and headwear.
    struct Outfit { uint32_t coat, trim, sash, hair, skin; };
    constexpr Outfit outfits[] = {
        {0x10515b, 0xf3bb52, 0xc52e22, 0x351c16, 0xc88454},
        {0xb06336, 0xf2d2a1, 0x245568, 0x211918, 0x87492f},
        {0x486f48, 0xffd07c, 0x8a3925, 0x633522, 0xd3996e},
        {0x9e3028, 0xf1c774, 0x222f44, 0x41271c, 0xaa6847},
    };
    const auto [coat, trim, sash, hair, skin] = outfits[std::clamp(style, 0, 3)];
    constexpr uint32_t shirt = 0xffeacf, boot = 0x3c241c, hide = 0x66391f, brass = 0xf6c05b;
    constexpr uint32_t felt = 0x14232e, ink = 0x211516;
    const float shoulder = 1.33f + bob;
    const float waist = 0.9f + bob;
    const float head = 1.565f + bob;

    // A limb segment connects two joints in the sagittal plane.
    auto segment = [&](uint32_t color, float px, float y0, float z0, float y1, float z1,
                       float width, float depth) {
        const float dy = y0 - y1, dz = z1 - z0;
        parts.add(color, px, (y0+y1)*0.5f, (z0+z1)*0.5f, width,
                  std::hypot(dy, dz) + 0.03f, depth, std::atan2(dz, dy));
    };

    for (float side : {-1.0f, 1.0f}) {
        // Flex the forward knee, leaving the other boot planted. The unit
        // stride is about 2.4 m for the shipyard's 2.65 rad/m walk cycle.
        const float lift = walking ? 0.12f * std::max(0.0f, side * std::cos(walkPhase)) : 0;
        const float footZ = side * swing * 0.29f;
        const float ankle = 0.115f + lift, hip = 0.82f + bob;
        const float knee = (ankle + hip) * 0.5f;
        const float kneeZ = footZ * 0.5f + 0.035f + lift;
        const float leg = side * 0.123f;
        segment(0x483832, leg, hip, 0, knee, kneeZ, 0.195f, 0.22f);
        segment(boot, leg, knee, kneeZ, ankle, footZ, 0.18f, 0.2f);
        parts.add(hide, leg, knee - 0.04f, kneeZ, 0.21f, 0.085f, 0.245f);
        parts.add(boot, leg, ankle, footZ + 0.035f, 0.196f, 0.145f, 0.31f);
        parts.add(ink, leg, lift + 0.025f, footZ + 0.035f, 0.21f, 0.05f, 0.33f);
        parts.add(brass, leg, ankle + 0.068f, footZ + 0.11f, 0.08f, 0.04f, 0.026f);

        const float arm = side * 0.298f;
        const float elbowZ = steering ? 0.08f : -side * swing * 0.13f;
        const float elbow = shoulder - 0.255f;
        const float handZ = steering ? 0.425f : elbowZ * 2 + 0.08f;
        const float hand = steering ? 1.145f : elbow - 0.25f + std::abs(elbowZ) * 0.34f;
        const float cuffY = std::lerp(elbow, hand, 0.65f);
        const float cuffZ = std::lerp(elbowZ, handZ, 0.65f);
        const float bend = std::atan2(handZ - elbowZ, elbow - hand);
        segment(coat, arm, shoulder, 0, elbow, elbowZ, 0.15f, 0.2f);
        segment(style == 1 ? shirt : coat, arm, elbow, elbowZ, hand, handZ, 0.145f, 0.17f);
        parts.add(sash, arm, cuffY, cuffZ, 0.168f, 0.085f, 0.19f, bend);
        parts.add(trim, arm, cuffY, cuffZ, 0.172f, 0.025f, 0.195f, bend);
        parts.add(skin, arm, hand, handZ, 0.13f, 0.145f, 0.15f);
        parts.add(coat, arm, shoulder, 0, 0.17f, 0.13f, 0.23f);
        if (captain || style == 3)
            parts.add(trim, arm, shoulder + 0.063f, 0, 0.2f, 0.046f, 0.235f);

        // Split coat tails move behind the knees. Narrow lapels flare
        // towards the epaulettes, framing the shirt and neckcloth.
        if (style != 1) {
            parts.add(coat, side * 0.116f, waist - 0.17f, -0.148f, 0.215f, 0.40f, 0.09f,
                      -0.22f + 0.11f * side * swing, 0, -0.065f * side);
            parts.add(trim, side * 0.115f, waist + 0.308f, 0.146f, 0.032f, 0.33f, 0.042f, 0, 0, side * 0.23f);
            for (int row = 0; row < 3; ++row)
                parts.add(brass, side * 0.165f, waist + 0.16f + 0.077f * row, 0.151f, 0.031f, 0.031f, 0.02f);
        }
    }
    parts.add(coat, 0, waist + 0.19f, 0, 0.454f, 0.579f, 0.287f);
    parts.add(shirt, 0, waist + 0.28f, 0.142f, 0.177f, 0.38f, 0.048f);
    parts.add(shirt, 0, shoulder + 0.065f, 0, 0.314f, 0.088f, 0.32f);
    parts.add(sash, 0, waist + 0.076f, 0, 0.465f, 0.095f, 0.315f);
    parts.add(boot, 0, waist - 0.015f, 0, 0.478f, 0.092f, 0.327f);
    parts.add(brass, 0, waist - 0.015f, 0.17f, 0.119f, 0.096f, 0.024f);
    parts.add(hide, 0, waist - 0.015f, 0.185f, 0.066f, 0.045f, 0.017f);
    parts.add(hide, 0.165f, waist - 0.064f, -0.206f, 0.138f, 0.164f, 0.09f);
    parts.add(brass, 0.165f, waist - 0.044f, -0.26f, 0.038f, 0.036f, 0.022f);
    if (captain) {
        for (float side : {-1.0f, 1.0f})
            parts.add(hide, 0.015f, waist + 0.29f, side * 0.179f, 0.076f, 0.55f, 0.031f, 0, 0, 0.695f);
        parts.add(brass, 0.108f, waist + 0.397f, 0.2f, 0.097f, 0.082f, 0.016f, 0, 0, 0.695f);
        // A cutlass in a leather scabbard, raked aft at the left hip.
        parts.add(boot, -0.256f, waist - 0.235f, -0.286f, 0.076f, 0.79f, 0.086f, -0.83f);
        parts.add(brass, -0.256f, waist - 0.499f, -0.576f, 0.08f, 0.062f, 0.09f, -0.83f);
        parts.add(brass, -0.256f, waist + 0.04f, 0.014f, 0.12f, 0.045f, 0.21f, -0.83f);
        parts.add(hide, -0.256f, waist + 0.108f, 0.088f, 0.056f, 0.164f, 0.056f, -0.83f);
    }

    parts.add(skin, 0, head, 0, 0.312f, 0.334f, 0.289f);
    parts.add(hair, 0, head, -0.114f, 0.354f, 0.37f, 0.147f);
    parts.add(skin, 0, head - 0.023f, 0.161f, 0.054f, 0.068f, 0.054f);
    for (float side : {-1.0f, 1.0f}) {
        parts.add(hair, side * 0.15f, head + 0.02f, -0.017f, 0.058f, 0.25f, 0.189f);
        parts.add(skin, side * 0.165f, head - 0.027f, 0.05f, 0.058f, 0.087f, 0.075f);
        parts.add(shirt, side * 0.07f, head + 0.014f, 0.148f, 0.06f, 0.037f, 0.017f);
        parts.add(ink, side * 0.066f, head + 0.014f, 0.158f, 0.029f, 0.041f, 0.01f);
        parts.add(hair, side * 0.074f, head + 0.054f, 0.15f, 0.087f, 0.019f, 0.024f, 0, 0, -0.085f*side);
    }
    parts.add(ink, 0, head - 0.087f, 0.148f, 0.084f, 0.016f, 0.014f);
    if (captain || style == 3) {
        parts.add(hair, 0, head - 0.133f, 0.091f, 0.285f, 0.081f, 0.122f);
        for (float side : {-1.0f, 1.0f})
            parts.add(hair, side * 0.064f, head - 0.065f, 0.157f, 0.12f, 0.037f, 0.03f, 0, 0, 0.23f * side);
    }
    if (captain || style == 2) {
        parts.add(brass, 0.176f, head - 0.087f, 0.057f, 0.038f, 0.06f, 0.032f);
        parts.add(hair, 0, head - 0.18f, -0.221f, 0.119f, 0.306f, 0.109f, -0.28f);
        parts.add(sash, 0, head - 0.1f, -0.202f, 0.143f, 0.052f, 0.124f);
    }
    parts.add(sash, 0, head + 0.116f, 0, 0.369f, 0.079f, 0.39f);
    if (captain) {
        // Gilt-edged tricorn, narrow in front with a swept-up back brim.
        parts.add(felt, 0, head + 0.218f, 0, 0.37f, 0.166f, 0.37f);
        parts.add(felt, 0, head + 0.166f, -0.027f, 0.512f, 0.058f, 0.49f);
        for (float side : {-1.0f, 1.0f}) {
            parts.add(felt, 0.172f * side, head + 0.226f, 0.019f, 0.082f, 0.14f, 0.594f, 0, side * 0.56f);
            parts.add(brass, 0.172f * side, head + 0.294f, 0.019f, 0.087f, 0.022f, 0.602f, 0, side * 0.56f);
        }
        parts.add(felt, 0, head + 0.223f, -0.23f, 0.642f, 0.135f, 0.071f);
        parts.add(brass, 0, head + 0.292f, -0.23f, 0.648f, 0.025f, 0.075f);
        parts.add(sash, -0.253f, head + 0.34f, -0.093f, 0.057f, 0.25f, 0.096f, 0.69f, 0, -0.21f);
        parts.add(brass, -0.244f, head + 0.245f, -0.006f, 0.071f, 0.071f, 0.055f);
    } else if (style == 2) {
        parts.add(trim, 0, head + 0.167f, 0, 0.57f, 0.042f, 0.51f);
        parts.add(trim, 0, head + 0.221f, 0, 0.366f, 0.105f, 0.346f);
    } else {
        parts.add(sash, 0, head + 0.177f, -0.026f, 0.334f, 0.092f, 0.33f);
        parts.add(trim, 0, head + 0.121f, 0.183f, 0.342f, 0.026f, 0.056f);
    }
    parts.draw(viewId);
}

} // namespace
