#include "EZSE/Engine/Engine.h"

#include "EZSE/Engine/Components/Camera.h"
#include "EZSE/Engine/Components/CharacterController.h"
#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Light.h"
#include "EZSE/Engine/Components/MeshRenderer.h"
#include "EZSE/Engine/Components/PreviousTransform.h"
#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Components/Velocity.h"
#include "EZSE/Engine/Components/WorldMatrix.h"
#include "EZSE/Engine/Systems/CameraSystem.h"
#include "EZSE/Engine/Systems/ColliderDrawSystem.h"
#include "EZSE/Engine/Systems/DebugDrawSystem.h"
#include "EZSE/Engine/Systems/LightSystem.h"
#include "EZSE/Engine/Systems/PhysicsSyncSystem.h"
#include "EZSE/Engine/Systems/RenderSystem.h"
#include "EZSE/Engine/Systems/TransformHistorySystem.h"
#include "EZSE/Engine/Systems/WorldMatrixSystem.h"

#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/Platform/FileSystem.h"
#include "EZSE/Platform/Time.h"
#include "EZSE/Platform/WindowEvent.h"

#include "EZSE/Core/Log.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <variant>

namespace ezse {

namespace {

// Longer frames (a dragged window, a breakpoint) are cut off, so the loop never has to catch up
// on hundreds of ticks at once. The simulation then runs behind real time for a moment.
// The same type as the frame time, so std::min can compare them.
constexpr std::chrono::steady_clock::duration c_maxFrameTime = std::chrono::milliseconds{250};

// Whether an event goes to the input of the game. Presses and scrolling that the debug UI wants
// (the mouse over a panel, typing in a text field) stay with the debug UI; releases always go
// through, so nothing stays held in the game.
bool IsForGame(const WindowEvent& event, const ImGuiIO& io) {
    if (std::holds_alternative<MouseButtonPressed>(event) ||
        std::holds_alternative<MouseScrolled>(event)) {
        return !io.WantCaptureMouse;
    }
    if (std::holds_alternative<KeyPressed>(event)) {
        return !io.WantCaptureKeyboard;
    }
    return true;
}

// What the headless loop measures; logged and cleared once per second.
struct TickStats {
    int ticks = 0;
    // The longest Step: the room the simulation has left within one tick.
    std::chrono::steady_clock::duration slowestTick{0};
    // How much later than asked SleepUntil returned: how precise sleeping is.
    std::chrono::steady_clock::duration latestWake{0};
    // Ticks that took longer than a tick may take.
    int overBudget = 0;
};

void LogTickStats(const TickStats& stats) {
    using Milliseconds = std::chrono::duration<float, std::milli>;
    LogInfo("Ticks {} | slowest tick {:.2f} ms | latest wake {:.2f} ms | over budget {}",
            stats.ticks,
            Milliseconds(stats.slowestTick).count(),
            Milliseconds(stats.latestWake).count(),
            stats.overBudget);
}

} // namespace

std::unique_ptr<Engine> Engine::Create(const EngineDesc& desc) {
    // Checked first, before a window opens; also in Release, where an assert is gone and the
    // tick duration below would divide by zero.
    if (desc.ticksPerSecond <= 0) {
        LogError("Ticks per second must be higher than 0, got {}", desc.ticksPerSecond);
        return nullptr;
    }
    // Not <= 0: every comparison with NaN is false, so this refuses NaN as well.
    if (!(desc.physicsCellSize > 0.0f)) {
        LogError("The physics cell size must be higher than 0, got {}", desc.physicsCellSize);
        return nullptr;
    }

    // Headless, both stay empty.
    std::unique_ptr<Window> window;
    std::unique_ptr<Renderer> renderer;
    if (desc.window.has_value()) {
        window = Window::Create(*desc.window);
        if (!window) {
            LogError("Failed to create window");
            return nullptr;
        }

        renderer = Renderer::Create(window->GetGLLoadFunction());
        if (!renderer) {
            LogError("Failed to create renderer");
            return nullptr;
        }
    } else {
        LogInfo("Running headless");
    }

    std::unique_ptr<Engine> engine(new Engine(std::move(window), std::move(renderer), desc));

    // Here and not in the constructor, which cannot fail. Also headless: the tree is the same with
    // and without a window. ezse_copy_engine_assets in CMake puts the folder there.
    if (!engine->m_fileSystem.MountDirectory(GetExecutableDirectory() / "assets" / "engine",
                                             "engine")) {
        LogError("Failed to mount the engine assets");
        return nullptr;
    }
    return engine;
}

Engine::Engine(std::unique_ptr<Window> window, std::unique_ptr<Renderer> renderer,
               const EngineDesc& desc)
    : m_window(std::move(window)),
      m_renderer(std::move(renderer)),
      // m_window is declared before m_debugDraw, so it is already set here; the parameter window
      // is not: it was moved into m_window.
      m_debugDraw(m_window != nullptr),
      // Create has checked that ticksPerSecond is higher than 0.
      m_tickDuration(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                         std::chrono::seconds{1}) / desc.ticksPerSecond),
      // m_tickDuration is declared before m_simulationTime, so it is already set here.
      m_simulationTime{.tickSeconds = std::chrono::duration<float>(m_tickDuration).count()} {
    if (!IsHeadless()) {
        m_gpuResources.emplace(*m_renderer, m_fileSystem);
    }
    m_world.RegisterComponent<Transform>();
    m_world.RegisterComponent<MeshRenderer>();
    m_world.RegisterComponent<Camera>();
    m_world.RegisterComponent<Light>();
    m_world.RegisterComponent<PreviousTransform>();
    m_world.RegisterComponent<WorldMatrix>();
    m_world.RegisterComponent<Collider>();
    m_world.RegisterComponent<Velocity>();
    m_world.RegisterComponent<CharacterController>();
    // The engine adds its own systems; the group sets their place, not the order of adding.
    // PreUpdate keeps the previous Transform before the game changes it in this tick.
    m_world.AddSystem<TransformHistorySystem>(SimulationGroup::PreUpdate,
                                              MakeSignature<Transform, PreviousTransform>());
    // Also headless: the server needs the physics too. The World destroys its systems before its
    // resources, so the system can keep a reference to the scene.
    PhysicsScene& physicsScene = m_world.AddResource<PhysicsScene>(desc.physicsCellSize);
    m_world.AddSystem<PhysicsSyncSystem>(SimulationGroup::PreUpdate,
                                         MakeSignature<Transform, Collider>(),
                                         physicsScene);
    if (!IsHeadless()) {
        InitPresentation(desc);
    }
}

Engine::~Engine() {
    // The body runs before the members are destroyed, so the Renderer and the window still exist.
    // Headless, there is no debug UI to shut down.
    if (!IsHeadless()) {
        m_renderer->ShutdownDebugUI();
        m_window->ShutdownDebugUI();
        ImGui::DestroyContext();
    }
}

void Engine::Run() {
    if (IsHeadless()) {
        RunHeadless();
    } else {
        RunWithWindow();
    }
}

void Engine::Quit() {
    m_quitRequested = true;
}

void Engine::Step() {
    // The input since the previous tick goes to this tick; the next one starts with only what is
    // still held, so a press is seen once even when one frame runs two ticks.
    m_tickInput = m_pendingTickInput;
    m_pendingTickInput.ClearChanges();
    // Lines drawn during the tick stay until the next tick.
    m_debugDraw.BeginTick();
    m_world.Update(SystemPhase::Simulation, m_simulationTime.tickSeconds);
    m_debugDraw.EndTick();
    ++m_simulationTime.tick;
}

bool Engine::IsHeadless() const {
    // Create makes the window and the Renderer together, or neither.
    return m_window == nullptr;
}

const SimulationTime& Engine::GetSimulationTime() const {
    return m_simulationTime;
}

const InputState& Engine::GetFrameInput() const {
    return m_frameInput;
}

const InputState& Engine::GetTickInput() const {
    return m_tickInput;
}

World& Engine::GetWorld() {
    return m_world;
}

VirtualFileSystem& Engine::GetFileSystem() {
    return m_fileSystem;
}

Window& Engine::GetWindow() {
    EZSE_ASSERT(!IsHeadless(), "There is no window when running headless");
    return *m_window;
}

Renderer& Engine::GetRenderer() {
    EZSE_ASSERT(!IsHeadless(), "There is no Renderer when running headless");
    return *m_renderer;
}

GPUResourceManager& Engine::GetGPUResources() {
    EZSE_ASSERT(!IsHeadless(), "There are no resources when running headless");
    return *m_gpuResources;
}

DebugUI& Engine::GetDebugUI() {
    EZSE_ASSERT(!IsHeadless(), "There is no debug UI when running headless");
    return m_debugUI;
}

ColliderDrawSystem& Engine::GetColliderDraw() {
    EZSE_ASSERT(!IsHeadless(), "Colliders are not drawn when running headless");
    return *m_colliderDraw;
}

DebugDraw& Engine::GetDebugDraw() {
    return m_debugDraw;
}

void Engine::InitPresentation(const EngineDesc& desc) {
    // In the simulation, because it shows the state of a tick: after the PhysicsSyncSystem, which
    // the constructor has already added to this group.
    m_colliderDraw = &m_world.AddSystem<ColliderDrawSystem>(SimulationGroup::PreUpdate,
                                                            MakeSignature<Transform, Collider>(),
                                                            m_debugDraw);
    // PostUpdate computes the WorldMatrix after the game changed this frame, before drawing.
    m_world.AddSystem<WorldMatrixSystem>(PresentationGroup::PostUpdate,
                                         MakeSignature<Transform>(),
                                         m_simulationTime);
    // Render, in the order of adding: the camera and the lights first, because the RenderSystem
    // draws with what they hand to the Renderer in the same frame (the view, the lights and the
    // shadow matrix). The debug lines last, over the meshes, so the depth test can hide a line
    // behind a wall.
    m_world.AddSystem<CameraSystem>(PresentationGroup::Render,
                                    MakeSignature<WorldMatrix, Camera>(),
                                    *m_window,
                                    *m_renderer);
    m_world.AddSystem<LightSystem>(PresentationGroup::Render,
                                   MakeSignature<WorldMatrix, Light>(),
                                   *m_renderer,
                                   desc.shadowExtent);
    m_world.AddSystem<RenderSystem>(PresentationGroup::Render,
                                    MakeSignature<WorldMatrix, MeshRenderer>(),
                                    *m_renderer,
                                    desc.clearColor);
    m_world.AddSystem<DebugDrawSystem>(PresentationGroup::Render,
                                       MakeSignature<>(),
                                       *m_renderer,
                                       m_debugDraw);

    ImGui::CreateContext();
    // No imgui.ini with window positions in the working folder.
    ImGui::GetIO().IniFilename = nullptr;
    m_window->InitDebugUI();
    m_renderer->InitDebugUI();
    // The init-captures belong to the lambda and keep their values between frames; mutable lets
    // it change them.
    m_debugUI.AddPanel("Stats", [this,
                                 windowStart = std::chrono::steady_clock::now(),
                                 ticksAtStart = std::uint64_t{0},
                                 measured = 0.0f](World&) mutable {
        const float framerate = ImGui::GetIO().Framerate;
        ImGui::Text("%.2f ms (%.0f FPS)", 1000.0f / framerate, framerate);

        // Measured over windows of one second, so the number is readable and shows when the
        // simulation cannot keep up with real time.
        const auto now = std::chrono::steady_clock::now();
        const std::chrono::duration<float> elapsed = now - windowStart;
        if (elapsed.count() >= 1.0f) {
            measured = static_cast<float>(m_simulationTime.tick - ticksAtStart) / elapsed.count();
            windowStart = now;
            ticksAtStart = m_simulationTime.tick;
        }
        const auto targetTicksPerSecond = std::chrono::seconds{1} / m_tickDuration;
        ImGui::Text(
            "Tick %llu (%.1f ticks/s, target %lld)",
            static_cast<unsigned long long>(m_simulationTime.tick),
            measured,
            static_cast<long long>(targetTicksPerSecond));
    });
    m_debugUI.AddPanel("Shadow map", [&renderer = *m_renderer](World&) {
        renderer.DrawShadowMapDebugUI();
    });
}

void Engine::RunWithWindow() {
    auto framebufferSize = m_window->GetFramebufferSize();
    m_renderer->SetViewport(framebufferSize.width, framebufferSize.height);
    auto lastFrame = std::chrono::steady_clock::now();
    // Time not yet simulated; whole ticks are taken out, the rest stays for the next frame.
    std::chrono::steady_clock::duration accumulator{0};

    while (!m_quitRequested && !m_window->ShouldClose()) {
        m_window->PollEvents();
        m_frameInput.ClearChanges();
        m_window->BeginDebugUIFrame();
        m_renderer->BeginDebugUIFrame();
        // A captured cursor is hidden but still moves: without this, ImGui would follow it, take
        // the game's clicks when it is over a panel, and act on them unseen.
        ImGuiIO& io = ImGui::GetIO();
        if (m_window->IsCursorCaptured()) {
            io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        } else {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        }
        // After NewFrame: ImGui has seen this frame's input, so WantCaptureMouse is up to date.
        ImGui::NewFrame();
        for (const WindowEvent& event : m_window->GetEvents()) {
            if (const auto* resized = std::get_if<FramebufferResized>(&event)) {
                if (resized->width == 0 || resized->height == 0) {
                    continue;
                }
                m_renderer->SetViewport(resized->width, resized->height);
                continue;
            }
            if (IsForGame(event, io)) {
                m_frameInput.Apply(event);
                m_pendingTickInput.Apply(event);
            }
        }
        const MouseDelta frameMouseDelta = m_window->GetMouseDelta();
        m_frameInput.AddMouseDelta(frameMouseDelta);
        m_pendingTickInput.AddMouseDelta(frameMouseDelta);

        const auto now = std::chrono::steady_clock::now();
        const std::chrono::steady_clock::duration frameTime =
            std::min(now - lastFrame, c_maxFrameTime);
        lastFrame = now;

        // Systems may call ImGui:: functions during the update.
        // The simulation runs zero or more fixed ticks, depending on the time that has passed.
        accumulator += frameTime;
        while (accumulator >= m_tickDuration) {
            accumulator -= m_tickDuration;
            Step();
        }
        // What is left in the accumulator is always less than one tick, so alpha stays below 1.
        m_simulationTime.alpha = std::chrono::duration<float>(accumulator) /
                                 std::chrono::duration<float>(m_tickDuration);

        const float frameSeconds = std::chrono::duration<float>(frameTime).count();
        m_world.Update(SystemPhase::Presentation, frameSeconds);
        // After the DebugDrawSystem has drawn: the lines of this frame go, timed lines count down.
        m_debugDraw.EndFrame(frameSeconds);

        m_debugUI.Draw(m_world);
        ImGui::Render();
        m_renderer->DrawDebugUI();
        m_window->SwapBuffers();
    }
}

void Engine::RunHeadless() {
    using Clock = std::chrono::steady_clock;
    // The moment the next tick is due. It moves by exactly one tick each time, so rounding in
    // sleeping does not add up over time.
    Clock::time_point nextTick = Clock::now();
    TickStats stats;
    Clock::time_point statsStart = nextTick;

    while (!m_quitRequested) {
        const Clock::time_point tickStart = Clock::now();
        Step();
        const Clock::duration tickTime = Clock::now() - tickStart;
        ++stats.ticks;
        stats.slowestTick = std::max(stats.slowestTick, tickTime);
        if (tickTime > m_tickDuration) {
            ++stats.overBudget;
        }
        // A system may have called Quit during the tick: stop without waiting for the next one.
        if (m_quitRequested) {
            break;
        }

        nextTick += m_tickDuration;
        const Clock::time_point now = Clock::now();
        if (now - nextTick > c_maxFrameTime) {
            // Too far behind (a breakpoint, a stalled disk): give up catching up, as the loop
            // with a window does. The simulation then runs behind real time.
            LogWarn("Simulation fell {} ms behind, skipping ahead",
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - nextTick).count());
            nextTick = now;
        }
        // Only measured when there is something to wait for: a tick that is already due runs at
        // once (catching up), and its delay says nothing about how precise sleeping is.
        if (now < nextTick) {
            SleepUntil(nextTick);
            stats.latestWake = std::max(stats.latestWake, Clock::now() - nextTick);
        }

        if (Clock::now() - statsStart >= std::chrono::seconds{1}) {
            LogTickStats(stats);
            stats = TickStats{};
            statsStart = Clock::now();
        }
    }
}

} // namespace ezse
