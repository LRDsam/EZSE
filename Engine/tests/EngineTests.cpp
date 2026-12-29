#include "EZSE/Engine/Components/Camera.h"
#include "EZSE/Engine/Components/CharacterController.h"
#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Light.h"
#include "EZSE/Engine/Components/MeshRenderer.h"
#include "EZSE/Engine/Components/PreviousTransform.h"
#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Components/Velocity.h"
#include "EZSE/Engine/Components/WorldMatrix.h"
#include "EZSE/Engine/Debug/DebugDraw.h"
#include "EZSE/Engine/Engine.h"
#include "EZSE/Engine/InputState.h"
#include "EZSE/Engine/Level.h"
#include "EZSE/Engine/Resources/Gltf.h"
#include "EZSE/Engine/Resources/Image.h"
#include "EZSE/Engine/Resources/MeshData.h"
#include "EZSE/Engine/Resources/Obj.h"
#include "EZSE/Engine/Resources/ResourceCache.h"
#include "EZSE/Engine/SimulationTime.h"
#include "EZSE/Engine/Systems/CharacterMovementSystem.h"
#include "EZSE/Engine/Systems/ColliderDrawSystem.h"
#include "EZSE/Engine/Systems/PhysicsSyncSystem.h"
#include "EZSE/Engine/Systems/TransformHistorySystem.h"
#include "EZSE/Engine/Systems/WorldMatrixSystem.h"

#include "EZSE/Core/VirtualFileSystem.h"

#include "EZSE/ECS/Signature.h"
#include "EZSE/ECS/SystemPhase.h"
#include "EZSE/ECS/World.h"

#include "EZSE/Math/Mat4.h"
#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"
#include "EZSE/Math/Vec4.h"

#include "EZSE/Physics/PhysicsScene.h"
#include "EZSE/Physics/Ray.h"
#include "EZSE/Physics/Shapes.h"

#include "EZSE/Platform/Key.h"
#include "EZSE/Platform/MouseButton.h"
#include "EZSE/Platform/Window.h"
#include "EZSE/Platform/WindowEvent.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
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

bool NearlyEqual(const ezse::Mat4& a, const ezse::Mat4& b) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            if (std::abs(a.m[column][row] - b.m[column][row]) > 0.0001f) {
                return false;
            }
        }
    }
    return true;
}

bool NearlyEqual(float a, float b) {
    return std::abs(a - b) <= 0.0001f;
}

bool NearlyEqual(const ezse::Vec3& a, const ezse::Vec3& b) {
    return std::abs(a.x - b.x) <= 0.0001f && std::abs(a.y - b.y) <= 0.0001f &&
           std::abs(a.z - b.z) <= 0.0001f;
}

bool NearlyEqual(const ezse::Vec4& a, const ezse::Vec4& b) {
    return std::abs(a.x - b.x) <= 0.0001f && std::abs(a.y - b.y) <= 0.0001f &&
           std::abs(a.z - b.z) <= 0.0001f && std::abs(a.w - b.w) <= 0.0001f;
}

// Built by hand so the tests do not depend on the Math functions that ModelMatrix uses.
ezse::Mat4 MakeTranslation(float x, float y, float z) {
    ezse::Mat4 result;
    result.m[3][0] = x;
    result.m[3][1] = y;
    result.m[3][2] = z;
    return result;
}

const float quarterTurn = std::numbers::pi_v<float> / 2.0f;

void TestModelMatrix() {
    Check(NearlyEqual(ezse::ModelMatrix(ezse::Transform{}), ezse::Mat4{}),
          "ModelMatrix: a default Transform gives the identity matrix");

    ezse::Transform moved;
    moved.position = ezse::Vec3{1.0f, 2.0f, 3.0f};
    Check(NearlyEqual(ezse::ModelMatrix(moved), MakeTranslation(1.0f, 2.0f, 3.0f)),
          "ModelMatrix: only a position gives a translation");

    // A quarter turn around Y takes +X to -Z; the translation comes after the rotation.
    ezse::Transform turned;
    turned.position = ezse::Vec3{1.0f, 0.0f, 0.0f};
    turned.rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f});
    Check(NearlyEqual(ezse::ModelMatrix(turned) * ezse::Vec4{1.0f, 0.0f, 0.0f, 1.0f},
                      ezse::Vec4{1.0f, 0.0f, -1.0f, 1.0f}),
          "ModelMatrix: rotation first, then translation");

    // FromEuler applies X before Y: +X stays on the X axis, then Y turns it to -Z.
    // In the other order the point would end up on +Y.
    ezse::Transform tilted;
    tilted.rotation = ezse::FromEuler(ezse::Vec3{quarterTurn, quarterTurn, 0.0f});
    Check(NearlyEqual(ezse::ModelMatrix(tilted) * ezse::Vec4{1.0f, 0.0f, 0.0f, 1.0f},
                      ezse::Vec4{0.0f, 0.0f, -1.0f, 1.0f}),
          "ModelMatrix: the X rotation comes before the Y rotation");

    // Scaling comes first: (1, 0, 0) becomes (2, 0, 0) and then turns to (0, 0, -2).
    ezse::Transform stretched;
    stretched.rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f});
    stretched.scale = ezse::Vec3{2.0f, 1.0f, 1.0f};
    Check(NearlyEqual(ezse::ModelMatrix(stretched) * ezse::Vec4{1.0f, 0.0f, 0.0f, 1.0f},
                      ezse::Vec4{0.0f, 0.0f, -2.0f, 1.0f}),
          "ModelMatrix: scaling comes before the rotation");
}

void TestCameraView() {
    // The CameraSystem draws with the inverse of the WorldMatrix of the camera as its view.
    ezse::Transform camera;
    camera.position = ezse::Vec3{2.0f, 1.0f, 3.0f};
    camera.rotation = ezse::FromEuler(ezse::Vec3{0.3f, -0.7f, 0.2f});
    const ezse::Mat4 view = ezse::Inverse(ezse::ModelMatrix(camera));

    Check(NearlyEqual(view * ezse::ModelMatrix(camera), ezse::Mat4{}),
          "Camera view: the inverse undoes ModelMatrix of the same Transform");

    Check(
        NearlyEqual(view * ezse::Vec4{2.0f, 1.0f, 3.0f, 1.0f}, ezse::Vec4{0.0f, 0.0f, 0.0f, 1.0f}),
        "Camera view: the camera position ends up in the origin");

    // A camera at (0, 0, 3) turned a quarter to the left looks along -X.
    // A point two units in front of it must end up on the -Z axis of the view.
    ezse::Transform turnedLeft;
    turnedLeft.position = ezse::Vec3{0.0f, 0.0f, 3.0f};
    turnedLeft.rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f});
    const ezse::Mat4 turnedView = ezse::Inverse(ezse::ModelMatrix(turnedLeft));
    Check(NearlyEqual(turnedView * ezse::Vec4{-2.0f, 0.0f, 3.0f, 1.0f},
                      ezse::Vec4{0.0f, 0.0f, -2.0f, 1.0f}),
          "Camera view: a point in front of a turned camera lies on -Z");
}

void TestWorldMatrixPositionForward() {
    ezse::Transform transform;
    transform.position = ezse::Vec3{1.0f, -2.0f, 3.0f};
    const ezse::WorldMatrix moved{ezse::ModelMatrix(transform)};
    Check(NearlyEqual(ezse::Position(moved), ezse::Vec3{1.0f, -2.0f, 3.0f}),
          "WorldMatrix Position: the translation of the matrix");
    Check(NearlyEqual(ezse::Forward(moved), ezse::Vec3{0.0f, 0.0f, -1.0f}),
          "WorldMatrix Forward: an entity that is not turned looks along -Z, wherever it stands");

    // A quarter to the left around Y: -Z turns to -X.
    transform.rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f});
    const ezse::WorldMatrix turned{ezse::ModelMatrix(transform)};
    Check(NearlyEqual(ezse::Forward(turned), ezse::Vec3{-1.0f, 0.0f, 0.0f}),
          "WorldMatrix Forward: a quarter turn left around Y looks along -X");
    Check(NearlyEqual(ezse::Position(turned), ezse::Vec3{1.0f, -2.0f, 3.0f}),
          "WorldMatrix Position: a rotation does not move the position");

    transform.scale = ezse::Vec3{2.0f, 3.0f, 4.0f};
    const ezse::WorldMatrix scaled{ezse::ModelMatrix(transform)};
    Check(NearlyEqual(ezse::Forward(scaled), ezse::Vec3{-1.0f, 0.0f, 0.0f}),
          "WorldMatrix Forward: of length 1, also with a scale");
}

void TestComponentDefaults() {
    constexpr ezse::Camera camera;
    Check(std::abs(camera.fovY - std::numbers::pi_v<float> / 2.5f) < 0.0001f,
          "Camera: the default field of view is 72 degrees");
    Check(camera.nearPlane < camera.farPlane, "Camera: the near plane lies before the far plane");

    constexpr ezse::MeshRenderer meshRenderer;
    Check(meshRenderer.mesh.id == 0 && meshRenderer.material.shader.id == 0 &&
              meshRenderer.material.texture.id == 0,
          "MeshRenderer: a default MeshRenderer has no mesh, shader or texture");

    // The defaults are the constants lit.frag had before materials.
    constexpr ezse::Material material;
    Check(material.tint.x == 1.0f && material.tint.y == 1.0f && material.tint.z == 1.0f,
          "Material: the default tint is white");
    Check(material.shininess == 128.0f && material.specularStrength == 0.5f,
          "Material: the default shine is shininess 128 and strength 0.5");

    constexpr ezse::Light light;
    Check(light.type == ezse::LightType::Directional, "Light: a default light is directional");
    Check(light.color.x == 1.0f && light.color.y == 1.0f && light.color.z == 1.0f &&
              light.intensity == 1.0f,
          "Light: the default light is white with intensity 1");
    Check(light.range > 0.0f, "Light: the default range is larger than 0");
    Check(light.innerAngle > 0.0f && light.innerAngle < light.outerAngle,
          "Light: the inner spot angle lies inside the outer one");
}

// A PNG of 2 by 2 pixels, made by a script. In the file the top row is red, green and the
// bottom row is blue, white (all fully opaque).
const std::uint8_t c_testPng[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44,
    0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72,
    0xB6, 0x0D, 0x24, 0x00, 0x00, 0x00, 0x12, 0x49, 0x44, 0x41, 0x54, 0x78, 0xDA, 0x63, 0xF8,
    0xCF, 0xC0, 0xF0, 0x1F, 0x0C, 0x81, 0x34, 0x18, 0x00, 0x00, 0x49, 0xC8, 0x09, 0xF7, 0x03,
    0xD9, 0x64, 0xF1, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

// The 4 bytes of the pixel at (column, row) of an Image; row 0 is the first row in memory.
bool PixelIs(const ezse::Image& image, int column, int row, std::uint8_t red, std::uint8_t green,
             std::uint8_t blue, std::uint8_t alpha) {
    const std::size_t index =
        (static_cast<std::size_t>(row) * static_cast<std::size_t>(image.width) +
         static_cast<std::size_t>(column)) *
        4;
    return image.pixels[index] == red && image.pixels[index + 1] == green &&
           image.pixels[index + 2] == blue && image.pixels[index + 3] == alpha;
}

void TestDecodeImage() {
    const std::optional<ezse::Image> image = ezse::DecodeImage(c_testPng);
    Check(image.has_value(), "DecodeImage: a valid PNG decodes");
    if (!image) {
        return;
    }

    Check(image->width == 2 && image->height == 2, "DecodeImage: width and height are 2");
    Check(image->pixels.size() == 16, "DecodeImage: 4 bytes per pixel");
    // Flipped: the bottom row of the file comes first in memory.
    Check(PixelIs(*image, 0, 0, 0, 0, 255, 255) && PixelIs(*image, 1, 0, 255, 255, 255, 255),
          "DecodeImage: the first row in memory is the bottom row of the file (blue, white)");
    Check(PixelIs(*image, 0, 1, 255, 0, 0, 255) && PixelIs(*image, 1, 1, 0, 255, 0, 255),
          "DecodeImage: the second row in memory is the top row of the file (red, green)");

    constexpr std::uint8_t notAnImage[] = {1, 2, 3, 4, 5, 6, 7, 8};
    Check(!ezse::DecodeImage(notAnImage).has_value(),
          "DecodeImage: bytes that are not an image give nothing");
}

// The positions, uvs and normal of a square in the XY plane, facing +Z. A test adds the faces.
constexpr std::string_view c_squareData = "v -0.5 -0.5 0.0\n"
                                          "v  0.5 -0.5 0.0\n"
                                          "v  0.5  0.5 0.0\n"
                                          "v -0.5  0.5 0.0\n"
                                          "vt 0 0\n"
                                          "vt 1 0\n"
                                          "vt 1 1\n"
                                          "vt 0 1\n"
                                          "vn 0 0 1\n";

bool IndicesAre(const ezse::MeshData& mesh, const std::vector<std::uint32_t>& expected) {
    return mesh.indices == expected;
}

void TestParseObj() {
    // Two triangles share two corners: those become one Vertex each.
    const std::string twoTriangles = std::string(c_squareData) + "f 1/1/1 2/2/1 3/3/1\n"
                                                                 "f 1/1/1 3/3/1 4/4/1\n";
    const std::optional<ezse::MeshData> square = ezse::ParseObj(twoTriangles);
    Check(square.has_value(), "ParseObj: a square of two triangles parses");
    if (square) {
        Check(square->vertices.size() == 4 && square->indices.size() == 6,
              "ParseObj: shared corners are merged (4 vertices, 6 indices)");
        Check(IndicesAre(*square, {0, 1, 2, 0, 2, 3}), "ParseObj: the indices follow the faces");
        const ezse::Vertex& corner = square->vertices[2];
        Check(corner.position[0] == 0.5f && corner.position[1] == 0.5f &&
                  corner.position[2] == 0.0f && corner.normal[2] == 1.0f && corner.uv[0] == 1.0f &&
                  corner.uv[1] == 1.0f,
              "ParseObj: a vertex gets its position, normal and uv");
    }

    // One face with four corners becomes a fan of two triangles.
    const std::optional<ezse::MeshData> quad =
        ezse::ParseObj(std::string(c_squareData) + "f 1/1/1 2/2/1 3/3/1 4/4/1\n");
    Check(quad.has_value() && quad->vertices.size() == 4 && IndicesAre(*quad, {0, 1, 2, 0, 2, 3}),
          "ParseObj: a face with four corners becomes two triangles");

    // Windows line endings, extra spaces, comments and other keywords are fine.
    const std::optional<ezse::MeshData> windows = ezse::ParseObj(
        "# a comment\r\no square\r\nv -0.5 -0.5 0.0\r\nv  0.5  -0.5   0.0\r\nv 0.5 0.5 0.0\r\n"
        "vt 0 0\r\nvn 0 0 1\r\ns off\r\nusemtl none\r\n\r\nf 1/1/1 2/1/1 3/1/1");
    Check(windows.has_value() && windows->indices.size() == 3,
          "ParseObj: CRLF, extra spaces, comments and other keywords are accepted");

    std::cout << "(the next four checks log an error on purpose)\n";
    Check(!ezse::ParseObj(std::string(c_squareData) + "f 1/1/1 2/2/1 5/3/1\n").has_value(),
          "ParseObj: an index past what was read gives nothing");
    Check(!ezse::ParseObj(std::string(c_squareData) + "f 1//1 2//1 3//1\n").has_value(),
          "ParseObj: a corner without uv gives nothing");
    Check(!ezse::ParseObj("v 1.0 O.5 3.0\n").has_value(),
          "ParseObj: a number with a letter in it gives nothing");
    Check(!ezse::ParseObj(c_squareData).has_value(), "ParseObj: text without faces gives nothing");
}

// One buffer shared by the glTF tests, as a data: uri. It holds, in this order:
//   offset   0: POSITION   3 x VEC3 float  (0, 0, 0), (1, 0, 0), (0, 1, 0)
//   offset  36: NORMAL     3 x VEC3 float  (0, 0, 1) three times
//   offset  72: TEXCOORD_0 3 x VEC2 float  (0, 0), (1, 0), (0, 1)
//   offset  96: indices    3 x uint16      0, 1, 2, and two bytes of padding
// Accessors 0 to 3 are those four; accessor 4 reads the texture coordinates as a VEC2 position.
constexpr std::string_view c_gltfBufferAndAccessors =
    R"(
    "asset": {"version": "2.0"},
    "buffers": [{"byteLength": 104, "uri": ")"
    "data:application/octet-stream;base64,"
    "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAA"
    "AAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA="
    R"("}],
    "bufferViews": [
        {"buffer": 0, "byteOffset": 0, "byteLength": 36},
        {"buffer": 0, "byteOffset": 36, "byteLength": 36},
        {"buffer": 0, "byteOffset": 72, "byteLength": 24},
        {"buffer": 0, "byteOffset": 96, "byteLength": 6}
    ],
    "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
        {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"},
        {"bufferView": 3, "componentType": 5123, "count": 3, "type": "SCALAR"},
        {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"}
    ])";

// A .gltf text with the shared buffer and accessors, plus the given top-level properties
// (meshes, materials), which start with a comma.
std::string MakeGltf(std::string_view properties) {
    return "{" + std::string(c_gltfBufferAndAccessors) + std::string(properties) + "}";
}

std::optional<ezse::SceneData> ParseGltfText(std::string_view text) {
    return ezse::ParseGltf(
        std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

bool UvIs(const ezse::Vertex& vertex, float u, float v) {
    return vertex.uv[0] == u && vertex.uv[1] == v;
}

void TestParseGltf() {
    // A full triangle: indices, texture coordinates and a material.
    const std::optional<ezse::SceneData> full = ParseGltfText(MakeGltf(R"(,
        "meshes": [{"name": "Triangle", "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
            "indices": 3, "material": 1}]}],
        "materials": [
            {"name": "Unused"},
            {"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.25, 1.0, 0.5]}}
        ])"));
    Check(full.has_value(), "ParseGltf: a triangle with indices, uv and a material parses");
    if (full) {
        Check(full->meshes.size() == 1 && full->meshes[0].name == "Triangle" &&
                  full->meshes[0].submeshes.size() == 1,
              "ParseGltf: one mesh with its name and one submesh");
        Check(full->materials.size() == 2 && full->materials[1].name == "Paint" &&
                  NearlyEqual(full->materials[1].baseColor, {0.5f, 0.25f, 1.0f}),
              "ParseGltf: materials keep their order, name and color without alpha");
        Check(NearlyEqual(full->materials[0].baseColor, {1.0f, 1.0f, 1.0f}),
              "ParseGltf: a material without pbrMetallicRoughness is white");
        if (full->meshes.size() == 1 && full->meshes[0].submeshes.size() == 1) {
            const ezse::SceneSubmesh& submesh = full->meshes[0].submeshes[0];
            Check(submesh.material == 1, "ParseGltf: a submesh points at its material");
            Check(submesh.mesh.vertices.size() == 3 && IndicesAre(submesh.mesh, {0, 1, 2}),
                  "ParseGltf: 3 vertices and the indices from the file");
            if (submesh.mesh.vertices.size() == 3) {
                const ezse::Vertex& corner = submesh.mesh.vertices[1];
                Check(corner.position[0] == 1.0f && corner.position[1] == 0.0f &&
                          corner.position[2] == 0.0f && corner.normal[2] == 1.0f,
                      "ParseGltf: a vertex gets its position and normal");
                Check(UvIs(submesh.mesh.vertices[0], 0.0f, 1.0f) &&
                          UvIs(submesh.mesh.vertices[1], 1.0f, 1.0f) &&
                          UvIs(submesh.mesh.vertices[2], 0.0f, 0.0f),
                      "ParseGltf: v becomes 1 - v");
            }
        }
    }

    // Only what is required: no indices, no texture coordinates, no material.
    const std::optional<ezse::SceneData> bare = ParseGltfText(MakeGltf(R"(,
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]}])"));
    Check(bare.has_value() && bare->materials.empty() && bare->meshes.size() == 1 &&
              bare->meshes[0].name.empty() && bare->meshes[0].submeshes.size() == 1,
          "ParseGltf: a primitive with only POSITION and NORMAL parses");
    if (bare && bare->meshes.size() == 1 && bare->meshes[0].submeshes.size() == 1) {
        const ezse::SceneSubmesh& submesh = bare->meshes[0].submeshes[0];
        Check(IndicesAre(submesh.mesh, {0, 1, 2}),
              "ParseGltf: without indices they become 0, 1, 2");
        Check(submesh.mesh.vertices.size() == 3 && UvIs(submesh.mesh.vertices[1], 0.0f, 0.0f),
              "ParseGltf: without TEXCOORD_0 the uv is (0, 0)");
        Check(submesh.material == -1, "ParseGltf: without a material the index is -1");
    }

    std::cout << "(the next check logs a warning on purpose)\n";
    const std::optional<ezse::SceneData> points = ParseGltfText(MakeGltf(R"(,
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1}, "mode": 0},
            {"attributes": {"POSITION": 0, "NORMAL": 1}}
        ]}])"));
    Check(points.has_value() && points->meshes.size() == 1 &&
              points->meshes[0].submeshes.size() == 1,
          "ParseGltf: a primitive of points is skipped, the triangles stay");

    std::cout << "(the next five checks log an error on purpose)\n";
    Check(!ParseGltfText("not a glTF file").has_value(), "ParseGltf: other bytes give nothing");
    Check(!ParseGltfText(R"({"asset": {"version": "2.0"},
              "buffers": [{"byteLength": 104, "uri": "triangle.bin"}]})")
               .has_value(),
          "ParseGltf: a buffer in another file gives nothing");
    Check(!ParseGltfText(MakeGltf(R"(,
              "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}])"))
               .has_value(),
          "ParseGltf: a primitive without NORMAL gives nothing");
    Check(!ParseGltfText(MakeGltf(R"(,
              "meshes": [{"primitives": [{"attributes": {"NORMAL": 1}}]}])"))
               .has_value(),
          "ParseGltf: a primitive without POSITION gives nothing");
    Check(!ParseGltfText(MakeGltf(R"(,
              "meshes": [{"primitives": [{"attributes": {"POSITION": 4, "NORMAL": 1}}]}])"))
               .has_value(),
          "ParseGltf: a POSITION that is not VEC3 gives nothing");
}

// One mesh, the triangle, for the nodes to point at.
constexpr std::string_view c_gltfOneMesh = R"(,
    "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]}])";

const ezse::SceneNode* FindNode(const ezse::SceneData& scene, std::string_view name) {
    for (const ezse::SceneNode& node : scene.nodes) {
        if (node.name == name) {
            return &node;
        }
    }
    return nullptr;
}

void TestParseGltfNodes() {
    // A parent moved to (1, 2, 3), turned 90 degrees around Y and scaled by 2, with a child one
    // step along its X axis, turned another 90 degrees around Y and squashed to half along X.
    // The rotation (0, 0.7071068, 0, 0.7071068) is 90 degrees around Y: it turns +X into -Z.
    const std::optional<ezse::SceneData> stacked =
        ParseGltfText(MakeGltf(std::string(c_gltfOneMesh) + R"(,
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "Parent", "mesh": 0, "children": [1], "translation": [1, 2, 3],
             "rotation": [0, 0.7071068, 0, 0.7071068], "scale": [2, 2, 2]},
            {"name": "Child", "mesh": 0, "translation": [1, 0, 0],
             "rotation": [0, 0.7071068, 0, 0.7071068], "scale": [0.5, 1, 1]}
        ])"));
    Check(stacked.has_value() && stacked->nodes.size() == 2,
          "ParseGltf: a parent and a child with a mesh become two nodes");
    if (stacked && stacked->nodes.size() == 2) {
        const ezse::SceneNode* parent = FindNode(*stacked, "Parent");
        const ezse::SceneNode* child = FindNode(*stacked, "Child");
        Check(parent != nullptr && child != nullptr && child->mesh == 0,
              "ParseGltf: a node keeps the name of the node and the index of its mesh");
        if (parent != nullptr && child != nullptr) {
            Check(NearlyEqual(parent->transform.position, {1.0f, 2.0f, 3.0f}) &&
                      NearlyEqual(parent->transform.scale, {2.0f, 2.0f, 2.0f}),
                  "ParseGltf: a node without a parent keeps its own transform");
            Check(NearlyEqual(child->transform.scale, {1.0f, 2.0f, 2.0f}),
                  "ParseGltf: the scales of parent and child multiply per axis");
            Check(NearlyEqual(ezse::Rotate(child->transform.rotation, ezse::Vec3::Right),
                              ezse::Vec3::Left),
                  "ParseGltf: the turns of parent and child add up (90 + 90 degrees)");
            // One step along the parent's X, scaled by 2 and turned to -Z, from (1, 2, 3).
            Check(NearlyEqual(child->transform.position, {1.0f, 2.0f, 1.0f}),
                  "ParseGltf: the child's position is scaled and turned by the parent");
        }
    }

    // An empty node only places its child; a root that the scene does not list is left out.
    const std::optional<ezse::SceneData> empty =
        ParseGltfText(MakeGltf(std::string(c_gltfOneMesh) + R"(,
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "Empty", "children": [1], "translation": [0, 5, 0]},
            {"name": "Box", "mesh": 0, "translation": [1, 0, 0]},
            {"name": "Elsewhere", "mesh": 0}
        ])"));
    Check(empty.has_value() && empty->nodes.size() == 1 && empty->nodes[0].name == "Box" &&
              NearlyEqual(empty->nodes[0].transform.position, {1.0f, 5.0f, 0.0f}),
          "ParseGltf: an empty node is left out but still moves its child");
    Check(empty.has_value() && FindNode(*empty, "Elsewhere") == nullptr,
          "ParseGltf: only the nodes of the default scene are read");

    // Without "scene" every node without a parent is a root; a child is still read only once.
    const std::optional<ezse::SceneData> noScene =
        ParseGltfText(MakeGltf(std::string(c_gltfOneMesh) + R"(,
        "nodes": [
            {"name": "A", "mesh": 0, "children": [1]},
            {"name": "B", "mesh": 0},
            {"name": "C", "mesh": 0}
        ])"));
    Check(noScene.has_value() && noScene->nodes.size() == 3 && FindNode(*noScene, "A") &&
              FindNode(*noScene, "B") && FindNode(*noScene, "C"),
          "ParseGltf: without a default scene all roots are read, each node once");

    std::cout << "(the next check logs a warning on purpose)\n";
    const std::optional<ezse::SceneData> sheared =
        ParseGltfText(MakeGltf(std::string(c_gltfOneMesh) + R"(,
        "nodes": [
            {"name": "Stretched", "children": [1], "scale": [2, 1, 1]},
            {"name": "Turned", "mesh": 0, "rotation": [0, 0.7071068, 0, 0.7071068]}
        ])"));
    Check(sheared.has_value() && sheared->nodes.size() == 1,
          "ParseGltf: a turned child under an uneven scale is still read");

    std::cout << "(the next check logs an error on purpose)\n";
    Check(!ParseGltfText(MakeGltf(std::string(c_gltfOneMesh) + R"(,
              "nodes": [{"name": "Matrix", "mesh": 0,
                         "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}])"))
               .has_value(),
          "ParseGltf: a node with a matrix gives nothing");
}

void TestValidateMeshData() {
    // Three vertices at the origin are enough: only the counts and the indices are checked.
    const std::vector<ezse::Vertex> threeVertices(3);
    Check(ezse::ValidateMeshData({.vertices = threeVertices, .indices = {0, 1, 2}}, "triangle"),
          "ValidateMeshData: a triangle is valid");

    std::cout << "(the next four checks log an error on purpose)\n";
    Check(!ezse::ValidateMeshData({.vertices = {}, .indices = {0, 1, 2}}, "no vertices"),
          "ValidateMeshData: a mesh without vertices is not valid");
    Check(!ezse::ValidateMeshData({.vertices = threeVertices, .indices = {}}, "no indices"),
          "ValidateMeshData: a mesh without indices is not valid");
    Check(!ezse::ValidateMeshData({.vertices = threeVertices, .indices = {0, 1, 2, 0}},
                                  "four indices"),
          "ValidateMeshData: a number of indices that is not a multiple of 3 is not valid");
    Check(!ezse::ValidateMeshData({.vertices = threeVertices, .indices = {0, 1, 3}},
                                  "index past the end"),
          "ValidateMeshData: an index past the last vertex is not valid");
}

void WriteTextFile(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

// Reads real files through a VirtualFileSystem, from a directory of its own in the temp folder.
void TestLoadSceneData() {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "ezse-engine-tests-gltf";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    WriteTextFile(
        directory / "triangle.gltf",
        MakeGltf(std::string(c_gltfOneMesh) + R"(, "nodes": [{"name": "Triangle", "mesh": 0}])"));
    WriteTextFile(directory / "broken.gltf", "{ this is not glTF");

    ezse::VirtualFileSystem fileSystem;
    Check(fileSystem.MountDirectory(directory, "test"), "LoadSceneData: the test files mount");

    const std::optional<ezse::SceneData> scene =
        ezse::LoadSceneData(fileSystem, "test/triangle.gltf");
    Check(scene.has_value() && scene->meshes.size() == 1 && scene->nodes.size() == 1 &&
              scene->nodes[0].name == "Triangle",
          "LoadSceneData: reads a file by its virtual path and parses it");

    std::cout << "(the next two checks log errors on purpose)\n";
    Check(!ezse::LoadSceneData(fileSystem, "test/missing.gltf").has_value(),
          "LoadSceneData: a file that is not mounted gives nothing");
    Check(!ezse::LoadSceneData(fileSystem, "test/broken.gltf").has_value(),
          "LoadSceneData: a file that is not glTF gives nothing");

    std::filesystem::remove_all(directory, error);
}

// The handles are made up here: the cache only stores them and never asks the Renderer.
void TestResourceCache() {
    ezse::ResourceCache<ezse::MeshHandle> cache;
    Check(cache.Acquire("models/cube.obj").id == 0, "ResourceCache: an unknown key gives id 0");
    Check(cache.GetHandles().empty(), "ResourceCache: a new cache has no handles");

    constexpr ezse::MeshHandle cube{7};
    cache.Add("models/cube.obj", cube);
    Check(cache.GetKey(cube) == "models/cube.obj",
          "ResourceCache: GetKey gives the key of a handle");
    Check(cache.Acquire("models/cube.obj").id == 7, "ResourceCache: a known key gives its handle");

    constexpr ezse::MeshHandle monkey{9};
    cache.Add("models/monkey.obj", monkey);
    Check(cache.GetHandles().size() == 2, "ResourceCache: GetHandles gives every handle");

    // The cube is at count 2 now (Add, then one Acquire).
    Check(!cache.Release(cube), "ResourceCache: the first Release of two is not the last");
    Check(cache.Acquire("models/cube.obj").id == 7,
          "ResourceCache: after one Release the key is still known");
    Check(!cache.Release(cube), "ResourceCache: Release counts down an Acquire");
    Check(cache.Release(cube), "ResourceCache: the last Release returns true");
    Check(cache.Acquire("models/cube.obj").id == 0,
          "ResourceCache: after the last Release the key is unknown");

    const std::vector<ezse::MeshHandle> left = cache.GetHandles();
    Check(left.size() == 1 && left[0].id == 9, "ResourceCache: other keys keep their own count");
    Check(cache.Release(monkey), "ResourceCache: a single Add needs a single Release");
    Check(cache.GetHandles().empty(),
          "ResourceCache: the cache is empty after everything is released");

    // A key can be added again after its last Release, with a new handle.
    cache.Add("models/cube.obj", ezse::MeshHandle{12});
    Check(cache.Acquire("models/cube.obj").id == 12,
          "ResourceCache: a released key can be added again");
}

// Exact comparison: the system and ResetInterpolation copy, they do not compute.
bool SameTransform(const ezse::Transform& a, const ezse::Transform& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y &&
           a.position.z == b.position.z && a.rotation.x == b.rotation.x &&
           a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z &&
           a.rotation.w == b.rotation.w && a.scale.x == b.scale.x && a.scale.y == b.scale.y &&
           a.scale.z == b.scale.z;
}

// The Engine needs a window, so the test builds the same World setup as the Engine constructor:
// both components and the TransformHistorySystem in SystemPhase::Simulation.
void TestInterpolationHistory() {
    ezse::World world;
    world.RegisterComponent<ezse::Transform>();
    world.RegisterComponent<ezse::PreviousTransform>();
    world.AddSystem<ezse::TransformHistorySystem>(
        ezse::SimulationGroup::PreUpdate,
        ezse::MakeSignature<ezse::Transform, ezse::PreviousTransform>());

    const ezse::Entity interpolated = world.CreateEntity();
    world.AddComponent(interpolated, ezse::Transform{.position = {1.0f, 2.0f, 3.0f}});
    ezse::EnableInterpolation(world, interpolated);
    Check(world.HasComponent<ezse::PreviousTransform>(interpolated),
          "EnableInterpolation: adds a PreviousTransform");
    Check(SameTransform(world.GetComponent<ezse::PreviousTransform>(interpolated).transform,
                        world.GetComponent<ezse::Transform>(interpolated)),
          "EnableInterpolation: the previous state equals the current one");

    const ezse::Entity plain = world.CreateEntity();
    world.AddComponent(plain, ezse::Transform{});

    // As a game system would do during a tick: move, turn and scale.
    const ezse::Transform start = world.GetComponent<ezse::Transform>(interpolated);
    const ezse::Transform moved{.position = {4.0f, 5.0f, 6.0f},
                                .rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f}),
                                .scale = {2.0f, 2.0f, 2.0f}};
    world.GetComponent<ezse::Transform>(interpolated) = moved;
    Check(SameTransform(world.GetComponent<ezse::PreviousTransform>(interpolated).transform, start),
          "PreviousTransform: a change of the Transform does not change it by itself");

    world.Update(ezse::SystemPhase::Presentation, 1.0f / 60.0f);
    Check(SameTransform(world.GetComponent<ezse::PreviousTransform>(interpolated).transform, start),
          "TransformHistorySystem: does not copy in Presentation");

    world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f);
    Check(SameTransform(world.GetComponent<ezse::PreviousTransform>(interpolated).transform, moved),
          "TransformHistorySystem: a tick copies position, rotation and scale");
    Check(!world.HasComponent<ezse::PreviousTransform>(plain),
          "TransformHistorySystem: an entity without interpolation gets no PreviousTransform");

    // A teleport after the copy of this tick: without a reset the next frames would blend.
    constexpr ezse::Transform teleported{.position = {100.0f, 0.0f, 0.0f}};
    world.GetComponent<ezse::Transform>(interpolated) = teleported;
    ezse::ResetInterpolation(world, interpolated);
    Check(SameTransform(world.GetComponent<ezse::PreviousTransform>(interpolated).transform,
                        teleported),
          "ResetInterpolation: the previous state equals the current one");

    ezse::ResetInterpolation(world, plain);
    Check(!world.HasComponent<ezse::PreviousTransform>(plain),
          "ResetInterpolation: does nothing for an entity without interpolation");
}

bool NearlyEqual(const ezse::Quat& a, const ezse::Quat& b) {
    return std::abs(a.x - b.x) <= 0.0001f && std::abs(a.y - b.y) <= 0.0001f &&
           std::abs(a.z - b.z) <= 0.0001f && std::abs(a.w - b.w) <= 0.0001f;
}

bool NearlyEqual(const ezse::Transform& a, const ezse::Transform& b) {
    return NearlyEqual(a.position, b.position) && NearlyEqual(a.rotation, b.rotation) &&
           NearlyEqual(a.scale, b.scale);
}

void TestInterpolate() {
    constexpr ezse::Transform a{.position = {0.0f, 0.0f, 0.0f}, .scale = {1.0f, 1.0f, 1.0f}};
    const ezse::Transform b{.position = {2.0f, 4.0f, -6.0f},
                            .rotation = ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn, 0.0f}),
                            .scale = {3.0f, 3.0f, 3.0f}};

    Check(NearlyEqual(ezse::Interpolate(a, b, 0.0f), a), "Interpolate: t = 0 gives a");
    Check(NearlyEqual(ezse::Interpolate(a, b, 1.0f), b), "Interpolate: t = 1 gives b");

    const ezse::Transform half = ezse::Interpolate(a, b, 0.5f);
    Check(NearlyEqual(half.position, ezse::Vec3{1.0f, 2.0f, -3.0f}),
          "Interpolate: t = 0.5 puts the position halfway");
    Check(NearlyEqual(half.scale, ezse::Vec3{2.0f, 2.0f, 2.0f}),
          "Interpolate: t = 0.5 puts the scale halfway");
    // Halfway along a quarter turn around Y is an eighth turn around Y.
    Check(NearlyEqual(half.rotation, ezse::FromEuler(ezse::Vec3{0.0f, quarterTurn / 2.0f, 0.0f})),
          "Interpolate: t = 0.5 turns the rotation halfway (Slerp)");
}

// The same World setup as the Engine constructor, with a SimulationTime of its own whose alpha the
// test sets by hand.
void TestWorldMatrixSystem() {
    ezse::World world;
    world.RegisterComponent<ezse::Transform>();
    world.RegisterComponent<ezse::PreviousTransform>();
    world.RegisterComponent<ezse::WorldMatrix>();
    ezse::SimulationTime time;
    world.AddSystem<ezse::WorldMatrixSystem>(ezse::PresentationGroup::PostUpdate,
                                             ezse::MakeSignature<ezse::Transform>(), time);

    const ezse::Entity plain = world.CreateEntity();
    world.AddComponent(plain, ezse::Transform{.position = {1.0f, 2.0f, 3.0f}});

    const ezse::Entity interpolated = world.CreateEntity();
    world.AddComponent(interpolated, ezse::Transform{});
    ezse::EnableInterpolation(world, interpolated);
    // As after a tick: the previous state is at the origin, the current one 2 along X.
    world.GetComponent<ezse::Transform>(interpolated).position = ezse::Vec3{2.0f, 0.0f, 0.0f};

    const ezse::Entity withoutTransform = world.CreateEntity();

    time.alpha = 0.25f;
    world.Update(ezse::SystemPhase::Presentation, 1.0f / 60.0f);
    Check(world.HasComponent<ezse::WorldMatrix>(plain) &&
              world.HasComponent<ezse::WorldMatrix>(interpolated),
          "WorldMatrixSystem: adds a WorldMatrix to every entity with a Transform");
    Check(!world.HasComponent<ezse::WorldMatrix>(withoutTransform),
          "WorldMatrixSystem: an entity without a Transform gets no WorldMatrix");
    Check(NearlyEqual(world.GetComponent<ezse::WorldMatrix>(plain).matrix,
                      MakeTranslation(1.0f, 2.0f, 3.0f)),
          "WorldMatrixSystem: without interpolation the matrix is the ModelMatrix of the "
          "Transform");
    Check(NearlyEqual(world.GetComponent<ezse::WorldMatrix>(interpolated).matrix,
                      MakeTranslation(0.5f, 0.0f, 0.0f)),
          "WorldMatrixSystem: with interpolation the matrix is blended by alpha");

    // The system holds a reference: a new alpha is seen without adding the system again.
    time.alpha = 0.75f;
    world.Update(ezse::SystemPhase::Presentation, 1.0f / 60.0f);
    Check(NearlyEqual(world.GetComponent<ezse::WorldMatrix>(interpolated).matrix,
                      MakeTranslation(1.5f, 0.0f, 0.0f)),
          "WorldMatrixSystem: reads the current alpha of the SimulationTime every frame");

    world.GetComponent<ezse::Transform>(plain).position = ezse::Vec3{5.0f, 0.0f, 0.0f};
    world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f);
    Check(NearlyEqual(world.GetComponent<ezse::WorldMatrix>(plain).matrix,
                      MakeTranslation(1.0f, 2.0f, 3.0f)),
          "WorldMatrixSystem: does not run in Simulation");
}

void TestHeadlessEngine() {
    // The first Engine in the tests: without a window it needs no GPU.
    std::unique_ptr<ezse::Engine> engine = ezse::Engine::Create({.window = std::nullopt});
    Check(engine != nullptr, "Headless Engine: Create succeeds without a window");
    if (!engine) {
        return;
    }
    Check(engine->IsHeadless(), "Headless Engine: IsHeadless is true");
    Check(engine->GetSimulationTime().tick == 0, "Headless Engine: starts at tick 0");

    // The built-in components are registered, also without a window.
    ezse::World& world = engine->GetWorld();
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, ezse::Transform{});
    world.AddComponent(entity, ezse::WorldMatrix{});
    Check(world.HasComponent<ezse::Transform>(entity) &&
              world.HasComponent<ezse::WorldMatrix>(entity),
          "Headless Engine: the built-in components are registered");

    Check(ezse::Engine::Create({.window = std::nullopt, .ticksPerSecond = 0}) == nullptr,
          "Headless Engine: ticksPerSecond 0 is still refused");
}

// Moves every entity one unit along X per tick and records the delta time it got.
class MoveSystem : public ezse::System {
public:
    explicit MoveSystem(std::vector<float>& deltaTimes) : deltaTimes(deltaTimes) {}

protected:
    void Update(ezse::World& world, float deltaTime) override {
        deltaTimes.push_back(deltaTime);
        for (const ezse::Entity entity : GetEntities()) {
            world.GetComponent<ezse::Transform>(entity).position.x += 1.0f;
        }
    }

private:
    std::vector<float>& deltaTimes;
};

// Counts how often it runs.
class CountSystem : public ezse::System {
public:
    explicit CountSystem(int& count) : count(count) {}

protected:
    void Update(ezse::World&, float) override {
        ++count;
    }

private:
    int& count;
};

void TestEngineStep() {
    std::unique_ptr<ezse::Engine> engine =
        ezse::Engine::Create({.window = std::nullopt, .ticksPerSecond = 30});
    if (!engine) {
        Check(false, "Engine Step: a headless Engine is created");
        return;
    }
    ezse::World& world = engine->GetWorld();
    std::vector<float> deltaTimes;
    int presentationRuns = 0;
    world.AddSystem<MoveSystem>(ezse::SimulationGroup::Update,
                                ezse::MakeSignature<ezse::Transform>(), deltaTimes);
    world.AddSystem<CountSystem>(ezse::PresentationGroup::Update, ezse::MakeSignature<>(),
                                 presentationRuns);

    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, ezse::Transform{});
    ezse::EnableInterpolation(world, entity);

    engine->Step();
    Check(engine->GetSimulationTime().tick == 1, "Engine Step: counts exactly one tick");
    Check(deltaTimes.size() == 1, "Engine Step: a simulation system runs once per step");
    Check(!deltaTimes.empty() && NearlyEqual(deltaTimes.front(), 1.0f / 30.0f),
          "Engine Step: the system gets the length of a tick as delta time");
    Check(presentationRuns == 0, "Engine Step: the presentation does not run");
    Check(NearlyEqual(world.GetComponent<ezse::PreviousTransform>(entity).transform.position.x,
                      0.0f) &&
              NearlyEqual(world.GetComponent<ezse::Transform>(entity).position.x, 1.0f),
          "Engine Step: the Engine keeps the Transform from before the tick (PreUpdate)");

    engine->Step();
    engine->Step();
    Check(engine->GetSimulationTime().tick == 3 && deltaTimes.size() == 3,
          "Engine Step: three steps are three ticks, without real time passing");
    Check(
        NearlyEqual(world.GetComponent<ezse::PreviousTransform>(entity).transform.position.x, 2.0f),
        "Engine Step: the previous state follows tick by tick");
}

// Calls Quit on the Engine once it has run the given number of ticks.
class QuitAfterSystem : public ezse::System {
public:
    QuitAfterSystem(ezse::Engine& engine, int ticks) : engine(engine), ticksLeft(ticks) {}

protected:
    void Update(ezse::World&, float) override {
        if (--ticksLeft == 0) {
            engine.Quit();
        }
    }

private:
    ezse::Engine& engine;
    int ticksLeft;
};

void TestHeadlessRun() {
    std::unique_ptr<ezse::Engine> engine =
        ezse::Engine::Create({.window = std::nullopt, .ticksPerSecond = 30});
    if (!engine) {
        Check(false, "Headless Run: a headless Engine is created");
        return;
    }
    engine->GetWorld().AddSystem<QuitAfterSystem>(ezse::SimulationGroup::Update,
                                                  ezse::MakeSignature<>(), *engine, 3);

    const auto start = std::chrono::steady_clock::now();
    engine->Run();
    const std::chrono::duration<float, std::milli> elapsed =
        std::chrono::steady_clock::now() - start;

    Check(engine->GetSimulationTime().tick == 3, "Headless Run: Run returns after Quit, at tick 3");
    // Three ticks are two waits of about 33 ms: not at once (it sleeps) and not seconds (it does
    // not wait a tick after Quit). Wide margins, so a busy machine does not fail the test.
    Check(elapsed.count() > 40.0f && elapsed.count() < 1000.0f,
          "Headless Run: follows real time, about two tick lengths for three ticks");
}

void TestWorldShape() {
    // The default Transform changes nothing.
    const ezse::Quat ownTurn = ezse::AxisAngle({1.0f, 0.0f, 0.0f}, 0.4f);
    const ezse::Shape unchanged =
        ezse::WorldShape({.shape = ezse::Box{.center = {1.0f, 2.0f, 3.0f},
                                             .halfExtents = {0.5f, 1.0f, 2.0f},
                                             .rotation = ownTurn}},
                         ezse::Transform{});
    const auto* unchangedBox = std::get_if<ezse::Box>(&unchanged);
    Check(unchangedBox && NearlyEqual(unchangedBox->center, {1.0f, 2.0f, 3.0f}) &&
              NearlyEqual(unchangedBox->halfExtents, {0.5f, 1.0f, 2.0f}) &&
              NearlyEqual(ezse::Dot(unchangedBox->rotation, ownTurn), 1.0f),
          "WorldShape: the default Transform does not change a box");

    // Scale (2, -3, 1), a quarter turn around Y (X to -Z), then a move: (1, 1, 0) becomes
    // (2, -3, 0), then (0, -3, -2), then (1, -1, 1).
    const ezse::Transform moved{
        .position = {1.0f, 2.0f, 3.0f},
        .rotation = ezse::AxisAngle({0.0f, 1.0f, 0.0f}, std::numbers::pi_v<float> / 2.0f),
        .scale = {2.0f, -3.0f, 1.0f}};
    const ezse::Shape sphere = ezse::WorldShape(
        {.shape = ezse::Sphere{.center = {1.0f, 1.0f, 0.0f}, .radius = 0.5f}}, moved);
    const auto* worldSphere = std::get_if<ezse::Sphere>(&sphere);
    Check(worldSphere && NearlyEqual(worldSphere->center, {1.0f, -1.0f, 1.0f}),
          "WorldShape: the center is scaled, then turned, then moved");
    Check(worldSphere && NearlyEqual(worldSphere->radius, 1.5f),
          "WorldShape: a sphere takes the largest scale, without its sign");

    // The same Transform for a capsule with its own rotation: the core is scaled by Y, the radius
    // by the larger of X and Z, and its own rotation comes first.
    const ezse::Shape capsule =
        ezse::WorldShape({.shape = ezse::Capsule{.center = {1.0f, 1.0f, 0.0f},
                                                 .halfHeight = 0.5f,
                                                 .radius = 0.5f,
                                                 .rotation = ownTurn}},
                         moved);
    const auto* worldCapsule = std::get_if<ezse::Capsule>(&capsule);
    Check(worldCapsule && NearlyEqual(worldCapsule->center, {1.0f, -1.0f, 1.0f}),
          "WorldShape: the center of a capsule moves like that of a sphere");
    Check(worldCapsule && NearlyEqual(worldCapsule->halfHeight, 1.5f) &&
              NearlyEqual(worldCapsule->radius, 1.0f),
          "WorldShape: a capsule scales its core by Y and its radius by the larger of X and Z");
    Check(worldCapsule &&
              NearlyEqual(std::abs(ezse::Dot(worldCapsule->rotation, moved.rotation * ownTurn)),
                          1.0f),
          "WorldShape: a capsule turns by its own rotation, then by that of the entity");

    // Mirrored on X: the size of the scale counts, not its sign.
    const ezse::Shape mirrored =
        ezse::WorldShape({.shape = ezse::Capsule{.halfHeight = 0.5f, .radius = 0.5f}},
                         ezse::Transform{.scale = {-3.0f, 1.0f, 1.0f}});
    const auto* mirroredCapsule = std::get_if<ezse::Capsule>(&mirrored);
    Check(mirroredCapsule && NearlyEqual(mirroredCapsule->radius, 1.5f),
          "WorldShape: a capsule mirrored on X takes that scale without its sign");

    // The floor of a level: a flat cube.
    const ezse::Shape floor =
        ezse::WorldShape({.shape = ezse::Box{.halfExtents = {0.5f, 0.5f, 0.5f}}},
                         ezse::Transform{.scale = {20.0f, 0.1f, 20.0f}});
    const auto* worldFloor = std::get_if<ezse::Box>(&floor);
    Check(worldFloor && NearlyEqual(worldFloor->halfExtents, {10.0f, 0.05f, 10.0f}),
          "WorldShape: a box is scaled on each axis");

    // Every corner that ModelMatrix moves along with a mesh must be a corner of the box in the
    // world: seen from that box, it lies exactly halfExtents from its center on each axis.
    const auto fitsMesh = [](const ezse::Box& local, const ezse::Transform& transform) {
        const ezse::Shape shape = ezse::WorldShape({.shape = local}, transform);
        const auto* world = std::get_if<ezse::Box>(&shape);
        if (!world) {
            return false;
        }
        const ezse::Mat4 matrix = ezse::ModelMatrix(transform);
        for (const float x : {-1.0f, 1.0f}) {
            for (const float y : {-1.0f, 1.0f}) {
                for (const float z : {-1.0f, 1.0f}) {
                    const ezse::Vec3 corner =
                        local.center + ezse::Rotate(local.rotation, {x * local.halfExtents.x,
                                                                     y * local.halfExtents.y,
                                                                     z * local.halfExtents.z});
                    const ezse::Vec4 moved4 =
                        matrix * ezse::Vec4{corner.x, corner.y, corner.z, 1.0f};
                    const ezse::Vec3 seen =
                        ezse::Rotate(ezse::Conjugate(world->rotation),
                                     ezse::Vec3{moved4.x, moved4.y, moved4.z} - world->center);
                    if (!NearlyEqual({std::abs(seen.x), std::abs(seen.y), std::abs(seen.z)},
                                     world->halfExtents)) {
                        return false;
                    }
                }
            }
        }
        return true;
    };
    const ezse::Quat turn = ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
    constexpr ezse::Box straight{.center = {0.5f, -1.0f, 0.2f}, .halfExtents = {0.5f, 1.0f, 2.0f}};
    Check(
        fitsMesh(straight,
                 {.position = {1.0f, 2.0f, 3.0f}, .rotation = turn, .scale = {2.0f, -0.5f, 1.5f}}),
        "WorldShape: a box fits a mesh that is turned, mirrored and not scaled evenly");
    ezse::Box ownRotation = straight;
    ownRotation.rotation = ownTurn;
    Check(fitsMesh(ownRotation,
                   {.position = {1.0f, 2.0f, 3.0f}, .rotation = turn, .scale = {2.0f, 2.0f, 2.0f}}),
          "WorldShape: a box with its own rotation fits a mesh that is turned and scaled evenly");
}

// Down through x and z = 0, from 10 meters up.
std::optional<ezse::RaycastHit> HitBelow(const ezse::PhysicsScene& scene, float x) {
    return scene.Raycast({.origin = {x, 10.0f, 0.0f}, .direction = {0.0f, -1.0f, 0.0f}}, 20.0f);
}

void TestPhysicsSyncSystem() {
    ezse::World world;
    world.RegisterComponent<ezse::Transform>();
    world.RegisterComponent<ezse::Collider>();
    ezse::PhysicsScene& scene = world.AddResource<ezse::PhysicsScene>(4.0f);
    world.AddSystem<ezse::PhysicsSyncSystem>(ezse::SimulationGroup::PreUpdate,
                                             ezse::MakeSignature<ezse::Transform, ezse::Collider>(),
                                             scene);
    const auto tick = [&world]() { world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f); };
    constexpr ezse::Collider ball{.shape = ezse::Sphere{.radius = 1.0f}};

    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, ezse::Transform{});
    tick();
    Check(!HitBelow(scene, 0.0f), "PhysicsSync: an entity without a Collider has no shape");
    world.AddComponent(entity, ball);
    Check(!HitBelow(scene, 0.0f),
          "PhysicsSync: a new Collider does not count before the next tick");
    tick();
    const std::optional<ezse::RaycastHit> added = HitBelow(scene, 0.0f);
    Check(added && added->entity == entity && NearlyEqual(added->distance, 9.0f),
          "PhysicsSync: a new Collider is hit from the next tick, with its entity");

    world.GetComponent<ezse::Transform>(entity).position.x = 20.0f;
    Check(HitBelow(scene, 0.0f) && !HitBelow(scene, 20.0f),
          "PhysicsSync: a move does not count before the next tick");
    tick();
    Check(!HitBelow(scene, 0.0f) && HitBelow(scene, 20.0f),
          "PhysicsSync: a move counts from the next tick");

    world.GetComponent<ezse::Collider>(entity).shape = ezse::Box{.halfExtents = {1.0f, 3.0f, 1.0f}};
    tick();
    const std::optional<ezse::RaycastHit> changed = HitBelow(scene, 20.0f);
    Check(changed && NearlyEqual(changed->distance, 7.0f),
          "PhysicsSync: another shape in the Collider counts from the next tick");

    world.RemoveComponent<ezse::Collider>(entity);
    tick();
    Check(!HitBelow(scene, 20.0f), "PhysicsSync: without its Collider, the shape is gone");
    world.AddComponent(entity, ball);
    tick();
    Check(HitBelow(scene, 20.0f).has_value(), "PhysicsSync: with a Collider again, it is back");
    world.RemoveComponent<ezse::Transform>(entity);
    tick();
    Check(!HitBelow(scene, 20.0f), "PhysicsSync: without its Transform, the shape is gone");

    // Removed and added again between two ticks: the shape moves along, and there is only one.
    world.AddComponent(entity, ezse::Transform{});
    tick();
    world.RemoveComponent<ezse::Collider>(entity);
    world.AddComponent(entity, ezse::Collider{.shape = ezse::Sphere{.center = {20.0f, 0.0f, 0.0f},
                                                                    .radius = 1.0f}});
    tick();
    Check(!HitBelow(scene, 0.0f) && HitBelow(scene, 20.0f),
          "PhysicsSync: a Collider replaced between two ticks leaves no old shape");

    // A copy is a Collider of its own.
    const ezse::Entity copy = world.CreateEntity();
    world.AddComponent(copy, ezse::Transform{.position = {-40.0f, 0.0f, 0.0f}});
    world.AddComponent(copy, ezse::Collider{world.GetComponent<ezse::Collider>(entity)});
    tick();
    const std::optional<ezse::RaycastHit> copyHit = HitBelow(scene, -20.0f);
    Check(copyHit && copyHit->entity == copy && HitBelow(scene, 20.0f),
          "PhysicsSync: a copied Collider gets its own shape");

    world.DestroyEntity(entity);
    const std::optional<ezse::RaycastHit> destroyedHit = HitBelow(scene, 20.0f);
    Check(destroyedHit && !world.IsAlive(destroyedHit->entity),
          "PhysicsSync: a destroyed entity can be hit until the next tick, and is not alive");
    tick();
    Check(!HitBelow(scene, 20.0f), "PhysicsSync: after the next tick, its shape is gone");
    Check(HitBelow(scene, -20.0f).has_value(), "PhysicsSync: the shape of its copy stays");
}

// An id that is free and used again between two ticks: the system still knows the old entity.
void TestPhysicsSyncReuse() {
    ezse::World world;
    world.RegisterComponent<ezse::Transform>();
    world.RegisterComponent<ezse::Collider>();
    ezse::PhysicsScene& scene = world.AddResource<ezse::PhysicsScene>(4.0f);
    world.AddSystem<ezse::PhysicsSyncSystem>(ezse::SimulationGroup::PreUpdate,
                                             ezse::MakeSignature<ezse::Transform, ezse::Collider>(),
                                             scene);
    constexpr ezse::Collider ball{.shape = ezse::Sphere{.radius = 1.0f}};
    const ezse::Entity old = world.CreateEntity();
    world.AddComponent(old, ezse::Transform{});
    world.AddComponent(old, ball);
    world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f);

    world.DestroyEntity(old);
    const ezse::Entity next = world.CreateEntity();
    world.AddComponent(next, ezse::Transform{.position = {20.0f, 0.0f, 0.0f}});
    world.AddComponent(next, ball);
    world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f);

    Check(next.id == old.id && !HitBelow(scene, 0.0f),
          "PhysicsSync reuse: the shape of the old entity is gone");
    const std::optional<ezse::RaycastHit> hit = HitBelow(scene, 20.0f);
    Check(hit && hit->entity == next, "PhysicsSync reuse: a hit gives the new entity");
}

// Looks for a shape at x = 0 and then moves its entity away, every tick.
class RaycastThenMoveSystem : public ezse::System {
public:
    RaycastThenMoveSystem(const ezse::PhysicsScene& scene, std::vector<bool>& hits)
        : scene(scene), hits(hits) {}

protected:
    void Update(ezse::World& world, float) override {
        for (const ezse::Entity entity : GetEntities()) {
            world.GetComponent<ezse::Transform>(entity).position.x += 20.0f;
        }
        hits.push_back(HitBelow(scene, 0.0f).has_value());
    }

private:
    const ezse::PhysicsScene& scene;
    std::vector<bool>& hits;
};

void TestEnginePhysics() {
    std::unique_ptr<ezse::Engine> engine = ezse::Engine::Create({.window = std::nullopt});
    if (!engine) {
        Check(false, "Engine physics: a headless Engine is created");
        return;
    }
    ezse::World& world = engine->GetWorld();
    Check(world.HasResource<ezse::PhysicsScene>(),
          "Engine physics: a headless Engine has a PhysicsScene");
    if (!world.HasResource<ezse::PhysicsScene>()) {
        return;
    }

    std::vector<bool> hits;
    world.AddSystem<RaycastThenMoveSystem>(ezse::SimulationGroup::Update,
                                           ezse::MakeSignature<ezse::Transform, ezse::Collider>(),
                                           world.GetResource<ezse::PhysicsScene>(), hits);
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, ezse::Transform{});
    world.AddComponent(entity, ezse::Collider{.shape = ezse::Sphere{.radius = 1.0f}});
    engine->Step();
    engine->Step();
    Check(hits.size() == 2 && hits[0],
          "Engine physics: a game system sees the scene as it was before the first tick");
    Check(hits.size() == 2 && !hits[1],
          "Engine physics: a game system sees a move of the previous tick");

    Check(!ezse::Engine::Create({.window = std::nullopt, .physicsCellSize = 0.0f}) &&
              !ezse::Engine::Create({.window = std::nullopt, .physicsCellSize = -1.0f}),
          "Engine physics: a cell size of 0 or lower is refused");
    Check(!ezse::Engine::Create(
              {.window = std::nullopt, .physicsCellSize = std::numeric_limits<float>::quiet_NaN()}),
          "Engine physics: a cell size that is not a number is refused");
}

} // namespace

void TestInputState() {
    ezse::InputState input;
    Check(!input.IsDown(ezse::Key::W) && !input.WasPressed(ezse::Key::W) &&
              !input.WasReleased(ezse::Key::W) && input.GetPressCount(ezse::Key::W) == 0,
          "InputState: starts with nothing held or pressed");
    Check(NearlyEqual(input.GetMouseDelta().x, 0.0f) && NearlyEqual(input.GetScrollDelta().y, 0.0f),
          "InputState: starts without mouse movement or scrolling");

    input.Apply(ezse::KeyPressed{ezse::Key::W});
    Check(input.IsDown(ezse::Key::W) && input.WasPressed(ezse::Key::W) &&
              !input.WasReleased(ezse::Key::W),
          "InputState: a press makes the key held and pressed");
    Check(!input.IsDown(ezse::Key::S), "InputState: a press changes only its own key");

    input.ClearChanges();
    Check(input.IsDown(ezse::Key::W) && !input.WasPressed(ezse::Key::W) &&
              input.GetPressCount(ezse::Key::W) == 0,
          "InputState: ClearChanges keeps a held key held, but not pressed again");

    input.Apply(ezse::KeyReleased{ezse::Key::W});
    Check(!input.IsDown(ezse::Key::W) && input.WasReleased(ezse::Key::W) &&
              input.GetReleaseCount(ezse::Key::W) == 1,
          "InputState: a release lets go of the key");

    // A tap: down and up again within one stretch.
    input.ClearChanges();
    input.Apply(ezse::KeyPressed{ezse::Key::Space});
    input.Apply(ezse::KeyReleased{ezse::Key::Space});
    Check(input.WasPressed(ezse::Key::Space) && input.WasReleased(ezse::Key::Space) &&
              !input.IsDown(ezse::Key::Space),
          "InputState: a tap within one stretch is pressed and released, but not held");

    // Two clicks within one stretch.
    input.Apply(ezse::MouseButtonPressed{ezse::MouseButton::Left});
    input.Apply(ezse::MouseButtonReleased{ezse::MouseButton::Left});
    input.Apply(ezse::MouseButtonPressed{ezse::MouseButton::Left});
    Check(input.GetPressCount(ezse::MouseButton::Left) == 2 &&
              input.GetReleaseCount(ezse::MouseButton::Left) == 1 &&
              input.IsDown(ezse::MouseButton::Left),
          "InputState: two clicks count as two presses; the second is still held");
    Check(!input.IsDown(ezse::MouseButton::Right) && !input.WasPressed(ezse::Key::A),
          "InputState: a mouse button does not change another button or a key");

    input.AddMouseDelta(ezse::MouseDelta{3.0f, -1.0f});
    input.AddMouseDelta(ezse::MouseDelta{2.0f, 4.0f});
    input.Apply(ezse::MouseScrolled{0.0f, 1.0f});
    input.Apply(ezse::MouseScrolled{0.5f, 1.0f});
    Check(NearlyEqual(input.GetMouseDelta().x, 5.0f) && NearlyEqual(input.GetMouseDelta().y, 3.0f),
          "InputState: mouse movement is summed");
    Check(NearlyEqual(input.GetScrollDelta().x, 0.5f) &&
              NearlyEqual(input.GetScrollDelta().y, 2.0f),
          "InputState: scrolling is summed");

    input.Apply(ezse::FramebufferResized{800, 600});
    Check(input.GetPressCount(ezse::MouseButton::Left) == 2,
          "InputState: other events are ignored");

    input.ClearChanges();
    Check(NearlyEqual(input.GetMouseDelta().x, 0.0f) &&
              NearlyEqual(input.GetScrollDelta().y, 0.0f) &&
              input.GetPressCount(ezse::MouseButton::Left) == 0 &&
              input.IsDown(ezse::MouseButton::Left),
          "InputState: ClearChanges clears movement, scrolling and counts, not what is held");
}

// What the Engine does with frames and ticks, done by hand: pending collects every frame, each
// tick takes it and clears the changes.
void TestTickInput() {
    ezse::InputState pending;
    ezse::InputState tick;
    const auto runTick = [&] {
        tick = pending;
        pending.ClearChanges();
    };

    // A frame without a tick: the press waits for the next tick.
    pending.Apply(ezse::KeyPressed{ezse::Key::Space});
    pending.Apply(ezse::KeyReleased{ezse::Key::Space});
    runTick();
    Check(tick.WasPressed(ezse::Key::Space),
          "Tick input: a tap in a frame without a tick reaches the next tick");

    // A frame with two ticks: only the first sees the press.
    pending.Apply(ezse::MouseButtonPressed{ezse::MouseButton::Left});
    runTick();
    const bool firstSees = tick.WasPressed(ezse::MouseButton::Left);
    runTick();
    Check(firstSees && !tick.WasPressed(ezse::MouseButton::Left),
          "Tick input: with two ticks in one frame only the first sees a press");
    Check(tick.IsDown(ezse::MouseButton::Left), "Tick input: a held button stays held over ticks");
}

void TestEngineInputHeadless() {
    std::unique_ptr<ezse::Engine> engine =
        ezse::Engine::Create({.window = std::nullopt, .ticksPerSecond = 30});
    if (!engine) {
        Check(false, "Engine input: a headless Engine is created");
        return;
    }
    engine->Step();
    Check(!engine->GetTickInput().WasPressed(ezse::Key::W) &&
              !engine->GetFrameInput().IsDown(ezse::MouseButton::Left) &&
              NearlyEqual(engine->GetTickInput().GetMouseDelta().x, 0.0f),
          "Engine input: headless, the frame and tick input are empty");
}

// The lifetime of debug lines, without an Engine or a Renderer.
void TestDebugDraw() {
    const auto countVertices = [](const ezse::DebugDraw& debugDraw) {
        std::vector<ezse::LineVertex> vertices;
        debugDraw.CollectVertices(vertices);
        return vertices.size();
    };
    constexpr ezse::Vec3 from{0.0f, 0.0f, 0.0f};
    constexpr ezse::Vec3 to{0.0f, 1.0f, 0.0f};
    constexpr ezse::Vec3 green{0.0f, 1.0f, 0.0f};

    // A line from a tick stays until the next tick, also over frames without a tick.
    {
        ezse::DebugDraw debugDraw{true};
        debugDraw.BeginTick();
        debugDraw.DrawLine(from, to, green);
        debugDraw.EndTick();
        Check(countVertices(debugDraw) == 2, "DebugDraw: a line from a tick has two vertices");
        debugDraw.EndFrame(0.016f);
        Check(countVertices(debugDraw) == 2,
              "DebugDraw: a line from a tick stays after the end of the frame");
        debugDraw.BeginTick();
        debugDraw.EndTick();
        Check(countVertices(debugDraw) == 0,
              "DebugDraw: a line from a tick is gone after the next tick");
    }

    // A line from a frame stays only that frame.
    {
        ezse::DebugDraw debugDraw{true};
        debugDraw.DrawLine(from, to, green);
        Check(countVertices(debugDraw) == 2, "DebugDraw: a line from a frame has two vertices");
        debugDraw.EndFrame(0.016f);
        Check(countVertices(debugDraw) == 0, "DebugDraw: a line from a frame is gone after it");
    }

    // A timed line counts down with the frame time, also across ticks.
    {
        ezse::DebugDraw debugDraw{true};
        debugDraw.BeginTick();
        debugDraw.DrawLine(from, to, green, 0.5f);
        debugDraw.EndTick();
        debugDraw.EndFrame(0.3f);
        debugDraw.BeginTick();
        debugDraw.EndTick();
        Check(countVertices(debugDraw) == 2,
              "DebugDraw: a line of 0.5 s stays after 0.3 s and a new tick");
        debugDraw.EndFrame(0.3f);
        Check(countVertices(debugDraw) == 0, "DebugDraw: a line of 0.5 s is gone after 0.6 s");
    }

    // All three kinds at once are collected together.
    {
        ezse::DebugDraw debugDraw{true};
        debugDraw.DrawLine(from, to, green);
        debugDraw.DrawLine(from, to, green, 1.0f);
        debugDraw.BeginTick();
        debugDraw.DrawLine(from, to, green);
        debugDraw.EndTick();
        Check(countVertices(debugDraw) == 6, "DebugDraw: lines of all three kinds are collected");
    }

    // A box is 12 edges along the axes: every end is a corner, every corner has three edges, and
    // every edge changes only one coordinate (a diagonal would change two or three).
    {
        ezse::DebugDraw debugDraw{true};
        constexpr ezse::Vec3 center{1.0f, 2.0f, 3.0f};
        constexpr ezse::Vec3 halfExtents{0.5f, 1.0f, 2.0f};
        debugDraw.DrawBox(center, halfExtents, ezse::Quat{}, green);
        std::vector<ezse::LineVertex> vertices;
        debugDraw.CollectVertices(vertices);
        Check(vertices.size() == 24, "DebugDraw: a box has 12 lines");

        const auto isCorner = [&](const ezse::Vec3& p) {
            return NearlyEqual(std::abs(p.x - center.x), halfExtents.x) &&
                   NearlyEqual(std::abs(p.y - center.y), halfExtents.y) &&
                   NearlyEqual(std::abs(p.z - center.z), halfExtents.z);
        };
        // The corner as a number from 0 to 7: one bit per axis, set on the positive side.
        const auto cornerIndex = [&](const ezse::Vec3& p) {
            return (p.x > center.x ? 1 : 0) | (p.y > center.y ? 2 : 0) | (p.z > center.z ? 4 : 0);
        };
        bool allCorners = true;
        bool allAlongAnAxis = true;
        int edgesPerCorner[8] = {};
        for (std::size_t i = 0; i + 1 < vertices.size(); i += 2) {
            const ezse::Vec3& start = vertices[i].position;
            const ezse::Vec3& end = vertices[i + 1].position;
            allCorners = allCorners && isCorner(start) && isCorner(end);
            const int changed = (NearlyEqual(start.x, end.x) ? 0 : 1) +
                                (NearlyEqual(start.y, end.y) ? 0 : 1) +
                                (NearlyEqual(start.z, end.z) ? 0 : 1);
            allAlongAnAxis = allAlongAnAxis && changed == 1;
            ++edgesPerCorner[cornerIndex(start)];
            ++edgesPerCorner[cornerIndex(end)];
        }
        bool threePerCorner = true;
        for (int edges : edgesPerCorner) {
            threePerCorner = threePerCorner && edges == 3;
        }
        Check(allCorners, "DebugDraw: every end of a box line is a corner");
        Check(allAlongAnAxis, "DebugDraw: every box line runs along one axis");
        Check(threePerCorner, "DebugDraw: every corner of a box has three lines");
    }

    // A rotated box is the straight one with every end turned around the center.
    {
        constexpr ezse::Vec3 center{1.0f, 2.0f, 3.0f};
        constexpr ezse::Vec3 halfExtents{0.5f, 1.0f, 2.0f};
        const ezse::Quat rotation =
            ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
        ezse::DebugDraw straight{true};
        straight.DrawBox(center, halfExtents, ezse::Quat{}, green);
        std::vector<ezse::LineVertex> straightVertices;
        straight.CollectVertices(straightVertices);

        ezse::DebugDraw rotated{true};
        rotated.DrawBox(center, halfExtents, rotation, green, 0.5f);
        std::vector<ezse::LineVertex> rotatedVertices;
        rotated.CollectVertices(rotatedVertices);

        bool allTurned = rotatedVertices.size() == 24 && straightVertices.size() == 24;
        for (std::size_t i = 0; allTurned && i < rotatedVertices.size(); ++i) {
            const ezse::Vec3 offset = straightVertices[i].position - center;
            allTurned =
                NearlyEqual(rotatedVertices[i].position, center + ezse::Rotate(rotation, offset)) &&
                NearlyEqual(rotatedVertices[i].color, green);
        }
        Check(allTurned, "DebugDraw: a rotated box is the straight one turned around its center");

        rotated.EndFrame(0.3f);
        const std::size_t afterShort = countVertices(rotated);
        rotated.EndFrame(0.3f);
        Check(afterShort == 24 && countVertices(rotated) == 0,
              "DebugDraw: a rotated box stays for its duration");
    }

    // A sphere is three rings: every end lies at the radius from the center, in one of the
    // planes XY, XZ or YZ through it.
    {
        ezse::DebugDraw debugDraw{true};
        constexpr ezse::Vec3 center{1.0f, 2.0f, 3.0f};
        constexpr float radius = 1.5f;
        debugDraw.DrawSphere(center, radius, green);
        std::vector<ezse::LineVertex> vertices;
        debugDraw.CollectVertices(vertices);
        Check(vertices.size() == 3 * ezse::DebugDraw::c_sphereSegments * 2,
              "DebugDraw: a sphere has three rings of c_sphereSegments lines");

        bool allOnTheSphere = true;
        bool allInARing = true;
        for (const ezse::LineVertex& vertex : vertices) {
            const ezse::Vec3 offset = vertex.position - center;
            allOnTheSphere = allOnTheSphere && NearlyEqual(ezse::Length(offset), radius);
            allInARing = allInARing && (NearlyEqual(offset.x, 0.0f) ||
                                        NearlyEqual(offset.y, 0.0f) || NearlyEqual(offset.z, 0.0f));
        }
        Check(allOnTheSphere, "DebugDraw: every end of a sphere line lies at the radius");
        Check(allInARing, "DebugDraw: every end of a sphere line lies in the plane of a ring");
    }

    // A capsule is two rings, four half rings and four lines along the side: every end lies at
    // the radius from the core, and the half rings reach the radius past each end of the core.
    {
        ezse::DebugDraw debugDraw{true};
        constexpr ezse::Vec3 center{1.0f, 2.0f, 3.0f};
        constexpr float halfHeight = 0.8f;
        constexpr float radius = 0.5f;
        const ezse::Quat rotation =
            ezse::AxisAngle(ezse::Normalize(ezse::Vec3{1.0f, 2.0f, 3.0f}), 0.8f);
        debugDraw.DrawCapsule(center, halfHeight, radius, rotation, green, 0.5f);
        std::vector<ezse::LineVertex> vertices;
        debugDraw.CollectVertices(vertices);
        const std::size_t lineCount = 4 * ezse::DebugDraw::c_sphereSegments + 4;
        Check(vertices.size() == lineCount * 2,
              "DebugDraw: a capsule has two rings, four half rings and four side lines");

        const ezse::Vec3 axis = ezse::Rotate(rotation, ezse::Vec3::Up);
        bool allAtRadius = true;
        float highest = -std::numeric_limits<float>::max();
        float lowest = std::numeric_limits<float>::max();
        for (const ezse::LineVertex& vertex : vertices) {
            const ezse::Vec3 offset = vertex.position - center;
            const float along = ezse::Dot(offset, axis);
            const ezse::Vec3 fromCore = offset - axis * std::clamp(along, -halfHeight, halfHeight);
            allAtRadius = allAtRadius && NearlyEqual(ezse::Length(fromCore), radius);
            highest = std::max(highest, along);
            lowest = std::min(lowest, along);
        }
        Check(allAtRadius,
              "DebugDraw: every end of a capsule line lies at the radius from the core");
        Check(NearlyEqual(highest, halfHeight + radius) &&
                  NearlyEqual(lowest, -(halfHeight + radius)),
              "DebugDraw: a capsule reaches its radius past each end of its core, along its axis");

        debugDraw.EndFrame(0.3f);
        const std::size_t afterShort = countVertices(debugDraw);
        debugDraw.EndFrame(0.3f);
        Check(afterShort == lineCount * 2 && countVertices(debugDraw) == 0,
              "DebugDraw: a capsule stays for its duration");
    }

    // Disabled (headless): nothing is kept.
    {
        ezse::DebugDraw debugDraw{false};
        debugDraw.DrawLine(from, to, green);
        debugDraw.DrawLine(from, to, green, 1.0f);
        debugDraw.DrawBox(from, to, ezse::Quat{}, green);
        debugDraw.DrawSphere(from, 1.0f, green);
        debugDraw.DrawCapsule(from, 1.0f, 0.5f, ezse::Quat{}, green);
        Check(countVertices(debugDraw) == 0, "DebugDraw: a disabled DebugDraw keeps nothing");
    }

    // A headless Engine has one, disabled, so the simulation can draw without checking.
    {
        std::unique_ptr<ezse::Engine> engine = ezse::Engine::Create({.window = std::nullopt});
        if (engine) {
            engine->GetDebugDraw().DrawLine(from, to, green);
            Check(countVertices(engine->GetDebugDraw()) == 0,
                  "DebugDraw: the DebugDraw of a headless Engine draws nothing");
        } else {
            Check(false, "DebugDraw: a headless Engine can be created");
        }
    }
}

// A headless Engine at 60 ticks with one character of 1.8 m high, for the tests of the
// CharacterMovementSystem. Standing on a floor at height 0, its center is at 0.91 m.
struct CharacterTest {
    std::unique_ptr<ezse::Engine> engine;
    ezse::Entity character;

    explicit CharacterTest(const ezse::Vec3& position)
        : engine(ezse::Engine::Create({.window = std::nullopt, .ticksPerSecond = 60})) {
        ezse::World& world = engine->GetWorld();
        world.AddSystem<ezse::CharacterMovementSystem>(
            ezse::SimulationGroup::Update,
            ezse::MakeSignature<ezse::Transform, ezse::Collider, ezse::Velocity,
                                ezse::CharacterController>(),
            world.GetResource<ezse::PhysicsScene>());
        character = world.CreateEntity();
        world.AddComponent(character, ezse::Transform{.position = position});
        world.AddComponent(character,
                           ezse::Collider{ezse::Capsule{.halfHeight = 0.6f, .radius = 0.3f}});
        world.AddComponent(character, ezse::Velocity{});
        world.AddComponent(character, ezse::CharacterController{});
    }

    void AddBox(const ezse::Vec3& center, const ezse::Vec3& halfExtents,
                const ezse::Quat& rotation = {}) {
        ezse::World& world = engine->GetWorld();
        const ezse::Entity box = world.CreateEntity();
        world.AddComponent(box, ezse::Transform{.position = center, .rotation = rotation});
        world.AddComponent(box, ezse::Collider{ezse::Box{.halfExtents = halfExtents}});
    }

    void Step(int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            engine->Step();
        }
    }

    ezse::Vec3 Position() {
        return engine->GetWorld().GetComponent<ezse::Transform>(character).position;
    }
    ezse::Vec3& Velocity() {
        return engine->GetWorld().GetComponent<ezse::Velocity>(character).linear;
    }
    ezse::CharacterController& Controller() {
        return engine->GetWorld().GetComponent<ezse::CharacterController>(character);
    }
};

void TestCharacterFall() {
    CharacterTest test({0.0f, 100.0f, 0.0f});
    test.Step(1);
    constexpr float gravityPerTick = 9.81f / 60.0f;
    Check(std::abs(test.Velocity().y + gravityPerTick) < 0.001f &&
              std::abs(test.Position().y - (100.0f - gravityPerTick / 60.0f)) < 0.001f,
          "CharacterMovement: in the air, gravity speeds it up and moves it down");
    test.Step(400);
    Check(test.Velocity().y == -50.0f && !test.Controller().grounded,
          "CharacterMovement: it falls no faster than maxFallSpeed");

    CharacterTest landing({0.0f, 3.0f, 0.0f});
    landing.AddBox({0.0f, -0.5f, 0.0f}, {20.0f, 0.5f, 20.0f});
    landing.Step(120);
    Check(landing.Controller().grounded && std::abs(landing.Position().y - 0.91f) < 0.005f,
          "CharacterMovement: it lands on the floor and is on the ground");
    Check(landing.Velocity().y == 0.0f,
          "CharacterMovement: on the ground, its velocity has no vertical part");
}

void TestCharacterWalk() {
    CharacterTest test({0.0f, 0.91f, 0.0f});
    test.AddBox({0.0f, -0.5f, 0.0f}, {20.0f, 0.5f, 20.0f});
    test.AddBox({5.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 20.0f});
    test.Step(1);
    test.Velocity() = {3.0f, 0.0f, 1.0f};
    test.Step(60);
    Check(std::abs(test.Position().x - 3.0f) < 0.01f && std::abs(test.Position().z - 1.0f) < 0.01f,
          "CharacterMovement: it walks at its velocity, and its own Collider is not in the way");
    test.Step(60);
    Check(test.Position().x < 3.7f && std::abs(test.Position().z - 2.0f) < 0.01f &&
              std::abs(test.Velocity().x) < 0.001f && std::abs(test.Velocity().z - 1.0f) < 0.001f,
          "CharacterMovement: a wall takes the velocity into it, and leaves the rest");
}

void TestCharacterSlope() {
    // A slope of 30 degrees through the origin, rising along +X.
    constexpr float angle = std::numbers::pi_v<float> / 6.0f;
    const ezse::Vec3 normal{-std::sin(angle), std::cos(angle), 0.0f};
    CharacterTest test({0.0f, 1.0f, 0.0f});
    test.AddBox(normal * -0.5f, {20.0f, 0.5f, 20.0f}, ezse::AxisAngle({0.0f, 0.0f, 1.0f}, angle));
    test.Step(30);
    const float startHeight = test.Position().y;
    test.Velocity() = {3.0f, 0.0f, 0.0f};
    test.Step(1);
    Check(test.Controller().grounded && test.Position().y > startHeight &&
              test.Velocity().y == 0.0f,
          "CharacterMovement: walking up a slope adds no vertical velocity");
    Check(ezse::Length(test.Controller().groundNormal - normal) < 0.001f,
          "CharacterMovement: the controller keeps the normal of the slope");
}

void TestCharacterJump() {
    CharacterTest test({0.0f, 0.91f, 0.0f});
    test.AddBox({0.0f, -0.5f, 0.0f}, {20.0f, 0.5f, 20.0f});
    test.Step(1);
    Check(test.Controller().grounded,
          "CharacterMovement: placed on the floor, it is on the ground");

    test.Velocity().y = 4.0f;
    test.Controller().grounded = false;
    test.Step(1);
    Check(!test.Controller().grounded && test.Position().y > 0.95f,
          "CharacterMovement: a jump leaves the ground");

    float highest = 0.0f;
    for (int tick = 0; tick < 60; ++tick) {
        test.Step(1);
        highest = std::max(highest, test.Position().y);
    }
    // Speed squared over twice the gravity: 0.815 m above the start.
    Check(std::abs(highest - (0.91f + 0.815f)) < 0.05f,
          "CharacterMovement: a jump reaches the height that belongs to its speed");
    Check(test.Controller().grounded && std::abs(test.Position().y - 0.91f) < 0.005f,
          "CharacterMovement: after a jump it lands again");
}

void TestColliderDrawSystem() {
    ezse::World world;
    world.RegisterComponent<ezse::Transform>();
    world.RegisterComponent<ezse::Collider>();
    ezse::DebugDraw debugDraw{true};
    ezse::ColliderDrawSystem& system = world.AddSystem<ezse::ColliderDrawSystem>(
        ezse::SimulationGroup::PreUpdate, ezse::MakeSignature<ezse::Transform, ezse::Collider>(),
        debugDraw);
    Check(!system.IsEnabled(), "ColliderDraw: it is off by default");
    // Runs one tick and gives the lines it left.
    const auto tick = [&world, &debugDraw]() {
        debugDraw.BeginTick();
        world.Update(ezse::SystemPhase::Simulation, 1.0f / 30.0f);
        debugDraw.EndTick();
        std::vector<ezse::LineVertex> vertices;
        debugDraw.CollectVertices(vertices);
        return vertices;
    };
    // How far the lines reach from center along each axis.
    const auto reach = [](const std::vector<ezse::LineVertex>& vertices, const ezse::Vec3& center) {
        ezse::Vec3 result;
        for (const ezse::LineVertex& vertex : vertices) {
            result.x = std::max(result.x, std::abs(vertex.position.x - center.x));
            result.y = std::max(result.y, std::abs(vertex.position.y - center.y));
            result.z = std::max(result.z, std::abs(vertex.position.z - center.z));
        }
        return result;
    };

    constexpr ezse::Vec3 position{5.0f, 1.0f, -3.0f};
    const ezse::Entity entity = world.CreateEntity();
    world.AddComponent(entity, ezse::Transform{.position = position, .scale = {2.0f, 2.0f, 2.0f}});
    system.SetEnabled(true);
    Check(tick().empty(), "ColliderDraw: an entity without a Collider is not drawn");

    world.AddComponent(entity, ezse::Collider{ezse::Box{.halfExtents = {1.0f, 2.0f, 3.0f}}});
    system.SetEnabled(false);
    Check(!system.IsEnabled() && tick().empty(), "ColliderDraw: switched off, it draws nothing");
    system.SetEnabled(true);
    const std::vector<ezse::LineVertex> box = tick();
    Check(box.size() == 24 &&
              ezse::Length(reach(box, position) - ezse::Vec3{2.02f, 4.02f, 6.02f}) < 0.001f,
          "ColliderDraw: a box is drawn where the Transform puts it, a little larger");
    Check(std::all_of(box.begin(), box.end(),
                      [](const ezse::LineVertex& vertex) {
                          return ezse::Length(vertex.color - ezse::Vec3{0.0f, 1.0f, 0.0f}) == 0.0f;
                      }),
          "ColliderDraw: the lines are green");

    world.GetComponent<ezse::Collider>(entity).shape = ezse::Sphere{.radius = 0.5f};
    Check(ezse::Length(reach(tick(), position) - ezse::Vec3{1.02f, 1.02f, 1.02f}) < 0.001f,
          "ColliderDraw: a sphere is drawn, a little larger");

    world.GetComponent<ezse::Collider>(entity).shape =
        ezse::Capsule{.halfHeight = 0.6f, .radius = 0.3f};
    Check(ezse::Length(reach(tick(), position) - ezse::Vec3{0.62f, 1.82f, 0.62f}) < 0.001f,
          "ColliderDraw: a capsule is drawn, a little larger");
}

// The box of the entity in the world. It must have a Collider with a Box.
ezse::Box WorldBox(ezse::World& world, ezse::Entity entity) {
    return std::get<ezse::Box>(ezse::WorldShape(world.GetComponent<ezse::Collider>(entity),
                                                world.GetComponent<ezse::Transform>(entity)));
}

// Whether box is the triangle of MakeGltf placed by transform: its bounds run from (0, 0, 0) to
// (1, 1, 0).
bool IsTriangleBox(const ezse::Box& box, const ezse::Transform& transform) {
    const ezse::Box expected = std::get<ezse::Box>(ezse::WorldShape(
        ezse::Collider{ezse::Box{.center = {0.5f, 0.5f, 0.0f}, .halfExtents = {0.5f, 0.5f, 0.0f}}},
        transform));
    // Turned the same way: the axes of both boxes point the same way.
    return ezse::Length(box.center - expected.center) < 0.001f &&
           ezse::Length(box.halfExtents - expected.halfExtents) < 0.001f &&
           ezse::Length(ezse::Rotate(box.rotation, ezse::Vec3::Right) -
                        ezse::Rotate(expected.rotation, ezse::Vec3::Right)) < 0.001f &&
           ezse::Length(ezse::Rotate(box.rotation, ezse::Vec3::Up) -
                        ezse::Rotate(expected.rotation, ezse::Vec3::Up)) < 0.001f;
}

void TestLoadLevel() {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "ezse-engine-tests-level";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    // The collider of Turned comes first in the file, and Turned is moved, turned 90 degrees
    // around Y and scaled. Mesh 1 has two submeshes.
    WriteTextFile(directory / "level.gltf", MakeGltf(R"(,
        "meshes": [
            {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]},
            {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}},
                            {"attributes": {"POSITION": 0, "NORMAL": 1}}]}],
        "nodes": [
            {"name": "UBX_Turned", "mesh": 0, "translation": [4, 1, -2], "scale": [3, 2, 1]},
            {"name": "Turned", "mesh": 0, "translation": [5, 0, 0],
             "rotation": [0, 0.7071068, 0, 0.7071068], "scale": [2, 2, 2]},
            {"name": "Parts", "mesh": 1, "translation": [0, 7, 0]},
            {"name": "UBX_Parts", "mesh": 0, "translation": [0, 7, 0]},
            {"name": "UBX_Alone", "mesh": 0, "translation": [-8, 0, 1],
             "rotation": [0, 0.7071068, 0, 0.7071068]}
        ])"));

    std::unique_ptr<ezse::Engine> engine = ezse::Engine::Create({.window = std::nullopt});
    if (!engine) {
        Check(false, "LoadLevel: a headless Engine is created");
        return;
    }
    engine->GetFileSystem().MountDirectory(directory, "test");
    ezse::World& world = engine->GetWorld();
    const ezse::Query& placed = world.AddQuery(ezse::MakeSignature<ezse::Transform>());
    const ezse::Query& solid =
        world.AddQuery(ezse::MakeSignature<ezse::Transform, ezse::Collider>());
    const ezse::Query& drawn = world.AddQuery(ezse::MakeSignature<ezse::MeshRenderer>());

    std::cout << "(the next check logs an error on purpose)\n";
    Check(!ezse::LoadLevel(*engine, "test/missing.gltf") && placed.GetEntities().empty(),
          "LoadLevel: a file that is not there gives nothing and no entities");

    const std::optional<ezse::Level> level = ezse::LoadLevel(*engine, "test/level.gltf");
    Check(level && level->markers.empty(), "LoadLevel: a level loads without a window");
    Check(placed.GetEntities().size() == 4,
          "LoadLevel: an entity per submesh, and one for a collider without an object");
    Check(solid.GetEntities().size() == 3, "LoadLevel: each UBX_ node becomes one Collider");
    Check(drawn.GetEntities().empty(), "LoadLevel: headless, nothing gets a MeshRenderer");

    // Each Collider by the position of its entity.
    bool foundTurned = false;
    bool foundParts = false;
    bool foundAlone = false;
    const ezse::Quat turned = ezse::AxisAngle(ezse::Vec3::Up, std::numbers::pi_v<float> / 2.0f);
    for (const ezse::Entity entity : solid.GetEntities()) {
        const ezse::Vec3 position = world.GetComponent<ezse::Transform>(entity).position;
        const ezse::Box box = WorldBox(world, entity);
        if (NearlyEqual(position, {5.0f, 0.0f, 0.0f})) {
            foundTurned =
                IsTriangleBox(box, {.position = {4.0f, 1.0f, -2.0f}, .scale = {3.0f, 2.0f, 1.0f}});
        } else if (NearlyEqual(position, {0.0f, 7.0f, 0.0f})) {
            foundParts = IsTriangleBox(box, {.position = {0.0f, 7.0f, 0.0f}});
        } else if (NearlyEqual(position, {-8.0f, 0.0f, 1.0f})) {
            foundAlone = IsTriangleBox(box, {.position = {-8.0f, 0.0f, 1.0f}, .rotation = turned});
        }
    }
    Check(foundTurned, "LoadLevel: the collider of a turned and scaled object lies where the file "
                       "puts it, on the entity of the object");
    Check(foundParts, "LoadLevel: an object with two submeshes gets one collider");
    Check(foundAlone, "LoadLevel: a collider without an object is placed like its node");

    std::filesystem::remove_all(directory, error);
}

void TestLoadLevelMarkers() {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "ezse-engine-tests-markers";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    WriteTextFile(directory / "level.gltf", MakeGltf(std::string(c_gltfOneMesh) + R"(,
        "nodes": [
            {"name": "SPAWN_A", "mesh": 0, "translation": [1, 2, 3],
             "rotation": [0, 0.7071068, 0, 0.7071068], "scale": [2, 2, 2]},
            {"name": "Floor", "mesh": 0},
            {"name": "SPAWN_B", "mesh": 0},
            {"name": "GOAL_A", "mesh": 0}
        ])"));

    std::unique_ptr<ezse::Engine> engine = ezse::Engine::Create({.window = std::nullopt});
    if (!engine) {
        Check(false, "LoadLevel: a headless Engine is created for the markers");
        return;
    }
    engine->GetFileSystem().MountDirectory(directory, "test");
    const ezse::Query& placed = engine->GetWorld().AddQuery(ezse::MakeSignature<ezse::Transform>());

    const std::vector<std::string_view> spawns{"SPAWN_"};
    const std::optional<ezse::Level> level = ezse::LoadLevel(*engine, "test/level.gltf", spawns);
    Check(level && level->markers.size() == 2 && level->markers[0].name == "SPAWN_A" &&
              level->markers[1].name == "SPAWN_B",
          "LoadLevel: nodes with the prefix come back as markers, with their names");
    Check(placed.GetEntities().size() == 2,
          "LoadLevel: a marker gets no entity, a node with another prefix does");
    if (level && level->markers.size() == 2) {
        // The middle of the bottom of the triangle is (0.5, 0, 0): scaled by 2 and turned from +X
        // to -Z.
        const ezse::Transform& transform = level->markers[0].transform;
        Check(ezse::Length(transform.position - ezse::Vec3{1.0f, 2.0f, 2.0f}) < 0.001f,
              "LoadLevel: a marker lies at the middle of the bottom of its mesh");
        Check(ezse::Length(ezse::Rotate(transform.rotation, ezse::Vec3::Right) -
                           ezse::Vec3::Forward) < 0.001f,
              "LoadLevel: a marker is turned like its node");
        Check(NearlyEqual(transform.scale, {1.0f, 1.0f, 1.0f}),
              "LoadLevel: a marker does not take over the scale");
    }

    const std::vector<std::string_view> both{"SPAWN_", "GOAL_"};
    const std::optional<ezse::Level> withGoal = ezse::LoadLevel(*engine, "test/level.gltf", both);
    Check(withGoal && withGoal->markers.size() == 3, "LoadLevel: several prefixes work together");

    std::filesystem::remove_all(directory, error);
}

int main() {
    TestModelMatrix();
    TestCameraView();
    TestWorldMatrixPositionForward();
    TestComponentDefaults();
    TestDecodeImage();
    TestParseObj();
    TestParseGltf();
    TestParseGltfNodes();
    TestValidateMeshData();
    TestLoadSceneData();
    TestResourceCache();
    TestInterpolationHistory();
    TestInterpolate();
    TestWorldMatrixSystem();
    TestHeadlessEngine();
    TestEngineStep();
    TestHeadlessRun();
    TestInputState();
    TestTickInput();
    TestEngineInputHeadless();
    TestDebugDraw();
    TestWorldShape();
    TestPhysicsSyncSystem();
    TestPhysicsSyncReuse();
    TestEnginePhysics();
    TestCharacterFall();
    TestCharacterWalk();
    TestCharacterSlope();
    TestCharacterJump();
    TestColliderDrawSystem();
    TestLoadLevel();
    TestLoadLevelMarkers();

    std::cout << failureCount << " check(s) failed\n";
    return failureCount == 0 ? 0 : 1;
}
