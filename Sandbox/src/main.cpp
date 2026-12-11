#include "EZSE/Engine/Components/Camera.h"
#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Light.h"
#include "EZSE/Engine/Components/MeshRenderer.h"
#include "EZSE/Engine/Components/PreviousTransform.h"
#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Components/WorldMatrix.h"
#include "EZSE/Engine/Engine.h"
#include "EZSE/Engine/Debug/DebugDraw.h"
#include "EZSE/Engine/Debug/DebugUI.h"
#include "EZSE/Engine/Debug/DebugWidgets.h"
#include "EZSE/Engine/Debug/ComponentEditors.h"
#include "EZSE/Engine/InputState.h"

#include "EZSE/ECS/SystemPhase.h"

#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/Core/Log.h"

#include "EZSE/Renderer/Mesh.h"

#include "EZSE/Platform/FileSystem.h"
#include "EZSE/Platform/Key.h"
#include "EZSE/Platform/MouseButton.h"
#include "EZSE/Platform/Window.h"
#include "EZSE/Platform/WindowEvent.h"

#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Transform.h"

#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string_view>
#include <variant>

namespace {

// Low on purpose, so the interpolation between ticks is easy to see.
constexpr int c_ticksPerSecond = 5;

// Components
// Turns an entity at a fixed speed
struct Spin {
    // Angular velocity: the direction is the axis (in world space), the length the radians per
    // second.
    ezse::Vec3 speed;
};

// Lets the keyboard and the mouse move and turn an entity.
struct CameraController {
    float moveSpeed = 1.0f; // units per second.
    float lookSensitivity = 0.002f; // radians per pixel of mouse movement.
    // The look angles are kept here as input and turned into the rotation of the Transform; with
    // two angles the limit on pitch is easy, which it is not on a Quat.
    float yaw = 0.0f;   // radians around Y, without limit
    float pitch = 0.0f; // radians around X, kept within +-89 degrees
};

// Systems
class GameControlSystem : public ezse::System {
public:
    GameControlSystem(ezse::Window& window, ezse::Engine& engine);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    ezse::Window& m_window;
    ezse::Engine& m_engine;
};

GameControlSystem::GameControlSystem(ezse::Window& window, ezse::Engine& engine) :
    m_window(window), m_engine(engine) {}

void GameControlSystem::Update(ezse::World&, float) {
    for (const ezse::WindowEvent& event : m_window.GetEvents()) {
        if (const ezse::KeyPressed* pressed =
            std::get_if<ezse::KeyPressed>(&event)) {
            if (pressed->key == ezse::Key::Escape) {
                m_engine.Quit();
            }
            // F1 shows or hides the debug UI; the cursor is free while it is shown.
            if (pressed->key == ezse::Key::F1) {
                ezse::DebugUI& debugUI = m_engine.GetDebugUI();
                const bool visible = !debugUI.IsVisible();
                debugUI.SetVisible(visible);
                m_window.SetCursorCaptured(!visible);
            }
        }
    }
}

// Turns each entity by its Spin speed, around the world axes.
class SpinSystem : public ezse::System {
protected:
    void Update(ezse::World& world, float deltaTime) override;
};

void SpinSystem::Update(ezse::World& world, float deltaTime) {
    for (ezse::Entity entity : GetEntities()) {
        ezse::Transform& transform = world.GetComponent<ezse::Transform>(entity);
        const Spin& spin = world.GetComponent<Spin>(entity);
        // A speed of zero gives a zero axis and angle, so AxisAngle does not turn.
        const ezse::Quat step =
            ezse::AxisAngle(ezse::Normalize(spin.speed), ezse::Length(spin.speed) * deltaTime);
        // The step on the left turns around the world axes (on the right: the entity's own axes).
        // Normalize undoes the rounding that builds up over many ticks.
        transform.rotation = ezse::Normalize(step * transform.rotation);
    }
}

// Enables control of the entity by user input.
// Mouse movement to look around and WASD to move. Does nothing while the debug UI is on.
class CameraControlSystem : public ezse::System {
public:
    CameraControlSystem(ezse::Window& window, ezse::Engine& engine);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    ezse::Window& m_window;
    ezse::Engine& m_engine;
};

CameraControlSystem::CameraControlSystem(ezse::Window& window, ezse::Engine& engine) :
    m_window(window), m_engine(engine) {}

void CameraControlSystem::Update(ezse::World& world, float deltaTime) {
    if (m_engine.GetDebugUI().IsVisible()) {
        return;
    }
    const float maxPitch = 89.0f * (std::numbers::pi_v<float> / 180.0f);

    ezse::Vec3 move;
    if (m_window.IsKeyDown(ezse::Key::W)) {
        move.z -= 1.0f;
    }
    if (m_window.IsKeyDown(ezse::Key::S)) {
        move.z += 1.0f;
    }
    if (m_window.IsKeyDown(ezse::Key::D)) {
        move.x += 1.0f;
    }
    if (m_window.IsKeyDown(ezse::Key::A)) {
        move.x -= 1.0f;
    }
    move = ezse::Normalize(move);
    const ezse::MouseDelta mouseDelta = m_window.GetMouseDelta();
    for (ezse::Entity entity : GetEntities()) {
        ezse::Transform& transform = world.GetComponent<ezse::Transform>(entity);
        CameraController& cameraController = world.GetComponent<CameraController>(entity);
        cameraController.yaw -= mouseDelta.x * cameraController.lookSensitivity;
        cameraController.pitch -= mouseDelta.y * cameraController.lookSensitivity;
        cameraController.pitch = std::clamp(cameraController.pitch, -maxPitch, maxPitch);
        transform.rotation =
            ezse::FromEuler(ezse::Vec3{cameraController.pitch, cameraController.yaw, 0.0f});
        // Walking follows only the yaw, so looking up or down does not slow it.
        const ezse::Vec3 moveEntity = ezse::TransformDirection(
            ezse::RotationY(cameraController.yaw),
            move);
        transform.position =
            transform.position + (moveEntity * (cameraController.moveSpeed * deltaTime));
    }
}

// Logs once per second, for every spinning entity, the tick and how far it has turned around Y.
// Only used headless: with a window you see the monkey turn.
class TickLogSystem : public ezse::System {
public:
    TickLogSystem(ezse::Engine& engine, int ticksPerSecond);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    ezse::Engine& m_engine;
    int m_ticksPerSecond;
};

TickLogSystem::TickLogSystem(ezse::Engine& engine, int ticksPerSecond) :
    m_engine(engine), m_ticksPerSecond(ticksPerSecond) {}

void TickLogSystem::Update(ezse::World& world, float) {
    const std::uint64_t tick = m_engine.GetSimulationTime().tick;
    if (tick % m_ticksPerSecond != 0) {
        return;
    }
    const float radiansToDegrees = 180.0f / std::numbers::pi_v<float>;
    for (const ezse::Entity entity : GetEntities()) {
        const ezse::Transform& transform = world.GetComponent<ezse::Transform>(entity);
        // ToEuler gives the yaw between -180 and 180 degrees.
        ezse::LogInfo("Tick {}: entity {} turned to {:.1f} degrees",
                      tick,
                      entity.id,
                      ezse::ToEuler(transform.rotation).y * radiansToDegrees);
    }
}

// Shows what DebugDraw can do: the axes on the floor, a box around one entity and a
// sphere at a lamp, which has no mesh of its own. Drawn every frame with duration 0, from the
// Transforms of this frame, so the shapes follow when an entity is moved in the debug UI.
class DebugShapesSystem : public ezse::System {
public:
    DebugShapesSystem(ezse::DebugDraw& debugDraw, ezse::Entity boxed, ezse::Entity lamp);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    ezse::DebugDraw& m_debugDraw;
    ezse::Entity m_boxed;
    ezse::Entity m_lamp;
};

DebugShapesSystem::DebugShapesSystem(ezse::DebugDraw& debugDraw, ezse::Entity boxed,
                                     ezse::Entity lamp) :
    m_debugDraw(debugDraw), m_boxed(boxed), m_lamp(lamp) {}

void DebugShapesSystem::Update(ezse::World& world, float) {
    // The directions of the world axes, one meter each, in the usual colors: X red, Y green,
    // Z blue. On the floor between the monkey and the middle cube instead of at the origin, which
    // is at the height of the camera. Just above the floor (at y = -2.5), so the X and Z lines do
    // not fight with it for the depth.
    const ezse::Vec3 origin{-1.0f, -2.49f, 1.5f};
    m_debugDraw.DrawLine(origin, origin + ezse::Vec3::Right, {1.0f, 0.0f, 0.0f});
    m_debugDraw.DrawLine(origin, origin + ezse::Vec3::Up, {0.0f, 1.0f, 0.0f});
    m_debugDraw.DrawLine(origin, origin + ezse::Vec3::Back, {0.0f, 0.0f, 1.0f});

    // A little larger than the cube of 1 meter: lines exactly on its faces would fight with them
    // for the depth and flicker.
    const ezse::Vec3& boxedPosition = world.GetComponent<ezse::Transform>(m_boxed).position;
    m_debugDraw.DrawBox(boxedPosition, {0.51f, 0.51f, 0.51f}, ezse::Quat{}, {1.0f, 1.0f, 1.0f});

    // A small sphere in the color of the light marks where the lamp is.
    const ezse::Vec3& lampPosition = world.GetComponent<ezse::Transform>(m_lamp).position;
    m_debugDraw.DrawSphere(lampPosition, 0.2f, world.GetComponent<ezse::Light>(m_lamp).color);
}

// Draws every Collider in green, as the PhysicsScene has it. Runs each tick right after the
// PhysicsSyncSystem, before anything moves: exactly what a ray hits until the next tick. The mesh
// of a moving entity is drawn between two ticks, so it can differ from its collider.
class ColliderDrawSystem : public ezse::System {
public:
    explicit ColliderDrawSystem(ezse::DebugDraw& debugDraw);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    ezse::DebugDraw& m_debugDraw;
};

ColliderDrawSystem::ColliderDrawSystem(ezse::DebugDraw& debugDraw) : m_debugDraw(debugDraw) {}

void ColliderDrawSystem::Update(ezse::World& world, float) {
    const ezse::Vec3 color{0.0f, 1.0f, 0.0f};
    // Drawn this much larger, in meters: lines exactly on the faces of a mesh would flicker. Not
    // the 0.01 of the white box around the orange cube, or the lines would cover each other.
    const float margin = 0.02f;

    for (const ezse::Entity entity : GetEntities()) {
        const ezse::Shape shape = ezse::WorldShape(world.GetComponent<ezse::Collider>(entity),
                                                   world.GetComponent<ezse::Transform>(entity));
        if (const ezse::Sphere* sphere = std::get_if<ezse::Sphere>(&shape)) {
            m_debugDraw.DrawSphere(sphere->center, sphere->radius + margin, color);
        } else if (const ezse::Box* box = std::get_if<ezse::Box>(&shape)) {
            m_debugDraw.DrawBox(box->center,
                                box->halfExtents + ezse::Vec3{margin, margin, margin},
                                box->rotation,
                                color);
        } else if (const ezse::Capsule* capsule = std::get_if<ezse::Capsule>(&shape)) {
            m_debugDraw.DrawCapsule(capsule->center,
                                    capsule->halfHeight,
                                    capsule->radius + margin,
                                    capsule->rotation,
                                    color);
        }
    }
}

// A left click casts a ray from the middle of the view. The ray, the hit and its normal stay for
// a few seconds, so you can walk around them. Does nothing while the debug UI is on.
class RaycastSystem : public ezse::System {
public:
    RaycastSystem(const ezse::InputState& input, const ezse::DebugUI& debugUI,
                  const ezse::PhysicsScene& scene, ezse::DebugDraw& debugDraw);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    const ezse::InputState& m_input;
    const ezse::DebugUI& m_debugUI;
    const ezse::PhysicsScene& m_scene;
    ezse::DebugDraw& m_debugDraw;
};

RaycastSystem::RaycastSystem(const ezse::InputState& input, const ezse::DebugUI& debugUI,
                             const ezse::PhysicsScene& scene, ezse::DebugDraw& debugDraw) :
    m_input(input), m_debugUI(debugUI), m_scene(scene), m_debugDraw(debugDraw) {}

void RaycastSystem::Update(ezse::World& world, float) {
    if (m_debugUI.IsVisible() || !m_input.WasPressed(ezse::MouseButton::Left)) {
        return;
    }
    const float maxDistance = 20.0f; // meters
    const float duration = 5.0f;     // seconds
    const ezse::Vec3 rayColor{1.0f, 1.0f, 0.0f};
    const ezse::Vec3 hitColor{1.0f, 0.0f, 0.0f};
    const ezse::Vec3 normalColor{0.0f, 1.0f, 1.0f};

    for (const ezse::Entity entity : GetEntities()) {
        const ezse::Transform& transform = world.GetComponent<ezse::Transform>(entity);
        // A camera looks along its own -Z.
        const ezse::Ray ray{.origin = transform.position,
                            .direction = ezse::Rotate(transform.rotation, ezse::Vec3::Forward)};

        const std::optional<ezse::RaycastHit> hit = m_scene.Raycast(ray, maxDistance);
        if (!hit) {
            m_debugDraw.DrawLine(ray.origin,
                                 ray.origin + ray.direction * maxDistance,
                                 rayColor,
                                 duration);
            ezse::LogInfo("The ray hit nothing within {:.0f} m", maxDistance);
            continue;
        }
        m_debugDraw.DrawLine(ray.origin, hit->point, rayColor, duration);
        m_debugDraw.DrawSphere(hit->point, 0.05f, hitColor, duration);
        m_debugDraw.DrawLine(hit->point, hit->point + hit->normal * 0.5f, normalColor, duration);
        ezse::LogInfo("The ray hit entity {} at {:.2f} m", hit->entity.id, hit->distance);
    }
}

// A right click sweeps an upright capsule the size of a player (0.3 m radius, 1.8 m tall) from
// the camera along the view, to see where it would stop. Grey where it starts, a yellow line for
// the path of its center; on a hit red where it stops, with the point and the normal; on a miss
// yellow at the end of the way. Stays for a few seconds, like the ray. Does nothing while the
// debug UI is on.
class ShapeCastSystem : public ezse::System {
public:
    ShapeCastSystem(const ezse::InputState& input, const ezse::DebugUI& debugUI,
                    const ezse::PhysicsScene& scene, ezse::DebugDraw& debugDraw);

protected:
    void Update(ezse::World& world, float deltaTime) override;

private:
    const ezse::InputState& m_input;
    const ezse::DebugUI& m_debugUI;
    const ezse::PhysicsScene& m_scene;
    ezse::DebugDraw& m_debugDraw;
};

ShapeCastSystem::ShapeCastSystem(const ezse::InputState& input, const ezse::DebugUI& debugUI,
                                 const ezse::PhysicsScene& scene, ezse::DebugDraw& debugDraw) :
    m_input(input), m_debugUI(debugUI), m_scene(scene), m_debugDraw(debugDraw) {}

void ShapeCastSystem::Update(ezse::World& world, float) {
    if (m_debugUI.IsVisible() || !m_input.WasPressed(ezse::MouseButton::Right)) {
        return;
    }
    const float maxDistance = 20.0f; // meters
    const float duration = 5.0f;     // seconds
    const ezse::Vec3 startColor{0.6f, 0.6f, 0.6f};
    const ezse::Vec3 pathColor{1.0f, 1.0f, 0.0f};
    const ezse::Vec3 hitColor{1.0f, 0.0f, 0.0f};
    const ezse::Vec3 normalColor{0.0f, 1.0f, 1.0f};

    for (const ezse::Entity entity : GetEntities()) {
        const ezse::Transform& transform = world.GetComponent<ezse::Transform>(entity);
        // Upright whichever way the camera looks, as a character stands; a camera looks along
        // its own -Z.
        const ezse::Capsule body{
            .center = transform.position, .halfHeight = 0.6f, .radius = 0.3f};
        const ezse::Vec3 direction = ezse::Rotate(transform.rotation, ezse::Vec3::Forward);
        const auto drawBody = [this, &body, duration](const ezse::Vec3& center,
                                                      const ezse::Vec3& color) {
            m_debugDraw.DrawCapsule(center, body.halfHeight, body.radius, body.rotation, color,
                                    duration);
        };
        drawBody(body.center, startColor);

        const std::optional<ezse::RaycastHit> hit =
            m_scene.ShapeCast(body, direction, maxDistance);
        if (!hit) {
            const ezse::Vec3 end = body.center + direction * maxDistance;
            m_debugDraw.DrawLine(body.center, end, pathColor, duration);
            drawBody(end, pathColor);
            ezse::LogInfo("The capsule hit nothing within {:.0f} m", maxDistance);
            continue;
        }
        const ezse::Vec3 stop = body.center + direction * hit->distance;
        m_debugDraw.DrawLine(body.center, stop, pathColor, duration);
        drawBody(stop, hitColor);
        m_debugDraw.DrawSphere(hit->point, 0.05f, hitColor, duration);
        m_debugDraw.DrawLine(hit->point, hit->point + hit->normal * 0.5f, normalColor, duration);
        ezse::LogInfo("The capsule hit entity {} after {:.2f} m", hit->entity.id, hit->distance);
    }
}

// Draws the Transform (not for ambient light, which has no place or direction) and the Light of
// one entity in the debug UI, under a heading.
void DebugLight(const char* label, ezse::Entity entity, ezse::World& world) {
    ImGui::SeparatorText(label);
    ImGui::PushID(static_cast<int>(entity.id));
    ezse::Light& light = world.GetComponent<ezse::Light>(entity);
    if (light.type != ezse::LightType::Ambient) {
        ezse::EditTransform(world.GetComponent<ezse::Transform>(entity));
    }
    ezse::EditLight(light);
    ImGui::PopID();
}

// What changes per tick: the spinning monkey and the SpinSystem. Runs with and without a window.
// Returns the monkey, so the presentation can give it a mesh.
ezse::Entity CreateSimulation(ezse::World& world) {
    world.RegisterComponent<Spin>();

    // Suzanne from Blender, left of the cubes: half size. Interpolated, so she turns smoothly
    // between the ticks; headless nobody reads it, but the simulation stays the same.
    const ezse::Entity monkey = world.CreateEntity();
    world.AddComponent(monkey, ezse::Transform{
        .position = {-1.75f, -2.0f, 0.0f},
        .scale = {0.5f, 0.5f, 0.5f}});
    world.AddComponent(monkey, Spin{.speed = {0.0f, 2.5f, 0.0f}});
    // A box just around the mesh, in its own size: the scale of the Transform halves it as well.
    world.AddComponent(monkey, ezse::Collider{ezse::Box{.center = {0.0f, -0.016f, 0.022f},
                                                        .halfExtents = {1.33f, 0.96f, 0.81f}}});
    ezse::EnableInterpolation(world, monkey);

    // Turns the monkey at a constant speed, per tick.
    world.AddSystem<SpinSystem>(ezse::SimulationGroup::Update,
                                ezse::MakeSignature<ezse::Transform, Spin>());
    return monkey;
}

// What is only there to be seen: resources, meshes, the cubes and the room, lights, the camera,
// the debug panels and the systems for keyboard and mouse. Only with a window.
void CreatePresentation(ezse::Engine& engine, ezse::Entity monkey) {
    ezse::GPUResourceManager& resources = engine.GetGPUResources();
    ezse::World& world = engine.GetWorld();
    world.RegisterComponent<CameraController>();

    const ezse::ShaderHandle shader = resources.LoadShader(
        "engine/shaders/lit.vert",
        "engine/shaders/lit.frag");

    // A missing texture or mesh gives a fallback (magenta) instead of stopping.
    const ezse::TextureHandle checkerTexture =
        resources.LoadTexture("sandbox/textures/checker.png");
    const ezse::MeshHandle cubeMesh = resources.LoadMesh("engine/models/cube.obj");
    const ezse::MeshHandle monkeyMesh = resources.LoadMesh("sandbox/models/monkey.obj");
    const ezse::MeshHandle roomMesh = resources.LoadMesh("sandbox/models/room.obj");

    // Checks the counter of the resource manager: loading the same path again gives the same
    // handle without loading it again, and one Unload does not destroy it yet (2 -> 1).
    const ezse::MeshHandle cubeMeshAgain = resources.LoadMesh("engine/models/cube.obj");
    ezse::LogInfo("Cube loaded twice: id {} and id {}", cubeMesh.id, cubeMeshAgain.id);
    resources.UnloadMesh(cubeMeshAgain);

    // The textured cube in the middle.
    const ezse::Entity cube = world.CreateEntity();
    world.AddComponent(cube, ezse::Transform{.position = {0.0f, -2.0f, 0.0f}});
    world.AddComponent(cube, ezse::MeshRenderer{cubeMesh,
                                                {.shader = shader, .texture = checkerTexture}});
    // The size of the mesh of 1 meter.
    const ezse::Collider cubeCollider{ezse::Box{.halfExtents = {0.5f, 0.5f, 0.5f}}};
    world.AddComponent(cube, cubeCollider);

    // The monkey from the simulation gets its mesh, with the checkerboard to show her uvs.
    world.AddComponent(monkey, ezse::MeshRenderer{monkeyMesh,
                                                  {.shader = shader, .texture = checkerTexture}});

    // All colors in this file are linear: they go to the shader unchanged, and the window converts
    // the result to sRGB. An sRGB color c becomes roughly c^2.2 (0.5 becomes 0.214).
    // A second cube with the same mesh: no texture (white), an orange tint and a different shine.
    const ezse::Entity orangeCube = world.CreateEntity();
    world.AddComponent(orangeCube, ezse::Transform{.position = {1.5f, -2.0f, 0.0f}});
    world.AddComponent(orangeCube, ezse::MeshRenderer{cubeMesh, {
        .shader = shader,
        .tint = {1.0f, 0.214f, 0.010f},
        .shininess = 16.0f,
        .specularStrength = 1.0f}});
    world.AddComponent(orangeCube, cubeCollider);

    // A room around everything: a floor under the cubes and four walls, open at the top. Grey
    // checkerboard with little shine, so it does not look like the cubes.
    const ezse::Entity room = world.CreateEntity();
    world.AddComponent(room, ezse::Transform{});
    world.AddComponent(room, ezse::MeshRenderer{roomMesh, {
        .shader = shader,
        .texture = checkerTexture,
        .tint = {0.319f, 0.319f, 0.319f},
        .shininess = 8.0f,
        .specularStrength = 0.1f}});

    // What the floor of the room collides with, its top at y = -2.5. Its own entity without a
    // mesh: one box around the whole room would have the camera inside. It ends 5 cm before the
    // walls (at 6 meters), so they do not hide its lines.
    const ezse::Entity floor = world.CreateEntity();
    world.AddComponent(floor, ezse::Transform{.position = {0.0f, -2.55f, 0.0f}});
    world.AddComponent(floor, ezse::Collider{ezse::Box{.halfExtents = {5.95f, 0.05f, 5.95f}}});

    // A capsule the size of a player standing on the floor, behind and to the right of the orange
    // cube: only a collider, so its green lines are all there is of it. Something to sweep a
    // capsule against, as two characters will.
    const ezse::Entity standing = world.CreateEntity();
    world.AddComponent(standing, ezse::Transform{.position = {3.0f, -1.6f, -1.5f}});
    world.AddComponent(standing,
                       ezse::Collider{ezse::Capsule{.halfHeight = 0.6f, .radius = 0.3f}});

    // A ray logs the id of what it hits; this tells which is which.
    ezse::LogInfo("Colliders: monkey {}, cube {}, orange cube {}, floor {}, capsule {}",
                  monkey.id, cube.id, orangeCube.id, floor.id, standing.id);

    // The sun: a white directional light, turned so it shines in the direction (-0.5, -1, -0.7),
    // like the light that Sandbox set by hand before.
    const float degrees = std::numbers::pi_v<float> / 180.0f;
    const ezse::Entity sun = world.CreateEntity();
    world.AddComponent(sun, ezse::Transform{
        .rotation = ezse::FromEuler(ezse::Vec3{-50.6f * degrees, 35.5f * degrees, 0.0f})});
    world.AddComponent(sun, ezse::Light{});
    // The light that reaches every surface from all sides.
    const ezse::Entity ambient = world.CreateEntity();
    world.AddComponent(ambient, ezse::Transform{});
    world.AddComponent(ambient, ezse::Light{
        .type = ezse::LightType::Ambient,
        .color = {0.019f, 0.019f, 0.019f}});
    // A warm lamp just in front of the middle cube (its front face is at z = 0.5).
    const ezse::Entity lamp = world.CreateEntity();
    world.AddComponent(lamp, ezse::Transform{.position = {0.0f, -2.0f, 1.25f}});
    world.AddComponent(lamp, ezse::Light{
        .type = ezse::LightType::Point,
        .color = {1.0f, 0.604f, 0.319f},
        .intensity = 2.0f,
        .range = 8.0f});
    // A cool lamp behind and to the left of Suzanne, so both lamps can be told apart.
    const ezse::Entity blueLamp = world.CreateEntity();
    world.AddComponent(blueLamp, ezse::Transform{.position = {-3.0f, -1.5f, -1.5f}});
    world.AddComponent(blueLamp, ezse::Light{
        .type = ezse::LightType::Point,
        .color = {0.319f, 0.448f, 1.0f},
        .intensity = 2.0f,
        .range = 6.0f});
    // A white spot light above the orange cube, turned to shine straight down.
    const ezse::Entity spot = world.CreateEntity();
    world.AddComponent(spot, ezse::Transform{
        .position = {1.5f, 1.0f, 0.0f},
        .rotation = ezse::FromEuler(ezse::Vec3{-90.0f * degrees, 0.0f, 0.0f})});
    world.AddComponent(spot, ezse::Light{
        .type = ezse::LightType::Spot,
        .intensity = 3.0f,
        .range = 6.0f,
        .innerAngle = 0.4f,
        .outerAngle = 0.45f});

    // Debug panel for all lights in the Sandbox.
    engine.GetDebugUI().AddPanel("Light", [sun, ambient, lamp, blueLamp, spot](ezse::World& world) {
        DebugLight("Sun", sun, world);
        DebugLight("Ambient", ambient, world);
        DebugLight("Lamp", lamp, world);
        DebugLight("Blue lamp", blueLamp, world);
        DebugLight("Spot", spot, world);
    });

    // The camera begins at (0, 0, 3) and looks down the negative Z axis.
    const ezse::Entity camera = world.CreateEntity();
    world.AddComponent(camera, ezse::Transform{.position = {0.0f, 0.0f, 3.0f}});
    world.AddComponent(camera, ezse::Camera{});
    world.AddComponent(camera, CameraController{});
    // A debug panel to place the camera by hand.
    engine.GetDebugUI().AddPanel("Camera", [camera](ezse::World& world) {
        ezse::Vec3& cameraPos = world.GetComponent<ezse::Transform>(camera).position;
        ezse::DragVec3("Position", cameraPos, 0.05f);
    });

    // Program controls (quit, debug UI, cursor) read the events of this frame, so they run once per
    // frame; in the simulation a key press would be missed in frames without a tick.
    world.AddSystem<GameControlSystem>(ezse::PresentationGroup::Update,
                                       ezse::MakeSignature<>(),
                                       engine.GetWindow(),
                                       engine);
    // The fly camera is a debug tool, not a player: per frame, so looking around stays smooth.
    world.AddSystem<CameraControlSystem>(ezse::PresentationGroup::Update,
                                         ezse::MakeSignature<ezse::Transform, CameraController>(),
                                         engine.GetWindow(), engine);
    // After the fly camera, so the ray follows the view of this frame.
    world.AddSystem<RaycastSystem>(ezse::PresentationGroup::Update,
                                   ezse::MakeSignature<ezse::Transform, CameraController>(),
                                   engine.GetFrameInput(),
                                   engine.GetDebugUI(),
                                   world.GetResource<ezse::PhysicsScene>(),
                                   engine.GetDebugDraw());
    // The same for a sweep, on the right mouse button.
    world.AddSystem<ShapeCastSystem>(ezse::PresentationGroup::Update,
                                     ezse::MakeSignature<ezse::Transform, CameraController>(),
                                     engine.GetFrameInput(),
                                     engine.GetDebugUI(),
                                     world.GetResource<ezse::PhysicsScene>(),
                                     engine.GetDebugDraw());
    // In PreUpdate, after the PhysicsSyncSystem that the Engine has already added there.
    world.AddSystem<ColliderDrawSystem>(ezse::SimulationGroup::PreUpdate,
                                        ezse::MakeSignature<ezse::Transform, ezse::Collider>(),
                                        engine.GetDebugDraw());
    // Shows the shapes of DebugDraw; the DebugDrawSystem of the Engine draws them.
    world.AddSystem<DebugShapesSystem>(ezse::PresentationGroup::Update,
                                       ezse::MakeSignature<>(),
                                       engine.GetDebugDraw(),
                                       orangeCube,
                                       lamp);
    // The camera, the lights and drawing are added by the Engine itself
    // (PresentationGroup::Render).

    // The mouse turns the camera; F1 frees the cursor again.
    engine.GetWindow().SetCursorCaptured(true);
}

} // namespace

int main(int argc, char* argv[]) {
    bool headless = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--headless") {
            headless = true;
        }
    }

    ezse::EngineDesc desc{};
    if (headless) {
        desc.window = std::nullopt;
    } else {
        desc.window = ezse::WindowDesc{.title = "EZSE Sandbox"};
    }
    desc.ticksPerSecond = c_ticksPerSecond;
    auto engine = ezse::Engine::Create(desc);
    if (!engine) {
        return 1;
    }

    // Our own assets, copied next to the exe by ezse_copy_assets (the Engine mounts "engine"
    // itself). Also when headless: the simulation may read data too.
    if (!engine->GetFileSystem().MountDirectory(
            ezse::GetExecutableDirectory() / "assets" / "sandbox", "sandbox")) {
        return 1;
    }

    const ezse::Entity monkey = CreateSimulation(engine->GetWorld());
    if (!headless) {
        CreatePresentation(*engine, monkey);
    } else {
        ezse::World& world = engine->GetWorld();
        world.AddSystem<TickLogSystem>(ezse::SimulationGroup::Update,
                                       ezse::MakeSignature<ezse::Transform, Spin>(),
                                       *engine,
                                       c_ticksPerSecond);
    }

    engine->Run();
    ezse::LogInfo("Sandbox closed");
    return 0;
}
