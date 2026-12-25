#include "Halls.h"
#include "Players.h"

using namespace juce;

namespace ens::v3
{
    namespace
    {
        enum class Wall { panel, slat, stone, baffle, plaster, brick, none };

        struct Info
        {
            float w, d, h;
            Wall wall;
            uint32_t col, ceiling, floor, stage, seat, glow;
            int balconies = 0;
            bool organ = false, coffer = false, clouds = false, columns = false, windows = false, pews = false, mics = false, booth = false,
                 flat = false, tall = false, beams = false, rig = false, tables = false, open = false;
            float chandelier = 0.0f;
        };

        // Kirche: ein Raster für alles. Joche von Wand zu Wand, Pfeiler neben der Bühne (halbe Breite 12,5) auf dem Boden.
        namespace nave
        {
            constexpr int bays = 9;
            constexpr float x = 13.5f, half = .45f;                 // Pfeilerreihe, halbe Dicke der Wand darüber
            constexpr float capital = 10.0f, arcade = 10.5f;        // Oberkante Schaft, Fuß der Bögen zwischen den Pfeilern
            constexpr float vault = 15.6f, top = 25.7f;             // Fuß und Scheitel des Gewölbes
            constexpr float aisle = 15.2f;                          // Decke der Seitenschiffe
        }

        Info infoOf (int hall)
        {
            switch (hall)
            {
                case hallAuditorium: { Info i { 32, 40, 13, Wall::slat, 0x6e4527, 0x3c281b, 0x2e2420, 0x9a6a3f, 0x1d3a66, 0xffe2b8 }; i.clouds = true; i.balconies = 1; return i; }
                case hallChurch:     { Info i { 36, 62, 26, Wall::stone, 0x978b78, 0x6f6657, 0x5d564c, 0x7a6348, 0x4a2c18, 0xffdca6 }; i.columns = i.windows = i.pews = true; return i; }
                case hallScoring:    { Info i { 30, 34, 11, Wall::baffle, 0x8a5a30, 0x24211f, 0x83532c, 0x8f5f35, 0x2a2326, 0xfff0d8 }; i.mics = i.booth = i.clouds = i.flat = true; return i; }
                case hallChamber:    { Info i { 27, 32, 11, Wall::plaster, 0xa99f8c, 0x6b4a30, 0x6a4327, 0x97683d, 0x2f4a3a, 0xffe0b0 }; i.tall = i.beams = true; i.chandelier = 0.6f; return i; }
                case hallClub:       { Info i { 27, 28, 7.6f, Wall::brick, 0x5e3427, 0x141214, 0x26221f, 0x4a3527, 0x2a2326, 0xff9d6a }; i.rig = i.tables = true; return i; }
                case hallOpenAir:    { Info i { 60, 70, 24, Wall::none, 0x6e4527, 0, 0x48682f, 0x8f633d, 0xe8e4da, 0xfff1d6 }; i.open = true; return i; }
                default:             { Info i { 30, 58, 19, Wall::panel, 0x7d4a28, 0xa8977b, 0x4a2614, 0xa06a3c, 0x7a1622, 0xffd9a0 }; i.organ = i.coffer = true; i.balconies = 2; i.chandelier = 1.0f; return i; }
            }
        }

        //--- Muster (gezeichnet auf 1024 x 1024 gedacht) --------------------------------
        Colour shaded (uint32_t rgb, float k)
        {
            const V3 c = linear (rgb) * k;
            return Colour::fromFloatRGBA (toSrgb (clamp01 (c.x)), toSrgb (clamp01 (c.y)), toSrgb (clamp01 (c.z)), 1.0f);
        }

        constexpr float T = 1024.0f;
        constexpr int textureSize = 512;

        Texture paint (const std::function<void (Graphics&)>& draw)
        {
            Image image (Image::ARGB, textureSize, textureSize, true, SoftwareImageType());
            {
                Graphics g (image);
                g.addTransform (AffineTransform::scale ((float) textureSize / T));
                draw (g);
            }
            Texture t;
            t.build (image);
            return t;
        }

        void planks (Graphics& g, uint32_t base, int rows, int seed)
        {
            Rng r (seed);
            const float ph = T / (float) rows;
            const Colour gap (0xff1c0f07);
            for (int y = 0; y < rows; ++y)
            {
                const float top = (float) y * ph;
                float x = -r() * T * 0.4f;
                while (x < T)
                {
                    const float len = T * (0.3f + r() * 0.35f);
                    g.setColour (shaded (base, 0.82f + r() * 0.34f));
                    g.fillRect (x, top, len, ph);
                    g.setColour (Colour (0xff1a0d05).withAlpha (0.10f));
                    for (int i = 0; i < 7; ++i)
                    {
                        const float yy = top + r() * ph;
                        Path p;
                        p.startNewSubPath (x, yy);
                        p.cubicTo (x + len * .3f, yy + 3 - r() * 6, x + len * .6f, yy + 3 - r() * 6, x + len, yy);
                        g.strokePath (p, PathStrokeType (1.0f));
                    }
                    g.setColour (gap.withAlpha (0.55f));
                    g.fillRect (x, top, 2.0f, ph);
                    x += len;
                }
                g.setColour (gap.withAlpha (0.5f));
                g.fillRect (0.0f, top, T, 2.0f);
            }
        }

        void wallPattern (Graphics& g, Wall style, uint32_t col)
        {
            Rng r (11);
            g.fillAll (shaded (col, 1.0f));
            if (style == Wall::panel)
            {
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 3; ++j)
                    {
                        const Rectangle<float> b ((float) i * T / 4 + 10, (float) j * T / 3 + 12, T / 4 - 20, T / 3 - 24);
                        g.setColour (shaded (col, 0.9f + r() * 0.2f));
                        g.fillRect (b);
                        g.setColour (shaded (col, 0.45f));
                        g.drawRect (b, 4.0f);
                        g.setColour (shaded (col, 1.55f));
                        g.drawRect (b.reduced (5.0f), 1.5f);
                        g.setColour (Colour (0xff120803).withAlpha (0.09f));
                        for (int k = 0; k < 22; ++k)
                        {
                            const float x = b.getX() + r() * b.getWidth();
                            g.drawLine (x, b.getY(), x + 4 - r() * 8, b.getBottom(), 1.0f);
                        }
                    }
            }
            else if (style == Wall::slat)
            {
                for (float x = 0; x < T; x += 16)
                {
                    g.setColour (shaded (col, 0.85f + r() * 0.35f));
                    g.fillRect (x, 0.0f, 11.0f, T);
                    g.setColour (shaded (col, 0.28f));
                    g.fillRect (x + 11, 0.0f, 5.0f, T);
                    g.setColour (shaded (col, 1.6f).withAlpha (.35f));
                    g.fillRect (x, 0.0f, 1.5f, T);
                }
            }
            else if (style == Wall::stone)
            {
                const float bh = T / 14;
                for (int j = 0; j < 14; ++j)
                    for (float x = -(float) (j % 2) * T / 12; x < T; x += T / 6)
                    {
                        g.setColour (shaded (col, 0.88f + r() * 0.2f));
                        g.fillRect (x, (float) j * bh, T / 6 - 2, bh - 2);
                    }
            }
            else if (style == Wall::plaster)
            {
                for (int i = 0; i < 260; ++i)
                {
                    g.setColour ((r() < .5f ? Colours::white : Colour (0xff3a2c1e)).withAlpha (.06f));
                    const float q = 8 + r() * 46;
                    g.fillEllipse (Rectangle<float> (2 * q, 2 * q).withCentre ({ r() * T, r() * T }));
                }
                const float wy = T * .70f;
                g.setColour (Colour (0xff4b2c18));
                g.fillRect (0.0f, wy, T, T - wy);
                for (int i = 0; i < 8; ++i)
                {
                    const Rectangle<float> b ((float) i * T / 8 + 10, wy + 22, T / 8 - 20, T - wy - 40);
                    g.setColour (Colour (0xff2b170b));
                    g.drawRect (b, 4.0f);
                    g.setColour (Colour (0xff7d4f2d));
                    g.drawRect (b.reduced (4.0f), 1.5f);
                }
                g.setColour (Colour (0xff6b4224));
                g.fillRect (0.0f, wy - 6, T, 12.0f);
                g.setColour (shaded (col, .72f));
                for (int i = 0; i < 2; ++i)
                    g.drawRect (Rectangle<float> ((float) i * T / 2 + 40, T * .12f, T / 2 - 80, T * .50f), 5.0f);
            }
            else if (style == Wall::brick)
            {
                for (int j = 0; j < 36; ++j)
                    for (float x = -(float) (j % 2) * T / 28; x < T; x += T / 14)
                    {
                        g.setColour (shaded (col, .7f + r() * .55f));
                        g.fillRect (x, (float) j * T / 36, T / 14 - 3, T / 36 - 3);
                    }
            }
            else if (style == Wall::baffle)
            {
                const float pw = T / 6;
                for (int i = 0; i < 6; ++i)
                    for (int j = 0; j < 3; ++j)
                    {
                        const bool wood = (i + j) % 2 != 0;
                        g.setColour (wood ? shaded (col, 1.05f) : Colour (0xff4a4743));
                        g.fillRect ((float) i * pw + 4, (float) j * T / 3 + 4, pw - 8, T / 3 - 8);
                        if (wood)
                        {
                            g.setColour (shaded (col, .55f));
                            for (int k = 0; k < 9; ++k)
                                g.fillRect ((float) i * pw + 4, (float) j * T / 3 + 10 + (float) k * T / 28, pw - 8, 2.0f);
                        }
                    }
            }

            // Lichtkegel der Wandleuchten, oben und unten dunkler
            for (int i = 0; i < 2; ++i)
            {
                const float x = T * (0.25f + (float) i * 0.5f);
                ColourGradient cone (Colour (0xffffd696).withAlpha (.42f), x, T * .56f, Colour (0xffffbe6e).withAlpha (0.0f), x, T * .56f + T * .50f, true);
                cone.addColour (.35, Colour (0xffffc478).withAlpha (.20f));
                g.setGradientFill (cone);
                g.fillRect (0.0f, 0.0f, T, T);
            }
            ColourGradient shadow (Colour (0xff080402).withAlpha (.62f), 0, 0, Colour (0xff080402).withAlpha (.30f), 0, T, false);
            shadow.addColour (.45, Colour (0xff080402).withAlpha (.10f));
            g.setGradientFill (shadow);
            g.fillRect (0.0f, 0.0f, T, T);
        }

        //--- Baukasten -------------------------------------------------------------------
        struct Builder
        {
            HallModel& m;

            int material (Material mat)
            {
                Surface s;
                s.material = mat;
                m.surfaces.push_back (s);
                return (int) m.surfaces.size() - 1;
            }
            int plain (uint32_t rgb, float roughness = .8f, float metalness = 0.0f, V3 emissive = {})
            {
                Material mat;
                mat.albedo = linear (rgb);
                mat.roughness = roughness;
                mat.metalness = metalness;
                mat.emissive = emissive;
                return material (mat);
            }
            int light (V3 colour)
            {
                Material mat;
                mat.unlit = true;
                mat.emissive = colour;
                return material (mat);
            }
            int textured (int texture, float roughness, V3 uAxis, float u0, V3 vAxis, float v0)
            {
                Surface s;
                s.material.roughness = roughness;
                s.texture = texture;
                s.uAxis = uAxis;
                s.u0 = u0;
                s.vAxis = vAxis;
                s.v0 = v0;
                m.surfaces.push_back (s);
                return (int) m.surfaces.size() - 1;
            }
            int texture (const std::function<void (Graphics&)>& draw)
            {
                m.textures.push_back (paint (draw));
                return (int) m.textures.size() - 1;
            }

            HallPoly& quad (V3 a, V3 b, V3 c, V3 d, int surface, bool casts = false, bool twoSided = false)
            {
                HallPoly p;
                p.p[0] = a;  p.p[1] = b;  p.p[2] = c;  p.p[3] = d;
                p.normal = unit (cross (b - a, d - a));
                if (length (d - a) < 1.0e-5f || length (b - a) < 1.0e-5f)
                    p.normal = unit (cross (c - b, d - b));
                p.surface = (uint16_t) surface;
                p.casts = casts;
                p.twoSided = twoSided;
                m.polys.push_back (p);
                return m.polys.back();
            }

            void box (float w, float h, float d, int surface, float x, float y, float z, float rx = 0, float ry = 0, float rz = 0, bool casts = true)
            {
                M34 k = M34::euler (rx, ry, rz);
                const V3 a = k.a * (.5f * w), b = k.b * (.5f * h), c = k.c * (.5f * d), o { x, y, z };
                quad (o + c - a - b, o + c + a - b, o + c + a + b, o + c - a + b, surface, casts);
                quad (o - c + a - b, o - c - a - b, o - c - a + b, o - c + a + b, surface, casts);
                quad (o + a + c - b, o + a - c - b, o + a - c + b, o + a + c + b, surface, casts);
                quad (o - a - c - b, o - a + c - b, o - a + c + b, o - a - c + b, surface, casts);
                quad (o + b - a + c, o + b + a + c, o + b + a - c, o + b - a - c, surface, casts);
                quad (o - b - a - c, o - b + a - c, o - b + a + c, o - b - a + c, surface, casts);
            }

            /** Stehender Zylinder. */
            void cylinder (float rTop, float rBottom, float h, int sides, int surface, float x, float y, float z, bool casts = true, bool cap = false)
            {
                for (int i = 0; i < sides; ++i)
                {
                    const float a = 2 * pi * (float) i / (float) sides, b = 2 * pi * (float) (i + 1) / (float) sides;
                    const V3 u { std::sin (a), 0, std::cos (a) }, v { std::sin (b), 0, std::cos (b) }, lo { x, y - .5f * h, z }, hi { x, y + .5f * h, z };
                    quad (lo + u * rBottom, lo + v * rBottom, hi + v * rTop, hi + u * rTop, surface, casts);
                    if (cap)
                        quad (hi, hi + u * rTop, hi + v * rTop, hi, surface, casts);
                }
            }

            /** Bogen (Teil eines Rings): Mitte o, Achsen a und b des Kreises, dritte Achse c. */
            void arch (V3 o, V3 a, V3 b, V3 c, float radius, float tube, float from, float to, int steps, int around, int surface, bool casts)
            {
                const auto at = [&] (float t, float q)
                {
                    const V3 out = a * std::cos (t) + b * std::sin (t);
                    return o + out * (radius + tube * std::cos (q)) + c * (tube * std::sin (q));
                };
                for (int i = 0; i < steps; ++i)
                    for (int j = 0; j < around; ++j)
                    {
                        const float t0 = from + (to - from) * (float) i / (float) steps, t1 = from + (to - from) * (float) (i + 1) / (float) steps;
                        const float q0 = 2 * pi * (float) j / (float) around, q1 = 2 * pi * (float) (j + 1) / (float) around;
                        auto& p = quad (at (t0, q0), at (t1, q0), at (t1, q1), at (t0, q1), surface, casts);
                        const V3 middle = (p.p[0] + p.p[2]) * .5f, ring = o + (a * std::cos (.5f * (t0 + t1)) + b * std::sin (.5f * (t0 + t1))) * radius;
                        if (dot (p.normal, middle - ring) < 0)
                        {
                            std::swap (p.p[1], p.p[3]);
                            p.normal = -p.normal;
                        }
                    }
            }
        };

        void openAir (Builder& b, float back)
        {
            Rng r (77);
            const int leaves[] = { b.plain (0x2f5130, 1), b.plain (0x3b6137, 1), b.plain (0x274629, 1), b.plain (0x4a6e3a, 1) }, trunk = b.plain (0x4a3524);
            const int ground = b.plain (0x40602c, 1);
            for (int i = 0; i < 20; ++i)
            {
                const float q = 2 * pi * (float) i / 20, s = 2 * pi * (float) (i + 1) / 20;
                b.quad ({ 0, -.05f, 0 }, { 150 * std::sin (q), -.05f, 150 * std::cos (q) }, { 150 * std::sin (s), -.05f, 150 * std::cos (s) }, { 0, -.05f, 0 }, ground);
            }
            for (int i = 0; i < 46; ++i)
            {
                const int side = i % 3;
                const float x = side == 0 ? -20 - r() * 22 : side == 1 ? 20 + r() * 22 : -34 + r() * 68;
                const float z = side == 2 ? back - 8 - r() * 14 : back + r() * 60, h = 5 + r() * 5;
                b.box (.5f, h, .5f, trunk, x, h / 2, z, 0, 0, 0, false);
                for (int k = 0; k < 3; ++k)
                {
                    const float s = 4.4f - (float) k * 1.1f + r();
                    b.box (s, 2.4f, s, leaves[(int) (r() * 3.999f)], x + r() - .5f, h - .6f + (float) k * 1.9f, z + r() - .5f, 0, r(), 0, false);
                }
            }
            // Konzertmuschel
            const size_t shell = b.m.polys.size();
            const int wood = b.plain (0xa87445, .5f), edge = b.plain (0xe9e1d0, .6f);
            constexpr int steps = 28;
            for (int i = 0; i < 7; ++i)
            {
                const float R = 14.6f + (float) i * .55f, z = back + .4f + (float) i * 2.05f;
                const auto at = [&] (int k, float zz) { const float q = pi * (float) k / steps; return V3 { R * std::cos (q), .4f + .8f * R * std::sin (q), zz }; };
                for (int k = 0; k < steps; ++k)
                    b.quad (at (k, z - 1.025f), at (k + 1, z - 1.025f), at (k + 1, z + 1.025f), at (k, z + 1.025f), wood, false, true);
                b.arch ({ 0, .4f, z + 1 }, { 1, 0, 0 }, { 0, .8f, 0 }, { 0, 0, 1 }, R, .13f, 0, pi, steps, 5, edge, false);
            }
            for (size_t i = shell; i < b.m.polys.size(); ++i)
                b.m.polys[i].overhead = true;
            for (int k = 0; k < steps; ++k)
            {
                const auto at = [&] (int i) { const float q = pi * (float) i / steps; return V3 { 14.7f * std::cos (q), .4f + .8f * 14.7f * std::sin (q), back - .5f }; };
                b.quad ({ 0, .4f, back - .5f }, at (k), at (k + 1), { 0, .4f, back - .5f }, wood);
            }
        }
    }

    //==============================================================================
    void Texture::build (const Image& source)
    {
        levels.clear();
        Level top;
        top.size = source.getWidth();
        top.pixels.resize ((size_t) (top.size * top.size));
        {
            const Image::BitmapData data (source, Image::BitmapData::readOnly);
            for (int y = 0; y < top.size; ++y)
                for (int x = 0; x < top.size; ++x)
                    top.pixels[(size_t) (y * top.size + x)] = data.getPixelColour (x, y).getARGB();
        }
        levels.push_back (std::move (top));
        while (levels.back().size > 2)
        {
            const auto& from = levels.back();
            Level next;
            next.size = from.size / 2;
            next.pixels.resize ((size_t) (next.size * next.size));
            for (int y = 0; y < next.size; ++y)
                for (int x = 0; x < next.size; ++x)
                {
                    uint32_t sum[3] {};
                    for (int k = 0; k < 4; ++k)
                    {
                        const uint32_t c = from.pixels[(size_t) ((2 * y + k / 2) * from.size + 2 * x + k % 2)];
                        for (int q = 0; q < 3; ++q)
                            sum[q] += (c >> (8 * q)) & 255;
                    }
                    next.pixels[(size_t) (y * next.size + x)] = 0xff000000u | ((sum[2] / 4) << 16) | ((sum[1] / 4) << 8) | (sum[0] / 4);
                }
            levels.push_back (std::move (next));
        }
    }

    V3 Texture::sample (float u, float v, float lod) const
    {
        struct Table
        {
            float v[256];
            Table() { for (int i = 0; i < 256; ++i) v[i] = toLinear ((float) i / 255.0f); }
        };
        static const Table table;

        const auto& l = levels[(size_t) jlimit (0, (int) levels.size() - 1, (int) (lod + 0.5f))];
        const int mask = l.size - 1;
        const float x = u * (float) l.size - 0.5f, y = v * (float) l.size - 0.5f;
        const float fx = std::floor (x), fy = std::floor (y), tx = x - fx, ty = y - fy;
        const int x0 = (int) fx & mask, y0 = (int) fy & mask, x1 = (x0 + 1) & mask, y1 = (y0 + 1) & mask;
        const uint32_t c[4] { l.pixels[(size_t) (y0 * l.size + x0)], l.pixels[(size_t) (y0 * l.size + x1)], l.pixels[(size_t) (y1 * l.size + x0)], l.pixels[(size_t) (y1 * l.size + x1)] };
        const float w[4] { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
        V3 out;
        for (int i = 0; i < 4; ++i)
            out += V3 { table.v[(c[i] >> 16) & 255], table.v[(c[i] >> 8) & 255], table.v[c[i] & 255] } * w[i];
        return out;
    }

    //==============================================================================
    HallModel HallModel::build (int hall)
    {
        const auto o = infoOf (hall);
        HallModel m;
        m.hall = hall;
        m.width = o.w;
        m.depth = o.d;
        m.height = o.h;
        m.open = o.open;
        m.background = o.open ? linear (0xa9c4dc) : linear (0x0d0a09);
        Builder b { m };

        const float back = stageBack - 1.4f, front = back + o.d, Y = o.flat ? stageHeight : 0.0f, mz = (back + front) / 2, hw = o.w / 2;
        m.roomLow = { -hw + .8f, 1.6f, stageBack - .6f };
        m.roomHigh = { hw - .8f, o.h - .8f, front - 1.0f };
        if (o.columns)      // Kamera bleibt im Mittelschiff, sonst steht ihr ein Pfeiler im Weg
        {
            m.roomLow.x = -(nave::x - 1.6f);
            m.roomHigh.x = nave::x - 1.6f;
        }
        const float bay = o.d / (float) nave::bays;
        const V3 X { 1, 0, 0 }, U { 0, 1, 0 }, Z { 0, 0, 1 };

        // Boden
        {
            const int t = b.texture ([&] (Graphics& g)
            {
                if (o.open)
                {
                    Rng r (31);
                    g.fillAll (shaded (o.floor, 1));
                    for (int i = 0; i < 9000; ++i)
                    {
                        g.setColour (shaded (o.floor, .65f + r() * .7f));
                        const float x = r() * T, y = r() * T;
                        g.fillRect (x, y, 2.0f, 5 + r() * 7);
                    }
                }
                else if (o.wall == Wall::stone)
                {
                    Rng r (5);
                    g.fillAll (shaded (o.floor, .35f));
                    for (int i = 0; i < 8; ++i)
                        for (int j = 0; j < 8; ++j)
                        {
                            g.setColour (shaded (o.floor, .8f + r() * .35f));
                            g.fillRect ((float) i * 128, (float) j * 128, 126.0f, 126.0f);
                        }
                }
                else
                    planks (g, o.floor, 14, 3);
            });
            const int s = b.textured (t, .55f, X * (1 / 8.0f), 0, Z * (1 / 8.0f), 0);
            b.quad ({ -hw, Y - .002f, front }, { hw, Y - .002f, front }, { hw, Y - .002f, back }, { -hw, Y - .002f, back }, s);
        }

        if (o.open)
            openAir (b, back);
        else
        {
            const int t = b.texture ([&] (Graphics& g) { wallPattern (g, o.wall, o.col); });
            const auto repeat = [] (float length) { return std::max (1.0f, std::round (length / 13.0f)) / length; };
            const V3 down = U * (-1 / o.h);
            const int across = b.textured (t, .8f, X * repeat (o.w), .5f * o.w * repeat (o.w), down, 1);
            const int along = b.textured (t, .8f, Z * repeat (o.d), -back * repeat (o.d), down, 1);
            b.quad ({ -hw, 0, back }, { hw, 0, back }, { hw, o.h, back }, { -hw, o.h, back }, across);
            b.quad ({ hw, 0, front }, { -hw, 0, front }, { -hw, o.h, front }, { hw, o.h, front }, across);
            b.quad ({ -hw, 0, front }, { -hw, 0, back }, { -hw, o.h, back }, { -hw, o.h, front }, along);
            b.quad ({ hw, 0, back }, { hw, 0, front }, { hw, o.h, front }, { hw, o.h, back }, along);
            b.quad ({ -hw, o.h, back }, { hw, o.h, back }, { hw, o.h, front }, { -hw, o.h, front }, b.plain (o.ceiling, .8f, 0, linear (o.glow) * .03f));
        }

        const auto tone = [] (uint32_t rgb, float k) { Material mat; mat.albedo = linear (rgb) * k; return mat; };
        auto trimMaterial = tone (o.col, .8f);
        trimMaterial.roughness = .5f;
        const int trim = b.material (trimMaterial), gold = b.plain (0xd9ab5a, .35f, .7f), dark = b.plain (0x241710), lamp = b.light (linear (o.glow) * 1.6f);
        const int ledge = o.wall == Wall::panel ? gold : trim;

        // Bühne mit gewölbter Vorderkante, dahinter die Podeste
        const int stageTexture = b.texture ([&] (Graphics& g) { planks (g, o.stage, 18, 9); });
        const int boards = b.textured (stageTexture, .42f, X * .12f, 0, Z * .12f, 0);
        const auto edgeOf = [&] (float k, float roughness) { auto mat = tone (o.stage, k); mat.roughness = roughness; return b.material (mat); };
        if (! o.flat)
        {
            const int side = edgeOf (.42f, .6f);
            constexpr int n = 28;
            const float sw = stageWidth / 2;
            const auto curve = [&] (int i) { const float t = (float) i / n; return V3 { sw * (2 * t - 1), stageHeight, 2.6f * (1 - 2 * t * (1 - t)) + 7.5f * 2 * t * (1 - t) }; };
            for (int i = 0; i < n; ++i)
            {
                const V3 p = curve (i), q = curve (i + 1), lower { 0, stageHeight, 0 };
                b.quad (p, q, { q.x, stageHeight, stageBack }, { p.x, stageHeight, stageBack }, boards, true);
                b.quad (p - lower, q - lower, q, p, side, true);
            }
            for (float s : { -1.0f, 1.0f })
            {
                const V3 a { s * sw, 0, 2.6f }, c { s * sw, 0, stageBack };
                if (s > 0) b.quad (a, c, c + U * stageHeight, a + U * stageHeight, side, true);
                else       b.quad (c, a, a + U * stageHeight, c + U * stageHeight, side, true);
            }
        }
        {
            const int side = edgeOf (.5f, .8f);
            for (const auto& q : risers)
            {
                constexpr int n = 22;
                const float outer = riserOuter + (q[1] > .9f ? .3f : 0.0f), a = q[2] * rad;
                const auto at = [&] (int i, float r, float h) { const float t = a * (2 * (float) i / n - 1); return V3 { podiumAt.x + std::sin (t) * r, stageHeight + h, podiumAt.z - std::cos (t) * r }; };
                for (int i = 0; i < n; ++i)
                {
                    b.quad (at (i, q[0], q[1]), at (i + 1, q[0], q[1]), at (i + 1, outer, q[1]), at (i, outer, q[1]), boards, true).riser = true;
                    b.quad (at (i, q[0], 0), at (i + 1, q[0], 0), at (i + 1, q[0], q[1]), at (i, q[0], q[1]), side, true).riser = true;
                }
                b.quad (at (0, outer, 0), at (0, q[0], 0), at (0, q[0], q[1]), at (0, outer, q[1]), side, true).riser = true;
                b.quad (at (n, q[0], 0), at (n, outer, 0), at (n, outer, q[1]), at (n, q[0], q[1]), side, true).riser = true;
            }
        }

        // Leisten
        if (! o.open)
        {
            for (float s : { -1.0f, 1.0f })
            {
                b.box (.25f, .5f, o.d, trim, s * (hw - .12f), Y + .25f, mz, 0, 0, 0, false);
                b.box (.5f, .35f, o.d, ledge, s * (hw - .25f), o.h - .5f, mz, 0, 0, 0, false);
            }
            b.box (o.w, .35f, .5f, ledge, 0, o.h - .5f, back + .25f, 0, 0, 0, false);
        }
        if (o.coffer)
        {
            const int beam = b.plain (0xc9b48f);
            for (float z = back + 3; z < front; z += 5.2f)
                b.box (o.w, .7f, .55f, beam, 0, o.h - .35f, z, 0, 0, 0, false);
            for (float x = -10; x <= 10; x += 5)
                b.box (.4f, .5f, o.d, beam, x, o.h - .25f, mz, 0, 0, 0, false);
        }

        // Orgel
        if (o.organ)
        {
            const int pipe = b.plain (0xcfd0cd, .32f, .75f), wood = b.plain (0x6e3f20, .5f);
            b.box (15.4f, 2.2f, 1.0f, wood, 0, 5.3f, back + .6f);
            b.box (15.8f, .25f, 1.3f, gold, 0, 6.5f, back + .7f);
            constexpr int n = 47;
            for (int i = 0; i < n; ++i)
            {
                const float u = (float) i / (n - 1) * 2 - 1;
                const float h = 3.4f + 4.2f * std::pow (std::abs (std::sin (u * pi * 1.5f)), 1.4f) * (1 - .25f * std::abs (u)) + 1.6f * (1 - std::abs (u));
                const float r = .115f + .025f * std::abs (std::sin (u * 4.7f));
                b.cylinder (r, r, h, 9, pipe, u * 7.3f, 6.6f + h / 2, back + .75f);
            }
            for (float x : { -7.75f, -2.55f, 2.55f, 7.75f })
            {
                b.box (.42f, 9.4f, .7f, wood, x, 9.0f, back + .6f);
                b.box (.6f, .4f, .9f, gold, x, 13.8f, back + .6f);
            }
        }

        // Ränge
        for (int i = 0; i < o.balconies; ++i)
        {
            const float y = 5.0f + (float) i * 4.6f, L = front - 4.5f, z = 4.5f + L / 2;
            auto faceMaterial = o.wall == Wall::panel ? tone (0xe4d6ba, 1) : tone (o.col, 1.1f);
            faceMaterial.roughness = .55f;
            const int face = b.material (faceMaterial), seat = b.plain (o.seat, .95f);
            for (float s : { -1.0f, 1.0f })
            {
                b.box (2.5f, .28f, L, dark, s * (hw - 1.25f), y, z, 0, 0, 0, false);
                b.box (.16f, 1.05f, L, face, s * (hw - 2.5f), y + .5f, z, 0, 0, 0, false);
                b.box (.26f, .1f, L, ledge, s * (hw - 2.5f), y + 1.06f, z, 0, 0, 0, false);
                b.box (.05f, .10f, L, lamp, s * (hw - 2.6f), y - .10f, z, 0, 0, 0, false);
                for (float q = 5.4f; q < front - 1; q += .8f)
                    b.box (.5f, .8f, .62f, seat, s * (hw - 1.5f), y + .5f, q, 0, 0, 0, false);
            }
            b.box (o.w, .28f, 4.6f, dark, 0, y, front - 2.3f, 0, 0, 0, false);
            b.box (o.w - 5, 1.05f, .16f, face, 0, y + .5f, front - 4.6f, 0, 0, 0, false);
            b.box (o.w - 5, .1f, .05f, lamp, 0, y - .1f, front - 4.68f, 0, 0, 0, false);
        }

        // Wandleuchten
        if (o.wall != Wall::baffle && ! o.open)
            for (float s : { -1.0f, 1.0f })
                for (float z = back + (o.columns ? .5f * bay : 3.4f); z < front; z += o.columns ? bay : 6.5f)
                {
                    b.box (.10f, .55f, .22f, lamp, s * (hw - .08f), 3.6f, z, 0, 0, 0, false);
                    b.box (.16f, .10f, .3f, gold, s * (hw - .1f), 3.28f, z, 0, 0, 0, false);
                }

        if (o.columns)
        {
            using namespace nave;
            const int stone = b.plain (0xc2b7a4), rib = b.plain (0xb5a994), ashlar = b.plain (0x978b78), web = b.plain (0x8a7f6d, .9f), aisleCeiling = b.plain (o.ceiling, .9f);
            // Fläche, deren Vorderseite nach "to" zeigt
            const auto face = [&] (V3 p0, V3 p1, V3 p2, V3 p3, V3 to, int surface)
            {
                if (dot (cross (p1 - p0, p3 - p0) + cross (p2 - p1, p3 - p1), to) < 0)
                    b.quad (p0, p3, p2, p1, surface);
                else
                    b.quad (p0, p1, p2, p3, surface);
            };
            const float rise = bay * .5f * 1.25f, span = x - half;
            constexpr int steps = 12, vaultSteps = 20;
            const auto vaultAt = [&] (int k, float z) { const float a = pi * (float) k / vaultSteps; return V3 { span * std::cos (a), vault + (top - vault) * std::sin (a), z }; };

            for (int k = 0; k <= bays; ++k)     // an beiden Stirnwänden halb in der Wand
            {
                const float z = back + bay * (float) k;
                for (float side : { -1.0f, 1.0f })
                {
                    b.box (1.6f, .7f, 1.6f, stone, side * x, .35f, z);
                    b.cylinder (.55f, .6f, capital - .7f, 14, stone, side * x, .7f + (capital - .7f) / 2, z);
                    b.box (1.5f, arcade - capital, 1.5f, stone, side * x, (arcade + capital) / 2, z);
                    // Dienst: trägt die Rippe des Gewölbes bis auf den Pfeiler
                    b.cylinder (.2f, .2f, vault - .35f - arcade, 8, stone, side * (span - .05f), (vault - .35f + arcade) / 2, z, false);
                    b.box (.8f, .35f, .8f, stone, side * (span - .1f), vault - .175f, z, 0, 0, 0, false);
                }
                b.arch ({ 0, vault, z }, X, U * ((top - vault - .15f) / (span - .15f)), Z, span - .15f, .3f, 0, pi, vaultSteps, 6, rib, false);
            }
            for (int k = 0; k < bays; ++k)
            {
                const float z0 = back + bay * (float) k, z1 = z0 + bay, zm = z0 + bay * .5f;
                for (float side : { -1.0f, 1.0f })
                {
                    b.arch ({ side * x, arcade, zm }, Z, U * 1.25f, X, bay * .5f, half, 0, pi, steps, 8, stone, false);
                    // Wand über dem Bogen, innen und außen, bis zum Gewölbe
                    for (int i = 0; i < steps; ++i)
                    {
                        const auto at = [&] (int n) { const float a = pi * (float) n / steps; return V3 { 0, arcade + rise * std::sin (a), zm + bay * .5f * std::cos (a) }; };
                        const V3 p = at (i), q = at (i + 1);
                        for (float outer : { -1.0f, 1.0f })
                        {
                            const V3 shift = X * (side * x + outer * half);
                            const float high = outer * side < 0 ? vault + .1f : aisle;
                            face (p + shift, q + shift, V3 { 0, high, q.z } + shift, V3 { 0, high, p.z } + shift, X * outer, ashlar);
                        }
                    }
                    face ({ side * (x + half), aisle, z0 }, { side * hw, aisle, z0 }, { side * hw, aisle, z1 }, { side * (x + half), aisle, z1 }, -U, aisleCeiling);
                }
                for (int i = 0; i < vaultSteps; ++i)
                    face (vaultAt (i, z0), vaultAt (i + 1, z0), vaultAt (i + 1, z1), vaultAt (i, z1), V3 { 0, vault, zm } - vaultAt (i, zm), web);
            }
        }

        if (o.windows)
        {
            const int glass = b.texture ([] (Graphics& g)
            {
                Rng r (23);
                static const uint32_t cs[] = { 0xff1f5fae, 0xffb3262e, 0xffe2b13c, 0xff2d7f6b, 0xff6a3fa0, 0xffdfe6ee, 0xff183a78 };
                for (int y = 0; y < 16; ++y)
                    for (int x = 0; x < 6; ++x)
                    {
                        g.setColour (Colour (cs[(int) (r() * 6.999f)]));
                        g.fillRect ((float) x * T / 6, (float) y * T / 16, T / 6 + 1, T / 16 + 1);
                    }
                ColourGradient glow (Colour (0xfffff8e1).withAlpha (.45f), T / 2, T * .45f, Colour (0xff0a0e1e).withAlpha (.35f), T / 2, T, true);
                g.setGradientFill (glow);
                g.fillRect (0.0f, 0.0f, T, T);
                g.setColour (Colour (0xff15120f));
                for (int x = 0; x <= 6; ++x) g.fillRect ((float) x * T / 6 - 8, 0.0f, 16.0f, T);
                for (int y = 0; y <= 16; ++y) g.fillRect (0.0f, (float) y * T / 16 - 4, T, 8.0f);
            });
            const auto window = [&] (V3 foot, V3 side, float w, float h)
            {
                const int s = b.textured (glass, 1, side * (1 / w), .5f - dot (side, foot) / w, U * (-1 / h), 1 + foot.y / h);
                m.surfaces[(size_t) s].material.unlit = true;
                constexpr int n = 8;
                const auto top = [&] (float t)      // Spitzbogen
                {
                    const float q = std::abs (2 * t - 1);
                    return h - w * .9f * std::pow (q, 2.2f);
                };
                for (int i = 0; i < n; ++i)
                {
                    const float a = (float) i / n, c = (float) (i + 1) / n;
                    const V3 p = foot + side * (w * (a - .5f)), q = foot + side * (w * (c - .5f));
                    b.quad (p, q, q + U * top (c), p + U * top (a), s);
                }
            };
            for (float x : { -5.6f, 0.0f, 5.6f })
                window ({ x, 7.2f, back + .06f }, X, 3.4f, x != 0 ? 11.0f : 13.0f);
            for (int k = 0; k < nave::bays; ++k)        // mitten im Joch
            {
                const float z = back + bay * ((float) k + .5f);
                window ({ hw - .06f, 5.2f, z }, Z, 2.6f, 8);
                window ({ -hw + .06f, 5.2f, z }, -Z, 2.6f, 8);
            }
        }

        const size_t ceilingParts = m.polys.size();
        if (o.clouds)
        {
            const int sail = b.plain (o.flat ? 0xb98d5c : 0xb07a48, .5f, 0, linear (o.glow) * .06f);
            for (int i = 0; i < 3; ++i)
                for (int j = -1; j <= 1; ++j)
                    b.box (6.4f, .16f, 3.4f, sail, (float) j * 7.2f, o.h - 2.3f + (float) i * .25f - std::abs ((float) j) * .4f, -9 + (float) i * 4.8f, .10f, 0, (float) j * -.12f, false);
        }

        if (o.chandelier > 0)
        {
            const bool grand = o.chandelier >= 1;
            const float cy = grand ? 13.0f : o.h - 3.2f;
            const float at[] = { grand ? 12.0f : -3.0f, grand ? 26.0f : 10.0f, 38.0f };
            const float rings[3][3] = { { 2.1f, 0, 30 }, { 1.4f, .6f, 22 }, { .7f, 1.15f, 14 } };
            for (int k = 0; k < (grand ? 3 : 2); ++k)
            {
                for (const auto& q : rings)
                {
                    for (int i = 0; i < (int) q[2]; ++i)
                    {
                        const float a = (float) i / q[2] * 2 * pi;
                        b.box (.13f, .3f, .13f, lamp, std::cos (a) * q[0], cy + q[1], at[k] + std::sin (a) * q[0], 0, 0, 0, false);
                    }
                    b.arch ({ 0, cy - .18f + q[1], at[k] }, X, Z, U, q[0], .07f, 0, 2 * pi, 24, 4, gold, false);
                }
                b.box (.06f, o.h - cy - .8f, .06f, gold, 0, (o.h + cy + .8f) / 2, at[k], 0, 0, 0, false);
            }
        }
        if (o.beams)
        {
            const int beam = b.plain (0x4a2d1a, .6f);
            for (float z = back + 1.6f; z < front; z += 3.2f)
                b.box (o.w, .55f, .4f, beam, 0, o.h - .28f, z, 0, 0, 0, false);
        }
        for (size_t i = ceilingParts; i < m.polys.size(); ++i)
            m.polys[i].overhead = true;
        if (o.tall)
        {
            const int day = b.light (linear (0xc9d6e6)), frame = b.plain (0xe6dfd0);
            for (float s : { -1.0f, 1.0f })
                for (float z = back + 4.6f; z < front - 2; z += 6.4f)
                {
                    b.box (.05f, 5.0f, 2.2f, day, s * (hw - .03f), 6.0f, z, 0, 0, 0, false);
                    for (float q : { -1.15f, 0.0f, 1.15f })
                        b.box (.14f, 5.2f, .10f, frame, s * (hw - .06f), 6.0f, z + q, 0, 0, 0, false);
                    for (float q : { -2.5f, -.8f, .9f, 2.5f })
                        b.box (.14f, .10f, 2.4f, frame, s * (hw - .06f), 6.0f + q, z, 0, 0, 0, false);
                }
        }
        const size_t rigParts = m.polys.size();
        if (o.rig)
        {
            const int metal = b.plain (0x2c2c30, .5f, .5f);
            static const uint32_t cs[] = { 0xff5a3c, 0xffb04a, 0x5a7dff, 0xff4f8a };
            int lights[4];
            for (int i = 0; i < 4; ++i)
                lights[i] = b.light (linear (cs[i]) * 1.5f);
            for (float z : { -9.0f, -2.5f, 4.0f })
            {
                for (float q : { 0.0f, .35f })
                    b.box (24, .07f, .07f, metal, 0, o.h - .7f + q, z, 0, 0, 0, false);
                for (int i = 0; i < 9; ++i)
                {
                    b.box (.34f, .42f, .34f, metal, -10.4f + (float) i * 2.6f, o.h - 1.05f, z, .5f, 0, 0, false);
                    b.box (.26f, .05f, .26f, lights[(i + (int) std::abs (z)) % 4], -10.4f + (float) i * 2.6f, o.h - 1.27f, z + .11f, .5f, 0, 0, false);
                }
            }
        }
        for (size_t i = rigParts; i < m.polys.size(); ++i)
            m.polys[i].overhead = true;
        if (o.mics)
        {
            const int metal = b.plain (0x26262a, .5f), head = b.plain (0xd5d7da, .3f, .6f);
            const float at[][3] = { { -9.8f, 2.6f, 3.6f }, { 9.8f, 2.6f, 3.6f }, { -5.4f, -2.2f, 3.3f }, { 5.6f, -2.2f, 3.3f }, { 0, -7.4f, 3.6f }, { 0, 4.9f, 4.3f } };
            for (const auto& q : at)
            {
                b.box (.05f, q[2], .05f, metal, q[0], stageHeight + q[2] / 2, q[1]);
                b.box (.7f, .04f, .05f, metal, q[0], stageHeight + .03f, q[1]);
                b.box (.05f, .04f, .7f, metal, q[0], stageHeight + .03f, q[1]);
                b.box (.05f, .05f, 1.5f, metal, q[0], stageHeight + q[2], q[1] - .6f);
                b.box (.09f, .24f, .09f, head, q[0], stageHeight + q[2] - .14f, q[1] - 1.35f);
            }
            b.box (2.4f, .05f, .05f, metal, 0, stageHeight + 4.3f, 3.6f);
            for (float x : { -1.2f, 1.2f })
                b.box (.09f, .24f, .09f, head, x, stageHeight + 4.16f, 3.6f);
        }
        if (o.booth)
        {
            b.box (11, 3.6f, .3f, dark, 0, 5.6f, front - .2f, 0, 0, 0, false);
            b.quad ({ 5.2f, 4.1f, front - .4f }, { -5.2f, 4.1f, front - .4f }, { -5.2f, 7.1f, front - .4f }, { 5.2f, 7.1f, front - .4f }, b.light (linear (0xd8b27c)));
        }

        // Publikum
        if (o.tables)
        {
            const int wood = b.plain (0x3a2519, .4f), seat = b.plain (o.seat);
            for (float z = 8; z < front - 2; z += 2.7f)
                for (float x = -10.5f; x <= 10.5f; x += 3.5f)
                {
                    b.cylinder (.5f, .5f, .05f, 12, wood, x, .75f, z, true, true);
                    b.box (.07f, .75f, .07f, wood, x, .37f, z, 0, 0, 0, false);
                    b.box (.09f, .13f, .09f, lamp, x, .84f, z, 0, 0, 0, false);
                    for (float s : { -.85f, .85f })
                    {
                        b.box (.42f, .06f, .42f, seat, x + s, .45f, z + .2f, 0, 0, 0, false);
                        b.box (.42f, .5f, .05f, seat, x + s, .72f, z + .42f, 0, 0, 0, false);
                    }
                }
        }
        else if (! o.flat)
        {
            const int seat = b.plain (o.seat, .95f), wood = b.plain (0x3b2114, .5f);
            const float z0 = 8.6f, z1 = front - 3.2f, half = o.columns ? 11.5f : o.open ? 12.0f : hw - 3.1f, step = o.pews ? 1.0f : .62f;
            const bool level = o.pews || o.open || o.tall;
            int row = 0;
            for (float z = z0; z < z1; z += 1.05f, ++row)
            {
                const float y = level ? 0.0f : (float) row * .055f;
                if (o.pews)
                {
                    // durchgehende Bänke links und rechts vom Mittelgang
                    for (float s : { -1.0f, 1.0f })
                    {
                        const float w = half - .5f, x = s * (.75f + w / 2);
                        b.box (w, .08f, .45f, seat, x, y + .45f, z, 0, 0, 0, false);
                        b.box (w, .75f, .07f, seat, x, y + .62f, z + .24f, 0, 0, 0, false);
                    }
                    continue;
                }
                for (float x = -half; x <= half; x += step)
                {
                    if (std::abs (x) <= .75f)
                        continue;
                    b.box (.52f, .14f, .48f, seat, x, y + .44f, z, 0, 0, 0, false);
                    b.box (.52f, .62f, .12f, seat, x, y + .80f, z + .27f, 0, 0, 0, false);
                    b.box (.56f, .5f, .05f, wood, x, y + .72f, z + .345f, 0, 0, 0, false);
                }
            }
            if (! level && row > 1)
            {
                auto slope = tone (o.floor, .8f);
                const int floorSlope = b.material (slope);
                const float L = z1 - z0 + 2, rise = (float) (row - 1) * .055f;
                b.box (half * 2 + .8f, .05f, L, floorSlope, 0, rise / 2 - .06f, z0 + L / 2 - 1, -std::atan (rise / L), 0, 0, false);
            }
        }
        return m;
    }

    void HallModel::setLights (Lights& l) const
    {
        const auto o = infoOf (hall);
        const bool low = o.h < 14;
        const V3 warm = linear (0xffe3b8);
        const float wide = low ? 1.08f : .80f;
        l.key.aim ({ -6, std::min (17.0f, o.h - .6f), 8 }, { 0, 1, -3.5f }, wide, .75f);
        l.key.intensity = o.rig ? 90.0f : low ? 170.0f : 290.0f;
        l.fill.aim ({ 9, std::min (15.0f, o.h - .8f), 6 }, { 0, 1, -5 }, wide, .75f);
        l.fill.intensity = o.rig ? 30.0f : low ? 55.0f : 70.0f;
        l.rim.aim ({ 0, std::min (14.0f, o.h - 1), -11 }, { 0, 1, 0 }, .9f, .75f);
        l.rim.intensity = o.rig ? 40.0f : low ? 60.0f : 110.0f;
        l.key.colour = l.fill.colour = l.rim.colour = warm;
        const float base = o.open ? 1.9f : o.rig ? .3f : .5f;
        l.sky = linear (o.open ? 0xdfeaff : 0xffe6c4) * base;
        l.ground = linear (o.open ? 0x5a6b3c : 0x3a2214) * base;
        l.numPoints = 0;
        if (! o.open)
            l.points[l.numPoints++] = { { 0, std::min (11.0f, o.h - 3), stageBack + o.d * .62f }, linear (0xffcf94), o.rig ? 14.0f : 34.0f, 60, 1.4f };
        if (o.rig)
        {
            l.points[l.numPoints++] = { { -9, o.h - 1.4f, -7 }, linear (0xff5a3c), 160, 26, 1.5f };
            l.points[l.numPoints++] = { { 9, o.h - 1.4f, -7 }, linear (0x5a7dff), 160, 26, 1.5f };
        }
        l.fog = linear (o.open ? 0xa9c4dc : o.columns ? 0x171310 : 0x120c09);
        l.fogNear = o.open ? 60.0f : 34.0f;
        l.fogFar = o.open ? 170.0f : 95.0f;
    }
}
