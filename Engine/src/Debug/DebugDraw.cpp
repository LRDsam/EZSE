#include "EZSE/Engine/Debug/DebugDraw.h"

#include "EZSE/Math/Quat.h"

#include <cmath>
#include <numbers>

namespace ezse {

DebugDraw::DebugDraw(bool enabled) : m_enabled(enabled) {}

void DebugDraw::DrawLine(const Vec3& from, const Vec3& to, const Vec3& color, float duration) {
    if (!m_enabled) {
        return;
    }
    if (duration > 0.0f) {
        m_timedLines.push_back(TimedLine{.from = LineVertex{from, color},
                                         .to = LineVertex{to, color},
                                         .remaining = duration});
        return;
    }
    // Duration 0: a line from a tick must outlive the frame, or it flickers when a frame runs no
    // tick.
    if (m_inTick) {
        m_tickVertices.push_back(LineVertex{from, color});
        m_tickVertices.push_back(LineVertex{to, color});
    } else {
        m_frameVertices.push_back(LineVertex{from, color});
        m_frameVertices.push_back(LineVertex{to, color});
    }
}

void DebugDraw::DrawBox(const Vec3& center, const Vec3& halfExtents, const Quat& rotation,
                        const Vec3& color, float duration) {
    if (!m_enabled) {
        return;
    }
    // From the center to the middle of three sides; every corner adds or takes off each of them.
    const Vec3 x = Rotate(rotation, Vec3{halfExtents.x, 0.0f, 0.0f});
    const Vec3 y = Rotate(rotation, Vec3{0.0f, halfExtents.y, 0.0f});
    const Vec3 z = Rotate(rotation, Vec3{0.0f, 0.0f, halfExtents.z});

    // As the box itself sees it: right is +x, top is +y and front is +z.
    const Vec3 bottomFrontLeft = center - x - y + z;
    const Vec3 bottomFrontRight = center + x - y + z;
    const Vec3 bottomBackLeft = center - x - y - z;
    const Vec3 bottomBackRight = center + x - y - z;
    const Vec3 topFrontLeft = center - x + y + z;
    const Vec3 topFrontRight = center + x + y + z;
    const Vec3 topBackLeft = center - x + y - z;
    const Vec3 topBackRight = center + x + y - z;

    // The bottom.
    DrawLine(bottomFrontLeft, bottomFrontRight, color, duration);
    DrawLine(bottomFrontRight, bottomBackRight, color, duration);
    DrawLine(bottomBackRight, bottomBackLeft, color, duration);
    DrawLine(bottomBackLeft, bottomFrontLeft, color, duration);
    // The vertical edges.
    DrawLine(bottomFrontLeft, topFrontLeft, color, duration);
    DrawLine(bottomFrontRight, topFrontRight, color, duration);
    DrawLine(bottomBackRight, topBackRight, color, duration);
    DrawLine(bottomBackLeft, topBackLeft, color, duration);
    // The top.
    DrawLine(topFrontLeft, topFrontRight, color, duration);
    DrawLine(topFrontRight, topBackRight, color, duration);
    DrawLine(topBackRight, topBackLeft, color, duration);
    DrawLine(topBackLeft, topFrontLeft, color, duration);
}

void DebugDraw::DrawSphere(const Vec3& center, float radius, const Vec3& color, float duration) {
    if (!m_enabled) {
        return;
    }
    // Each ring is center + a * cos + b * sin for two of the axes, scaled to the radius. The
    // three rings share their angles, so each cos and sin is computed once instead of three times.
    const Vec3 x{radius, 0.0f, 0.0f};
    const Vec3 y{0.0f, radius, 0.0f};
    const Vec3 z{0.0f, 0.0f, radius};
    const auto pointOn = [&center](const Vec3& a, const Vec3& b, float cosine, float sine) {
        return center + a * cosine + b * sine;
    };

    // At angle 0 each ring starts at center + a.
    Vec3 previousXY = center + x;
    Vec3 previousXZ = center + x;
    Vec3 previousYZ = center + y;
    const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(c_sphereSegments);
    for (int i = 1; i <= c_sphereSegments; ++i) {
        const float angle = static_cast<float>(i) * step;
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);

        const Vec3 pointXY = pointOn(x, y, cosine, sine);
        const Vec3 pointXZ = pointOn(x, z, cosine, sine);
        const Vec3 pointYZ = pointOn(y, z, cosine, sine);
        DrawLine(previousXY, pointXY, color, duration);
        DrawLine(previousXZ, pointXZ, color, duration);
        DrawLine(previousYZ, pointYZ, color, duration);
        previousXY = pointXY;
        previousXZ = pointXZ;
        previousYZ = pointYZ;
    }
}

void DebugDraw::DrawCapsule(const Vec3& center, float halfHeight, float radius,
                            const Quat& rotation, const Vec3& color, float duration) {
    if (!m_enabled) {
        return;
    }
    // The axes of the capsule in the world, at the length of the radius, and from the center to
    // the top end of its core. The bottom end lies at center - offset.
    const Vec3 x = Rotate(rotation, Vec3{radius, 0.0f, 0.0f});
    const Vec3 y = Rotate(rotation, Vec3{0.0f, radius, 0.0f});
    const Vec3 z = Rotate(rotation, Vec3{0.0f, 0.0f, radius});
    const Vec3 offset = Rotate(rotation, Vec3{0.0f, halfHeight, 0.0f});
    const auto pointOn = [&center](const Vec3& a, const Vec3& b, float cosine, float sine) {
        return center + a * cosine + b * sine;
    };

    // Three circles around center, as in DrawSphere. The XZ circle is drawn at both ends of the
    // core. The XY and ZY circles are cut in two: from angle 0 to pi the sine is not negative, so
    // that half bends towards +y and goes over the top end; the other half over the bottom end.
    Vec3 previousXY = center + x;
    Vec3 previousXZ = center + x;
    Vec3 previousZY = center + z;
    const float step = 2.0f * std::numbers::pi_v<float> / static_cast<float>(c_sphereSegments);
    for (int i = 1; i <= c_sphereSegments; ++i) {
        const float angle = static_cast<float>(i) * step;
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);

        const Vec3 pointXY = pointOn(x, y, cosine, sine);
        const Vec3 pointXZ = pointOn(x, z, cosine, sine);
        const Vec3 pointZY = pointOn(z, y, cosine, sine);
        if (i <= c_sphereSegments / 2) {
            DrawLine(previousXY + offset, pointXY + offset, color, duration);
            DrawLine(previousZY + offset, pointZY + offset, color, duration);
        } else {
            DrawLine(previousXY - offset, pointXY - offset, color, duration);
            DrawLine(previousZY - offset, pointZY - offset, color, duration);
        }
        DrawLine(previousXZ + offset, pointXZ + offset, color, duration);
        DrawLine(previousXZ - offset, pointXZ - offset, color, duration);
        previousXY = pointXY;
        previousXZ = pointXZ;
        previousZY = pointZY;
    }
    // The side: from the top ring to the bottom one, where the half rings start.
    DrawLine(center + offset + x, center - offset + x, color, duration);
    DrawLine(center + offset - x, center - offset - x, color, duration);
    DrawLine(center + offset + z, center - offset + z, color, duration);
    DrawLine(center + offset - z, center - offset - z, color, duration);
}

void DebugDraw::BeginTick() {
    // The lines of the previous tick are replaced by those of this one. With two ticks in one
    // frame only the last is seen, which is what the frame shows.
    m_tickVertices.clear();
    m_inTick = true;
}

void DebugDraw::EndTick() {
    m_inTick = false;
}

void DebugDraw::EndFrame(float frameSeconds) {
    m_frameVertices.clear();
    for (TimedLine& timedLine : m_timedLines) {
        timedLine.remaining -= frameSeconds;
    }
    std::erase_if(m_timedLines,
                  [](const TimedLine& timedLine) { return timedLine.remaining <= 0.0f; });
}

void DebugDraw::CollectVertices(std::vector<LineVertex>& vertices) const {
    vertices.insert(vertices.end(), m_frameVertices.begin(), m_frameVertices.end());
    vertices.insert(vertices.end(), m_tickVertices.begin(), m_tickVertices.end());
    for (const TimedLine& timedLine : m_timedLines) {
        vertices.push_back(timedLine.from);
        vertices.push_back(timedLine.to);
    }
}

} // namespace ezse
