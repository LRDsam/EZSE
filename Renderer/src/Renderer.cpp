#include "EZSE/Renderer/Renderer.h"

#include "EZSE/Core/Assert.h"
#include "EZSE/Core/Log.h"

#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>

namespace ezse {

namespace {

constexpr GLuint c_cameraBindingPoint = 0;
constexpr GLuint c_lightBindingPoint = 1;
constexpr GLuint c_pointLightBindingPoint = 2;
constexpr GLuint c_spotLightBindingPoint = 3;
constexpr GLuint c_maxPointLights = 16;
constexpr GLuint c_maxSpotLights = 16;
constexpr GLuint c_textureUnit = 0;
constexpr GLuint c_shadowMapUnit = 1;
constexpr GLsizei c_shadowMapSize = 2048;
// Depth offset in the shadow pass against shadow acne: factor grows with the slope of a triangle
// as seen from the light, units is a fixed number of the smallest depth steps.
constexpr float c_shadowOffsetFactor = 2.0f;
constexpr float c_shadowOffsetUnits = 2.0f;
constexpr std::string_view c_shadowVertexSource = R"(
#version 460 core

layout(location = 0) in vec3 a_position;

uniform mat4 u_model;

layout(std140, binding = 1) uniform Light {
    vec3 u_lightDirection;      // offset 0, 12 bytes, then 4 bytes padding
    vec3 u_lightColor;          // offset 16, 12 bytes, then 4 bytes padding
    vec3 u_ambientColor;        // offset 32, 12 bytes, then 4 bytes padding
    mat4 u_lightViewProjection; // offset 48, 64 bytes
};

void main() {
    gl_Position = u_lightViewProjection * u_model * vec4(a_position, 1.0);
}
)";
constexpr std::string_view c_shadowFragmentSource = R"(
#version 460 core

void main() {}
)";
// The lines of DrawLines are already in world space: no model matrix, only the camera.
constexpr std::string_view c_lineVertexSource = R"(
#version 460 core

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_color;

layout(std140, binding = 0) uniform Camera { mat4 u_viewProjection; };

out vec3 color;

void main() {
    gl_Position = u_viewProjection * vec4(a_position, 1.0);
    color = a_color;
}
)";
constexpr std::string_view c_lineFragmentSource = R"(
#version 460 core

in vec3 color;

out vec4 fragColor;

void main() {
    fragColor = vec4(color, 1.0);
}
)";

const char* GetString(GLenum name) {
    return reinterpret_cast<const char*>(glGetString(name));
}

void GLAD_API_PTR OnDebugMessage(GLenum, GLenum, GLuint, GLenum severity, GLsizei,
                                 const GLchar* message, const void*) {
    switch (severity) {
        case GL_DEBUG_SEVERITY_HIGH:   LogError("OpenGL: {}", message); break;
        case GL_DEBUG_SEVERITY_MEDIUM: LogWarn("OpenGL: {}", message); break;
        case GL_DEBUG_SEVERITY_LOW:    LogInfo("OpenGL: {}", message); break;
        default:                       LogTrace("OpenGL: {}", message); break;
    }
}

GLuint CompileShader(GLenum type, std::string_view source) {
    const char* sourceText = source.data();
    const GLint sourceLength = static_cast<GLint>(source.size());

    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &sourceText, &sourceLength);
    glCompileShader(shader);

    GLint status = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE) {
        char error[512];
        glGetShaderInfoLog(shader, sizeof(error), nullptr, error);
        LogError("OpenGL: Error while compiling {}: {}", type, error);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// The Light block in the shaders, laid out as std140: a vec3 takes the room of a vec4 (16 bytes),
// so each vec3 is followed by one float of padding.
struct LightData {
    float direction[3];
    float padding0 = 0.0f;
    float color[3];
    float padding1 = 0.0f;
    float ambient[3];
    float padding2 = 0.0f;
    Mat4 lightViewProjection;
};
static_assert(sizeof(LightData) == 112);
static_assert(offsetof(LightData, lightViewProjection) == 48);

// One element of u_pointLights in the PointLights block, laid out as std140: range fills the hole
// after position, and color is followed by one float of padding (32 bytes in all).
struct PointLightData {
    float position[3];
    float range;
    float color[3];
    float padding0 = 0.0f;
};
static_assert(sizeof(PointLightData) == 32);

// The PointLights block: the array, then the number of lights in use (a GLSL int).
struct PointLightDataArray {
    PointLightData pointLights[c_maxPointLights];
    std::int32_t count = 0;
    float padding0[3] = {};
};
static_assert(offsetof(PointLightDataArray, count) == 512);

struct SpotLightData {
    float position[3];
    float range;
    float direction[3];
    float cosInner;
    float color[3];
    float cosOuter;
};
static_assert(sizeof(SpotLightData) == 48);

struct SpotLightDataArray {
    SpotLightData spotLights[c_maxSpotLights];
    std::int32_t count = 0;
    float padding0[3] = {};
};
static_assert(offsetof(SpotLightDataArray, count) == 768);

// The Camera block in the shaders, laid out as std140: the mat4 takes 64 bytes, and the vec3 after
// it takes the room of a vec4, so it is followed by one float of padding.
struct CameraData {
    Mat4 viewProjection;
    float position[3];
    float padding0 = 0.0f;
};
static_assert(sizeof(CameraData) == 80);

} // namespace

std::unique_ptr<Renderer> Renderer::Create(GLLoadFunction loadFunction) {
    EZSE_ASSERT(loadFunction != nullptr, "Renderer needs a function to load OpenGL with");

    const int version = gladLoadGL(loadFunction);
    if (version == 0) {
        LogError("Failed to load OpenGL functions");
        return nullptr;
    }

#if defined(EZSE_DEBUG)
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(OnDebugMessage, nullptr);
#endif

    LogInfo("Loaded OpenGL {}.{}", GLAD_VERSION_MAJOR(version), GLAD_VERSION_MINOR(version));
    LogInfo("Graphics card: {}", GetString(GL_RENDERER));
    LogInfo("Driver: {}", GetString(GL_VERSION));

    std::unique_ptr<Renderer> renderer(new Renderer());
    glCreateBuffers(1, &renderer->m_cameraBuffer);
    glNamedBufferStorage(renderer->m_cameraBuffer, sizeof(CameraData), nullptr,
                         GL_DYNAMIC_STORAGE_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, c_cameraBindingPoint, renderer->m_cameraBuffer);

    glCreateBuffers(1, &renderer->m_lightBuffer);
    glNamedBufferStorage(renderer->m_lightBuffer, sizeof(LightData), nullptr,
                         GL_DYNAMIC_STORAGE_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, c_lightBindingPoint, renderer->m_lightBuffer);

    // Starts with zero point lights, so a frame without SetPointLights reads a count of 0.
    constexpr PointLightDataArray noPointLights{};
    glCreateBuffers(1, &renderer->m_pointLightBuffer);
    glNamedBufferStorage(renderer->m_pointLightBuffer, sizeof(PointLightDataArray), &noPointLights,
                         GL_DYNAMIC_STORAGE_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, c_pointLightBindingPoint, renderer->m_pointLightBuffer);

    // Starts with zero spot lights, so a frame without SetSpotLights reads a count of 0.
    constexpr SpotLightDataArray noSpotLights{};
    glCreateBuffers(1, &renderer->m_spotLightBuffer);
    glNamedBufferStorage(renderer->m_spotLightBuffer, sizeof(SpotLightDataArray), &noSpotLights,
                         GL_DYNAMIC_STORAGE_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, c_spotLightBindingPoint, renderer->m_spotLightBuffer);

    constexpr std::uint8_t whitePixel[] = {255, 255, 255, 255};
    renderer->m_whiteTexture = renderer->CreateTexture(1, 1, whitePixel);

    // Create the shadow map texture
    glCreateTextures(GL_TEXTURE_2D, 1, &renderer->m_shadowMap);
    glTextureStorage2D(renderer->m_shadowMap, 1, GL_DEPTH_COMPONENT32F, c_shadowMapSize,
                       c_shadowMapSize);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_SWIZZLE_G, GL_RED);
    glTextureParameteri(renderer->m_shadowMap, GL_TEXTURE_SWIZZLE_B, GL_RED);

    constexpr float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTextureParameterfv(renderer->m_shadowMap, GL_TEXTURE_BORDER_COLOR, borderColor);

    // Framebuffer that the shadow pass of the sun draws into
    glCreateFramebuffers(1, &renderer->m_shadowFramebuffer);
    glNamedFramebufferTexture(renderer->m_shadowFramebuffer, GL_DEPTH_ATTACHMENT,
                              renderer->m_shadowMap, 0);
    glNamedFramebufferDrawBuffer(renderer->m_shadowFramebuffer, GL_NONE);
    glNamedFramebufferReadBuffer(renderer->m_shadowFramebuffer, GL_NONE);
    const GLenum frameBufferStatus =
        glCheckNamedFramebufferStatus(renderer->m_shadowFramebuffer, GL_FRAMEBUFFER);
    if (frameBufferStatus != GL_FRAMEBUFFER_COMPLETE) {
        LogError("Framebuffer for shadowmap not created successfully: {:#x}", frameBufferStatus);
        return nullptr;
    }

    // Sampler for reading the shadow map in lit: the GPU compares the given depth with the stored
    // depth of the 4 nearest texels and averages the results (0 is shadow, 1 is light).
    glCreateSamplers(1, &renderer->m_shadowSampler);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    // A sampler replaces all settings of the texture, so it needs its own border.
    glSamplerParameterfv(renderer->m_shadowSampler, GL_TEXTURE_BORDER_COLOR, borderColor);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_COMPARE_MODE,
                        GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(renderer->m_shadowSampler, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    // The shader of the shadow pass: only positions, writes depth
    renderer->m_shadowMapShader =
        renderer->CreateShader(c_shadowVertexSource, c_shadowFragmentSource);
    if (renderer->m_shadowMapShader.id == 0) {
        LogError("Failed to create the shadow map shader");
        return nullptr;
    }

    // The lines of DrawLines: one buffer, refilled every frame. Made with glNamedBufferData and not
    // glNamedBufferStorage, whose size is fixed: the number of lines changes every frame.
    glCreateBuffers(1, &renderer->m_lineVertexBuffer);
    glNamedBufferData(renderer->m_lineVertexBuffer, 0, nullptr, GL_STREAM_DRAW);

    // How the shader reads a LineVertex: position on location 0, color on location 1. No index
    // buffer: every two vertices are one line, nothing is shared.
    glCreateVertexArrays(1, &renderer->m_lineVertexArray);
    glVertexArrayVertexBuffer(renderer->m_lineVertexArray, 0, renderer->m_lineVertexBuffer, 0,
                              sizeof(LineVertex));
    glVertexArrayAttribFormat(renderer->m_lineVertexArray, 0, 3, GL_FLOAT, GL_FALSE,
                              offsetof(LineVertex, position));
    glVertexArrayAttribFormat(renderer->m_lineVertexArray, 1, 3, GL_FLOAT, GL_FALSE,
                              offsetof(LineVertex, color));
    glEnableVertexArrayAttrib(renderer->m_lineVertexArray, 0);
    glEnableVertexArrayAttrib(renderer->m_lineVertexArray, 1);
    glVertexArrayAttribBinding(renderer->m_lineVertexArray, 0, 0);
    glVertexArrayAttribBinding(renderer->m_lineVertexArray, 1, 0);

    // The shader of DrawLines.
    renderer->m_lineShader = renderer->CreateShader(c_lineVertexSource, c_lineFragmentSource);
    if (renderer->m_lineShader.id == 0) {
        LogError("Failed to create the line shader");
        return nullptr;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    // Shaders write linear colors; the GPU converts them to sRGB when writing to the window.
    glEnable(GL_FRAMEBUFFER_SRGB);
    int encoding = 0;
    glGetNamedFramebufferAttachmentParameteriv(0, GL_BACK_LEFT,
                                               GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
    if (encoding != GL_SRGB) {
        LogWarn("The window has no sRGB framebuffer; colors are not converted to sRGB");
    }

    return renderer;
}

void Renderer::SetViewport(int width, int height) {
    if (width > 0 && height > 0) {
        m_viewportWidth = width;
        m_viewportHeight = height;
        glViewport(0, 0, width, height);
    }
}

MeshHandle Renderer::CreateMesh(std::span<const Vertex> vertices,
                                std::span<const std::uint32_t> indices) {
    EZSE_ASSERT(!vertices.empty(), "CreateMesh needs at least one vertex");
    EZSE_ASSERT(!indices.empty(), "CreateMesh needs at least one index");
    EZSE_ASSERT(indices.size() % 3 == 0, "CreateMesh needs indices to be a multiple of 3");
    for (const std::uint32_t index : indices) {
        EZSE_ASSERT(index < vertices.size(),
                    "CreateMesh got an index that points past the last vertex");
    }

    GPUMesh gpuMesh;
    glCreateBuffers(1, &gpuMesh.vertexBufferObj);
    glNamedBufferStorage(gpuMesh.vertexBufferObj, vertices.size_bytes(), vertices.data(), 0);
    LogInfo("OpenGL: Vertex buffer {} created", gpuMesh.vertexBufferObj);

    glCreateVertexArrays(1, &gpuMesh.vertexArrayObj);
    glVertexArrayVertexBuffer(gpuMesh.vertexArrayObj, 0, gpuMesh.vertexBufferObj, 0,
                              sizeof(Vertex));
    glVertexArrayAttribFormat(gpuMesh.vertexArrayObj, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribFormat(gpuMesh.vertexArrayObj, 1, 3, GL_FLOAT, GL_FALSE,
                              offsetof(Vertex, normal));
    glVertexArrayAttribFormat(gpuMesh.vertexArrayObj, 2, 2, GL_FLOAT, GL_FALSE,
                              offsetof(Vertex, uv));
    glEnableVertexArrayAttrib(gpuMesh.vertexArrayObj, 0);
    glEnableVertexArrayAttrib(gpuMesh.vertexArrayObj, 1);
    glEnableVertexArrayAttrib(gpuMesh.vertexArrayObj, 2);
    glVertexArrayAttribBinding(gpuMesh.vertexArrayObj, 0, 0);
    glVertexArrayAttribBinding(gpuMesh.vertexArrayObj, 1, 0);
    glVertexArrayAttribBinding(gpuMesh.vertexArrayObj, 2, 0);
    LogInfo("OpenGL: Vertex Array {} created", gpuMesh.vertexArrayObj);

    glCreateBuffers(1, &gpuMesh.indexBufferObj);
    glNamedBufferStorage(gpuMesh.indexBufferObj, indices.size_bytes(), indices.data(), 0);
    glVertexArrayElementBuffer(gpuMesh.vertexArrayObj, gpuMesh.indexBufferObj);
    LogInfo("OpenGL: Index buffer {} created", gpuMesh.indexBufferObj);

    gpuMesh.indexCount = static_cast<unsigned int>(indices.size());
    m_gpuMeshes.push_back(gpuMesh);
    return MeshHandle{static_cast<std::uint32_t>(m_gpuMeshes.size())};
}

void Renderer::DestroyMesh(MeshHandle mesh) {
    GPUMesh& gpuMesh = GetGPUMesh(mesh);

    glDeleteBuffers(1, &gpuMesh.vertexBufferObj);
    glDeleteBuffers(1, &gpuMesh.indexBufferObj);
    glDeleteVertexArrays(1, &gpuMesh.vertexArrayObj);

    gpuMesh = GPUMesh{};
}

void Renderer::DrawMesh(MeshHandle mesh, const Material& material, const Mat4& model) {
    const GPUMesh& gpuMesh = GetGPUMesh(mesh);
    const GPUShader& gpuShader = GetGPUShader(material.shader);

    glUseProgram(gpuShader.shaderProgram);
    glBindVertexArray(gpuMesh.vertexArrayObj);
    // Id 0 draws with the white texture, so a shader always has a texture to read.
    const TextureHandle drawTexture = material.texture.id == 0 ? m_whiteTexture : material.texture;
    glBindTextureUnit(c_textureUnit, GetGPUTexture(drawTexture).textureObj);
    glBindTextureUnit(c_shadowMapUnit, m_shadowMap);
    glBindSampler(c_shadowMapUnit, m_shadowSampler);
    glProgramUniformMatrix4fv(gpuShader.shaderProgram, gpuShader.modelLocation, 1, GL_FALSE,
                              &model.m[0][0]);
    glProgramUniform3f(gpuShader.shaderProgram, gpuShader.tintLocation, material.tint.x,
                       material.tint.y, material.tint.z);
    glProgramUniform1f(gpuShader.shaderProgram, gpuShader.shininessLocation, material.shininess);
    glProgramUniform1f(gpuShader.shaderProgram, gpuShader.specularStrengthLocation,
                       material.specularStrength);
    glDrawElements(GL_TRIANGLES, gpuMesh.indexCount, GL_UNSIGNED_INT, nullptr);
}

TextureHandle Renderer::CreateTexture(int width, int height, std::span<const std::uint8_t> pixels) {
    EZSE_ASSERT(width > 0 && height > 0, "CreateTexture needs a width and height larger than 0");
    EZSE_ASSERT(pixels.size() ==
                    static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4,
                "CreateTexture needs exactly width * height * 4 bytes (RGBA)");

    // One level for every halving of the largest side, down to 1 pixel: 256 gives 9 levels.
    const int levels =
        static_cast<int>(std::bit_width(static_cast<unsigned int>(std::max(width, height))));

    GPUTexture gpuTexture;
    glCreateTextures(GL_TEXTURE_2D, 1, &gpuTexture.textureObj);
    // sRGB storage: the GPU converts the colors to linear when sampling, before filtering.
    // The upload format (GL_RGBA, GL_UNSIGNED_BYTE) only describes the bytes we pass in.
    glTextureStorage2D(gpuTexture.textureObj, levels, GL_SRGB8_ALPHA8, width, height);
    glTextureSubImage2D(gpuTexture.textureObj, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                        pixels.data());
    glGenerateTextureMipmap(gpuTexture.textureObj);

    glTextureParameteri(gpuTexture.textureObj, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(gpuTexture.textureObj, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(gpuTexture.textureObj, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(gpuTexture.textureObj, GL_TEXTURE_WRAP_T, GL_REPEAT);
    LogInfo("OpenGL: Texture {} created ({}x{}, {} levels)", gpuTexture.textureObj, width, height,
            levels);

    m_gpuTextures.push_back(gpuTexture);
    return TextureHandle{static_cast<std::uint32_t>(m_gpuTextures.size())};
}

void Renderer::DestroyTexture(TextureHandle texture) {
    GPUTexture& gpuTexture = GetGPUTexture(texture);
    glDeleteTextures(1, &gpuTexture.textureObj);
    gpuTexture = GPUTexture{};
}

ShaderHandle Renderer::CreateShader(std::string_view vertexSource,
                                    std::string_view fragmentSource) {
    const GLuint vertShader = CompileShader(GL_VERTEX_SHADER, vertexSource);
    if (vertShader == 0) {
        return {};
    }
    const GLuint fragShader = CompileShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (fragShader == 0) {
        glDeleteShader(vertShader);
        return {};
    }
    GPUShader gpuShader;
    gpuShader.shaderProgram = glCreateProgram();
    glAttachShader(gpuShader.shaderProgram, vertShader);
    glAttachShader(gpuShader.shaderProgram, fragShader);
    glLinkProgram(gpuShader.shaderProgram);
    glDeleteShader(vertShader);
    glDeleteShader(fragShader);
    GLint status = 0;
    glGetProgramiv(gpuShader.shaderProgram, GL_LINK_STATUS, &status);
    if (status != GL_TRUE) {
        char error[512];
        glGetProgramInfoLog(gpuShader.shaderProgram, sizeof(error), nullptr, error);
        LogError("OpenGL: Error while linking shader program: {}", error);
        glDeleteProgram(gpuShader.shaderProgram);
        return {};
    }

    gpuShader.modelLocation = glGetUniformLocation(gpuShader.shaderProgram, "u_model");
    if (gpuShader.modelLocation < 0) {
        LogWarn("Uniform u_model not found in shader!");
    }
    gpuShader.tintLocation = glGetUniformLocation(gpuShader.shaderProgram, "u_tint");
    gpuShader.shininessLocation = glGetUniformLocation(gpuShader.shaderProgram, "u_shininess");
    gpuShader.specularStrengthLocation =
        glGetUniformLocation(gpuShader.shaderProgram, "u_specularStrength");

    m_gpuShaders.push_back(gpuShader);
    return ShaderHandle{static_cast<std::uint32_t>(m_gpuShaders.size())};
}

void Renderer::DestroyShader(ShaderHandle shader) {
    GPUShader& gpuShader = GetGPUShader(shader);
    glDeleteProgram(gpuShader.shaderProgram);
    gpuShader = GPUShader{};
}

void Renderer::SetCamera(const Mat4& view, const Mat4& projection, const Vec3& position) {
    const CameraData cameraData = {.viewProjection = projection * view,
                                   .position{position.x, position.y, position.z}};
    glNamedBufferSubData(m_cameraBuffer, 0, sizeof(CameraData), &cameraData);
}

void Renderer::SetDirectionalLight(const Vec3& direction, const Vec3& color) {
    const Vec3 lightDirection = Normalize(direction);
    const LightData lightData = {.direction{lightDirection.x, lightDirection.y, lightDirection.z},
                                 .color{color.x, color.y, color.z}};
    glNamedBufferSubData(m_lightBuffer, 0, offsetof(LightData, ambient), &lightData);
}

void Renderer::SetDirectionalShadow(const Mat4& lightViewProjection) {
    glNamedBufferSubData(m_lightBuffer, offsetof(LightData, lightViewProjection), sizeof(Mat4),
                         &lightViewProjection);
}

void Renderer::SetAmbientLight(const Vec3& color) {
    const float ambient[3] = {color.x, color.y, color.z};
    glNamedBufferSubData(m_lightBuffer, offsetof(LightData, ambient), sizeof(ambient), ambient);
}

void Renderer::SetPointLights(std::span<const PointLight> lights) {
    if (lights.size() > c_maxPointLights && !m_pointLightWarningLogged) {
        LogWarn("{} point lights given, only the first {} are drawn", lights.size(),
                c_maxPointLights);
        m_pointLightWarningLogged = true;
    }
    PointLightDataArray data{};
    for (const PointLight& light : lights) {
        if (data.count >= static_cast<std::int32_t>(c_maxPointLights)) {
            break;
        }
        data.pointLights[data.count] =
            PointLightData{.position{light.position.x, light.position.y, light.position.z},
                           .range = light.range,
                           .color{light.color.x, light.color.y, light.color.z}};
        ++data.count;
    }
    glNamedBufferSubData(m_pointLightBuffer, 0, sizeof(PointLightDataArray), &data);
}

void Renderer::SetSpotLights(std::span<const SpotLight> lights) {
    if (lights.size() > c_maxSpotLights && !m_spotLightWarningLogged) {
        LogWarn("{} spot lights given, only the first {} are drawn", lights.size(),
                c_maxSpotLights);
        m_spotLightWarningLogged = true;
    }
    SpotLightDataArray data{};
    for (const SpotLight& light : lights) {
        EZSE_ASSERT(light.innerAngle < light.outerAngle,
                    "innerAngle must be smaller than outerAngle");
        if (data.count >= static_cast<std::int32_t>(c_maxSpotLights)) {
            break;
        }
        const Vec3 normalDirection = Normalize(light.direction);
        data.spotLights[data.count] =
            SpotLightData{.position{light.position.x, light.position.y, light.position.z},
                          .range = light.range,
                          .direction{normalDirection.x, normalDirection.y, normalDirection.z},
                          .cosInner = std::cos(light.innerAngle),
                          .color{light.color.x, light.color.y, light.color.z},
                          .cosOuter = std::cos(light.outerAngle)};
        ++data.count;
    }
    glNamedBufferSubData(m_spotLightBuffer, 0, sizeof(SpotLightDataArray), &data);
}

Renderer::GPUMesh& Renderer::GetGPUMesh(MeshHandle mesh) {
    EZSE_ASSERT(mesh.id > 0 && mesh.id <= m_gpuMeshes.size(), "Mesh handle is out of range");

    GPUMesh& gpuMesh = m_gpuMeshes[mesh.id - 1];
    EZSE_ASSERT(gpuMesh.vertexArrayObj != 0, "Mesh handle refers to a destroyed mesh");
    return gpuMesh;
}

Renderer::GPUShader& Renderer::GetGPUShader(ShaderHandle shader) {
    EZSE_ASSERT(shader.id > 0 && shader.id <= m_gpuShaders.size(), "Shader handle is out of range");

    GPUShader& gpuShader = m_gpuShaders[shader.id - 1];
    EZSE_ASSERT(gpuShader.shaderProgram != 0, "Shader handle refers to a destroyed shader");
    return gpuShader;
}

Renderer::GPUTexture& Renderer::GetGPUTexture(TextureHandle texture) {
    EZSE_ASSERT(texture.id > 0 && texture.id <= m_gpuTextures.size(),
                "Texture handle is out of range");
    GPUTexture& gpuTexture = m_gpuTextures[texture.id - 1];
    EZSE_ASSERT(gpuTexture.textureObj != 0, "Texture handle refers to a destroyed texture");
    return gpuTexture;
}

void Renderer::Clear(float red, float green, float blue) {
    glClearColor(red, green, blue, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::BeginShadowPass() {
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFramebuffer);
    glViewport(0, 0, c_shadowMapSize, c_shadowMapSize);

    constexpr float depth = 1.0f;
    glClearNamedFramebufferfv(m_shadowFramebuffer, GL_DEPTH, 0, &depth);

    glUseProgram(GetGPUShader(m_shadowMapShader).shaderProgram);
    // Both sides of every triangle cast a shadow, so open meshes like the walls of the room do too.
    glDisable(GL_CULL_FACE);
    // Push the stored depth slightly away from the light, so a surface does not shadow itself.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(c_shadowOffsetFactor, c_shadowOffsetUnits);
}

void Renderer::DrawShadowCaster(MeshHandle mesh, const Mat4& model) {
    const GPUMesh& gpuMesh = GetGPUMesh(mesh);
    const GPUShader& gpuShader = GetGPUShader(m_shadowMapShader);

    glBindVertexArray(gpuMesh.vertexArrayObj);

    glProgramUniformMatrix4fv(gpuShader.shaderProgram, gpuShader.modelLocation, 1, GL_FALSE,
                              &model.m[0][0]);
    glDrawElements(GL_TRIANGLES, gpuMesh.indexCount, GL_UNSIGNED_INT, nullptr);
}

void Renderer::EndShadowPass() {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    SetViewport(m_viewportWidth, m_viewportHeight);
    // Back to the settings of the normal pass.
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_CULL_FACE);
}

void Renderer::DrawLines(std::span<const LineVertex> vertices) {
    if (vertices.empty()) {
        return;
    }
    EZSE_ASSERT(vertices.size() % 2 == 0, "DrawLines needs two vertices per line");

    // A new size each frame; the driver may give fresh memory while the GPU still draws the old.
    glNamedBufferData(m_lineVertexBuffer, static_cast<GLsizeiptr>(vertices.size_bytes()),
                      vertices.data(), GL_STREAM_DRAW);
    // The camera is in the uniform buffer of SetCamera and the depth test is on since Create.
    glUseProgram(GetGPUShader(m_lineShader).shaderProgram);
    glBindVertexArray(m_lineVertexArray);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(vertices.size()));
}

void Renderer::InitDebugUI() {
    ImGui_ImplOpenGL3_Init("#version 460");
}

void Renderer::BeginDebugUIFrame() {
    ImGui_ImplOpenGL3_NewFrame();
}

void Renderer::DrawDebugUI() {
    // The backend saves the OpenGL state (depth test, culling, blending) and restores it after,
    // but not the sRGB conversion. ImGui colors are already sRGB, so converting them again
    // would wash out the UI.
    glDisable(GL_FRAMEBUFFER_SRGB);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glEnable(GL_FRAMEBUFFER_SRGB);
}

void Renderer::DrawShadowMapDebugUI() {
    ImGui::Image(static_cast<ImTextureID>(m_shadowMap), ImVec2(256.0f, 256.0f), ImVec2(0, 1),
                 ImVec2(1, 0));
}

void Renderer::ShutdownDebugUI() {
    ImGui_ImplOpenGL3_Shutdown();
}

Renderer::~Renderer() {
    for (auto& gpuMesh : m_gpuMeshes) {
        glDeleteBuffers(1, &gpuMesh.vertexBufferObj);
        glDeleteBuffers(1, &gpuMesh.indexBufferObj);
        glDeleteVertexArrays(1, &gpuMesh.vertexArrayObj);
    }

    for (auto& gpuShader : m_gpuShaders) {
        glDeleteProgram(gpuShader.shaderProgram);
    }

    for (auto& gpuTexture : m_gpuTextures) {
        glDeleteTextures(1, &gpuTexture.textureObj);
    }

    glDeleteBuffers(1, &m_cameraBuffer);
    glDeleteBuffers(1, &m_lightBuffer);
    glDeleteBuffers(1, &m_pointLightBuffer);
    glDeleteBuffers(1, &m_spotLightBuffer);
    glDeleteFramebuffers(1, &m_shadowFramebuffer);
    glDeleteTextures(1, &m_shadowMap);
    glDeleteSamplers(1, &m_shadowSampler);
    glDeleteBuffers(1, &m_lineVertexBuffer);
    glDeleteVertexArrays(1, &m_lineVertexArray);
}

} // namespace ezse
