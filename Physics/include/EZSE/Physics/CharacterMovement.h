#pragma once

#include "EZSE/Physics/PhysicsScene.h"
#include "EZSE/Physics/Shapes.h"

#include "EZSE/Math/Vec3.h"

#include <numbers>

namespace ezse {

// How a character moves through the scene; the same for every character with these numbers.
struct CharacterMoveSettings {
    float skinWidth = 0.01f;    // meters kept between the character and what it touches
    int maxIterations = 4;      // sweeps per move: about one per surface it slides along
    float gravity = 9.81f;      // meters per second squared, downwards
    float maxFallSpeed = 50.0f; // meters per second
    // Steepest slope it can walk on, in radians from horizontal; steeper is a wall on the ground.
    float maxSlopeAngle = std::numbers::pi_v<float> / 4.0f;
    // How far below it, in meters, a character that stood on the ground still finds it and is
    // put back on it, such as walking down a slope or stairs.
    float groundSnapDistance = 0.35f;
    // How high a ledge, in meters, a character on the ground steps onto by walking against it.
    float maxStepHeight = 0.35f;
};

struct CharacterMoveResult {
    Vec3 movement; // how far the capsule actually moved
    // The velocity without the parts that went into what it hit. On the ground a slope it can walk
    // on takes nothing away.
    Vec3 velocity;
    bool grounded = false;                    // after the move
    Vec3 groundNormal = Vec3::Up; // of what it stands on; only valid when grounded
};

// Moves capsule (in world space) for deltaTime seconds at velocity through scene, then looks below
// it for ground. grounded tells whether it stood on the ground before the move; then it looks
// further down and puts the capsule on the ground it finds. Keeps no state.
CharacterMoveResult MoveCharacter(const PhysicsScene& scene, const Capsule& capsule,
                                  const Vec3& velocity, bool grounded, float deltaTime,
                                  const CharacterMoveSettings& settings,
                                  const QueryFilter& filter);

} // namespace ezse
