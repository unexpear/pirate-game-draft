// A short history of the stern in world metres, independent of the camera.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace sea {

class WakeTrail {
public:
    using Points = std::array<std::array<float, 4>, 12>;

    void clear() { *this = {}; }
    float x() const { return x_; }
    float z() const { return z_; }
    float heading() const { return heading_; }
    float halfLength() const { return halfLength_; }
    float halfBeam() const { return halfBeam_; }
    float strength() const { return head_.strength; }

    void update(float timeSec, float worldX, float worldZ, float heading, float speed,
                float halfLength, float halfBeam) {
        if (halfLength <= 0 || halfBeam <= 0) {
            clear();
            return;
        }
        const double dt = timeSec - head_.time;
        if (count_) {
            // Check the centre, since even an idle ship can swing its stern.
            const float dx = worldX - x_, dz = worldZ - z_;
            const float reach = 0.5f + 1.5f * std::max(speed, speed_) * float(dt);
            if (dt < 0 || dt > 2 * spacing || dx * dx + dz * dz > reach * reach)
                count_ = 0; // teleport or time discontinuity
            else if (dt == 0) return;
        }
        x_ = worldX;
        z_ = worldZ;
        heading_ = heading;
        speed_ = speed;
        halfLength_ = halfLength;
        halfBeam_ = halfBeam;

        // Full sail is near Froude 0.4. Leave some headroom for travel
        // speed and give broader hulls a stronger wash at the same speed.
        const float fullness = std::clamp(3 * halfBeam / halfLength, 0.6f, 1.4f);
        const float drive = (speed - 0.2f) * std::sqrt(fullness / (9.81f * 2 * halfLength)) / 0.5f;
        const Sample now{timeSec, worldX - halfLength * std::sin(heading),
                         worldZ - halfLength * std::cos(heading), std::clamp(drive, 0.0f, 1.0f)};
        if (now.strength > 0) lastMoving_ = timeSec;
        else if (timeSec - lastMoving_ >= 8) count_ = 0;

        // Interpolate between frames at a fixed cadence. The live endpoint
        // stays attached to the hull as the older samples spread and fade.
        if (count_) {
            for (double t = history_[0].time + spacing; t <= timeSec; t += spacing) {
                const float f = float((t - head_.time) / dt);
                push({t, std::lerp(head_.x, now.x, f), std::lerp(head_.z, now.z, f),
                      std::lerp(head_.strength, now.strength, f)});
            }
        } else if (now.strength > 0) push(now);
        head_ = now;
    }

    // Newest first. The shader fades by age, preserving the original drive
    // even when the ship stops. A negative age marks the end of the trail.
    Points points(float worldX, float worldZ) const {
        Points out{};
        for (auto& p : out) p[2] = -1;
        if (!count_) return out;
        out[0] = {head_.x - worldX, head_.z - worldZ, 0, head_.strength};
        std::size_t n = 1;
        for (std::size_t i = 0; i < count_; ++i) {
            const auto& p = history_[i];
            const float age = float(head_.time - p.time);
            if (age > 0.0001f) out[n++] = {p.x - worldX, p.z - worldZ, age, p.strength};
        }
        return out;
    }

private:
    struct Sample {
        double time;
        float x, z, strength;
    };
    static constexpr double spacing = 0.8;
    Sample head_{};
    std::array<Sample, 11> history_{};
    std::size_t count_ = 0;
    float x_ = 0, z_ = 0, heading_ = 0, speed_ = 0, halfLength_ = 0, halfBeam_ = 0, lastMoving_ = 0;

    void push(Sample sample) {
        count_ = std::min(count_ + 1, history_.size());
        std::move_backward(history_.begin(), history_.begin() + count_ - 1, history_.begin() + count_);
        history_[0] = sample;
    }
};

} // namespace sea
