#include "EZSE/Physics/CharacterMovement.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace ezse {

namespace {

// Below this length in meters, what is left of a move is too small to sweep.
constexpr float c_remainderTolerance = 0.0001f;
// How far below the capsule the ground probe looks, in skin widths.
constexpr float c_groundProbeSkinWidths = 4.0f;
// In the air, a character that moves away from the ground faster than this, in meters per second,
// does not land on it. Not 0: after sliding along the ground a rounding error may be left.
constexpr float c_leavingTolerance = 0.001f;
// To see the surface behind an edge: how far past the edge a ray goes down, and how far above the
// edge it starts, in meters. It starts higher than a slope that is only just too steep rises over
// that distance, so it sees that slope from outside.
constexpr float c_edgeProbeInset = 0.01f;
constexpr float c_edgeProbeHeight = 0.02f;

// vector without the part that goes into a surface with this normal (length 1, pointing out of
// the surface): what is left runs along the surface. A part that moves away from the surface
// stays, so a character can still leave it, such as when jumping off the ground.
Vec3 RemoveInto(const Vec3& vector, const Vec3& normal) {
    const float along = Dot(vector, normal);
    if (along >= 0.0f) {
        return vector;
    }
    return vector - normal * along;
}

// Whether a surface with this normal (length 1) is flat enough to stand and walk on.
bool IsWalkable(const Vec3& normal, float maxSlopeAngle) {
    return normal.y >= std::cos(maxSlopeAngle);
}

// The normal of the ground that a sweep down hit, or nothing if it cannot be walked on. The round
// bottom of a capsule touches the edge of a step with a slanted normal, however flat the step is.
// So below maxEdgeHeight (in world space) the surface just behind the edge counts instead.
std::optional<Vec3> FindGroundNormal(const PhysicsScene& scene, const RaycastHit& hit,
                                     float maxEdgeHeight, const CharacterMoveSettings& settings,
                                     const QueryFilter& filter) {
    if (IsWalkable(hit.normal, settings.maxSlopeAngle)) {
        return hit.normal;
    }
    const Vec3 outward{hit.normal.x, 0.0f, hit.normal.z};
    if (hit.point.y > maxEdgeHeight || Length(outward) == 0.0f) {
        return std::nullopt;
    }

    const Vec3 origin = hit.point - Normalize(outward) * c_edgeProbeInset +
                        Vec3::Up * c_edgeProbeHeight;
    const std::optional<RaycastHit> surface = scene.Raycast(
        Ray{.origin = origin, .direction = Vec3::Down}, 2.0f * c_edgeProbeHeight, filter);
    // At distance 0 the ray starts inside a shape, such as a very steep slope: not an edge.
    if (!surface || surface->distance == 0.0f ||
        !IsWalkable(surface->normal, settings.maxSlopeAngle)) {
        return std::nullopt;
    }
    return surface->normal;
}

// What SlideMove did.
struct SlideResult {
    Vec3 movement;  // how far the capsule actually moved
    Vec3 velocity;  // the velocity without the parts that went into what it hit
    bool blocked = false; // whether it hit something too steep to walk on
};

// Sweeps capsule by displacement through scene and slides along what it hits, up to
// maxIterations sweeps. velocity loses the same parts as the displacement, except on the ground to
// a slope it can walk on. grounded makes a slope too steep to walk on a wall.
SlideResult SlideMove(const PhysicsScene& scene, const Capsule& capsule,
                      const Vec3& displacement, const Vec3& velocity, bool grounded,
                      const CharacterMoveSettings& settings, const QueryFilter& filter) {
    SlideResult result{.movement = {}, .velocity = velocity};
    Vec3 remaining = displacement;
    Capsule moved = capsule;

    for (int iteration = 0; iteration < settings.maxIterations; ++iteration) {
        const float length = Length(remaining);
        if (length <= c_remainderTolerance) {
            break;
        }
        // Where the capsule goes this iteration: after sliding, no longer along the velocity.
        const Vec3 direction = remaining * (1.0f / length);

        moved.center = capsule.center + result.movement;
        // A skin width further than the move, so a surface just beyond it still keeps its
        // distance.
        const std::optional<RaycastHit> hit =
            scene.ShapeCast(moved, direction, length + settings.skinWidth, filter);
        if (!hit) {
            result.movement = result.movement + remaining;
            break;
        }

        if (hit->distance == 0.0f) {
            // It starts inside the shape. ShapeCast gives no depth, so push it out a skin width
            // at a time without using up the move; the next sweep then hits the surface itself.
            result.movement = result.movement + hit->normal * settings.skinWidth;
            continue;
        }

        // Stop a skin width in front of the surface. Closer than that already, stay put rather
        // than step back into whatever is behind.
        const float travel = std::max(hit->distance - settings.skinWidth, 0.0f);
        result.movement = result.movement + direction * travel;
        remaining = remaining - direction * travel;

        if (!IsWalkable(hit->normal, settings.maxSlopeAngle)) {
            result.blocked = true;
        }

        // On the ground a slope facing up but too steep to walk on is a wall: with its upward
        // part, sliding would push the character up it. A surface facing down, such as a ceiling,
        // stays as it is; without its upward part nothing would be left of it.
        Vec3 slideNormal = hit->normal;
        if (grounded && slideNormal.y > 0.0f && !IsWalkable(slideNormal, settings.maxSlopeAngle)) {
            slideNormal.y = 0.0f;
            slideNormal = Normalize(slideNormal);
        }

        // Slide: the rest of the move and the velocity lose what goes into the surface.
        remaining = RemoveInto(remaining, slideNormal);
        // Walking up a slope only steers the move. If the velocity lost a part as well, a character
        // that builds on its velocity would lose more of it every tick and hardly get up the slope.
        if (!grounded || !IsWalkable(hit->normal, settings.maxSlopeAngle)) {
            result.velocity = RemoveInto(result.velocity, slideNormal);
        }
    }
    return result;
}

// The length of vector along the ground: x and z only.
float HorizontalLength(const Vec3& vector) {
    return Length(Vec3{vector.x, 0.0f, vector.z});
}

} // namespace

CharacterMoveResult MoveCharacter(const PhysicsScene& scene, const Capsule& capsule,
                                  const Vec3& velocity, bool grounded, float deltaTime,
                                  const CharacterMoveSettings& settings,
                                  const QueryFilter& filter) {
    const SlideResult slide =
        SlideMove(scene, capsule, velocity * deltaTime, velocity, grounded, settings, filter);
    CharacterMoveResult result{.movement = slide.movement, .velocity = slide.velocity};
    // The height of its lowest point before the move: what it steps onto is measured from here.
    const float bottom = CoreSupport(capsule, Vec3::Down).y - capsule.radius;

    // Blocked on the ground: try again over a step. Up as far as fits, the same move from there,
    // and back down onto the step.
    if (grounded && slide.blocked) {
        // Up: a sweep, so a ceiling lower than a step keeps the capsule below it.
        const std::optional<RaycastHit> ceilingHit = scene.ShapeCast(
            capsule, Vec3::Up, settings.maxStepHeight + settings.skinWidth, filter);
        float rise = 0.0f;
        if (ceilingHit) {
            rise = std::max(ceilingHit->distance - settings.skinWidth, 0.0f);
        } else {
            rise = settings.maxStepHeight;
        }

        Capsule capsuleUp = capsule;
        capsuleUp.center.y += rise;

        // Forward: the whole move again, from the raised capsule.
        const SlideResult stepSlide = SlideMove(scene, capsuleUp, velocity * deltaTime, velocity,
                                                grounded, settings, filter);

        // Down: as far as it went up, to land on the step.
        capsuleUp.center = capsuleUp.center + stepSlide.movement;
        const std::optional<RaycastHit> stepHitDown =
            scene.ShapeCast(capsuleUp, Vec3::Down, rise + settings.skinWidth, filter);

        // Keep the step only on ground it can walk on, and only if it got further: not onto a
        // steep slope, into the air or up against a wall higher than a step. Nor onto anything
        // higher than it went up: in a long move its round bottom can slide up over such an edge.
        const float maxLandingHeight = bottom + rise;
        if (stepHitDown && stepHitDown->point.y <= maxLandingHeight &&
            FindGroundNormal(scene, *stepHitDown, maxLandingHeight, settings, filter) &&
            HorizontalLength(stepSlide.movement) > HorizontalLength(slide.movement)) {
            const float drop = std::max(stepHitDown->distance - settings.skinWidth, 0.0f);
            result.movement =
                Vec3::Up * rise + stepSlide.movement + Vec3::Down * drop;
            result.velocity = stepSlide.velocity;
        }
    }

    Capsule moved = capsule;
    moved.center = capsule.center + result.movement;
    // Ground probe: a sweep down from where the capsule ended. On the ground it looks far enough
    // to follow a slope or stairs down; in the air just far enough to see the ground.
    const float probeLength =
        grounded ? settings.groundSnapDistance : c_groundProbeSkinWidths * settings.skinWidth;
    const std::optional<RaycastHit> groundHit =
        scene.ShapeCast(moved, Vec3::Down, probeLength, filter);

    if (!groundHit) {
        return result;
    }

    // In the air an edge is no ground: it slides off, rather than hang on to a ledge it just
    // missed. Nor does it land on ground it moves away from: just after a jump up a slope, the
    // ground is still within reach of the probe.
    std::optional<Vec3> groundNormal;
    if (grounded) {
        groundNormal = FindGroundNormal(scene, *groundHit, bottom + settings.maxStepHeight,
                                        settings, filter);
    } else if (IsWalkable(groundHit->normal, settings.maxSlopeAngle) &&
               Dot(result.velocity, groundHit->normal) <= c_leavingTolerance) {
        groundNormal = groundHit->normal;
    }

    if (groundNormal) {
        if (grounded) {
            // Stay on the ground: straight down, the way the probe went, to a skin width above
            // it. Closer than that already, stay put rather than move up without a sweep.
            const float drop = std::max(groundHit->distance - settings.skinWidth, 0.0f);
            result.movement = result.movement + Vec3::Down * drop;
        }
        result.grounded = true;
        result.groundNormal = *groundNormal;
    }
    return result;
}

} // namespace ezse
