#include "Light.h"
#include <array>

namespace ens::v3
{
    namespace
    {
        /** Leuchtflächen der Umgebung: machen den Glanz auf Blech und Lack und etwas warmes Grundlicht. */
        struct Panel { V3 dir, light; float solid; };       // Richtung, Leuchtdichte, Raumwinkel
        const Panel panels[4] = {
            { unit ({ 0.0f, 6.0f, 2.0f }),  { 6.0f, 4.6f, 3.0f },   0.30f },
            { unit ({ -6.0f, 2.0f, 1.0f }), { 3.0f, 2.0f, 1.2f },   0.12f },
            { unit ({ 6.0f, 2.0f, 1.0f }),  { 3.0f, 2.0f, 1.2f },   0.12f },
            { unit ({ 0.0f, 1.0f, 8.0f }),  { 0.5f, 0.55f, 0.7f },  0.46f } };
        const V3 around { 0.0232f, 0.0116f, 0.0060f };

        V3 environmentLight (V3 n)
        {
            V3 e = around * pi;
            for (const auto& p : panels)
                e += p.light * (p.solid * std::max (0.0f, dot (n, p.dir)));
            return e;
        }

        V3 environmentMirror (V3 r, float roughness)
        {
            V3 e = around;
            for (const auto& p : panels)
            {
                const float own = p.solid / pi, blur = own + 0.9f * roughness * roughness;
                const float angle2 = 2.0f * (1.0f - dot (r, p.dir));
                const float x = angle2 / blur;
                if (x < 7.0f)
                    e += p.light * (std::exp (-x) * own / blur);
            }
            return e;
        }

        float power (float d, float exponent)       { return std::exp (-exponent * std::log (d)); }

        float window (float d, float reach)
        {
            const float q = d / reach, w = clamp01 (1.0f - q * q * q * q);
            return w * w;
        }

        struct SrgbTable
        {
            std::array<uint8_t, 4097> v;
            SrgbTable()
            {
                for (size_t i = 0; i < v.size(); ++i)
                    v[i] = (uint8_t) (255.0f * toSrgb ((float) i / 4096.0f) + 0.5f);
            }
        };
        const SrgbTable srgb;
    }

    void ShadowMap::begin (V3 pos, V3 target, float angle)
    {
        frame.setSize (size, size);
        std::fill (frame.depth.begin(), frame.depth.end(), 0.0f);
        cam = Camera::look (pos, target, std::min (2.0f * angle / rad, 150.0f), size, size);
    }

    float ShadowMap::lit (V3 p, V3 normal, bool wide) const
    {
        const V3 s = cam.project (p + normal * 0.035f);
        if (s.z < Camera::nearest)
            return 1.0f;
        const int x = (int) s.x, y = (int) s.y, r = wide ? 2 : 1;
        if (x < r || y < r || x >= size - r || y >= size - r)
            return 1.0f;
        const float mine = 1.0f / s.z * 1.0035f;
        int open = 0;
        for (int j = -r; j <= r; ++j)
        {
            const float* row = frame.depth.data() + (size_t) (y + j) * (size_t) size + x;
            for (int i = -r; i <= r; ++i)
                open += row[i] <= mine ? 1 : 0;
        }
        const int side = 2 * r + 1;
        return (float) open / (float) (side * side);
    }

    V3 Lights::shade (V3 p, V3 n, V3 v, const Material& m, float keyLit) const
    {
        if (m.unlit)
            return m.emissive;

        const V3 diffuse = m.albedo * ((1.0f - m.metalness) / pi);
        const V3 f0 = mix ({ 0.04f, 0.04f, 0.04f }, m.albedo, m.metalness);
        const float a = m.roughness * m.roughness, a2 = a * a, nv = std::max (0.02f, dot (n, v));

        V3 out = m.emissive;
        out += diffuse * mix (ground, sky, 0.5f * n.y + 0.5f);
        out += diffuse * environmentLight (n) * m.environment;
        {
            const float edge = 1.0f - nv, e2 = edge * edge, rim5 = e2 * e2 * edge * (1.0f - m.roughness);
            const V3 r = n * (2.0f * dot (n, v)) - v;
            out += environmentMirror (r, m.roughness) * mix (f0, { 1.0f, 1.0f, 1.0f }, rim5) * m.environment;
        }

        const auto light = [&] (V3 l, V3 radiance)
        {
            const float nl = dot (n, l);
            if (nl <= 0.0f)
                return;
            const V3 h = unit (l + v);
            const float nh = std::max (0.0f, dot (n, h)), lh = clamp01 (dot (l, h));
            const float q = nh * nh * (a2 - 1.0f) + 1.0f, d = a2 / (pi * q * q);
            const float gv = nl * std::sqrt (a2 + (1.0f - a2) * nv * nv), gl = nv * std::sqrt (a2 + (1.0f - a2) * nl * nl);
            const float g = 0.5f / std::max (1.0e-4f, gv + gl);
            const float s = 1.0f - lh, s2 = s * s;
            const V3 f = mix (f0, { 1.0f, 1.0f, 1.0f }, s2 * s2 * s);
            out += (diffuse + f * (d * g)) * radiance * nl;
        };

        const auto spot = [&] (const SpotLight& s, float seen)
        {
            if (s.intensity <= 0.0f || seen <= 0.0f)
                return;
            const V3 to = s.pos - p;
            const float d = length (to);
            const V3 l = to * (1.0f / std::max (0.01f, d));
            const float c = -dot (l, s.dir);
            if (c <= s.cosOuter)
                return;
            const float t = clamp01 ((c - s.cosOuter) / (s.cosInner - s.cosOuter));
            light (l, s.colour * (s.intensity * seen * t * t * (3.0f - 2.0f * t) * power (std::max (0.1f, d), s.decay) * window (d, s.reach)));
        };
        spot (key, keyLit);
        spot (fill, 1.0f);
        spot (rim, 1.0f);
        spot (focus, 1.0f);

        for (int i = 0; i < numPoints; ++i)
        {
            const auto& q = points[i];
            const V3 to = q.pos - p;
            const float d = length (to);
            if (d < q.reach)
                light (to * (1.0f / std::max (0.01f, d)), q.colour * (q.intensity * power (std::max (0.1f, d), q.decay) * window (d, q.reach)));
        }
        return out;
    }

    uint32_t toScreen (V3 c)
    {
        // Filmkurve nach S. Hill (ACES-Näherung), Belichtung wie im Entwurf
        constexpr float exposure = 0.92f / 0.6f;
        c = c * exposure;
        const V3 a { 0.59719f * c.x + 0.35458f * c.y + 0.04823f * c.z, 0.07600f * c.x + 0.90834f * c.y + 0.01566f * c.z, 0.02840f * c.x + 0.13383f * c.y + 0.83777f * c.z };
        const auto curve = [] (float x) { return (x * (x + 0.0245786f) - 0.000090537f) / (x * (0.983729f * x + 0.4329510f) + 0.238081f); };
        const V3 b { curve (a.x), curve (a.y), curve (a.z) };
        const float r = 1.60475f * b.x - 0.53108f * b.y - 0.07367f * b.z, g = -0.10208f * b.x + 1.10813f * b.y - 0.00605f * b.z, u = -0.00327f * b.x - 0.07276f * b.y + 1.07602f * b.z;
        const auto code = [] (float x) { return (uint32_t) srgb.v[(size_t) (4096.0f * clamp01 (x))]; };
        return 0xff000000u | (code (r) << 16) | (code (g) << 8) | code (u);
    }
}
