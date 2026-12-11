#pragma once

namespace ezse {

// A point, a direction or a color (red, green and blue in x, y and z). In the world, +Y is up and
// a camera or light looks along its own -Z (right-handed, as in OpenGL).
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    // The six directions of the world, each of length 1. Forward is -Z, the way a camera or light
    // looks, and Right is +X when looking forward with Up above.
    static const Vec3 Up;
    static const Vec3 Down;
    static const Vec3 Right;
    static const Vec3 Left;
    static const Vec3 Forward;
    static const Vec3 Back;
};

// Defined after the struct: inside it Vec3 is not complete yet, so they cannot be constexpr there.
inline constexpr Vec3 Vec3::Up{0.0f, 1.0f, 0.0f};
inline constexpr Vec3 Vec3::Down{0.0f, -1.0f, 0.0f};
inline constexpr Vec3 Vec3::Right{1.0f, 0.0f, 0.0f};
inline constexpr Vec3 Vec3::Left{-1.0f, 0.0f, 0.0f};
inline constexpr Vec3 Vec3::Forward{0.0f, 0.0f, -1.0f};
inline constexpr Vec3 Vec3::Back{0.0f, 0.0f, 1.0f};

// Part by part; a vector times a number scales its length.
Vec3 operator+(const Vec3& a, const Vec3& b);
Vec3 operator-(const Vec3& a, const Vec3& b);
Vec3 operator-(const Vec3& a);
Vec3 operator*(const Vec3& vec, float scalar);

// A vector perpendicular to both a and b, with length |a| * |b| * sin(angle); zero when a and b
// are parallel. The direction follows the right-hand rule: Cross(X, Y) is Z, and
// Cross(b, a) is -Cross(a, b).
Vec3 Cross(const Vec3& a, const Vec3& b);

// The dot product: a.x * b.x + a.y * b.y + a.z * b.z, which is |a| * |b| * cos(angle).
// For two vectors of length 1 it is the cosine of the angle between them.
float Dot(const Vec3& a, const Vec3& b);

// The length of the vector: sqrt(x*x + y*y + z*z).
float Length(const Vec3& vec);

// A vector in the same direction with length 1.
// A vector that is (nearly) zero has no direction; then the zero vector is returned.
Vec3 Normalize(const Vec3& vec);

// The point a fraction t of the way from a to b: a + (b - a) * t. t = 0 gives a, t = 1 gives b.
Vec3 Lerp(const Vec3& a, const Vec3& b, float t);

// Part by part: (a.x * b.x, a.y * b.y, a.z * b.z). Scales each axis of a by its own factor in b.
Vec3 Scale(const Vec3& a, const Vec3& b);

} // namespace ezse
