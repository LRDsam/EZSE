#include "EZSE/Physics/CharacterMovement.h"
#include "EZSE/Physics/Distance.h"
#include "EZSE/Physics/PhysicsScene.h"
#include "EZSE/Physics/Ray.h"
#include "EZSE/Physics/Raycast.h"
#include "EZSE/Physics/Shapes.h"
#include "EZSE/Physics/SpatialHash.h"

// The private core of GJK, from Physics/src.
#include "Gjk.h"

#include "EZSE/Math/Aabb.h"
#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
#include <random>
#include <vector>

namespace {

int failureCount = 0;

void Check(bool condition, const char* description) {
    if (condition) {
        std::cout << "[PASS] " << description << '\n';
    } else {
        std::cout << "[FAIL] " << description << '\n';
        ++failureCount;
    }
}

bool NearlyEqual(float a, float b) {
    return std::abs(a - b) < 0.0001f;
}

bool NearlyEqual(const ezse::Vec3& a, const ezse::Vec3& b) {
    return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z);
}

void TestRaycastSphere() {
    // A sphere of radius 1, five meters in front of the origin.
    const ezse::Sphere sphere{.center = {0.0f, 0.0f, -5.0f}, .radius = 1.0f};
    const ezse::Ray ray{.origin = {0.0f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};

    const std::optional<ezse::RaycastHit> hit = ezse::RaycastSphere(ray, 100.0f, sphere);
    Check(hit.has_value(), "RaycastSphere: a ray straight at the sphere hits it");
    if (hit) {
        Check(NearlyEqual(hit->distance, 4.0f),
              "RaycastSphere: the distance is to the near side of the sphere");
        Check(NearlyEqual(hit->point, {0.0f, 0.0f, -4.0f}),
              "RaycastSphere: the point lies on the near side");
        Check(NearlyEqual(hit->normal, {0.0f, 0.0f, 1.0f}),
              "RaycastSphere: the normal points out of the sphere, towards the ray");
        Check(hit->entity.id == 0, "RaycastSphere: a ray against one shape has no entity");
    }

    // Hitting off center: the normal is still out of the sphere, with length 1.
    const ezse::Ray offCenter{.origin = {0.6f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> sideHit = ezse::RaycastSphere(offCenter, 100.0f, sphere);
    Check(sideHit && NearlyEqual(sideHit->distance, 4.2f) &&
              NearlyEqual(sideHit->normal, {0.6f, 0.0f, 0.8f}),
          "RaycastSphere: off center, the distance and the normal follow the curve");

    const ezse::Ray beside{.origin = {1.5f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    Check(!ezse::RaycastSphere(beside, 100.0f, sphere),
          "RaycastSphere: a ray beside the sphere misses");

    const ezse::Ray away{.origin = {0.0f, 0.0f, 0.0f}, .direction = {0.0f, 0.0f, 1.0f}};
    Check(!ezse::RaycastSphere(away, 100.0f, sphere),
          "RaycastSphere: a ray pointing away from the sphere misses");

    Check(!ezse::RaycastSphere(ray, 3.0f, sphere),
          "RaycastSphere: a sphere beyond maxDistance is not hit");
    Check(ezse::RaycastSphere(ray, 4.5f, sphere).has_value(),
          "RaycastSphere: a sphere within maxDistance is hit");

    // Starting inside, also when pointing away from the center: a hit at 0.
    const ezse::Ray inside{.origin = {0.0f, 0.0f, -5.5f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> insideHit = ezse::RaycastSphere(inside, 100.0f, sphere);
    Check(insideHit && NearlyEqual(insideHit->distance, 0.0f) &&
              NearlyEqual(insideHit->point, inside.origin) &&
              NearlyEqual(insideHit->normal, {0.0f, 0.0f, 1.0f}),
          "RaycastSphere: from inside, a hit at distance 0 with the normal against the ray");
}

void TestRaycastBox() {
    // A box of 2 x 4 x 2 meters, five meters in front of the origin.
    const ezse::Box box{.center = {0.0f, 0.0f, -5.0f}, .halfExtents = {1.0f, 2.0f, 1.0f}};
    const ezse::Ray ray{.origin = {0.0f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};

    const std::optional<ezse::RaycastHit> hit = ezse::RaycastBox(ray, 100.0f, box);
    Check(hit.has_value(), "RaycastBox: a ray straight at the box hits it");
    if (hit) {
        Check(NearlyEqual(hit->distance, 4.0f), "RaycastBox: the distance is to the near face");
        Check(NearlyEqual(hit->point, {0.0f, 0.0f, -4.0f}),
              "RaycastBox: the point lies on the near face");
        Check(NearlyEqual(hit->normal, {0.0f, 0.0f, 1.0f}),
              "RaycastBox: the normal of the +z face points along +z");
        Check(hit->entity.id == 0, "RaycastBox: a ray against one shape has no entity");
    }

    // The other faces: each normal points out of the face the ray enters through.
    const ezse::Ray fromRight{.origin = {5.0f, 0.0f, -5.0f}, .direction = {-1.0f, 0.0f, 0.0f}};
    const std::optional<ezse::RaycastHit> rightHit = ezse::RaycastBox(fromRight, 100.0f, box);
    Check(rightHit && NearlyEqual(rightHit->distance, 4.0f) &&
              NearlyEqual(rightHit->normal, {1.0f, 0.0f, 0.0f}),
          "RaycastBox: from the right, the +x face with its normal");
    const ezse::Ray fromAbove{.origin = {0.0f, 10.0f, -5.0f}, .direction = {0.0f, -1.0f, 0.0f}};
    const std::optional<ezse::RaycastHit> topHit = ezse::RaycastBox(fromAbove, 100.0f, box);
    Check(topHit && NearlyEqual(topHit->distance, 8.0f) &&
              NearlyEqual(topHit->normal, {0.0f, 1.0f, 0.0f}),
          "RaycastBox: from above, the +y face with its normal");

    // Diagonal: through the +z face, not first through the plane of a side face.
    const ezse::Vec3 diagonal = ezse::Normalize(ezse::Vec3{0.1f, 0.0f, -1.0f});
    const ezse::Ray slanted{.origin = {0.0f, 0.0f, 0.0f}, .direction = diagonal};
    const std::optional<ezse::RaycastHit> slantedHit = ezse::RaycastBox(slanted, 100.0f, box);
    Check(slantedHit && NearlyEqual(slantedHit->normal, {0.0f, 0.0f, 1.0f}) &&
              NearlyEqual(slantedHit->point.z, -4.0f),
          "RaycastBox: a slanted ray gets the face it really enters through");

    const ezse::Ray beside{.origin = {3.0f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    Check(!ezse::RaycastBox(beside, 100.0f, box),
          "RaycastBox: a ray parallel to a face, outside the box, misses");

    const ezse::Ray onFacePlane{.origin = {1.0f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    Check(ezse::RaycastBox(onFacePlane, 100.0f, box).has_value(),
          "RaycastBox: a ray along the plane of a face touches the box");

    const ezse::Ray away{.origin = {0.0f, 0.0f, 0.0f}, .direction = {0.0f, 0.0f, 1.0f}};
    Check(!ezse::RaycastBox(away, 100.0f, box), "RaycastBox: a ray pointing away misses");

    Check(!ezse::RaycastBox(ray, 3.0f, box), "RaycastBox: a box beyond maxDistance is not hit");

    const ezse::Ray inside{.origin = {0.0f, 0.0f, -5.0f}, .direction = {1.0f, 0.0f, 0.0f}};
    const std::optional<ezse::RaycastHit> insideHit = ezse::RaycastBox(inside, 100.0f, box);
    Check(insideHit && NearlyEqual(insideHit->distance, 0.0f) &&
              NearlyEqual(insideHit->point, inside.origin) &&
              NearlyEqual(insideHit->normal, {-1.0f, 0.0f, 0.0f}),
          "RaycastBox: from inside, a hit at distance 0 with the normal against the ray");
}

constexpr float c_quarterTurn = std::numbers::pi_v<float> / 2.0f;

void TestRaycastRotatedBox() {
    // A quarter turn around Y: along X in the world, the box reaches halfExtents.z.
    const ezse::Box quarter{.center = {5.0f, 0.0f, 0.0f},
                            .halfExtents = {3.0f, 1.0f, 0.5f},
                            .rotation = ezse::AxisAngle(ezse::Vec3::Up, c_quarterTurn)};
    const ezse::Ray alongX{.origin = {0.0f, 0.0f, 0.0f}, .direction = {1.0f, 0.0f, 0.0f}};
    const std::optional<ezse::RaycastHit> hit = ezse::RaycastBox(alongX, 100.0f, quarter);
    Check(hit && NearlyEqual(hit->distance, 4.5f) && NearlyEqual(hit->point, {4.5f, 0.0f, 0.0f}),
          "RaycastBox: after a quarter turn, the ray meets another side of the box");
    Check(hit && NearlyEqual(hit->normal, {-1.0f, 0.0f, 0.0f}),
          "RaycastBox: after a quarter turn, the normal still points against the ray");
    Check(!ezse::RaycastBox(alongX, 4.4f, quarter) &&
              ezse::RaycastBox(alongX, 4.6f, quarter).has_value(),
          "RaycastBox: maxDistance works the same for a rotated box");

    // Turned by 45 degrees around Y: the ray meets a sloping side, beside the edge in front.
    const ezse::Quat eighth = ezse::AxisAngle(ezse::Vec3::Up, c_quarterTurn / 2.0f);
    const ezse::Box sloped{.center = {0.0f, 0.0f, -5.0f},
                           .halfExtents = {1.0f, 1.0f, 1.0f},
                           .rotation = eighth};
    const ezse::Ray beside{.origin = {0.5f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> slopedHit = ezse::RaycastBox(beside, 100.0f, sloped);
    const float half = std::sqrt(0.5f);
    Check(slopedHit && NearlyEqual(slopedHit->distance, 5.5f - std::sqrt(2.0f)) &&
              NearlyEqual(slopedHit->normal, {half, 0.0f, half}),
          "RaycastBox: on a sloping side, the distance and the normal follow the slope");

    // A thin wall from (-7, -7) to (7, 7) in x and -z: most of the box around it is empty.
    const ezse::Box wall{.center = {0.0f, 0.0f, 0.0f},
                         .halfExtents = {10.0f, 1.5f, 0.1f},
                         .rotation = eighth};
    const ezse::Ray downOnWall{.origin = {5.0f, 10.0f, -5.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> wallHit = ezse::RaycastBox(downOnWall, 100.0f, wall);
    Check(wallHit && NearlyEqual(wallHit->distance, 8.5f) &&
              NearlyEqual(wallHit->normal, ezse::Vec3::Up),
          "RaycastBox: a rotated wall is hit where it really is");
    const ezse::Ray downBesideWall{.origin = {5.0f, 10.0f, 5.0f}, .direction = ezse::Vec3::Down};
    Check(!ezse::RaycastBox(downBesideWall, 100.0f, wall),
          "RaycastBox: a rotated wall is not hit in the empty space around it");

    const ezse::Ray inside{.origin = {5.0f, 0.0f, -5.0f}, .direction = {1.0f, 0.0f, 0.0f}};
    const std::optional<ezse::RaycastHit> insideHit = ezse::RaycastBox(inside, 100.0f, wall);
    Check(insideHit && insideHit->distance == 0.0f &&
              NearlyEqual(insideHit->point, inside.origin) &&
              NearlyEqual(insideHit->normal, {-1.0f, 0.0f, 0.0f}),
          "RaycastBox: from inside a rotated box, the hit is at the origin, in the world");

    // Turning the ray and the box together must turn the hit with them, and change nothing else.
    const ezse::Quat turn =
        ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
    const ezse::Box straight{.center = {1.0f, 2.0f, -1.0f}, .halfExtents = {1.0f, 2.0f, 0.5f}};
    const ezse::Box turned{.center = ezse::Rotate(turn, straight.center),
                           .halfExtents = straight.halfExtents,
                           .rotation = turn};
    bool allSame = true;
    int hitCount = 0;
    int missCount = 0;
    for (int x = -5; x <= 5; ++x) {
        for (int y = -5; y <= 5; ++y) {
            // From in front of the box towards a grid of points that is wider than the box.
            const ezse::Vec3 origin{-3.0f, 1.0f, 4.0f};
            const ezse::Vec3 target = straight.center + ezse::Vec3{static_cast<float>(x) * 0.47f,
                                                                  static_cast<float>(y) * 0.73f,
                                                                  0.0f};
            const ezse::Ray ray{.origin = origin, .direction = ezse::Normalize(target - origin)};
            const ezse::Ray turnedRay{.origin = ezse::Rotate(turn, ray.origin),
                                      .direction = ezse::Rotate(turn, ray.direction)};
            const auto expected = ezse::RaycastBox(ray, 100.0f, straight);
            const auto actual = ezse::RaycastBox(turnedRay, 100.0f, turned);
            if (expected.has_value() != actual.has_value()) {
                allSame = false;
            } else if (expected) {
                ++hitCount;
                allSame = allSame && NearlyEqual(actual->distance, expected->distance) &&
                          NearlyEqual(actual->point, ezse::Rotate(turn, expected->point)) &&
                          NearlyEqual(actual->normal, ezse::Rotate(turn, expected->normal));
            } else {
                ++missCount;
            }
        }
    }
    Check(allSame, "RaycastBox: turning 121 rays and the box together only turns the hits");
    Check(hitCount > 20 && missCount > 20,
          "RaycastBox: those rays are a mix of hits and misses");
}

void TestRaycastCapsule() {
    // Upright, five meters in front of the origin: the core runs from y = -1 to 1, and the
    // capsule reaches from y = -1.5 to 1.5.
    const ezse::Capsule capsule{
        .center = {0.0f, 0.0f, -5.0f}, .halfHeight = 1.0f, .radius = 0.5f};
    const ezse::Ray ray{.origin = {0.0f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};

    const std::optional<ezse::RaycastHit> hit = ezse::RaycastCapsule(ray, 100.0f, capsule);
    Check(hit.has_value(), "RaycastCapsule: a ray straight at the capsule hits it");
    if (hit) {
        Check(NearlyEqual(hit->distance, 4.5f) && NearlyEqual(hit->point, {0.0f, 0.0f, -4.5f}),
              "RaycastCapsule: the distance and the point are on the near side");
        Check(NearlyEqual(hit->normal, {0.0f, 0.0f, 1.0f}),
              "RaycastCapsule: on the side, the normal points away from the core");
        Check(hit->entity.id == 0, "RaycastCapsule: a ray against one shape has no entity");
    }

    // Above the core, but within the radius: the half sphere on top, 0.3 above its center.
    const ezse::Ray high{.origin = {0.0f, 1.3f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> highHit = ezse::RaycastCapsule(high, 100.0f, capsule);
    Check(highHit && NearlyEqual(highHit->distance, 4.6f) &&
              NearlyEqual(highHit->normal, {0.0f, 0.6f, 0.8f}),
          "RaycastCapsule: above the core, the end is hit as a sphere");

    // Along the core: only an end can be hit.
    const ezse::Ray down{.origin = {0.0f, 5.0f, -5.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> topHit = ezse::RaycastCapsule(down, 100.0f, capsule);
    Check(topHit && NearlyEqual(topHit->distance, 3.5f) &&
              NearlyEqual(topHit->point, {0.0f, 1.5f, -5.0f}) &&
              NearlyEqual(topHit->normal, ezse::Vec3::Up),
          "RaycastCapsule: straight down, the top of the upper end");
    const ezse::Ray up{.origin = {0.0f, -5.0f, -5.0f}, .direction = ezse::Vec3::Up};
    const std::optional<ezse::RaycastHit> bottomHit = ezse::RaycastCapsule(up, 100.0f, capsule);
    Check(bottomHit && NearlyEqual(bottomHit->distance, 3.5f) &&
              NearlyEqual(bottomHit->normal, ezse::Vec3::Down),
          "RaycastCapsule: straight up, the bottom of the lower end");

    // Down, off the axis but within the radius: the ray starts inside the endless cylinder, so
    // the side is skipped and the end is hit off its top.
    const ezse::Ray downOffAxis{.origin = {0.2f, 5.0f, -5.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> offAxisHit =
        ezse::RaycastCapsule(downOffAxis, 100.0f, capsule);
    const float rise = std::sqrt(0.21f); // above the center of the end, at 0.2 beside it
    Check(offAxisHit && NearlyEqual(offAxisHit->distance, 4.0f - rise) &&
              NearlyEqual(offAxisHit->normal, ezse::Vec3{0.4f, 2.0f * rise, 0.0f}),
          "RaycastCapsule: down beside the axis, the end is hit off its top");

    const ezse::Ray beside{.origin = {0.6f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    Check(!ezse::RaycastCapsule(beside, 100.0f, capsule),
          "RaycastCapsule: a ray beside the capsule misses");
    const ezse::Ray over{.origin = {0.0f, 1.6f, 0.0f}, .direction = ezse::Vec3::Forward};
    Check(!ezse::RaycastCapsule(over, 100.0f, capsule),
          "RaycastCapsule: a ray over the capsule misses");
    const ezse::Ray away{.origin = {0.0f, 0.0f, 0.0f}, .direction = {0.0f, 0.0f, 1.0f}};
    Check(!ezse::RaycastCapsule(away, 100.0f, capsule),
          "RaycastCapsule: a ray pointing away misses");

    Check(!ezse::RaycastCapsule(ray, 4.4f, capsule) &&
              ezse::RaycastCapsule(ray, 4.6f, capsule).has_value(),
          "RaycastCapsule: only a capsule within maxDistance is hit");

    // Starting inside, beside the core and in an end: a hit at 0.
    const ezse::Ray besideCore{.origin = {0.3f, 0.0f, -5.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> besideCoreHit =
        ezse::RaycastCapsule(besideCore, 100.0f, capsule);
    Check(besideCoreHit && NearlyEqual(besideCoreHit->distance, 0.0f) &&
              NearlyEqual(besideCoreHit->point, besideCore.origin) &&
              NearlyEqual(besideCoreHit->normal, {0.0f, 0.0f, 1.0f}),
          "RaycastCapsule: from inside, beside the core, a hit at 0 against the ray");
    const ezse::Ray inEnd{.origin = {0.0f, 1.2f, -5.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> inEndHit = ezse::RaycastCapsule(inEnd, 100.0f, capsule);
    Check(inEndHit && NearlyEqual(inEndHit->distance, 0.0f),
          "RaycastCapsule: from inside an end, a hit at 0");

    // Without a core it is a sphere.
    const ezse::Ray offCenter{.origin = {0.6f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> ballHit = ezse::RaycastCapsule(
        offCenter, 100.0f, ezse::Capsule{.center = {0.0f, 0.0f, -5.0f}, .radius = 1.0f});
    Check(ballHit && NearlyEqual(ballHit->distance, 4.2f) &&
              NearlyEqual(ballHit->normal, {0.6f, 0.0f, 0.8f}),
          "RaycastCapsule: with halfHeight 0, the same hit as a sphere");
}

void TestRaycastRotatedCapsule() {
    // Lying along X: the core runs from x = -1 to 1, so it is hit where an upright one is not.
    const ezse::Capsule lying{.center = {0.0f, 0.0f, -5.0f},
                              .halfHeight = 1.0f,
                              .radius = 0.5f,
                              .rotation = ezse::AxisAngle({0.0f, 0.0f, 1.0f}, -c_quarterTurn)};
    const ezse::Ray downOnSide{.origin = {0.8f, 5.0f, -5.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> sideHit =
        ezse::RaycastCapsule(downOnSide, 100.0f, lying);
    Check(sideHit && NearlyEqual(sideHit->distance, 4.5f) &&
              NearlyEqual(sideHit->point, {0.8f, 0.5f, -5.0f}) &&
              NearlyEqual(sideHit->normal, ezse::Vec3::Up),
          "RaycastCapsule: a lying capsule is hit on its side, from above");

    const ezse::Ray downOnEnd{.origin = {1.2f, 5.0f, -5.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> endHit = ezse::RaycastCapsule(downOnEnd, 100.0f, lying);
    const float rise = std::sqrt(0.21f); // above the center of the end, at 0.2 beside it
    Check(endHit && NearlyEqual(endHit->distance, 5.0f - rise) &&
              NearlyEqual(endHit->normal, ezse::Vec3{0.4f, 2.0f * rise, 0.0f}),
          "RaycastCapsule: a lying capsule is hit on its end, past its core");

    const ezse::Ray downPast{.origin = {1.6f, 5.0f, -5.0f}, .direction = ezse::Vec3::Down};
    Check(!ezse::RaycastCapsule(downPast, 100.0f, lying),
          "RaycastCapsule: a lying capsule is not hit past its end");

    // Turning the rays and the capsule together may only turn the hits, as for the box.
    const ezse::Quat turn =
        ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
    const ezse::Capsule straight{
        .center = {1.0f, 2.0f, -1.0f}, .halfHeight = 1.5f, .radius = 0.6f};
    const ezse::Capsule turned{.center = ezse::Rotate(turn, straight.center),
                               .halfHeight = straight.halfHeight,
                               .radius = straight.radius,
                               .rotation = turn};
    bool allSame = true;
    int hitCount = 0;
    int missCount = 0;
    for (int x = -5; x <= 5; ++x) {
        for (int y = -5; y <= 5; ++y) {
            // From in front of the capsule towards a grid of points that is wider than it.
            const ezse::Vec3 origin{-3.0f, 1.0f, 4.0f};
            const ezse::Vec3 target = straight.center + ezse::Vec3{static_cast<float>(x) * 0.3f,
                                                                  static_cast<float>(y) * 0.45f,
                                                                  0.0f};
            const ezse::Ray ray{.origin = origin, .direction = ezse::Normalize(target - origin)};
            const ezse::Ray turnedRay{.origin = ezse::Rotate(turn, ray.origin),
                                      .direction = ezse::Rotate(turn, ray.direction)};
            const auto expected = ezse::RaycastCapsule(ray, 100.0f, straight);
            const auto actual = ezse::RaycastCapsule(turnedRay, 100.0f, turned);
            if (expected.has_value() != actual.has_value()) {
                allSame = false;
            } else if (expected) {
                ++hitCount;
                allSame = allSame && NearlyEqual(actual->distance, expected->distance) &&
                          NearlyEqual(actual->point, ezse::Rotate(turn, expected->point)) &&
                          NearlyEqual(actual->normal, ezse::Rotate(turn, expected->normal));
            } else {
                ++missCount;
            }
        }
    }
    Check(allSame, "RaycastCapsule: turning 121 rays and the capsule together only turns the hits");
    Check(hitCount > 20 && missCount > 20,
          "RaycastCapsule: those rays are a mix of hits and misses");
}

using Ids = std::vector<std::uint32_t>;

// A box around center, reaching half on each axis.
ezse::Aabb BoxAround(const ezse::Vec3& center, float half) {
    const ezse::Vec3 extent{half, half, half};
    return ezse::Aabb{.min = center - extent, .max = center + extent};
}

// The ids of a query, sorted: a test compares them without caring in which order the hash finds
// them.
// Query on a const hash, without sorting afterwards: it gives the ids from low to high itself.
Ids SortedQuery(const ezse::SpatialHash& hash, const ezse::Aabb& bounds) {
    Ids ids;
    hash.Query(bounds, ids);
    return ids;
}

void TestSpatialHashQuery() {
    ezse::SpatialHash hash(4.0f);
    hash.Insert(0, BoxAround({1.0f, 1.0f, 1.0f}, 0.5f));
    hash.Insert(1, BoxAround({50.0f, 1.0f, 1.0f}, 0.5f));

    Check(SortedQuery(hash, BoxAround({1.0f, 1.0f, 1.0f}, 1.0f)) == Ids{0},
          "SpatialHash: a query finds what lies there, and not what lies far away");
    Check(SortedQuery(hash, BoxAround({20.0f, 20.0f, 20.0f}, 1.0f)).empty(),
          "SpatialHash: a query where nothing lies finds nothing");
    Check(SortedQuery(hash, ezse::Aabb{.min = {0.0f, 0.0f, 0.0f}, .max = {60.0f, 2.0f, 2.0f}}) ==
              Ids{0, 1},
          "SpatialHash: a query over many cells finds everything in them");

    // The same cell (0, 0, 0), but the boxes do not meet: the hash itself leaves it out.
    Check(SortedQuery(hash, BoxAround({3.0f, 3.0f, 3.0f}, 0.5f)).empty(),
          "SpatialHash: an id in the same cell whose box does not overlap is left out");
    Check(SortedQuery(hash, ezse::Aabb{.min = {1.5f, 0.0f, 0.0f}, .max = {2.0f, 1.0f, 1.0f}}) ==
              Ids{0},
          "SpatialHash: boxes that only touch count as overlapping");

    Ids out{7, 8, 9};
    hash.Query(BoxAround({20.0f, 20.0f, 20.0f}, 1.0f), out);
    Check(out.empty(), "SpatialHash: Query clears out first");
}

void TestSpatialHashManyCells() {
    ezse::SpatialHash hash(4.0f);
    // A wall of 20 meters along X lies in six cells (x from -2 to 3).
    hash.Insert(3, ezse::Aabb{.min = {-6.0f, 0.0f, 0.0f}, .max = {14.0f, 3.0f, 0.2f}});

    Check(SortedQuery(hash, ezse::Aabb{.min = {-10.0f, -1.0f, -1.0f},
                                       .max = {20.0f, 4.0f, 1.0f}}) == Ids{3},
          "SpatialHash: an id in several cells is found once");
    Check(SortedQuery(hash, BoxAround({13.0f, 1.0f, 0.0f}, 0.5f)) == Ids{3},
          "SpatialHash: an id in several cells is found from its far end");

    // More walls across the same cells, inserted out of order: each once, from low to high.
    hash.Insert(7, ezse::Aabb{.min = {-6.0f, 0.0f, 1.0f}, .max = {14.0f, 3.0f, 1.2f}});
    hash.Insert(1, ezse::Aabb{.min = {-6.0f, 0.0f, 2.0f}, .max = {14.0f, 3.0f, 2.2f}});
    hash.Insert(5, ezse::Aabb{.min = {-6.0f, 0.0f, -1.2f}, .max = {14.0f, 3.0f, -1.0f}});
    Check(SortedQuery(hash, ezse::Aabb{.min = {-10.0f, -1.0f, -2.0f},
                                       .max = {20.0f, 4.0f, 3.0f}}) == Ids{1, 3, 5, 7},
          "SpatialHash: several ids in several cells, each once and from low to high");
}

void TestSpatialHashNegative() {
    ezse::SpatialHash hash(4.0f);
    // On both sides of 0 on every axis, where floor and a plain cast differ.
    hash.Insert(0, BoxAround({-0.5f, -0.5f, -0.5f}, 0.25f));
    hash.Insert(1, BoxAround({0.5f, 0.5f, 0.5f}, 0.25f));
    hash.Insert(2, BoxAround({-100.0f, -30.0f, -250.0f}, 1.0f));

    Check(SortedQuery(hash, BoxAround({-0.5f, -0.5f, -0.5f}, 0.3f)) == Ids{0},
          "SpatialHash: an id just below 0 is found there");
    Check(SortedQuery(hash, BoxAround({0.5f, 0.5f, 0.5f}, 0.3f)) == Ids{1},
          "SpatialHash: an id just above 0 is found there");
    Check(SortedQuery(hash, BoxAround({0.0f, 0.0f, 0.0f}, 1.0f)) == Ids{0, 1},
          "SpatialHash: a query across 0 finds both sides");
    Check(SortedQuery(hash, BoxAround({-100.0f, -30.0f, -250.0f}, 0.5f)) == Ids{2},
          "SpatialHash: an id far into the negative is found");
}

void TestSpatialHashMove() {
    ezse::SpatialHash hash(4.0f);
    hash.Insert(0, BoxAround({1.0f, 1.0f, 1.0f}, 0.5f));

    // Within the same cell: only the box changes.
    hash.Move(0, BoxAround({3.0f, 1.0f, 1.0f}, 0.5f));
    Check(SortedQuery(hash, BoxAround({1.0f, 1.0f, 1.0f}, 0.3f)).empty(),
          "SpatialHash: after a Move within its cell, the old place is empty");
    Check(SortedQuery(hash, BoxAround({3.0f, 1.0f, 1.0f}, 0.3f)) == Ids{0},
          "SpatialHash: after a Move within its cell, it is found at the new place");

    // To cells far away.
    hash.Move(0, BoxAround({-40.0f, 1.0f, 20.0f}, 0.5f));
    Check(SortedQuery(hash, BoxAround({3.0f, 1.0f, 1.0f}, 2.0f)).empty(),
          "SpatialHash: after a Move to other cells, the old cells are empty");
    Check(SortedQuery(hash, BoxAround({-40.0f, 1.0f, 20.0f}, 0.3f)) == Ids{0},
          "SpatialHash: after a Move to other cells, it is found there");
}

void TestSpatialHashRemove() {
    ezse::SpatialHash hash(4.0f);
    // Three ids in one cell; removing the middle one moves the last into its place.
    hash.Insert(0, BoxAround({1.0f, 1.0f, 1.0f}, 0.5f));
    hash.Insert(1, BoxAround({2.0f, 1.0f, 1.0f}, 0.5f));
    hash.Insert(2, BoxAround({3.0f, 1.0f, 1.0f}, 0.5f));
    const ezse::Aabb cell{.min = {0.0f, 0.0f, 0.0f}, .max = {4.0f, 4.0f, 4.0f}};

    hash.Remove(1);
    Check(SortedQuery(hash, cell) == Ids{0, 2},
          "SpatialHash: after Remove, the other ids in its cell stay");

    hash.Remove(0);
    hash.Remove(2);
    Check(SortedQuery(hash, cell).empty(),
          "SpatialHash: after removing everything, nothing is found");

    // An id may come back, also in a cell that was emptied.
    hash.Insert(1, BoxAround({1.0f, 1.0f, 1.0f}, 0.5f));
    Check(SortedQuery(hash, cell) == Ids{1}, "SpatialHash: a removed id can be inserted again");
}

void TestSpatialHashIds() {
    ezse::SpatialHash hash(4.0f);
    // The ids do not have to come in order.
    hash.Insert(10, BoxAround({1.0f, 1.0f, 1.0f}, 0.5f));
    hash.Insert(2, BoxAround({1.5f, 1.0f, 1.0f}, 0.5f));
    Check(SortedQuery(hash, BoxAround({1.0f, 1.0f, 1.0f}, 1.0f)) == Ids{2, 10},
          "SpatialHash: ids inserted out of order are both found");

    // The stamps of one query must not hide ids from the next.
    Check(SortedQuery(hash, BoxAround({1.0f, 1.0f, 1.0f}, 1.0f)) == Ids{2, 10},
          "SpatialHash: a second query finds the same ids again");
}

// All ids that the walk gives, in its order.
Ids WalkIds(const ezse::SpatialHash& hash, const ezse::Ray& ray, float maxDistance) {
    Ids ids;
    ezse::SpatialHash::RayWalk walk = hash.WalkRay(ray, maxDistance);
    while (const auto cell = walk.Next()) {
        ids.insert(ids.end(), cell->begin(), cell->end());
    }
    return ids;
}

// The box in the middle of a cell of 4 meters, so it lies in that cell only.
ezse::Aabb BoxInCell(int x, int y, int z) {
    return BoxAround({static_cast<float>(x) * 4.0f + 2.0f, static_cast<float>(y) * 4.0f + 2.0f,
                      static_cast<float>(z) * 4.0f + 2.0f},
                     1.0f);
}

void TestRayWalkAxes() {
    // On each axis the cells -2, 0 and 1 hold an id; -1 is empty. Inserted out of order.
    ezse::SpatialHash alongX(4.0f);
    alongX.Insert(2, BoxInCell(1, 0, 0));
    alongX.Insert(0, BoxInCell(-2, 0, 0));
    alongX.Insert(1, BoxInCell(0, 0, 0));
    Check(WalkIds(alongX, {{-7.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}}, 20.0f) == Ids{0, 1, 2},
          "RayWalk: along +X, from near to far and past the empty cell");
    Check(WalkIds(alongX, {{7.0f, 1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}}, 20.0f) == Ids{2, 1, 0},
          "RayWalk: along -X, from near to far and past the empty cell");

    ezse::SpatialHash alongY(4.0f);
    alongY.Insert(2, BoxInCell(0, 1, 0));
    alongY.Insert(0, BoxInCell(0, -2, 0));
    alongY.Insert(1, BoxInCell(0, 0, 0));
    Check(WalkIds(alongY, {{1.0f, -7.0f, 1.0f}, {0.0f, 1.0f, 0.0f}}, 20.0f) == Ids{0, 1, 2},
          "RayWalk: along +Y, from near to far and past the empty cell");
    Check(WalkIds(alongY, {{1.0f, 7.0f, 1.0f}, {0.0f, -1.0f, 0.0f}}, 20.0f) == Ids{2, 1, 0},
          "RayWalk: along -Y, from near to far and past the empty cell");

    ezse::SpatialHash alongZ(4.0f);
    alongZ.Insert(2, BoxInCell(0, 0, 1));
    alongZ.Insert(0, BoxInCell(0, 0, -2));
    alongZ.Insert(1, BoxInCell(0, 0, 0));
    Check(WalkIds(alongZ, {{1.0f, 1.0f, -7.0f}, {0.0f, 0.0f, 1.0f}}, 20.0f) == Ids{0, 1, 2},
          "RayWalk: along +Z, from near to far and past the empty cell");
    Check(WalkIds(alongZ, {{1.0f, 1.0f, 7.0f}, {0.0f, 0.0f, -1.0f}}, 20.0f) == Ids{2, 1, 0},
          "RayWalk: along -Z, from near to far and past the empty cell");
}

void TestRayWalkDiagonal() {
    // The ray enters the cells at 0, 3.75, 5 and 8.75 meters. Ids 8 and 9 lie beside its path.
    ezse::SpatialHash hash(4.0f);
    hash.Insert(0, BoxInCell(0, 0, 0));
    hash.Insert(1, BoxInCell(1, 0, 0));
    hash.Insert(2, BoxInCell(1, 1, 0));
    hash.Insert(3, BoxInCell(2, 1, 0));
    hash.Insert(8, BoxInCell(0, 1, 0));
    hash.Insert(9, BoxInCell(2, 0, 0));
    const ezse::Ray ray{.origin = {1.0f, 1.0f, 1.0f}, .direction = {0.8f, 0.6f, 0.0f}};
    Check(WalkIds(hash, ray, 10.0f) == Ids{0, 1, 2, 3},
          "RayWalk: a diagonal ray gives the cells on its path, and not those beside it");
    Check(WalkIds(hash, ray, 6.0f) == Ids{0, 1, 2},
          "RayWalk: a cell that starts beyond maxDistance is left out");

    // The same path, mirrored through 0.
    ezse::SpatialHash mirrored(4.0f);
    mirrored.Insert(0, BoxInCell(-1, -1, -1));
    mirrored.Insert(1, BoxInCell(-2, -1, -1));
    mirrored.Insert(2, BoxInCell(-2, -2, -1));
    mirrored.Insert(3, BoxInCell(-3, -2, -1));
    mirrored.Insert(8, BoxInCell(-1, -2, -1));
    mirrored.Insert(9, BoxInCell(-3, -1, -1));
    const ezse::Ray back{.origin = {-1.0f, -1.0f, -1.0f}, .direction = {-0.8f, -0.6f, 0.0f}};
    Check(WalkIds(mirrored, back, 10.0f) == Ids{0, 1, 2, 3},
          "RayWalk: a diagonal ray works the same in the negative direction");
}

void TestRayWalkEdges() {
    ezse::SpatialHash hash(4.0f);
    const ezse::Ray ray{.origin = {1.0f, 1.0f, 1.0f}, .direction = {1.0f, 0.0f, 0.0f}};
    Check(WalkIds(hash, ray, 100.0f).empty(), "RayWalk: an empty hash gives nothing");

    hash.Insert(0, BoxInCell(0, 0, 0));
    hash.Insert(1, BoxInCell(1, 0, 0));
    Check(WalkIds(hash, ray, 0.0f) == Ids{0},
          "RayWalk: with maxDistance 0, the cell of the origin still counts");
    Check(WalkIds(hash, ray, 2.9f) == Ids{0},
          "RayWalk: a ray that ends before the next cell does not give it");
    Check(WalkIds(hash, ray, 3.0f) == Ids{0, 1},
          "RayWalk: a ray that ends exactly where a cell starts gives it");

    // x = 4 belongs to cell 1, but a ray to the left leaves it at once.
    const ezse::Ray onBoundary{.origin = {4.0f, 1.0f, 1.0f}, .direction = {-1.0f, 0.0f, 0.0f}};
    Check(WalkIds(hash, onBoundary, 0.0f) == Ids{1, 0},
          "RayWalk: from a boundary in the negative direction, the next cell starts at 0");

    // Exactly through the corner between (0, 0) and (1, 1).
    ezse::SpatialHash corner(4.0f);
    corner.Insert(0, BoxInCell(0, 0, 0));
    corner.Insert(1, BoxInCell(1, 1, 0));
    corner.Insert(2, BoxInCell(2, 2, 0));
    const ezse::Ray throughCorner{.origin = {1.0f, 1.0f, 1.0f},
                                  .direction = ezse::Normalize(ezse::Vec3{1.0f, 1.0f, 0.0f})};
    Check(WalkIds(corner, throughCorner, 15.0f) == Ids{0, 1, 2},
          "RayWalk: a ray through the corners of cells gives the cells behind them");

    ezse::SpatialHash wall(4.0f);
    wall.Insert(5, ezse::Aabb{.min = {1.0f, 0.5f, 0.5f}, .max = {11.0f, 1.5f, 1.5f}});
    Check(WalkIds(wall, ray, 20.0f) == Ids{5, 5, 5},
          "RayWalk: an id in several cells comes once for each cell");
}

void TestRayWalkClipTo() {
    // The ray enters the cells at 0, 3, 7 and 11 meters.
    ezse::SpatialHash hash(4.0f);
    for (int x = 0; x < 4; ++x) {
        hash.Insert(static_cast<std::uint32_t>(x), BoxInCell(x, 0, 0));
    }
    const ezse::Ray ray{.origin = {1.0f, 1.0f, 1.0f}, .direction = {1.0f, 0.0f, 0.0f}};

    ezse::SpatialHash::RayWalk walk = hash.WalkRay(ray, 100.0f);
    walk.Next();
    walk.ClipTo(5.0f);
    const auto second = walk.Next();
    Check(second && second->front() == 1,
          "RayWalk: after ClipTo, a cell that starts before the new end still comes");
    Check(!walk.Next(), "RayWalk: after ClipTo, a cell that starts beyond the new end does not");
    Check(!walk.Next(), "RayWalk: once the walk is over, it stays over");

    ezse::SpatialHash::RayWalk longer = hash.WalkRay(ray, 100.0f);
    longer.ClipTo(5.0f);
    longer.ClipTo(50.0f);
    int cellCount = 0;
    while (longer.Next()) {
        ++cellCount;
    }
    Check(cellCount == 2, "RayWalk: ClipTo never makes the ray longer");
}

// Rays in many directions through a block where every cell holds its own id, checked without
// the walk: every point along the ray lies in a cell that the walk gives, in the same order, and
// the ray really meets every cell that the walk gives.
void TestRayWalkManyDirections() {
    constexpr int c_low = -4;
    constexpr int c_size = 8; // cells -4 to 3 on each axis: -16 to 16 meters
    const auto idOf = [](int x, int y, int z) {
        return static_cast<std::uint32_t>(((x - c_low) * c_size + (y - c_low)) * c_size +
                                          (z - c_low));
    };
    const auto cellOf = [](float position) {
        return static_cast<int>(std::floor(position / 4.0f));
    };

    ezse::SpatialHash hash(4.0f);
    std::vector<ezse::Box> cellBoxes(c_size * c_size * c_size);
    for (int x = c_low; x < c_low + c_size; ++x) {
        for (int y = c_low; y < c_low + c_size; ++y) {
            for (int z = c_low; z < c_low + c_size; ++z) {
                const ezse::Aabb bounds = BoxInCell(x, y, z);
                hash.Insert(idOf(x, y, z), bounds);
                // Slightly larger than the cell, for rounding at its edges.
                cellBoxes[idOf(x, y, z)] =
                    ezse::Box{.center = (bounds.min + bounds.max) * 0.5f,
                              .halfExtents = {2.001f, 2.001f, 2.001f}};
            }
        }
    }

    const ezse::Vec3 origin{0.3f, -0.7f, 1.1f};
    constexpr float c_maxDistance = 14.0f; // stays inside the block
    bool allPointsFound = true;
    bool allCellsMet = true;
    bool noneTwice = true;
    for (int x = -3; x <= 3; ++x) {
        for (int y = -3; y <= 3; ++y) {
            for (int z = -3; z <= 3; ++z) {
                if (x == 0 && y == 0 && z == 0) {
                    continue;
                }
                const ezse::Ray ray{
                    .origin = origin,
                    .direction = ezse::Normalize(ezse::Vec3{static_cast<float>(x),
                                                            static_cast<float>(y),
                                                            static_cast<float>(z)})};
                const Ids walked = WalkIds(hash, ray, c_maxDistance);

                // Each point lies in the same cell as the one before it, or in a later one.
                auto current = walked.begin();
                for (float t = 0.0f; t <= c_maxDistance; t += 0.05f) {
                    const ezse::Vec3 point = ray.origin + ray.direction * t;
                    current = std::find(current, walked.end(),
                                        idOf(cellOf(point.x), cellOf(point.y), cellOf(point.z)));
                    if (current == walked.end()) {
                        allPointsFound = false;
                        break;
                    }
                }

                for (const std::uint32_t id : walked) {
                    if (!ezse::RaycastBox(ray, c_maxDistance + 0.01f, cellBoxes[id])) {
                        allCellsMet = false;
                    }
                }

                Ids sorted = walked;
                std::sort(sorted.begin(), sorted.end());
                if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
                    noneTwice = false;
                }
            }
        }
    }
    Check(allPointsFound, "RayWalk: in 342 directions, no cell on the path is skipped");
    Check(allCellsMet, "RayWalk: in 342 directions, the ray meets every cell it gives");
    Check(noneTwice, "RayWalk: in 342 directions, no cell comes twice");
}

void TestComputeBounds() {
    const ezse::Aabb sphere =
        ezse::ComputeBounds(ezse::Sphere{.center = {1.0f, 2.0f, -3.0f}, .radius = 0.5f});
    Check(NearlyEqual(sphere.min, {0.5f, 1.5f, -3.5f}) &&
              NearlyEqual(sphere.max, {1.5f, 2.5f, -2.5f}),
          "ComputeBounds: a sphere reaches its radius on each axis");

    const ezse::Aabb box = ezse::ComputeBounds(
        ezse::Box{.center = {1.0f, 2.0f, -3.0f}, .halfExtents = {1.0f, 2.0f, 3.0f}});
    Check(NearlyEqual(box.min, {0.0f, 0.0f, -6.0f}) && NearlyEqual(box.max, {2.0f, 4.0f, 0.0f}),
          "ComputeBounds: a box reaches its halfExtents on each axis");

    const ezse::Aabb wall = ezse::ComputeBounds(
        ezse::Box{.center = {1.0f, 2.0f, -3.0f},
                  .halfExtents = {10.0f, 1.5f, 0.1f},
                  .rotation = ezse::AxisAngle(ezse::Vec3::Up, c_quarterTurn / 2.0f)});
    const float reach = 10.1f * std::sqrt(0.5f);
    Check(NearlyEqual(wall.min, {1.0f - reach, 0.5f, -3.0f - reach}) &&
              NearlyEqual(wall.max, {1.0f + reach, 3.5f, -3.0f + reach}),
          "ComputeBounds: a box turned by 45 degrees reaches further on two axes");

    // Turned on all axes: the bounds must be exactly those of the eight corners.
    const ezse::Box turned{
        .center = {1.0f, 2.0f, -3.0f},
        .halfExtents = {3.0f, 0.5f, 1.2f},
        .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 2.3f)};
    ezse::Aabb corners{.min = turned.center, .max = turned.center};
    for (const float x : {-1.0f, 1.0f}) {
        for (const float y : {-1.0f, 1.0f}) {
            for (const float z : {-1.0f, 1.0f}) {
                const ezse::Vec3 corner =
                    turned.center +
                    ezse::Rotate(turned.rotation, ezse::Vec3{x * turned.halfExtents.x,
                                                             y * turned.halfExtents.y,
                                                             z * turned.halfExtents.z});
                corners.min = {std::min(corners.min.x, corner.x),
                               std::min(corners.min.y, corner.y),
                               std::min(corners.min.z, corner.z)};
                corners.max = {std::max(corners.max.x, corner.x),
                               std::max(corners.max.y, corner.y),
                               std::max(corners.max.z, corner.z)};
            }
        }
    }
    const ezse::Aabb bounds = ezse::ComputeBounds(turned);
    Check(NearlyEqual(bounds.min, corners.min) && NearlyEqual(bounds.max, corners.max),
          "ComputeBounds: a box turned on all axes fits exactly around its corners");

    const ezse::Aabb upright = ezse::ComputeBounds(
        ezse::Capsule{.center = {1.0f, 2.0f, -3.0f}, .halfHeight = 1.0f, .radius = 0.5f});
    Check(NearlyEqual(upright.min, {0.5f, 0.5f, -3.5f}) &&
              NearlyEqual(upright.max, {1.5f, 3.5f, -2.5f}),
          "ComputeBounds: an upright capsule reaches its radius past each end of its core");

    // Turned on all axes: the bounds must be exactly those of the spheres around both ends.
    const ezse::Capsule capsule{
        .center = {1.0f, 2.0f, -3.0f},
        .halfHeight = 1.5f,
        .radius = 0.4f,
        .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 2.3f)};
    const ezse::Vec3 top =
        capsule.center + ezse::Rotate(capsule.rotation, ezse::Vec3{0.0f, capsule.halfHeight, 0.0f});
    const ezse::Vec3 bottom = capsule.center - (top - capsule.center);
    const ezse::Vec3 reachAll{capsule.radius, capsule.radius, capsule.radius};
    const ezse::Vec3 endsMin{std::min(top.x, bottom.x), std::min(top.y, bottom.y),
                             std::min(top.z, bottom.z)};
    const ezse::Vec3 endsMax{std::max(top.x, bottom.x), std::max(top.y, bottom.y),
                             std::max(top.z, bottom.z)};
    const ezse::Aabb capsuleBounds = ezse::ComputeBounds(capsule);
    Check(NearlyEqual(capsuleBounds.min, endsMin - reachAll) &&
              NearlyEqual(capsuleBounds.max, endsMax + reachAll),
          "ComputeBounds: a capsule turned on all axes fits exactly around both ends");
}

void TestCoreSupport() {
    // The core of a sphere is its center, in every direction.
    const ezse::Sphere sphere{.center = {1.0f, 2.0f, 3.0f}, .radius = 0.5f};
    Check(NearlyEqual(ezse::CoreSupport(sphere, {1.0f, -2.0f, 3.0f}), sphere.center) &&
              NearlyEqual(ezse::CoreSupport(sphere, {0.0f, 0.0f, 0.0f}), sphere.center),
          "CoreSupport: the core of a sphere is its center");

    // An upright capsule: the end of its core on the side the direction points to.
    const ezse::Capsule upright{.center = {1.0f, 2.0f, 3.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    Check(NearlyEqual(ezse::CoreSupport(upright, ezse::Vec3::Up), {1.0f, 2.6f, 3.0f}) &&
              NearlyEqual(ezse::CoreSupport(upright, ezse::Vec3::Down), {1.0f, 1.4f, 3.0f}),
          "CoreSupport: an upright capsule gives the top or bottom end of its core");
    Check(NearlyEqual(ezse::CoreSupport(upright, {5.0f, 0.1f, -3.0f}), {1.0f, 2.6f, 3.0f}),
          "CoreSupport: a capsule gives its top end for a direction slightly upwards");
    const ezse::Vec3 sideways = ezse::CoreSupport(upright, ezse::Vec3::Right);
    Check(NearlyEqual(sideways, {1.0f, 2.6f, 3.0f}) || NearlyEqual(sideways, {1.0f, 1.4f, 3.0f}),
          "CoreSupport: across the axis of a capsule, either end of its core");
    const ezse::Capsule lying{.center = {1.0f, 2.0f, 3.0f},
                              .halfHeight = 0.6f,
                              .radius = 0.3f,
                              .rotation = ezse::AxisAngle({0.0f, 0.0f, 1.0f}, -c_quarterTurn)};
    Check(NearlyEqual(ezse::CoreSupport(lying, ezse::Vec3::Right), {1.6f, 2.0f, 3.0f}) &&
              NearlyEqual(ezse::CoreSupport(lying, ezse::Vec3::Left), {0.4f, 2.0f, 3.0f}),
          "CoreSupport: a capsule lying along X gives an end on X");

    // A box: the corner with the sign of the direction on each axis.
    const ezse::Box box{.center = {1.0f, 2.0f, 3.0f}, .halfExtents = {0.5f, 1.0f, 2.0f}};
    Check(NearlyEqual(ezse::CoreSupport(box, {1.0f, -2.0f, 3.0f}), {1.5f, 1.0f, 5.0f}),
          "CoreSupport: a box gives the corner on the side of the direction on each axis");
    Check(NearlyEqual(ezse::CoreSupport(box, {100.0f, -200.0f, 300.0f}), {1.5f, 1.0f, 5.0f}),
          "CoreSupport: the length of the direction does not matter");

    // Every direction, also along an axis or of length 0, gives a point of the core that lies at
    // least as far along it as every corner (box) or end (capsule): the furthest one.
    const ezse::Quat turn =
        ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
    const ezse::Box turnedBox{
        .center = box.center, .halfExtents = box.halfExtents, .rotation = turn};
    const ezse::Capsule turnedCapsule{.center = upright.center,
                                      .halfHeight = upright.halfHeight,
                                      .radius = upright.radius,
                                      .rotation = turn};
    std::vector<ezse::Vec3> corners;
    for (const float x : {-1.0f, 1.0f}) {
        for (const float y : {-1.0f, 1.0f}) {
            for (const float z : {-1.0f, 1.0f}) {
                corners.push_back(turnedBox.center +
                                  ezse::Rotate(turn, ezse::Vec3{x * box.halfExtents.x,
                                                                y * box.halfExtents.y,
                                                                z * box.halfExtents.z}));
            }
        }
    }
    const ezse::Vec3 axis = ezse::Rotate(turn, ezse::Vec3::Up) * upright.halfHeight;
    const std::vector<ezse::Vec3> ends{upright.center + axis, upright.center - axis};
    // Furthest along direction, and one of points: the support of those points.
    const auto isSupport = [](const ezse::Vec3& support, const std::vector<ezse::Vec3>& points,
                              const ezse::Vec3& direction) {
        bool isOne = false;
        bool furthest = true;
        for (const ezse::Vec3& point : points) {
            isOne = isOne || NearlyEqual(support, point);
            furthest = furthest &&
                       ezse::Dot(support, direction) >= ezse::Dot(point, direction) - 0.0001f;
        }
        return isOne && furthest;
    };
    bool allBox = true;
    bool allCapsule = true;
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            for (int z = -2; z <= 2; ++z) {
                const ezse::Vec3 direction{static_cast<float>(x), static_cast<float>(y),
                                           static_cast<float>(z)};
                allBox = allBox &&
                         isSupport(ezse::CoreSupport(turnedBox, direction), corners, direction);
                allCapsule = allCapsule && isSupport(ezse::CoreSupport(turnedCapsule, direction),
                                                     ends, direction);
            }
        }
    }
    Check(allBox, "CoreSupport: a turned box gives its furthest corner in 125 directions");
    Check(allCapsule, "CoreSupport: a turned capsule gives its furthest end in 125 directions");

    Check(NearlyEqual(ezse::ConvexRadius(sphere), 0.5f) &&
              NearlyEqual(ezse::ConvexRadius(upright), 0.3f) &&
              NearlyEqual(ezse::ConvexRadius(box), 0.0f),
          "ConvexRadius: the radius of a sphere and a capsule, 0 for a box");
}

// The weights add up to 1, the unused ones are 0, and point is the weighted sum of the vertices.
bool IsWeightedSum(const ezse::ClosestToOrigin& closest, const std::vector<ezse::Vec3>& vertices) {
    ezse::Vec3 sum{};
    float total = 0.0f;
    for (std::size_t i = 0; i < closest.weights.size(); ++i) {
        if (i < vertices.size()) {
            sum = sum + vertices[i] * closest.weights[i];
            total += closest.weights[i];
        } else if (closest.weights[i] != 0.0f) {
            return false;
        }
    }
    return NearlyEqual(total, 1.0f) && NearlyEqual(sum, closest.point);
}

void TestClosestOnSegment() {
    // The origin projects onto the middle of the segment.
    const ezse::Vec3 left{-2.0f, 1.0f, 0.0f};
    const ezse::Vec3 right{2.0f, 1.0f, 0.0f};
    const ezse::ClosestToOrigin middle = ezse::ClosestOnSegment(left, right);
    Check(NearlyEqual(middle.point, {0.0f, 1.0f, 0.0f}) && NearlyEqual(middle.weights[0], 0.5f) &&
              NearlyEqual(middle.weights[1], 0.5f) && IsWeightedSum(middle, {left, right}),
          "ClosestOnSegment: inside the segment, both ends weigh in");

    // The origin projects before a or past b: that end, with weight 1.
    const ezse::Vec3 nearEnd{1.0f, 1.0f, 0.0f};
    const ezse::Vec3 farEnd{3.0f, 1.0f, 0.0f};
    const ezse::ClosestToOrigin beforeA = ezse::ClosestOnSegment(nearEnd, farEnd);
    Check(NearlyEqual(beforeA.point, nearEnd) && beforeA.weights[0] == 1.0f &&
              beforeA.weights[1] == 0.0f,
          "ClosestOnSegment: before a, the point is a with weight 1");
    const ezse::ClosestToOrigin pastB = ezse::ClosestOnSegment(farEnd, nearEnd);
    Check(NearlyEqual(pastB.point, nearEnd) && pastB.weights[0] == 0.0f && pastB.weights[1] == 1.0f,
          "ClosestOnSegment: past b, the point is b with weight 1");

    // A slanted segment: the point is the weighted sum and the line to it is at right angles.
    const ezse::Vec3 a{1.0f, 2.0f, -3.0f};
    const ezse::Vec3 b{-2.0f, 0.5f, 1.0f};
    const ezse::ClosestToOrigin slanted = ezse::ClosestOnSegment(a, b);
    Check(IsWeightedSum(slanted, {a, b}) && slanted.weights[0] > 0.0f &&
              slanted.weights[1] > 0.0f && NearlyEqual(ezse::Dot(slanted.point, b - a), 0.0f),
          "ClosestOnSegment: on a slanted segment, the origin is seen at right angles");

    const ezse::ClosestToOrigin through =
        ezse::ClosestOnSegment({-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    Check(NearlyEqual(through.point, {0.0f, 0.0f, 0.0f}),
          "ClosestOnSegment: a segment through the origin gives the origin");

    // Both ends at the same place, exactly or almost: that point, without dividing by 0.
    const ezse::ClosestToOrigin same = ezse::ClosestOnSegment(a, a);
    Check(NearlyEqual(same.point, a) && same.weights[0] == 1.0f && same.weights[1] == 0.0f,
          "ClosestOnSegment: two ends at the same place are that point, a with weight 1");
    const ezse::ClosestToOrigin almost =
        ezse::ClosestOnSegment(a, a + ezse::Vec3{1e-7f, 0.0f, 0.0f});
    Check(NearlyEqual(almost.point, a) && IsWeightedSum(almost, {a, a}),
          "ClosestOnSegment: two ends less than a micrometer apart are one point");
}

// The triangle (0, 0), (2, 0), (0, 2) in x and z at height 1, moved by offset in x and z, so the
// origin falls below a chosen part of it.
ezse::ClosestToOrigin ClosestOnMovedTriangle(float offsetX, float offsetZ,
                                             std::vector<ezse::Vec3>& vertices) {
    const ezse::Vec3 offset{offsetX, 0.0f, offsetZ};
    vertices = {ezse::Vec3{0.0f, 1.0f, 0.0f} + offset, ezse::Vec3{2.0f, 1.0f, 0.0f} + offset,
                ezse::Vec3{0.0f, 1.0f, 2.0f} + offset};
    return ezse::ClosestOnTriangle(vertices[0], vertices[1], vertices[2]);
}

void TestClosestOnTriangle() {
    // Each region: three vertices, three edges and the face.
    std::vector<ezse::Vec3> v;
    const auto weightsAre = [](const ezse::ClosestToOrigin& closest, float a, float b, float c) {
        return NearlyEqual(closest.weights[0], a) && NearlyEqual(closest.weights[1], b) &&
               NearlyEqual(closest.weights[2], c) && closest.weights[3] == 0.0f;
    };
    const ezse::ClosestToOrigin vertexA = ClosestOnMovedTriangle(1.0f, 1.0f, v);
    Check(NearlyEqual(vertexA.point, v[0]) && weightsAre(vertexA, 1.0f, 0.0f, 0.0f),
          "ClosestOnTriangle: in the region of a, the point is a");
    const ezse::ClosestToOrigin vertexB = ClosestOnMovedTriangle(-3.0f, 1.0f, v);
    Check(NearlyEqual(vertexB.point, v[1]) && weightsAre(vertexB, 0.0f, 1.0f, 0.0f),
          "ClosestOnTriangle: in the region of b, the point is b");
    const ezse::ClosestToOrigin vertexC = ClosestOnMovedTriangle(1.0f, -3.0f, v);
    Check(NearlyEqual(vertexC.point, v[2]) && weightsAre(vertexC, 0.0f, 0.0f, 1.0f),
          "ClosestOnTriangle: in the region of c, the point is c");
    const ezse::ClosestToOrigin edgeAb = ClosestOnMovedTriangle(-1.0f, 1.0f, v);
    Check(NearlyEqual(edgeAb.point, {0.0f, 1.0f, 1.0f}) && weightsAre(edgeAb, 0.5f, 0.5f, 0.0f),
          "ClosestOnTriangle: in the region of edge ab, a point on it without c");
    const ezse::ClosestToOrigin edgeAc = ClosestOnMovedTriangle(1.0f, -1.0f, v);
    Check(NearlyEqual(edgeAc.point, {1.0f, 1.0f, 0.0f}) && weightsAre(edgeAc, 0.5f, 0.0f, 0.5f),
          "ClosestOnTriangle: in the region of edge ac, a point on it without b");
    const ezse::ClosestToOrigin edgeBc = ClosestOnMovedTriangle(-2.0f, -2.0f, v);
    Check(NearlyEqual(edgeBc.point, {-1.0f, 1.0f, -1.0f}) && weightsAre(edgeBc, 0.0f, 0.5f, 0.5f),
          "ClosestOnTriangle: in the region of edge bc, a point on it without a");
    const ezse::ClosestToOrigin face = ClosestOnMovedTriangle(-0.5f, -0.5f, v);
    Check(NearlyEqual(face.point, {0.0f, 1.0f, 0.0f}) && weightsAre(face, 0.5f, 0.25f, 0.25f) &&
              IsWeightedSum(face, v),
          "ClosestOnTriangle: below the face, the point straight above the origin");

    const ezse::ClosestToOrigin through = ezse::ClosestOnTriangle(
        {-1.0f, 0.0f, -1.0f}, {2.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 2.0f});
    Check(NearlyEqual(through.point, {0.0f, 0.0f, 0.0f}),
          "ClosestOnTriangle: a triangle through the origin gives the origin");

    // Slanted triangles in all directions: the point is a weighted sum with weights from 0 to 1,
    // and no point of the triangle lies closer to the origin.
    bool allClosest = true;
    for (int i = 0; i < 27; ++i) {
        const float x = static_cast<float>(i % 3) - 1.0f;
        const float y = static_cast<float>(i / 3 % 3) - 1.0f;
        const float z = static_cast<float>(i / 9) - 1.0f;
        const ezse::Vec3 a = ezse::Vec3{x, y, z} * 1.3f + ezse::Vec3{0.2f, -0.4f, 0.7f};
        const ezse::Vec3 b = a + ezse::Vec3{1.5f, 0.3f * x, -0.8f};
        const ezse::Vec3 c = a + ezse::Vec3{-0.6f * y, 1.1f, 0.9f + 0.2f * z};
        const ezse::ClosestToOrigin closest = ezse::ClosestOnTriangle(a, b, c);
        bool inRange = true;
        for (int k = 0; k < 3; ++k) {
            inRange = inRange && closest.weights[static_cast<std::size_t>(k)] >= -0.0001f &&
                      closest.weights[static_cast<std::size_t>(k)] <= 1.0001f;
        }
        bool noneCloser = true;
        for (int u = 0; u <= 20; ++u) {
            for (int w = 0; u + w <= 20; ++w) {
                const ezse::Vec3 q = a + (b - a) * (static_cast<float>(u) / 20.0f) +
                                     (c - a) * (static_cast<float>(w) / 20.0f);
                noneCloser = noneCloser && ezse::Dot(closest.point, closest.point) <=
                                               ezse::Dot(q, q) + 0.0001f;
            }
        }
        allClosest = allClosest && inRange && noneCloser && IsWeightedSum(closest, {a, b, c});
    }
    Check(allClosest,
          "ClosestOnTriangle: in 27 slanted triangles, no point of the triangle lies closer");

    // Flat triangles: on a line, with two vertices at the same place, or all three.
    const ezse::Vec3 left{-1.0f, 1.0f, 0.0f};
    const ezse::Vec3 middle{0.0f, 1.0f, 0.0f};
    const ezse::Vec3 right{1.0f, 1.0f, 0.0f};
    const ezse::ClosestToOrigin onALine = ezse::ClosestOnTriangle(left, right, middle);
    Check(NearlyEqual(onALine.point, middle) && IsWeightedSum(onALine, {left, right, middle}),
          "ClosestOnTriangle: three vertices on a line are a segment");
    const ezse::ClosestToOrigin twoSame = ezse::ClosestOnTriangle(left, left, right);
    Check(NearlyEqual(twoSame.point, middle) && IsWeightedSum(twoSame, {left, left, right}),
          "ClosestOnTriangle: two vertices at the same place are a segment");
    const ezse::ClosestToOrigin allSame = ezse::ClosestOnTriangle(right, right, right);
    Check(NearlyEqual(allSame.point, right) && IsWeightedSum(allSame, {right, right, right}),
          "ClosestOnTriangle: three vertices at the same place are that point");
}

void TestClosestOnTetrahedron() {
    // Below its base, the closest point is on that face, and the top gets weight 0.
    const ezse::Vec3 a{-0.5f, 1.0f, -0.5f};
    const ezse::Vec3 b{1.5f, 1.0f, -0.5f};
    const ezse::Vec3 c{-0.5f, 1.0f, 1.5f};
    const ezse::Vec3 top{0.0f, 3.0f, 0.0f};
    const ezse::ClosestToOrigin base = ezse::ClosestOnTetrahedron(a, b, c, top);
    Check(NearlyEqual(base.point, {0.0f, 1.0f, 0.0f}) && NearlyEqual(base.weights[0], 0.5f) &&
              NearlyEqual(base.weights[1], 0.25f) && NearlyEqual(base.weights[2], 0.25f) &&
              base.weights[3] == 0.0f,
          "ClosestOnTetrahedron: below a face, a point on it, and 0 for the vertex across");
    const ezse::ClosestToOrigin baseLast = ezse::ClosestOnTetrahedron(top, c, b, a);
    Check(NearlyEqual(baseLast.point, {0.0f, 1.0f, 0.0f}) && baseLast.weights[0] == 0.0f &&
              IsWeightedSum(baseLast, {top, c, b, a}),
          "ClosestOnTetrahedron: the same with the vertices in another order");

    // Around the origin: the origin itself, with all four weights above 0.
    const ezse::Vec3 p{-1.0f, -1.0f, -1.0f};
    const ezse::Vec3 q{3.0f, -1.0f, -1.0f};
    const ezse::Vec3 r{-1.0f, 3.0f, -1.0f};
    const ezse::Vec3 s{-1.0f, -1.0f, 3.0f};
    const ezse::ClosestToOrigin inside = ezse::ClosestOnTetrahedron(p, q, r, s);
    bool quarters = true;
    for (const float weight : inside.weights) {
        quarters = quarters && NearlyEqual(weight, 0.25f);
    }
    Check(NearlyEqual(inside.point, {0.0f, 0.0f, 0.0f}) && quarters,
          "ClosestOnTetrahedron: inside, the origin, weighted from all four vertices");
    const ezse::ClosestToOrigin mirrored = ezse::ClosestOnTetrahedron(p, r, q, s);
    Check(NearlyEqual(mirrored.point, {0.0f, 0.0f, 0.0f}) && IsWeightedSum(mirrored, {p, r, q, s}),
          "ClosestOnTetrahedron: inside, also with the vertices turned the other way around");

    // Moved around the origin, so it falls in every kind of region: the point is a weighted sum,
    // inside only with all weights above 0, and no point of the tetrahedron lies closer.
    bool allClosest = true;
    int insideCount = 0;
    int outsideCount = 0;
    for (int i = 0; i < 125; ++i) {
        const ezse::Vec3 offset{static_cast<float>(i % 5) - 2.0f,
                                static_cast<float>(i / 5 % 5) - 2.0f,
                                static_cast<float>(i / 25) - 2.0f};
        const ezse::Vec3 v0 = ezse::Vec3{-0.7f, -0.4f, -0.5f} + offset * 0.8f;
        const ezse::Vec3 v1 = ezse::Vec3{1.3f, -0.2f, -0.3f} + offset * 0.8f;
        const ezse::Vec3 v2 = ezse::Vec3{0.1f, 1.4f, -0.6f} + offset * 0.8f;
        const ezse::Vec3 v3 = ezse::Vec3{0.2f, 0.3f, 1.2f} + offset * 0.8f;
        const ezse::ClosestToOrigin closest = ezse::ClosestOnTetrahedron(v0, v1, v2, v3);
        bool allAbove = true;
        bool inRange = true;
        for (const float weight : closest.weights) {
            allAbove = allAbove && weight > 0.0f;
            inRange = inRange && weight >= -0.0001f && weight <= 1.0001f;
        }
        const bool atOrigin = NearlyEqual(closest.point, {0.0f, 0.0f, 0.0f});
        if (allAbove) {
            ++insideCount;
        } else {
            ++outsideCount;
        }
        bool noneCloser = true;
        for (int j = 0; j <= 8; ++j) {
            for (int k = 0; j + k <= 8; ++k) {
                for (int l = 0; j + k + l <= 8; ++l) {
                    const ezse::Vec3 point = v0 + (v1 - v0) * (static_cast<float>(j) / 8.0f) +
                                             (v2 - v0) * (static_cast<float>(k) / 8.0f) +
                                             (v3 - v0) * (static_cast<float>(l) / 8.0f);
                    noneCloser = noneCloser && ezse::Dot(closest.point, closest.point) <=
                                                   ezse::Dot(point, point) + 0.0001f;
                }
            }
        }
        allClosest = allClosest && inRange && noneCloser && (!allAbove || atOrigin) &&
                     IsWeightedSum(closest, {v0, v1, v2, v3});
    }
    Check(allClosest,
          "ClosestOnTetrahedron: in 125 places, no point of the tetrahedron lies closer");
    Check(insideCount > 0 && outsideCount > 50,
          "ClosestOnTetrahedron: those places are a mix of inside and outside");

    // Flat: four vertices in one plane, or all at the same place.
    const ezse::Vec3 f0{-1.0f, 1.0f, -1.0f};
    const ezse::Vec3 f1{1.0f, 1.0f, -1.0f};
    const ezse::Vec3 f2{-1.0f, 1.0f, 1.0f};
    const ezse::Vec3 f3{1.0f, 1.0f, 1.0f};
    const ezse::ClosestToOrigin flat = ezse::ClosestOnTetrahedron(f0, f1, f2, f3);
    Check(NearlyEqual(flat.point, {0.0f, 1.0f, 0.0f}) && IsWeightedSum(flat, {f0, f1, f2, f3}),
          "ClosestOnTetrahedron: four vertices in one plane are a flat shape");
    const ezse::ClosestToOrigin flatThrough =
        ezse::ClosestOnTetrahedron(f0 - ezse::Vec3::Up, f1 - ezse::Vec3::Up,
                                   f2 - ezse::Vec3::Up, f3 - ezse::Vec3::Up);
    Check(NearlyEqual(flatThrough.point, {0.0f, 0.0f, 0.0f}),
          "ClosestOnTetrahedron: a flat shape through the origin gives the origin");
    const ezse::ClosestToOrigin allSame = ezse::ClosestOnTetrahedron(f3, f3, f3, f3);
    Check(NearlyEqual(allSame.point, f3) && IsWeightedSum(allSame, {f3, f3, f3, f3}),
          "ClosestOnTetrahedron: four vertices at the same place are that point");
}

bool NearlyEqual(float a, float b, float tolerance) {
    return std::abs(a - b) < tolerance;
}

bool NearlyEqual(const ezse::Vec3& a, const ezse::Vec3& b, float tolerance) {
    return NearlyEqual(a.x, b.x, tolerance) && NearlyEqual(a.y, b.y, tolerance) &&
           NearlyEqual(a.z, b.z, tolerance);
}

// How far a point lies outside a box, with its rotation; 0 inside.
float DistanceToBox(const ezse::Vec3& point, const ezse::Box& box) {
    const ezse::Vec3 local = ezse::Rotate(ezse::Conjugate(box.rotation), point - box.center);
    const ezse::Vec3 outside{std::max(std::abs(local.x) - box.halfExtents.x, 0.0f),
                             std::max(std::abs(local.y) - box.halfExtents.y, 0.0f),
                             std::max(std::abs(local.z) - box.halfExtents.z, 0.0f)};
    return ezse::Length(outside);
}

float DistanceToSegment(const ezse::Vec3& point, const ezse::Vec3& a, const ezse::Vec3& b) {
    const ezse::Vec3 ab = b - a;
    const float t = std::clamp(ezse::Dot(point - a, ab) / ezse::Dot(ab, ab), 0.0f, 1.0f);
    return ezse::Length(point - (a + ab * t));
}

// One end of the core of a capsule: side -1 for the bottom, 1 for the top.
ezse::Vec3 CapsuleEnd(const ezse::Capsule& capsule, float side) {
    return capsule.center +
           ezse::Rotate(capsule.rotation, ezse::Vec3::Up) * (capsule.halfHeight * side);
}

void TestComputeCoreDistance() {
    // The core of a sphere is its center: GJK has the answer at once, and one more support point
    // confirms it.
    const ezse::Sphere a{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f};
    const ezse::Sphere b{.center = {0.0f, 2.0f, 0.0f}, .radius = 0.5f};
    const std::optional<ezse::CoreDistance> centers = ezse::ComputeCoreDistance(a, b);
    Check(centers && NearlyEqual(centers->pointA, a.center) &&
              NearlyEqual(centers->pointB, b.center),
          "ComputeCoreDistance: for two spheres, the closest points are the centers");
    Check(centers && centers->iterations == 2,
          "ComputeCoreDistance: there, the first support point and one to confirm it");

    // Touching or overlapping cores give no answer.
    Check(!ezse::ComputeCoreDistance(a, ezse::Sphere{.center = a.center, .radius = 0.2f}),
          "ComputeCoreDistance: two cores at the same place touch: no answer");
    const ezse::Box box{.center = {1.0f, 2.0f, 3.0f}, .halfExtents = {1.0f, 1.0f, 1.0f}};
    const ezse::Capsule through{.center = box.center, .halfHeight = 2.0f, .radius = 0.3f};
    Check(!ezse::ComputeCoreDistance(through, box),
          "ComputeCoreDistance: a core straight through a box overlaps it: no answer");
    const ezse::Capsule onFace{
        .center = {1.0f, 3.6f, 3.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    Check(!ezse::ComputeCoreDistance(onFace, box),
          "ComputeCoreDistance: a core that ends on a face touches it: no answer");

    // A turned capsule in many places around a turned box. With an answer, the points lie on the
    // cores and as close as the cores come (found by walking along the core of the capsule);
    // without one, the cores touch.
    const ezse::Box turnedBox{
        .center = {0.5f, -0.25f, 1.0f},
        .halfExtents = {1.0f, 0.5f, 0.75f},
        .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f)};
    bool allClosest = true;
    int apartCount = 0;
    int touchingCount = 0;
    int mostIterations = 0;
    for (int i = 0; i < 343; ++i) {
        const ezse::Vec3 offset{static_cast<float>(i % 7) - 3.0f,
                                static_cast<float>(i / 7 % 7) - 3.0f,
                                static_cast<float>(i / 49) - 3.0f};
        const ezse::Capsule capsule{
            .center = turnedBox.center + offset * 0.7f,
            .halfHeight = 0.6f,
            .radius = 0.3f,
            .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{0.3f, -1.0f, 0.5f}),
                                        0.3f * static_cast<float>(i))};
        const ezse::Vec3 bottom = CapsuleEnd(capsule, -1.0f);
        const ezse::Vec3 top = CapsuleEnd(capsule, 1.0f);
        float walked = std::numeric_limits<float>::max();
        for (int step = 0; step <= 200; ++step) {
            const ezse::Vec3 point = bottom + (top - bottom) * (static_cast<float>(step) / 200.0f);
            walked = std::min(walked, DistanceToBox(point, turnedBox));
        }

        const std::optional<ezse::CoreDistance> cores =
            ezse::ComputeCoreDistance(capsule, turnedBox);
        if (!cores) {
            ++touchingCount;
            allClosest = allClosest && walked < 0.01f;
            continue;
        }
        ++apartCount;
        mostIterations = std::max(mostIterations, cores->iterations);
        const float distance = ezse::Length(cores->pointA - cores->pointB);
        // Walking in steps of 6 mm overshoots by at most that much.
        allClosest = allClosest && DistanceToSegment(cores->pointA, bottom, top) < 0.001f &&
                     DistanceToBox(cores->pointB, turnedBox) < 0.001f &&
                     distance <= walked + 0.001f && distance >= walked - 0.01f;
    }
    Check(allClosest,
          "ComputeCoreDistance: in 343 places, the points lie on the cores and are the closest");
    Check(apartCount > 100 && touchingCount > 0,
          "ComputeCoreDistance: those places are a mix of apart and touching");
    // Mostly 4 or 5; the most there is 9.
    Check(mostIterations <= 12,
          "ComputeCoreDistance: there, a box and a segment take at most 12 support points of 33");
}

void TestComputeDistance() {
    // Two spheres, exact: the surfaces lie a radius from the centers, towards each other.
    const ezse::Sphere bigSphere{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f};
    const ezse::Sphere smallSphere{.center = {0.0f, 0.0f, 0.0f}, .radius = 0.5f};
    const std::optional<ezse::ShapeDistance> spheres = ezse::ComputeDistance(bigSphere, smallSphere);
    Check(spheres && NearlyEqual(spheres->distance, 3.5f) &&
              NearlyEqual(spheres->normal, ezse::Vec3::Right) &&
              NearlyEqual(spheres->pointA, {4.0f, 0.0f, 0.0f}) &&
              NearlyEqual(spheres->pointB, {0.5f, 0.0f, 0.0f}),
          "ComputeDistance: two spheres, with the points on their surfaces and the normal to a");

    // A capsule above a box, nearest to its top face, an edge and a corner.
    const ezse::Box box{.center = {0.0f, 0.0f, 0.0f}, .halfExtents = {1.0f, 1.0f, 1.0f}};
    const ezse::Capsule aboveFace{
        .center = {0.2f, 3.0f, -0.1f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::ShapeDistance> face = ezse::ComputeDistance(aboveFace, box);
    Check(face && NearlyEqual(face->distance, 1.1f, 0.001f) &&
              NearlyEqual(face->normal, ezse::Vec3::Up, 0.001f) &&
              NearlyEqual(face->pointA, {0.2f, 2.1f, -0.1f}, 0.001f) &&
              NearlyEqual(face->pointB, {0.2f, 1.0f, -0.1f}, 0.001f),
          "ComputeDistance: a capsule above the face of a box");

    // Lying along z next to an edge: the closest points are not one pair, so only check that
    // they lie on that edge and on the capsule, a distance apart along the normal.
    const ezse::Capsule besideEdge{
        .center = {2.0f, 2.0f, 0.0f},
        .halfHeight = 0.6f,
        .radius = 0.3f,
        .rotation = ezse::AxisAngle(ezse::Vec3::Right, std::numbers::pi_v<float> / 2.0f)};
    const std::optional<ezse::ShapeDistance> edge = ezse::ComputeDistance(besideEdge, box);
    const float diagonal = std::sqrt(2.0f);
    Check(edge && NearlyEqual(edge->distance, diagonal - 0.3f, 0.001f) &&
              NearlyEqual(edge->normal, ezse::Vec3{1.0f, 1.0f, 0.0f} * (1.0f / diagonal), 0.001f) &&
              NearlyEqual(edge->pointB.x, 1.0f, 0.001f) &&
              NearlyEqual(edge->pointB.y, 1.0f, 0.001f) && std::abs(edge->pointB.z) <= 0.601f &&
              NearlyEqual(edge->pointA, edge->pointB + edge->normal * edge->distance, 0.001f),
          "ComputeDistance: a capsule lying beside an edge of a box");

    const ezse::Capsule aboveCorner{
        .center = {2.0f, 3.0f, 2.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::ShapeDistance> corner = ezse::ComputeDistance(aboveCorner, box);
    const ezse::Vec3 toBottom = ezse::Vec3{2.0f, 2.4f, 2.0f} - ezse::Vec3{1.0f, 1.0f, 1.0f};
    const ezse::Vec3 cornerNormal = ezse::Normalize(toBottom);
    Check(corner && NearlyEqual(corner->distance, ezse::Length(toBottom) - 0.3f, 0.001f) &&
              NearlyEqual(corner->normal, cornerNormal, 0.001f) &&
              NearlyEqual(corner->pointB, {1.0f, 1.0f, 1.0f}, 0.001f) &&
              NearlyEqual(corner->pointA, ezse::Vec3{2.0f, 2.4f, 2.0f} - cornerNormal * 0.3f,
                          0.001f),
          "ComputeDistance: a capsule above a corner of a box");

    // Side by side and partly level: the points lie across from each other where both reach.
    const ezse::Capsule left{.center = {0.0f, 0.0f, 0.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    const ezse::Capsule right{.center = {2.0f, 0.4f, 0.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::ShapeDistance> parallel = ezse::ComputeDistance(left, right);
    Check(parallel && NearlyEqual(parallel->distance, 1.4f, 0.001f) &&
              NearlyEqual(parallel->normal, {-1.0f, 0.0f, 0.0f}, 0.001f) &&
              NearlyEqual(parallel->pointA.x, 0.3f, 0.001f) &&
              NearlyEqual(parallel->pointB.x, 1.7f, 0.001f) &&
              NearlyEqual(parallel->pointA.y, parallel->pointB.y, 0.001f) &&
              parallel->pointA.y >= -0.201f && parallel->pointA.y <= 0.601f,
          "ComputeDistance: two capsules side by side");

    // A shallow overlap: the cores are apart, so there is still a depth and a direction.
    const std::optional<ezse::ShapeDistance> spheresIn = ezse::ComputeDistance(
        ezse::Sphere{.center = {1.5f, 0.0f, 0.0f}, .radius = 1.0f},
        ezse::Sphere{.center = {0.0f, 0.0f, 0.0f}, .radius = 1.0f});
    Check(spheresIn && NearlyEqual(spheresIn->distance, -0.5f) &&
              NearlyEqual(spheresIn->normal, ezse::Vec3::Right) &&
              NearlyEqual(spheresIn->pointA, {0.5f, 0.0f, 0.0f}) &&
              NearlyEqual(spheresIn->pointB, {1.0f, 0.0f, 0.0f}),
          "ComputeDistance: two spheres 0.5 into each other, the points past each other");
    const ezse::Capsule sunken{.center = {0.2f, 1.8f, -0.1f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::ShapeDistance> shallow = ezse::ComputeDistance(sunken, box);
    Check(shallow && NearlyEqual(shallow->distance, -0.1f, 0.001f) &&
              NearlyEqual(shallow->normal, ezse::Vec3::Up, 0.001f) &&
              NearlyEqual(shallow->pointA, {0.2f, 0.9f, -0.1f}, 0.001f) &&
              NearlyEqual(shallow->pointB, {0.2f, 1.0f, -0.1f}, 0.001f),
          "ComputeDistance: sunk 0.1 into a box, the distance is -0.1 with the way out");

    // The cores themselves touch: no depth or direction to give.
    Check(!ezse::ComputeDistance(ezse::Sphere{.center = {0.5f, 0.2f, 0.0f}, .radius = 0.3f}, box),
          "ComputeDistance: the center of a sphere inside a box gives no answer");

    // a and b swapped: the same distance, the normal the other way and the points swapped.
    const std::optional<ezse::ShapeDistance> swapped = ezse::ComputeDistance(box, aboveCorner);
    Check(corner && swapped && NearlyEqual(swapped->distance, corner->distance, 0.001f) &&
              NearlyEqual(swapped->normal, -corner->normal, 0.001f) &&
              NearlyEqual(swapped->pointA, corner->pointB, 0.001f) &&
              NearlyEqual(swapped->pointB, corner->pointA, 0.001f),
          "ComputeDistance: with a and b swapped, the normal turns and the points swap");

    // Far from the origin the same, within what a float can tell apart there.
    const ezse::Vec3 farAway{10000.0f, -5000.0f, 20000.0f};
    const std::optional<ezse::ShapeDistance> farCorner = ezse::ComputeDistance(
        ezse::Capsule{.center = aboveCorner.center + farAway, .halfHeight = 0.6f, .radius = 0.3f},
        ezse::Box{.center = farAway, .halfExtents = box.halfExtents});
    Check(corner && farCorner && NearlyEqual(farCorner->distance, corner->distance, 0.01f) &&
              NearlyEqual(farCorner->normal, corner->normal, 0.01f) &&
              NearlyEqual(farCorner->pointB, corner->pointB + farAway, 0.01f),
          "ComputeDistance: 20 km from the origin, the same answer");
}

// How far apart the cores of two shapes are; 0 when they touch or overlap.
float CoreGap(const ezse::Shape& a, const ezse::Shape& b) {
    const std::optional<ezse::CoreDistance> cores = ezse::ComputeCoreDistance(a, b);
    return cores ? ezse::Length(cores->pointA - cores->pointB) : 0.0f;
}

void TestCastCores() {
    // A sphere straight at a sphere: it stops where they touch, never past it.
    const ezse::Sphere ball{.center = {0.0f, 0.0f, 0.0f}, .radius = 0.5f};
    const ezse::Sphere target{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f};
    const std::optional<ezse::CoreCast> headOn =
        ezse::CastCores(ball, ezse::Vec3::Right, 10.0f, target);
    Check(headOn && NearlyEqual(headOn->distance, 3.5f, 0.001f) && headOn->distance <= 3.5f &&
              NearlyEqual(headOn->pointA, {headOn->distance, 0.0f, 0.0f}) &&
              NearlyEqual(headOn->pointB, target.center),
          "CastCores: a sphere at a sphere stops where they touch, with a moved along");

    // Off center: the centers touch at 1.5 apart, 0.9 of it across the way.
    const ezse::Sphere high{.center = {0.0f, 0.9f, 0.0f}, .radius = 0.5f};
    const std::optional<ezse::CoreCast> offCenter =
        ezse::CastCores(high, ezse::Vec3::Right, 10.0f, target);
    Check(offCenter && NearlyEqual(offCenter->distance, 3.8f, 0.001f),
          "CastCores: off center, a sphere goes on until the curves meet");

    // Away from it, or not far enough: no hit.
    Check(!ezse::CastCores(ball, {-1.0f, 0.0f, 0.0f}, 10.0f, target),
          "CastCores: moving away never hits");
    Check(!ezse::CastCores(ball, ezse::Vec3::Up, 10.0f, target),
          "CastCores: moving past it never hits");
    Check(!ezse::CastCores(ball, ezse::Vec3::Right, 3.4f, target),
          "CastCores: a hit beyond maxDistance is no hit");
    Check(ezse::CastCores(ball, ezse::Vec3::Right, 3.6f, target).has_value(),
          "CastCores: a hit within maxDistance is a hit");

    // A capsule onto the face, an edge and a corner of a box.
    const ezse::Box box{.center = {0.0f, 0.0f, 0.0f}, .halfExtents = {1.0f, 1.0f, 1.0f}};
    const ezse::Capsule falling{.center = {0.2f, 5.0f, -0.1f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::CoreCast> face =
        ezse::CastCores(falling, {0.0f, -1.0f, 0.0f}, 10.0f, box);
    Check(face && NearlyEqual(face->distance, 3.1f, 0.001f) &&
              NearlyEqual(face->pointA, {0.2f, 1.3f, -0.1f}, 0.001f) &&
              NearlyEqual(face->pointB, {0.2f, 1.0f, -0.1f}, 0.001f),
          "CastCores: a capsule falling onto the face of a box");

    // Lying along z, 0.2 above the top: its side meets the edge at x = 1, y = 1.
    const ezse::Capsule lying{
        .center = {5.0f, 1.2f, 0.0f},
        .halfHeight = 0.6f,
        .radius = 0.3f,
        .rotation = ezse::AxisAngle(ezse::Vec3::Right, std::numbers::pi_v<float> / 2.0f)};
    const std::optional<ezse::CoreCast> edge =
        ezse::CastCores(lying, {-1.0f, 0.0f, 0.0f}, 10.0f, box);
    Check(edge && NearlyEqual(edge->distance, 5.0f - 1.0f - std::sqrt(0.05f), 0.001f) &&
              NearlyEqual(edge->pointB.x, 1.0f, 0.001f) &&
              NearlyEqual(edge->pointB.y, 1.0f, 0.001f),
          "CastCores: a lying capsule against an edge of a box");

    // Its bottom end 0.2 beside a corner on two axes, moving along the third.
    const ezse::Capsule beside{.center = {1.2f, 1.8f, 5.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::CoreCast> corner =
        ezse::CastCores(beside, {0.0f, 0.0f, -1.0f}, 10.0f, box);
    Check(corner && NearlyEqual(corner->distance, 3.9f, 0.001f) &&
              NearlyEqual(corner->pointB, {1.0f, 1.0f, 1.0f}, 0.001f),
          "CastCores: a capsule against a corner of a box");

    // Grazing along the top edge of a box: 1 mm into the radius hits, 1 mm past it misses.
    const ezse::Box ahead{.center = {5.0f, 0.0f, 0.0f}, .halfExtents = {1.0f, 1.0f, 1.0f}};
    const std::optional<ezse::CoreCast> graze = ezse::CastCores(
        ezse::Sphere{.center = {0.0f, 1.499f, 0.0f}, .radius = 0.5f}, ezse::Vec3::Right, 10.0f,
        ahead);
    const float grazeX = 4.0f - std::sqrt(0.25f - 0.499f * 0.499f);
    Check(graze && NearlyEqual(graze->distance, grazeX, 0.003f) && graze->distance <= grazeX,
          "CastCores: grazing an edge just within the radius hits it");
    Check(!ezse::CastCores(ezse::Sphere{.center = {0.0f, 1.501f, 0.0f}, .radius = 0.5f},
                           ezse::Vec3::Right, 10.0f, ahead),
          "CastCores: grazing an edge just outside the radius misses it");

    // Already touching, or the cores overlapping: a hit at distance 0.
    const std::optional<ezse::CoreCast> touching = ezse::CastCores(
        ezse::Sphere{.center = {4.0f, 0.0f, 0.0f}, .radius = 0.5f}, ezse::Vec3::Right, 10.0f,
        target);
    Check(touching && touching->distance == 0.0f,
          "CastCores: already within the radii, a hit at distance 0");
    const std::optional<ezse::CoreCast> inside = ezse::CastCores(
        ezse::Capsule{.center = {0.0f, 0.0f, 0.0f}, .halfHeight = 2.0f, .radius = 0.3f},
        ezse::Vec3::Right, 10.0f, box);
    Check(inside && inside->distance == 0.0f,
          "CastCores: with the cores overlapping, a hit at distance 0");

    // A turned capsule from many places around a turned box, in many directions, compared with
    // small steps along the way: on a hit the cores touch there and nowhere before; on a miss
    // they never come within the radii.
    const ezse::Box turnedBox{
        .center = {0.5f, -0.25f, 1.0f},
        .halfExtents = {1.0f, 0.5f, 0.75f},
        .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f)};
    const float radius = 0.3f;
    const float maxDistance = 6.0f;
    bool allRight = true;
    int hitCount = 0;
    int missCount = 0;
    int mostIterations = 0;
    for (int i = 0; i < 200; ++i) {
        // Spread over a sphere of 3.5 m around the box, so every cast starts apart.
        const float t = (static_cast<float>(i) + 0.5f) / 200.0f;
        const float height = 1.0f - 2.0f * t;
        const float around = 2.39996f * static_cast<float>(i);
        const float across = std::sqrt(1.0f - height * height);
        const ezse::Vec3 start =
            turnedBox.center +
            ezse::Vec3{across * std::cos(around), height, across * std::sin(around)} * 3.5f;
        const ezse::Vec3 aside{std::sin(1.7f * static_cast<float>(i)),
                               std::cos(2.3f * static_cast<float>(i)),
                               std::sin(0.9f * static_cast<float>(i))};
        const ezse::Vec3 direction = ezse::Normalize(turnedBox.center - start + aside * 1.5f);
        const ezse::Capsule capsule{
            .center = start,
            .halfHeight = 0.6f,
            .radius = radius,
            .rotation = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{0.3f, -1.0f, 0.5f}),
                                        0.3f * static_cast<float>(i))};
        const auto movedBy = [&capsule, &direction](float distance) {
            ezse::Capsule moved = capsule;
            moved.center = capsule.center + direction * distance;
            return moved;
        };

        const std::optional<ezse::CoreCast> cast =
            ezse::CastCores(capsule, direction, maxDistance, turnedBox);
        if (!cast) {
            ++missCount;
            for (float distance = 0.0f; distance <= maxDistance; distance += 0.01f) {
                allRight = allRight && CoreGap(movedBy(distance), turnedBox) >= radius - 0.001f;
            }
            continue;
        }
        ++hitCount;
        mostIterations = std::max(mostIterations, cast->iterations);
        const ezse::Capsule atHit = movedBy(cast->distance);
        const float gapAtHit = CoreGap(atHit, turnedBox);
        allRight = allRight && cast->distance > 0.0f && cast->distance <= maxDistance &&
                   gapAtHit >= radius - 0.001f && gapAtHit <= radius + 0.001f &&
                   DistanceToSegment(cast->pointA, CapsuleEnd(atHit, -1.0f),
                                     CapsuleEnd(atHit, 1.0f)) < 0.001f &&
                   DistanceToBox(cast->pointB, turnedBox) < 0.001f;
        for (float distance = 0.0f; distance < cast->distance; distance += 0.01f) {
            allRight = allRight && CoreGap(movedBy(distance), turnedBox) >= radius - 0.001f;
        }
    }
    Check(allRight,
          "CastCores: from 200 places, a hit is where the cores first touch, a miss never does");
    Check(hitCount > 50 && missCount > 50,
          "CastCores: those casts are a mix of hits and misses");
    // Mostly 4 to 6; the most there is 10.
    Check(mostIterations <= 15,
          "CastCores: there, a cast takes at most 15 support points of 33");
}

void TestRaycastShape() {
    // Off center, so the two shapes give different hits.
    const ezse::Ray ray{.origin = {0.6f, 0.0f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> sphereHit = ezse::RaycastShape(
        ray, 100.0f, ezse::Sphere{.center = {0.0f, 0.0f, -5.0f}, .radius = 1.0f});
    Check(sphereHit && NearlyEqual(sphereHit->distance, 4.2f),
          "RaycastShape: a sphere is tested as a sphere");

    const ezse::Shape box =
        ezse::Box{.center = {0.0f, 0.0f, -5.0f}, .halfExtents = {1.0f, 1.0f, 1.0f}};
    const std::optional<ezse::RaycastHit> boxHit = ezse::RaycastShape(ray, 100.0f, box);
    Check(boxHit && NearlyEqual(boxHit->distance, 4.0f),
          "RaycastShape: a box is tested as a box");
    Check(!ezse::RaycastShape(ray, 3.0f, box), "RaycastShape: maxDistance is passed on");

    // 0.5 above the core of the capsule, where a sphere of the same radius would be missed.
    const ezse::Ray high{.origin = {0.0f, 1.5f, 0.0f}, .direction = ezse::Vec3::Forward};
    const std::optional<ezse::RaycastHit> capsuleHit = ezse::RaycastShape(
        high, 100.0f,
        ezse::Capsule{.center = {0.0f, 0.0f, -5.0f}, .halfHeight = 1.0f, .radius = 1.0f});
    Check(capsuleHit && NearlyEqual(capsuleHit->distance, 5.0f - std::sqrt(0.75f)),
          "RaycastShape: a capsule is tested as a capsule");
}

// Along +X; its cells of 4 meters start at 0, 3, 7, 11 and 15 meters.
const ezse::Ray c_alongX{.origin = {1.0f, 1.0f, 1.0f}, .direction = {1.0f, 0.0f, 0.0f}};

// A cube of 0.5 meter on the path of c_alongX; the ray hits it at x - 1.25 meters.
ezse::Box SmallBox(float x) {
    return ezse::Box{.center = {x, 1.0f, 1.0f}, .halfExtents = {0.25f, 0.25f, 0.25f}};
}

void TestSceneRaycast() {
    ezse::PhysicsScene scene(4.0f);
    Check(!scene.Raycast(c_alongX, 100.0f), "PhysicsScene: an empty scene has no hit");

    // Far before near, in the same cell.
    scene.AddShape(ezse::Entity{7}, SmallBox(7.25f));
    scene.AddShape(ezse::Entity{5}, SmallBox(5.25f));
    const std::optional<ezse::RaycastHit> hit = scene.Raycast(c_alongX, 100.0f);
    Check(hit && hit->entity == ezse::Entity{5},
          "PhysicsScene: of two shapes in a cell, the nearest is hit when it was added last");
    Check(hit && NearlyEqual(hit->distance, 4.0f) &&
              NearlyEqual(hit->point, {5.0f, 1.0f, 1.0f}) &&
              NearlyEqual(hit->normal, {-1.0f, 0.0f, 0.0f}),
          "PhysicsScene: a hit has the distance, point and normal of the shape");

    Check(!scene.Raycast(c_alongX, 3.9f), "PhysicsScene: a shape beyond maxDistance is not hit");
    Check(scene.Raycast(c_alongX, 4.0f).has_value(),
          "PhysicsScene: a shape exactly at maxDistance is hit");

    ezse::PhysicsScene nearFirst(4.0f);
    nearFirst.AddShape(ezse::Entity{5}, SmallBox(5.25f));
    nearFirst.AddShape(ezse::Entity{7}, SmallBox(7.25f));
    const std::optional<ezse::RaycastHit> firstHit = nearFirst.Raycast(c_alongX, 100.0f);
    Check(firstHit && firstHit->entity == ezse::Entity{5},
          "PhysicsScene: of two shapes in a cell, the nearest is hit when it was added first");

    // The first cell that holds a shape gives no hit.
    ezse::PhysicsScene behind(4.0f);
    behind.AddShape(ezse::Entity{1}, ezse::Sphere{.center = {2.0f, 3.0f, 1.0f}, .radius = 0.5f});
    behind.AddShape(ezse::Entity{2}, SmallBox(14.25f));
    const std::optional<ezse::RaycastHit> behindHit = behind.Raycast(c_alongX, 100.0f);
    Check(behindHit && behindHit->entity == ezse::Entity{2},
          "PhysicsScene: past a shape that the ray misses, the one behind it is hit");

    // The walk already gives the large sphere in the second cell, but the ray only meets it in
    // the third, behind the small box there.
    ezse::PhysicsScene large(4.0f);
    large.AddShape(ezse::Entity{1}, ezse::Sphere{.center = {14.0f, 10.5f, 1.0f}, .radius = 10.0f});
    const std::optional<ezse::RaycastHit> largeHit = large.Raycast(c_alongX, 100.0f);
    Check(largeHit && largeHit->distance > 9.0f && largeHit->distance < 10.0f,
          "PhysicsScene: a large shape is hit beyond the cell where the walk first gives it");
    large.AddShape(ezse::Entity{2}, SmallBox(9.0f));
    const std::optional<ezse::RaycastHit> smallHit = large.Raycast(c_alongX, 100.0f);
    Check(smallHit && smallHit->entity == ezse::Entity{2},
          "PhysicsScene: a small shape in a later cell wins from a large one hit behind it");

    ezse::PhysicsScene around(4.0f);
    around.AddShape(ezse::Entity{3}, ezse::Sphere{.center = c_alongX.origin, .radius = 1.0f});
    const std::optional<ezse::RaycastHit> insideHit = around.Raycast(c_alongX, 0.0f);
    Check(insideHit && insideHit->entity == ezse::Entity{3} && insideHit->distance == 0.0f,
          "PhysicsScene: from inside a shape, a hit at distance 0 with its entity");
}

void TestSceneRotatedBox() {
    // A thin wall, turned by 45 degrees. Near its end it lies in other cells than it would
    // without the turn, so the scene only finds it there with the right bounds.
    ezse::PhysicsScene scene(4.0f);
    const ezse::Quat eighth = ezse::AxisAngle(ezse::Vec3::Up, c_quarterTurn / 2.0f);
    const ezse::Box straight{.center = {0.0f, 0.0f, 0.0f}, .halfExtents = {10.0f, 1.5f, 0.1f}};
    ezse::Box wall = straight;
    wall.rotation = eighth;
    const ezse::ShapeId id = scene.AddShape(ezse::Entity{1}, wall);

    const ezse::Ray down{.origin = {6.0f, 10.0f, -6.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> hit = scene.Raycast(down, 100.0f);
    Check(hit && hit->entity == ezse::Entity{1} && NearlyEqual(hit->distance, 8.5f),
          "PhysicsScene: the far end of a rotated wall is hit");

    scene.SetShape(id, straight);
    Check(!scene.Raycast(down, 100.0f),
          "PhysicsScene: after turning the wall back with SetShape, it is gone from there");
    scene.SetShape(id, wall);
    Check(scene.Raycast(down, 100.0f).has_value(),
          "PhysicsScene: after turning the wall again with SetShape, it is hit there");
}

void TestSceneCapsule() {
    // A long capsule lying along X, from x = 1.5 to 14.5, over four cells. Near its ends it lies
    // in other cells than its center, so the scene only finds it there with the right bounds.
    ezse::PhysicsScene scene(4.0f);
    scene.AddShape(ezse::Entity{1},
                   ezse::Capsule{.center = {8.0f, 0.0f, 0.0f},
                                 .halfHeight = 6.0f,
                                 .radius = 0.5f,
                                 .rotation = ezse::AxisAngle({0.0f, 0.0f, 1.0f}, -c_quarterTurn)});

    const ezse::Ray nearStart{.origin = {2.0f, 10.0f, 0.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> sideHit = scene.Raycast(nearStart, 100.0f);
    Check(sideHit && sideHit->entity == ezse::Entity{1} && NearlyEqual(sideHit->distance, 9.5f),
          "PhysicsScene: a lying capsule is hit far from its center");

    const ezse::Ray onEnd{.origin = {14.2f, 10.0f, 0.0f}, .direction = ezse::Vec3::Down};
    const std::optional<ezse::RaycastHit> endHit = scene.Raycast(onEnd, 100.0f);
    Check(endHit && NearlyEqual(endHit->distance, 10.0f - std::sqrt(0.21f)),
          "PhysicsScene: a lying capsule is hit on its end");

    const ezse::Ray pastEnd{.origin = {14.6f, 10.0f, 0.0f}, .direction = ezse::Vec3::Down};
    Check(!scene.Raycast(pastEnd, 100.0f), "PhysicsScene: a lying capsule is not hit past its end");
}

void TestSceneFilter() {
    // The shooter has two shapes, such as a body and a head.
    ezse::PhysicsScene scene(4.0f);
    const ezse::Entity shooter{1};
    scene.AddShape(shooter, ezse::Sphere{.center = c_alongX.origin, .radius = 0.5f});
    scene.AddShape(shooter, SmallBox(3.0f));
    const ezse::ShapeId wall = scene.AddShape(ezse::Entity{2}, SmallBox(14.25f));

    const std::optional<ezse::RaycastHit> all = scene.Raycast(c_alongX, 100.0f);
    Check(all && all->entity == shooter, "PhysicsScene: without a filter, every shape counts");
    const std::optional<ezse::RaycastHit> filtered =
        scene.Raycast(c_alongX, 100.0f, {.ignoredEntity = shooter});
    Check(filtered && filtered->entity == ezse::Entity{2},
          "PhysicsScene: a filter skips every shape of an entity, and not those behind them");

    scene.RemoveShape(wall);
    Check(!scene.Raycast(c_alongX, 100.0f, {.ignoredEntity = shooter}),
          "PhysicsScene: with only skipped shapes, there is no hit");
}

void TestSceneSetShape() {
    ezse::PhysicsScene scene(4.0f);
    const ezse::ShapeId id = scene.AddShape(ezse::Entity{1}, SmallBox(5.25f));

    scene.SetShape(id, SmallBox(6.25f));
    const std::optional<ezse::RaycastHit> near = scene.Raycast(c_alongX, 100.0f);
    Check(near && NearlyEqual(near->distance, 5.0f),
          "PhysicsScene: after SetShape within its cell, it is hit at the new place");

    scene.SetShape(id, SmallBox(30.25f));
    Check(!scene.Raycast(c_alongX, 20.0f),
          "PhysicsScene: after SetShape to another cell, the old place is empty");
    const std::optional<ezse::RaycastHit> far = scene.Raycast(c_alongX, 100.0f);
    Check(far && NearlyEqual(far->distance, 29.0f) && far->entity == ezse::Entity{1},
          "PhysicsScene: after SetShape to another cell, it is hit there with the same entity");

    scene.SetShape(id, ezse::Sphere{.center = {30.0f, 1.0f, 1.0f}, .radius = 9.0f});
    const std::optional<ezse::RaycastHit> sphere = scene.Raycast(c_alongX, 100.0f);
    Check(sphere && NearlyEqual(sphere->distance, 20.0f),
          "PhysicsScene: SetShape can change the kind and the size");
}

void TestSceneRemoveShape() {
    ezse::PhysicsScene scene(4.0f);
    const ezse::ShapeId first = scene.AddShape(ezse::Entity{1}, SmallBox(5.25f));
    const ezse::ShapeId second = scene.AddShape(ezse::Entity{1}, SmallBox(14.25f));
    Check(first.generation != 0 && second.generation != 0,
          "PhysicsScene: the id of a shape never has generation 0");
    Check(first.index != second.index, "PhysicsScene: two shapes have different indices");

    scene.RemoveShape(first);
    const std::optional<ezse::RaycastHit> left = scene.Raycast(c_alongX, 100.0f);
    Check(left && NearlyEqual(left->distance, 13.0f),
          "PhysicsScene: after RemoveShape, the other shape of the entity stays");

    const ezse::ShapeId reused = scene.AddShape(ezse::Entity{9}, SmallBox(7.25f));
    Check(reused.index == first.index, "PhysicsScene: the index of a removed shape is reused");
    Check(reused.generation != first.generation && reused.generation != 0,
          "PhysicsScene: a reused index gets another generation");
    const std::optional<ezse::RaycastHit> hit = scene.Raycast(c_alongX, 100.0f);
    Check(hit && hit->entity == ezse::Entity{9} && NearlyEqual(hit->distance, 6.0f),
          "PhysicsScene: a reused index has the new shape and the new entity");

    scene.RemoveShape(reused);
    scene.RemoveShape(second);
    Check(!scene.Raycast(c_alongX, 100.0f),
          "PhysicsScene: after removing every shape, there is no hit");
}

// Many shapes and rays, compared with a plain loop over every shape. Some shapes are moved,
// changed or removed first. The numbers look random, but are the same in each run.
void TestSceneAgainstLoop() {
    std::mt19937 engine(37);
    const auto random = [&engine](float low, float high) {
        return low + (high - low) * static_cast<float>(engine() % 10000) / 10000.0f;
    };
    const auto randomPoint = [&random]() {
        const float x = random(-30.0f, 30.0f);
        const float y = random(-30.0f, 30.0f);
        const float z = random(-30.0f, 30.0f);
        return ezse::Vec3{x, y, z};
    };
    const auto randomShape = [&]() -> ezse::Shape {
        const ezse::Vec3 center = randomPoint();
        if (engine() % 2 == 0) {
            return ezse::Sphere{.center = center, .radius = random(0.2f, 5.0f)};
        }
        const float x = random(0.2f, 5.0f);
        const float y = random(0.2f, 5.0f);
        const float z = random(0.2f, 5.0f);
        const ezse::Vec3 axis = ezse::Normalize(randomPoint());
        return ezse::Box{.center = center,
                         .halfExtents = {x, y, z},
                         .rotation = ezse::AxisAngle(axis, random(-3.0f, 3.0f))};
    };

    // Each shape has its own entity, so the entity of a hit says which shape it was.
    struct Item {
        ezse::Entity entity;
        ezse::ShapeId id;
        ezse::Shape shape;
    };
    ezse::PhysicsScene scene(4.0f);
    std::vector<Item> items;
    std::uint32_t nextEntity = 1;
    const auto add = [&]() {
        const ezse::Entity entity{nextEntity++};
        const ezse::Shape shape = randomShape();
        items.push_back(Item{entity, scene.AddShape(entity, shape), shape});
    };
    for (int i = 0; i < 200; ++i) {
        add();
    }
    for (int i = 0; i < 50; ++i) {
        scene.RemoveShape(items.back().id);
        items.pop_back();
    }
    for (int i = 0; i < 30; ++i) {
        add();
    }
    for (std::size_t i = 0; i < items.size(); i += 3) {
        items[i].shape = randomShape();
        scene.SetShape(items[i].id, items[i].shape);
    }

    // True if the scene gives a hit that is as near as the nearest in the loop, and that hit
    // belongs to its entity (two shapes can be equally near, such as around the origin).
    const auto sameAsLoop = [&](const ezse::Ray& ray, float maxDistance, ezse::Entity ignored) {
        const std::optional<ezse::RaycastHit> hit =
            scene.Raycast(ray, maxDistance, {.ignoredEntity = ignored});
        std::optional<float> nearest;
        std::optional<float> ofHitEntity;
        for (const Item& item : items) {
            const auto itemHit = ezse::RaycastShape(ray, maxDistance, item.shape);
            if (!itemHit || item.entity == ignored) {
                continue;
            }
            nearest = std::min(nearest.value_or(itemHit->distance), itemHit->distance);
            if (hit && hit->entity == item.entity) {
                ofHitEntity = itemHit->distance;
            }
        }
        if (!hit || !nearest) {
            return hit.has_value() == nearest.has_value();
        }
        return NearlyEqual(hit->distance, *nearest) && ofHitEntity &&
               NearlyEqual(hit->distance, *ofHitEntity);
    };

    bool allSame = true;
    bool allFilteredSame = true;
    int hitCount = 0;
    int missCount = 0;
    for (int i = 0; i < 2000; ++i) {
        const ezse::Ray ray{.origin = randomPoint(),
                            .direction = ezse::Normalize(randomPoint())};
        const float maxDistance = random(1.0f, 60.0f);
        allSame = allSame && sameAsLoop(ray, maxDistance, ezse::Entity{});
        if (const auto hit = scene.Raycast(ray, maxDistance)) {
            ++hitCount;
            allFilteredSame = allFilteredSame && sameAsLoop(ray, maxDistance, hit->entity);
        } else {
            ++missCount;
        }
    }
    Check(allSame, "PhysicsScene: 2000 rays give the same as a loop over every shape");
    Check(allFilteredSame, "PhysicsScene: also when the entity that was hit is skipped");
    Check(hitCount > 200 && missCount > 200,
          "PhysicsScene: those rays are a mix of hits and misses");
}

} // namespace

void TestSceneShapeCast() {
    const ezse::Sphere ball{.center = {0.0f, 0.0f, 0.0f}, .radius = 0.5f};
    ezse::PhysicsScene empty(4.0f);
    Check(!empty.ShapeCast(ball, ezse::Vec3::Right, 10.0f),
          "ShapeCast: an empty scene has no hit");

    // Far before near: the nearest is hit, with the point on its surface and the normal out of it.
    ezse::PhysicsScene scene(4.0f);
    scene.AddShape(ezse::Entity{8}, ezse::Sphere{.center = {8.0f, 0.0f, 0.0f}, .radius = 1.0f});
    scene.AddShape(ezse::Entity{5}, ezse::Sphere{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f});
    const std::optional<ezse::RaycastHit> hit = scene.ShapeCast(ball, ezse::Vec3::Right, 10.0f);
    Check(hit && hit->entity == ezse::Entity{5}, "ShapeCast: of two shapes, the nearest is hit");
    Check(hit && NearlyEqual(hit->distance, 3.5f, 0.001f) &&
              NearlyEqual(hit->point, {4.0f, 0.0f, 0.0f}, 0.001f) &&
              NearlyEqual(hit->normal, {-1.0f, 0.0f, 0.0f}, 0.001f),
          "ShapeCast: the distance moved, the point on the shape hit, the normal out of it");
    Check(!scene.ShapeCast(ball, ezse::Vec3::Right, 3.4f),
          "ShapeCast: a shape beyond maxDistance is not hit");
    Check(scene.ShapeCast(ball, ezse::Vec3::Right, 3.6f).has_value(),
          "ShapeCast: a shape within maxDistance is hit");
    Check(!scene.ShapeCast(ezse::Sphere{.center = {0.0f, 3.0f, 0.0f}, .radius = 0.5f},
                           ezse::Vec3::Right, 10.0f),
          "ShapeCast: shapes beside the way are not hit");

    // Five cells further along, far outside the bounds of the shape at the start.
    ezse::PhysicsScene distant(4.0f);
    distant.AddShape(ezse::Entity{9}, ezse::Sphere{.center = {20.0f, 0.0f, 0.0f}, .radius = 1.0f});
    const std::optional<ezse::RaycastHit> farHit = distant.ShapeCast(ball, ezse::Vec3::Right, 30.0f);
    Check(farHit && farHit->entity == ezse::Entity{9} &&
              NearlyEqual(farHit->distance, 18.5f, 0.001f),
          "ShapeCast: a shape cells away along the way is hit");

    // A capsule falling onto a floor.
    ezse::PhysicsScene ground(4.0f);
    ground.AddShape(ezse::Entity{2}, ezse::Box{.center = {0.0f, -0.05f, 0.0f},
                                               .halfExtents = {10.0f, 0.05f, 10.0f}});
    const ezse::Capsule body{.center = {2.0f, 3.0f, 1.0f}, .halfHeight = 0.6f, .radius = 0.3f};
    const std::optional<ezse::RaycastHit> landed =
        ground.ShapeCast(body, {0.0f, -1.0f, 0.0f}, 10.0f);
    Check(landed && NearlyEqual(landed->distance, 2.1f, 0.001f) &&
              NearlyEqual(landed->point, {2.0f, 0.0f, 1.0f}, 0.001f) &&
              NearlyEqual(landed->normal, ezse::Vec3::Up, 0.001f),
          "ShapeCast: a capsule falling onto a floor lands on it");

    // Its own collider overlaps where it starts, as a character's does.
    ezse::PhysicsScene own(4.0f);
    const ezse::Entity mover{1};
    own.AddShape(mover, ezse::Sphere{.center = {0.3f, 0.0f, 0.0f}, .radius = 0.5f});
    own.AddShape(ezse::Entity{5}, ezse::Sphere{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f});
    const std::optional<ezse::RaycastHit> startHit = own.ShapeCast(ball, ezse::Vec3::Right, 10.0f);
    Check(startHit && startHit->entity == mover && startHit->distance == 0.0f &&
              NearlyEqual(startHit->normal, {-1.0f, 0.0f, 0.0f}, 0.001f) &&
              NearlyEqual(startHit->point, {-0.2f, 0.0f, 0.0f}, 0.001f),
          "ShapeCast: starting in a shape, a hit at 0 with the way out from ComputeDistance");
    const std::optional<ezse::RaycastHit> filtered =
        own.ShapeCast(ball, ezse::Vec3::Right, 10.0f, {.ignoredEntity = mover});
    Check(filtered && filtered->entity == ezse::Entity{5},
          "ShapeCast: a filter skips the shapes of the one that moves");

    // With its core inside a box, that box is skipped (with a warning in the log), and what lies
    // beyond it is still hit.
    ezse::PhysicsScene deep(4.0f);
    deep.AddShape(ezse::Entity{3}, ezse::Box{.center = {0.0f, 0.0f, 0.0f},
                                             .halfExtents = {1.0f, 1.0f, 1.0f}});
    deep.AddShape(ezse::Entity{5}, ezse::Sphere{.center = {5.0f, 0.0f, 0.0f}, .radius = 1.0f});
    std::cout << "(the warning below is expected)\n";
    const std::optional<ezse::RaycastHit> past = deep.ShapeCast(ball, ezse::Vec3::Right, 10.0f);
    Check(past && past->entity == ezse::Entity{5} && NearlyEqual(past->distance, 3.5f, 0.001f),
          "ShapeCast: a shape with the core inside it is skipped");
}

void TestSceneShapeCastAgainstLoop() {
    // Many shapes and casts, each cast compared with CastCores against every shape on its own.
    std::mt19937 engine(41);
    const auto random = [&engine](float low, float high) {
        return low + (high - low) * static_cast<float>(engine() % 10000) / 10000.0f;
    };
    const auto randomPoint = [&random]() {
        const float x = random(-15.0f, 15.0f);
        const float y = random(-15.0f, 15.0f);
        const float z = random(-15.0f, 15.0f);
        return ezse::Vec3{x, y, z};
    };
    const auto randomRotation = [&]() {
        return ezse::AxisAngle(ezse::Normalize(randomPoint()), random(-3.0f, 3.0f));
    };

    ezse::PhysicsScene scene(4.0f);
    std::vector<ezse::Shape> shapes;
    for (std::uint32_t i = 0; i < 150; ++i) {
        const ezse::Vec3 center = randomPoint();
        ezse::Shape shape;
        switch (engine() % 3) {
        case 0:
            shape = ezse::Sphere{.center = center, .radius = random(0.2f, 2.0f)};
            break;
        case 1: {
            const float x = random(0.2f, 2.0f);
            const float y = random(0.2f, 2.0f);
            const float z = random(0.2f, 2.0f);
            shape = ezse::Box{
                .center = center, .halfExtents = {x, y, z}, .rotation = randomRotation()};
            break;
        }
        default: {
            const float halfHeight = random(0.0f, 2.0f);
            const float radius = random(0.2f, 1.0f);
            shape = ezse::Capsule{.center = center,
                                  .halfHeight = halfHeight,
                                  .radius = radius,
                                  .rotation = randomRotation()};
            break;
        }
        }
        // The entity is the index plus 1, so a hit says which shape it was.
        scene.AddShape(ezse::Entity{i + 1}, shape);
        shapes.push_back(shape);
    }

    bool allSame = true;
    int hitCount = 0;
    int missCount = 0;
    int castCount = 0;
    while (castCount < 300) {
        const ezse::Capsule body{.center = randomPoint(),
                                 .halfHeight = 0.6f,
                                 .radius = 0.3f,
                                 .rotation = randomRotation()};
        const ezse::Vec3 direction = ezse::Normalize(randomPoint());
        const float maxDistance = random(1.0f, 10.0f);

        std::optional<ezse::CoreCast> nearest;
        std::uint32_t nearestEntity = 0;
        bool startsInside = false;
        for (std::uint32_t i = 0; i < shapes.size(); ++i) {
            const std::optional<ezse::CoreCast> cast =
                ezse::CastCores(body, direction, maxDistance, shapes[i]);
            if (cast && cast->distance == 0.0f) {
                startsInside = true;
            }
            if (cast && (!nearest || cast->distance < nearest->distance)) {
                nearest = cast;
                nearestEntity = i + 1;
            }
        }
        // Starting inside is checked above; here only casts that start free.
        if (startsInside || ezse::Length(direction) == 0.0f) {
            continue;
        }
        ++castCount;

        const std::optional<ezse::RaycastHit> hit = scene.ShapeCast(body, direction, maxDistance);
        if (nearest) {
            ++hitCount;
            allSame = allSame && hit && hit->entity == ezse::Entity{nearestEntity} &&
                      NearlyEqual(hit->distance, nearest->distance, 0.0001f);
        } else {
            ++missCount;
            allSame = allSame && !hit;
        }
    }
    Check(allSame,
          "ShapeCast: 300 casts through 150 shapes hit what a loop over all of them hits");
    Check(hitCount > 50 && missCount > 50, "ShapeCast: those casts are a mix of hits and misses");
}

// A character of 1.8 m high for the tests of MoveCharacter. Standing on a floor at height 0, its
// center is at c_standingHeight: half its height and the skin width.
constexpr float c_standingHeight = 0.91f;
constexpr float c_tick = 1.0f / 60.0f;

ezse::Capsule MakeBody(const ezse::Vec3& center) {
    return ezse::Capsule{.center = center, .halfHeight = 0.6f, .radius = 0.3f};
}

// A floor with its top at height 0, 40 m wide.
void AddFloor(ezse::PhysicsScene& scene) {
    scene.AddShape(ezse::Entity{1}, ezse::Box{.center = {0.0f, -0.5f, 0.0f},
                                              .halfExtents = {20.0f, 0.5f, 20.0f}});
}

// A block on the floor that starts at x = 1, 10 m long.
void AddBlock(ezse::PhysicsScene& scene, float height) {
    scene.AddShape(ezse::Entity{2}, ezse::Box{.center = {6.0f, height * 0.5f, 0.0f},
                                              .halfExtents = {5.0f, height * 0.5f, 5.0f}});
}

// A slope through the point (x, 0, 0) that rises along +X at angle, or falls when it is negative.
void AddSlope(ezse::PhysicsScene& scene, float x, float angle) {
    const ezse::Vec3 normal{-std::sin(angle), std::cos(angle), 0.0f};
    scene.AddShape(ezse::Entity{3},
                   ezse::Box{.center = ezse::Vec3{x, 0.0f, 0.0f} - normal * 0.5f,
                             .halfExtents = {15.0f, 0.5f, 5.0f},
                             .rotation = ezse::AxisAngle({0.0f, 0.0f, 1.0f}, angle)});
}

struct WalkResult {
    ezse::Vec3 center;
    bool grounded = true;       // after the last tick
    bool alwaysGrounded = true; // after every tick
};

// Walks from center, standing on the ground, with the same velocity every tick.
WalkResult Walk(const ezse::PhysicsScene& scene, const ezse::Vec3& center,
                const ezse::Vec3& velocity, int ticks, float deltaTime = c_tick) {
    WalkResult result{.center = center};
    for (int tick = 0; tick < ticks; ++tick) {
        const ezse::CharacterMoveResult move = ezse::MoveCharacter(
            scene, MakeBody(result.center), velocity, result.grounded, deltaTime, {}, {});
        result.center = result.center + move.movement;
        result.grounded = move.grounded;
        result.alwaysGrounded = result.alwaysGrounded && move.grounded;
    }
    return result;
}

void TestMoveCharacterFree() {
    const ezse::PhysicsScene empty(4.0f);
    const ezse::Vec3 velocity{3.0f, -1.0f, 2.0f};
    const ezse::CharacterMoveResult move =
        ezse::MoveCharacter(empty, MakeBody({}), velocity, false, 0.5f, {}, {});
    Check(NearlyEqual(move.movement, velocity * 0.5f) && NearlyEqual(move.velocity, velocity),
          "MoveCharacter: with nothing around, the whole move and the same velocity");
    Check(!move.grounded, "MoveCharacter: with nothing below, not on the ground");
}

void TestMoveCharacterWall() {
    ezse::PhysicsScene scene(4.0f);
    const ezse::Entity wall{2};
    scene.AddShape(wall, ezse::Box{.center = {2.0f, 0.0f, 0.0f},
                                   .halfExtents = {1.0f, 5.0f, 20.0f}});

    const ezse::CharacterMoveResult straight =
        ezse::MoveCharacter(scene, MakeBody({}), {10.0f, 0.0f, 0.0f}, false, 1.0f, {}, {});
    Check(ezse::Length(straight.movement - ezse::Vec3{0.69f, 0.0f, 0.0f}) < 0.001f,
          "MoveCharacter: it stops a skin width in front of a wall");
    Check(ezse::Length(straight.velocity) < 0.001f,
          "MoveCharacter: the velocity into a wall is gone");

    const ezse::CharacterMoveResult slanted =
        ezse::MoveCharacter(scene, MakeBody({}), {10.0f, 0.0f, 5.0f}, false, 1.0f, {}, {});
    Check(slanted.movement.x < 0.7f && std::abs(slanted.movement.z - 5.0f) < 0.001f,
          "MoveCharacter: it slides along a wall for the rest of the move");
    Check(ezse::Length(slanted.velocity - ezse::Vec3{0.0f, 0.0f, 5.0f}) < 0.001f,
          "MoveCharacter: the velocity along a wall stays");

    const ezse::CharacterMoveResult ignored = ezse::MoveCharacter(
        scene, MakeBody({}), {10.0f, 0.0f, 0.0f}, false, 1.0f, {}, {.ignoredEntity = wall});
    Check(NearlyEqual(ignored.movement, {10.0f, 0.0f, 0.0f}),
          "MoveCharacter: the filter skips the shapes of an entity");
}

void TestMoveCharacterStartsInside() {
    ezse::PhysicsScene scene(4.0f);
    scene.AddShape(ezse::Entity{2}, ezse::Box{.center = {2.0f, 0.0f, 0.0f},
                                              .halfExtents = {1.0f, 5.0f, 20.0f}});
    // 5 cm into the wall, walking along it.
    ezse::Vec3 center{0.75f, 0.0f, 0.0f};
    for (int tick = 0; tick < 10; ++tick) {
        const ezse::CharacterMoveResult move = ezse::MoveCharacter(
            scene, MakeBody(center), {0.0f, 0.0f, 3.0f}, false, c_tick, {}, {});
        center = center + move.movement;
    }
    Check(center.x < 0.7f && center.x > 0.6f, "MoveCharacter: it is pushed out of a wall");
    Check(center.z > 0.2f, "MoveCharacter: once out of the wall, it moves along it");
}

void TestMoveCharacterGround() {
    ezse::PhysicsScene scene(4.0f);
    AddFloor(scene);

    const ezse::CharacterMoveResult landing = ezse::MoveCharacter(
        scene, MakeBody({0.0f, 1.0f, 0.0f}), {0.0f, -5.0f, 0.0f}, false, 0.1f, {}, {});
    Check(std::abs(landing.movement.y - (c_standingHeight - 1.0f)) < 0.001f && landing.grounded,
          "MoveCharacter: falling onto a floor, it lands a skin width above it");
    Check(ezse::Length(landing.groundNormal - ezse::Vec3::Up) < 0.001f &&
              std::abs(landing.velocity.y) < 0.001f,
          "MoveCharacter: landing gives the normal of the floor and ends the fall");

    const ezse::CharacterMoveResult jump =
        ezse::MoveCharacter(scene, MakeBody({0.0f, c_standingHeight, 0.0f}), {0.0f, 4.0f, 0.0f},
                            false, c_tick, {}, {});
    Check(std::abs(jump.movement.y - 4.0f * c_tick) < 0.001f && !jump.grounded,
          "MoveCharacter: a jump leaves the floor in one tick");

    // Off the edge of the floor at x = 20, with nothing below.
    const WalkResult edge = Walk(scene, {19.0f, c_standingHeight, 0.0f}, {5.0f, 0.0f, 0.0f}, 60);
    Check(!edge.grounded, "MoveCharacter: walking off an edge, it is no longer on the ground");
}

void TestMoveCharacterSlope() {
    const float degree = std::numbers::pi_v<float> / 180.0f;
    const ezse::Vec3 velocity{3.0f, 0.0f, 0.0f};

    ezse::PhysicsScene down(4.0f);
    AddSlope(down, 0.0f, -30.0f * degree);
    const WalkResult descent = Walk(down, {0.0f, 1.0f, 0.0f}, velocity, 60);
    Check(descent.alwaysGrounded, "MoveCharacter: walking down a slope, it stays on the ground");
    Check(std::abs(descent.center.x - 3.0f) < 0.05f &&
              std::abs(descent.center.y - (1.0f - 3.0f * std::tan(30.0f * degree))) < 0.1f,
          "MoveCharacter: walking down a slope, it follows the slope");

    ezse::PhysicsScene up(4.0f);
    AddFloor(up);
    AddSlope(up, 1.0f, 30.0f * degree);
    const WalkResult climb = Walk(up, {0.0f, c_standingHeight, 0.0f}, velocity, 60);
    Check(climb.alwaysGrounded && climb.center.y > c_standingHeight + 0.5f,
          "MoveCharacter: it walks up a slope of 30 degrees");

    // Every tick goes on with the velocity that the last one left, as a game with friction does.
    ezse::Vec3 center{0.0f, c_standingHeight, 0.0f};
    ezse::Vec3 kept = velocity;
    bool grounded = true;
    for (int tick = 0; tick < 60; ++tick) {
        const ezse::CharacterMoveResult move =
            ezse::MoveCharacter(up, MakeBody(center), kept, grounded, c_tick, {}, {});
        center = center + move.movement;
        kept = move.velocity;
        grounded = move.grounded;
    }
    Check(grounded && NearlyEqual(kept, velocity),
          "MoveCharacter: walking up a slope takes nothing from the velocity");

    // Only a little faster upwards than the slope rises, so after a tick the ground is still near.
    const ezse::CharacterMoveResult jump =
        ezse::MoveCharacter(up, MakeBody(center), {3.0f, 2.5f, 0.0f}, false, c_tick, {}, {});
    Check(!jump.grounded, "MoveCharacter: a jump while walking up a slope leaves the ground");

    ezse::PhysicsScene steep(4.0f);
    AddFloor(steep);
    AddSlope(steep, 1.0f, 60.0f * degree);
    const WalkResult stopped = Walk(steep, {0.0f, c_standingHeight, 0.0f}, velocity, 60);
    Check(stopped.alwaysGrounded && stopped.center.x < 1.0f &&
              std::abs(stopped.center.y - c_standingHeight) < 0.02f,
          "MoveCharacter: a slope of 60 degrees stops it like a wall");
}

void TestMoveCharacterStep() {
    const ezse::Vec3 start{0.0f, c_standingHeight, 0.0f};
    const ezse::Vec3 velocity{3.0f, 0.0f, 0.0f};

    ezse::PhysicsScene low(4.0f);
    AddFloor(low);
    AddBlock(low, 0.2f);
    const WalkResult stepped = Walk(low, start, {5.0f, 0.0f, 0.0f}, 60);
    Check(stepped.alwaysGrounded && stepped.center.x > 2.5f &&
              std::abs(stepped.center.y - (c_standingHeight + 0.2f)) < 0.01f,
          "MoveCharacter: it steps onto a block of 0.2 m");
    const WalkResult back = Walk(low, stepped.center, {-5.0f, 0.0f, 0.0f}, 60);
    Check(back.alwaysGrounded && back.center.x < 0.5f &&
              std::abs(back.center.y - c_standingHeight) < 0.01f,
          "MoveCharacter: it steps down a block of 0.2 m and stays on the ground");

    ezse::PhysicsScene high(4.0f);
    AddFloor(high);
    AddBlock(high, 0.5f);
    const WalkResult blocked = Walk(high, start, velocity, 60);
    Check(blocked.center.x < 0.71f && std::abs(blocked.center.y - c_standingHeight) < 0.01f,
          "MoveCharacter: a block of 0.5 m is too high to step onto");

    // A ceiling at 1.9 m: high enough to stand below, too low to step onto the block.
    ezse::PhysicsScene tight(4.0f);
    AddFloor(tight);
    AddBlock(tight, 0.2f);
    tight.AddShape(ezse::Entity{4}, ezse::Box{.center = {0.0f, 2.4f, 0.0f},
                                              .halfExtents = {20.0f, 0.5f, 20.0f}});
    const WalkResult underCeiling = Walk(tight, start, velocity, 60);
    Check(underCeiling.center.x < 1.0f &&
              std::abs(underCeiling.center.y - c_standingHeight) < 0.02f,
          "MoveCharacter: below a low ceiling, it does not step onto a block of 0.2 m");
}

// A step may not depend on how far a character moves in one tick.
void TestMoveCharacterStepRates() {
    const ezse::Vec3 start{0.0f, c_standingHeight, 0.0f};
    bool allStepped = true;
    bool allBackDown = true;
    bool allBlocked = true;
    bool allBlockedBySlope = true;
    for (const int rate : {30, 60, 128}) {
        for (const float speed : {1.0f, 3.0f, 5.0f}) {
            const float deltaTime = 1.0f / static_cast<float>(rate);
            // Long enough for 3 m.
            const int ticks = static_cast<int>(3.0f / speed * static_cast<float>(rate));
            const ezse::Vec3 velocity{speed, 0.0f, 0.0f};

            for (const float height : {0.1f, 0.2f, 0.3f, 0.34f}) {
                ezse::PhysicsScene scene(4.0f);
                AddFloor(scene);
                AddBlock(scene, height);
                const WalkResult up = Walk(scene, start, velocity, ticks, deltaTime);
                allStepped = allStepped && up.alwaysGrounded && up.center.x > 2.0f &&
                             std::abs(up.center.y - (c_standingHeight + height)) < 0.015f;
                const WalkResult down =
                    Walk(scene, up.center, velocity * -1.0f, ticks, deltaTime);
                allBackDown = allBackDown && down.alwaysGrounded && down.center.x < 0.7f &&
                              std::abs(down.center.y - c_standingHeight) < 0.015f;
            }
            for (const float height : {0.4f, 0.5f, 0.6f, 1.0f}) {
                ezse::PhysicsScene scene(4.0f);
                AddFloor(scene);
                AddBlock(scene, height);
                const WalkResult end = Walk(scene, start, velocity, ticks, deltaTime);
                allBlocked = allBlocked && end.alwaysGrounded && end.center.x < 0.71f &&
                             std::abs(end.center.y - c_standingHeight) < 0.01f;
            }
            for (const float degrees : {50.0f, 60.0f, 75.0f, 85.0f}) {
                ezse::PhysicsScene scene(4.0f);
                AddFloor(scene);
                AddSlope(scene, 1.0f, degrees * std::numbers::pi_v<float> / 180.0f);
                const WalkResult end = Walk(scene, start, velocity, ticks, deltaTime);
                allBlockedBySlope = allBlockedBySlope && end.alwaysGrounded &&
                                    end.center.x < 1.0f &&
                                    std::abs(end.center.y - c_standingHeight) < 0.02f;
            }
        }
    }
    Check(allStepped, "MoveCharacter: at 30, 60 and 128 ticks and 1 to 5 m/s, it steps onto "
                      "blocks up to 0.34 m");
    Check(allBackDown, "MoveCharacter: at those rates and speeds, it steps down them as well");
    Check(allBlocked, "MoveCharacter: at those rates and speeds, blocks from 0.4 m stop it");
    Check(allBlockedBySlope,
          "MoveCharacter: at those rates and speeds, slopes from 50 degrees stop it");
}

// The edge of a block, touched with the side of the round bottom.
void TestMoveCharacterEdge() {
    ezse::PhysicsScene scene(4.0f);
    AddBlock(scene, 1.0f);
    // The center is 0.25 m outside the block; the bottom rests on the edge.
    const float height = 1.0f + std::sqrt(0.31f * 0.31f - 0.25f * 0.25f) + 0.6f;
    const ezse::Capsule body = MakeBody({0.75f, height, 0.0f});

    const ezse::CharacterMoveResult standing =
        ezse::MoveCharacter(scene, body, {}, true, c_tick, {}, {});
    Check(standing.grounded && ezse::Length(standing.groundNormal - ezse::Vec3::Up) < 0.001f,
          "MoveCharacter: on an edge it stays on the ground, with the normal of the top");
    const ezse::CharacterMoveResult falling =
        ezse::MoveCharacter(scene, body, {0.0f, -1.0f, 0.0f}, false, c_tick, {}, {});
    Check(!falling.grounded, "MoveCharacter: falling past an edge, it does not land on it");
}

int main() {
    TestRaycastSphere();
    TestRaycastBox();
    TestRaycastRotatedBox();
    TestRaycastCapsule();
    TestRaycastRotatedCapsule();
    TestSpatialHashQuery();
    TestSpatialHashManyCells();
    TestSpatialHashNegative();
    TestSpatialHashMove();
    TestSpatialHashRemove();
    TestSpatialHashIds();
    TestRayWalkAxes();
    TestRayWalkDiagonal();
    TestRayWalkEdges();
    TestRayWalkClipTo();
    TestRayWalkManyDirections();
    TestComputeBounds();
    TestCoreSupport();
    TestClosestOnSegment();
    TestClosestOnTriangle();
    TestClosestOnTetrahedron();
    TestComputeCoreDistance();
    TestComputeDistance();
    TestCastCores();
    TestRaycastShape();
    TestSceneRaycast();
    TestSceneRotatedBox();
    TestSceneCapsule();
    TestSceneFilter();
    TestSceneSetShape();
    TestSceneRemoveShape();
    TestSceneAgainstLoop();
    TestSceneShapeCast();
    TestSceneShapeCastAgainstLoop();
    TestMoveCharacterFree();
    TestMoveCharacterWall();
    TestMoveCharacterStartsInside();
    TestMoveCharacterGround();
    TestMoveCharacterSlope();
    TestMoveCharacterStep();
    TestMoveCharacterStepRates();
    TestMoveCharacterEdge();

    std::cout << failureCount << " check(s) failed\n";
    return failureCount == 0 ? 0 : 1;
}
