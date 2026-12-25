#pragma once

// FH Ensemble Player - Vektoren und Lagen für die 3D-Bühne. Meter; x nach rechts, y nach oben, z zum Publikum.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ens::v3
{
    struct V3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        V3 operator+ (V3 o) const      { return { x + o.x, y + o.y, z + o.z }; }
        V3 operator- (V3 o) const      { return { x - o.x, y - o.y, z - o.z }; }
        V3 operator* (float s) const   { return { x * s, y * s, z * s }; }
        V3 operator* (V3 o) const      { return { x * o.x, y * o.y, z * o.z }; }
        V3 operator-() const           { return { -x, -y, -z }; }
        V3& operator+= (V3 o)          { x += o.x; y += o.y; z += o.z; return *this; }
    };

    inline float dot (V3 a, V3 b)      { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline V3 cross (V3 a, V3 b)       { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline float length (V3 a)         { return std::sqrt (dot (a, a)); }
    inline V3 unit (V3 a)              { const float l = length (a); return l > 1.0e-8f ? a * (1.0f / l) : V3 { 0.0f, 1.0f, 0.0f }; }
    inline V3 mix (V3 a, V3 b, float t) { return a + (b - a) * t; }
    inline float clamp01 (float v)     { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

    constexpr float pi = 3.14159265f, rad = pi / 180.0f;

    /** Lage: drei Achsen (mit Größe) und Ort. */
    struct M34
    {
        V3 a { 1.0f, 0.0f, 0.0f }, b { 0.0f, 1.0f, 0.0f }, c { 0.0f, 0.0f, 1.0f }, t;

        V3 dir (V3 v) const            { return a * v.x + b * v.y + c * v.z; }
        V3 point (V3 v) const          { return dir (v) + t; }
        M34 operator* (const M34& o) const { return { dir (o.a), dir (o.b), dir (o.c), point (o.t) }; }

        static M34 move (V3 p)         { M34 m; m.t = p; return m; }
        static M34 scale (V3 s)        { return { { s.x, 0, 0 }, { 0, s.y, 0 }, { 0, 0, s.z }, {} }; }

        /** Drehung um x, y, z (Bogenmaß), Reihenfolge X * Y * Z. */
        static M34 euler (float rx, float ry, float rz)
        {
            const float cx = std::cos (rx), sx = std::sin (rx), cy = std::cos (ry), sy = std::sin (ry), cz = std::cos (rz), sz = std::sin (rz);
            M34 m;
            m.a = { cy * cz, cx * sz + sx * sy * cz, sx * sz - cx * sy * cz };
            m.b = { -cy * sz, cx * cz - sx * sy * sz, sx * cz + cx * sy * sz };
            m.c = { sy, -sx * cy, cx * cy };
            return m;
        }
    };

    /** Fester Zufall: gleicher Start, gleiches Bild. */
    struct Rng
    {
        int64_t s;
        explicit Rng (int seed) : s (seed) {}
        float operator()()             { s = (s * 16807) % 2147483647; return (float) ((double) s / 2147483647.0); }
    };

    /** Farbe "#rrggbb" als sRGB 0..1 oder in linearem Licht. */
    inline float toLinear (float c)    { return c <= 0.04045f ? c / 12.92f : std::pow ((c + 0.055f) / 1.055f, 2.4f); }
    inline float toSrgb (float c)      { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow (c, 1.0f / 2.4f) - 0.055f; }
    inline V3 linear (uint32_t rgb)
    {
        return { toLinear ((float) ((rgb >> 16) & 255) / 255.0f), toLinear ((float) ((rgb >> 8) & 255) / 255.0f), toLinear ((float) (rgb & 255) / 255.0f) };
    }
}
