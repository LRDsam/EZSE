#pragma once

#include "EZSE/Renderer/LineVertex.h"

#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"

#include <vector>

namespace ezse {

// Lines to see what the game does, such as where a raycast hits. Call it
// from anywhere; the Engine draws everything at the end of the frame. Without a window it does
// nothing, so the same code runs on a server.
class DebugDraw {
public:
    // The number of pieces in each ring of DrawSphere.
    static constexpr int c_sphereSegments = 24;

    // enabled: false when running headless; then every Draw call returns at once.
    explicit DebugDraw(bool enabled);

    // duration 0: from a tick it stays until the next tick, from a frame only this frame.
    // A longer duration is in seconds of real time.
    void DrawLine(const Vec3& from, const Vec3& to, const Vec3& color, float duration = 0.0f);

    // A box as 12 lines around center, the same as the Box shape: it reaches halfExtents from
    // center on each of its own axes (so it is twice as large), and rotation (length 1) turns it
    // around center. Quat{} lies along the axes of the world.
    void DrawBox(const Vec3& center, const Vec3& halfExtents, const Quat& rotation,
                 const Vec3& color, float duration = 0.0f);

    // A sphere as a wire model: three rings of c_sphereSegments pieces each, in the planes XY, XZ
    // and YZ through center.
    void DrawSphere(const Vec3& center, float radius, const Vec3& color, float duration = 0.0f);

    // A capsule as a wire model, the same as the Capsule shape: its core runs along its own Y axis
    // through center, halfHeight to each end, and rotation (length 1) turns it around center. A
    // ring of c_sphereSegments pieces around each end of the core, four lines along the side
    // between them, and over each end two half rings, in its own planes XY and YZ.
    void DrawCapsule(const Vec3& center, float halfHeight, float radius, const Quat& rotation,
                     const Vec3& color, float duration = 0.0f);

    // For the Engine: around each tick, and once at the end of each frame.
    void BeginTick();
    void EndTick();
    void EndFrame(float frameSeconds);

    // Adds the two vertices of every line that is alive to vertices (without clearing it first).
    void CollectVertices(std::vector<LineVertex>& vertices) const;

private:
    struct TimedLine {
        LineVertex from;
        LineVertex to;
        float remaining = 0.0f; // seconds
    };

    bool m_enabled = false;
    bool m_inTick = false;
    std::vector<LineVertex> m_frameVertices; // duration 0 from a frame
    std::vector<LineVertex> m_tickVertices;  // duration 0 from a tick
    std::vector<TimedLine> m_timedLines;     // duration above 0
};

} // namespace ezse
