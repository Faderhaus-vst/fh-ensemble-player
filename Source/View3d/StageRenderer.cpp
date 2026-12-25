#include "StageRenderer.h"
#include "Simd.h"

using namespace juce;

namespace ens::v3
{
    namespace
    {
        struct Face { V3 p[4]; V3 normal; bool twoSided = false; };

        /** Grundkörper der Größe 1 als Flächen. */
        std::vector<Face> cylinderFaces (float top, float bottom, int sides, bool caps, bool twoSided)
        {
            std::vector<Face> out;
            for (int i = 0; i < sides; ++i)
            {
                const float a = 2 * pi * (float) i / (float) sides, b = 2 * pi * (float) (i + 1) / (float) sides;
                const V3 u { std::sin (a), 0, std::cos (a) }, v { std::sin (b), 0, std::cos (b) }, lo { 0, -.5f, 0 }, hi { 0, .5f, 0 };
                out.push_back ({ { lo + u * bottom, lo + v * bottom, hi + v * top, hi + u * top }, {}, twoSided });
                if (caps)
                {
                    out.push_back ({ { hi, hi + u * top, hi + v * top, hi }, {}, false });
                    out.push_back ({ { lo, lo + v * bottom, lo + u * bottom, lo }, {}, false });
                }
            }
            return out;
        }

        std::vector<Face> ringFaces()
        {
            std::vector<Face> out;
            constexpr int steps = 18, around = 6;
            const auto at = [] (float t, float q) { return V3 { std::cos (t) * (.44f + .075f * std::cos (q)), std::sin (t) * (.44f + .075f * std::cos (q)), .075f * std::sin (q) }; };
            for (int i = 0; i < steps; ++i)
                for (int j = 0; j < around; ++j)
                {
                    const float t0 = 2 * pi * (float) i / steps, t1 = 2 * pi * (float) (i + 1) / steps, q0 = 2 * pi * (float) j / around, q1 = 2 * pi * (float) (j + 1) / around;
                    out.push_back ({ { at (t0, q0), at (t1, q0), at (t1, q1), at (t0, q1) }, {}, false });
                }
            return out;
        }

        std::vector<Face> kettleFaces()
        {
            std::vector<Face> out;
            constexpr int sides = 16, rings = 5;
            const auto at = [&] (int i, int j)
            {
                const float a = 2 * pi * (float) i / sides, q = .5f * pi * (float) j / rings;      // j = 0 unten
                return V3 { std::sin (a) * .5f * std::sin (q), .5f - std::cos (q), std::cos (a) * .5f * std::sin (q) };
            };
            for (int i = 0; i < sides; ++i)
                for (int j = 0; j < rings; ++j)
                    out.push_back ({ { at (i, j), at (i + 1, j), at (i + 1, j + 1), at (i, j + 1) }, {}, false });
            return out;
        }

        const std::vector<Face>& facesOf (Shape s)
        {
            static const auto cylinder = cylinderFaces (.5f, .5f, 14, true, false), bell = cylinderFaces (.5f, .10f, 12, false, true), ring = ringFaces(), kettle = kettleFaces();
            return s == Shape::cylinder ? cylinder : s == Shape::bell ? bell : s == Shape::ring ? ring : kettle;
        }

        Material materialOf (const Part& p)
        {
            Material m;
            m.albedo = p.colour;
            switch (p.finish)
            {
                case Finish::cloth: m.roughness = .78f; m.environment = .5f; break;
                case Finish::gloss: m.roughness = .3f; m.environment = .9f; break;
                case Finish::metal: m.roughness = .24f; m.metalness = .9f; m.environment = 1.5f; break;
            }
            return m;
        }

        bool sameSeats (const StageState& a, const StageState& b)
        {
            return a.layout == b.layout && a.panorama == b.panorama && a.showConductor == b.showConductor && a.slots == b.slots;
        }

        double msNow()      { return Time::getMillisecondCounterHiRes(); }
    }

    View viewOf (Angle a, int layout, bool panorama)
    {
        View v;
        switch (a)
        {
            case Angle::side:   v = { { -11.6f, 7.6f, 12.0f }, { .4f, 1.6f, -3.0f }, 40 }; break;
            case Angle::podium: v = { { 0, 3.5f, 4.0f }, { 0, 1.75f, -4 }, 60 }; break;
            case Angle::stage:  v = { { 3.4f, 5.6f, -11.6f }, { -.6f, 1.7f, 5 }, 56 }; break;
            case Angle::top:    return { { 0, 17.5f, .6f }, { 0, 1, -3.2f }, 50 };
            default:            v = { { 0, 7.0f, 19.0f }, { 0, 2.35f, -3.4f }, 39 }; break;
        }
        if (layout == layoutQuartet && ! panorama)      // vier Leute: näher heran
        {
            v.pos = { v.pos.x * .5f, 1 + (v.pos.y - 1) * .55f, podiumAt.z + (v.pos.z - podiumAt.z) * .5f };
            v.target = { 0, 1.7f, podiumAt.z - .9f };
        }
        return v;
    }

    StageRenderer::StageRenderer (int helperThreads) : workers (helperThreads) {}

    //==============================================================================
    void StageRenderer::addPart (const Part& part, int owner, std::vector<ScreenPoly>& out) const
    {
        const auto material = materialOf (part);
        const float w = (float) shownWidth * (float) shownSamples, h = (float) shownHeight * (float) shownSamples;
        ScreenPoly s;
        s.owner = (int16_t) owner;

        const auto add = [&] (const V3* p, V3 normal, bool twoSided)
        {
            if (! twoSided && dot (normal, p[0] - cam.pos) >= 0.0f)
                return;
            if (! projectPoly (cam, p, 4, normal, twoSided, w, h, s))
                return;
            const V3 middle = (p[0] + p[2]) * .5f;
            V3 to = cam.pos - middle;
            const float d = length (to);
            to = to * (1.0f / std::max (.01f, d));
            const V3 facing = dot (normal, to) < 0.0f ? -normal : normal;
            s.value = toScreen (lights.withFog (lights.shade (middle, facing, to, material, lights.shadow.lit (middle, facing, false)), d));
            out.push_back (s);
        };

        if (part.shape == Shape::box)
        {
            const V3 a = part.at.a * .5f, b = part.at.b * .5f, c = part.at.c * .5f, o = part.at.t;
            const V3 toCam = cam.pos - o;
            const bool flipped = dot (cross (a, b), c) < 0.0f;
            const V3 axes[3] { a, b, c };
            for (int k = 0; k < 3; ++k)
            {
                // von je zwei gegenüberliegenden Seiten ist höchstens eine zu sehen
                V3 n = axes[k];
                const float side = dot (n, toCam) >= 0.0f ? 1.0f : -1.0f;
                n = n * side;
                if (dot (n, toCam - n) <= 0.0f)
                    continue;
                V3 u = axes[(k + 1) % 3], v = axes[(k + 2) % 3];
                if ((side < 0.0f) != flipped)
                    std::swap (u, v);
                const V3 m = o + n;
                const V3 p[4] { m - u - v, m + u - v, m + u + v, m - u + v };
                add (p, unit (n), false);
            }
            return;
        }

        for (const auto& f : facesOf (part.shape))
        {
            V3 p[4];
            for (int i = 0; i < 4; ++i)
                p[i] = part.at.point (f.p[i]);
            V3 n = cross (p[2] - p[0], p[3] - p[1]);
            if (dot (n, n) < 1.0e-14f)
                continue;
            n = unit (n);
            if (dot (cross (part.at.a, part.at.b), part.at.c) < 0.0f)
                n = -n;
            add (p, n, f.twoSided);
        }
    }

    void StageRenderer::addRing (const Musician& m, V3 colour, float inner, float outer, std::vector<ScreenPoly>& out) const
    {
        ScreenPoly s;
        s.owner = (int16_t) m.slot;
        s.value = toScreen (colour);
        constexpr int steps = 20;
        const V3 o { m.pos.x, m.pos.y + .015f, m.pos.z };
        for (int i = 0; i < steps; ++i)
        {
            const float a = 2 * pi * (float) i / steps, b = 2 * pi * (float) (i + 1) / steps;
            const V3 u { std::sin (a), 0, std::cos (a) }, v { std::sin (b), 0, std::cos (b) };
            const V3 p[4] { o + u * outer, o + v * outer, o + v * inner, o + u * inner };
            if (projectPoly (cam, p, 4, { 0, 1, 0 }, false, (float) (shownWidth * shownSamples), (float) (shownHeight * shownSamples), s))
                out.push_back (s);
        }
    }

    void StageRenderer::expand (const std::vector<Musician>& all, const StageState& state, bool moving, const std::vector<uint8_t>& playing, std::vector<Chunk>& chunks)
    {
        constexpr int perChunk = 6;
        chunks.resize ((all.size() + perChunk - 1) / perChunk);
        workers.run ((int) chunks.size(), [&] (int c)
        {
            auto& chunk = chunks[(size_t) c];
            chunk.polys.clear();
            for (size_t i = (size_t) (c * perChunk); i < std::min (all.size(), (size_t) ((c + 1) * perChunk)); ++i)
            {
                const auto& m = all[i];
                const bool plays = m.slot < 0 ? playing.back() != 0 : playing[(size_t) m.slot] != 0;
                if (plays != moving)
                    continue;
                float swing = 0.15f;
                if (m.slot >= 0)
                {
                    const float level = (size_t) m.slot < state.levels.size() ? clamp01 (state.levels[(size_t) m.slot]) : 0.0f;
                    swing = level * std::sin (state.time * swingSpeed (m.kind) + m.phase) + (1.0f - level) * 0.15f;
                }
                chunk.parts.clear();
                buildMusician (m, plays ? swing : 0.15f, plays ? state.time : 0.0f, chunk.parts);
                for (const auto& p : chunk.parts)
                    addPart (p, m.slot, chunk.polys);
                if (m.slot >= 0)
                {
                    if (m.slot == state.selected)
                        addRing (m, { 2.2f, 1.5f, .55f }, .57f, .69f, chunk.polys);
                    else if (state.slots[(size_t) m.slot].foreign)
                        addRing (m, { .10f, .42f, .85f }, .57f, .64f, chunk.polys);
                }
            }
        });
    }

    void StageRenderer::drawPolys (Frame& target, const std::vector<Chunk>& chunks)
    {
        const int bands = workers.size() * 3;
        workers.run (bands, [&] (int b)
        {
            const int first = target.height * b / bands, last = target.height * (b + 1) / bands;
            for (const auto& c : chunks)
                for (const auto& p : c.polys)
                    if (p.bottom > (float) first && p.top < (float) last)
                        drawPoly (target, p, first, last);
        });
    }

    //==============================================================================
    void StageRenderer::updateShadow()
    {
        auto& s = lights.shadow;
        s.begin (lights.key.pos, lights.key.pos + lights.key.dir * 10.0f, std::acos (lights.key.cosOuter));

        std::vector<ScreenPoly> polys;
        ScreenPoly p;
        const bool flat = shown.layout == layoutQuartet || shown.panorama;
        const auto add = [&] (const V3* q, V3 n)
        {
            if (projectPoly (s.cam, q, 4, n, true, (float) ShadowMap::size, (float) ShadowMap::size, p))
                polys.push_back (p);
        };
        for (const auto& h : hall.polys)
            if (h.casts && ! (flat && h.riser))
                add (h.p, h.normal);
        std::vector<Part> parts;
        for (const auto& m : musicians)
            buildMusician (m, 0.15f, 0.0f, parts);
        for (const auto& part : parts)
        {
            if (part.shape == Shape::box)
            {
                const V3 a = part.at.a * .5f, b = part.at.b * .5f, c = part.at.c * .5f, o = part.at.t;
                const V3 ax[3] { a, b, c };
                for (int k = 0; k < 3; ++k)
                    for (float side : { -1.0f, 1.0f })
                    {
                        const V3 m = o + ax[k] * side, u = ax[(k + 1) % 3], v = ax[(k + 2) % 3];
                        const V3 q[4] { m - u - v, m + u - v, m + u + v, m - u + v };
                        add (q, unit (ax[k]));
                    }
                continue;
            }
            for (const auto& f : facesOf (part.shape))
            {
                V3 q[4];
                for (int i = 0; i < 4; ++i)
                    q[i] = part.at.point (f.p[i]);
                const V3 n = cross (q[2] - q[0], q[3] - q[1]);
                if (dot (n, n) > 1.0e-14f)
                    add (q, unit (n));
            }
        }
        const int bands = workers.size() * 3;
        workers.run (bands, [&] (int b)
        {
            const int first = ShadowMap::size * b / bands, last = ShadowMap::size * (b + 1) / bands;
            for (const auto& q : polys)
                if (q.bottom > (float) first && q.top < (float) last)
                    drawPoly (s.frame, q, first, last, false);
        });
    }

    //==============================================================================
    V3 StageRenderer::shadeAt (int x, int y, uint32_t id) const
    {
        const auto& poly = hall.polys[id - 1];
        const auto& surface = hall.surfaces[poly.surface];
        const V3 ray = cam.ray ((float) x + 0.5f, (float) y + 0.5f);
        const float along = dot (poly.normal, poly.p[0] - cam.pos) / dot (poly.normal, ray);
        const V3 p = cam.pos + ray * along;
        const float stretch = length (ray), d = along * stretch;
        const V3 v = ray * (-1.0f / stretch);
        V3 n = poly.normal;
        if (dot (n, v) < 0.0f)
            n = -n;

        Material m = surface.material;
        if (surface.texture >= 0)
        {
            const auto& t = hall.textures[(size_t) surface.texture];
            const float slope = std::max (0.12f, dot (n, v));
            const float texels = (float) t.levels[0].size * std::max (length (surface.uAxis), length (surface.vAxis));
            const float lod = std::log2 (std::max (1.0f, along / cam.focal * texels / std::sqrt (slope)));
            const V3 c = t.sample (dot (surface.uAxis, p) + surface.u0, dot (surface.vAxis, p) + surface.v0, lod);
            if (m.unlit) m.emissive = c;
            else         m.albedo = c;
        }
        if (m.unlit)
            return lights.withFog (m.emissive, d);
        return lights.withFog (lights.shade (p, n, v, m, lights.shadow.lit (p, n, true)), d);
    }

    void StageRenderer::shadeRows (int first, int last, int samples)
    {
        const int w = ids.width;
        const uint32_t empty = toScreen (hall.background);
        // Je 2 x 2 Punkte: liegen sie auf derselben Fläche, reicht einmal Licht rechnen. Bei samples = 1 (Bewegung) ist das
        // die halbe Auflösung für Muster, Kanten bleiben genau.
        ignoreUnused (samples);
        for (int y = first; y < last; y += 2)
            for (int x = 0; x < w; x += 2)
            {
                const size_t a = (size_t) (y * w + x), right = x + 1 < w ? 1 : 0, b = y + 1 < ids.height ? a + (size_t) w : a;
                const uint32_t i[4] { ids.value[a], ids.value[a + right], ids.value[b], ids.value[b + right] };
                uint32_t c[4];
                for (int k = 0; k < 4; ++k)
                {
                    int same = 0;
                    while (same < k && i[same] != i[k])
                        ++same;
                    c[k] = same < k ? c[same] : i[k] == 0 ? empty : toScreen (shadeAt (x + k % 2, y + k / 2, i[k]));
                }
                base.value[a] = c[0];
                base.value[a + right] = c[1];
                base.value[b] = c[2];
                base.value[b + right] = c[3];
            }
    }

    void StageRenderer::drawHall (int width, int height, int samples)
    {
        const int w = width * samples, h = height * samples;
        ids.setSize (w, h);
        base.setSize (w, h);
        std::fill (ids.value.begin(), ids.value.end(), 0u);
        std::fill (ids.depth.begin(), ids.depth.end(), 0.0f);

        hallPolys.clear();
        const bool flat = shown.layout == layoutQuartet || shown.panorama;
        ScreenPoly s;
        s.owner = -1;
        for (size_t i = 0; i < hall.polys.size(); ++i)
        {
            const auto& p = hall.polys[i];
            if (p.overhead && fromAbove)
                continue;
            if (flat && p.riser)
                continue;
            if (projectPoly (cam, p.p, p.n, p.normal, p.twoSided, (float) w, (float) h, s))
            {
                s.value = (uint32_t) i + 1;
                hallPolys.push_back (s);
            }
        }
        const int bands = workers.size() * 4;
        workers.run (bands, [&] (int b)
        {
            const int first = (h * b / bands) & ~1, last = b + 1 == bands ? h : (h * (b + 1) / bands) & ~1;
            for (const auto& p : hallPolys)
                if (p.bottom > (float) first && p.top < (float) last)
                    drawPoly (ids, p, first, last);
            shadeRows (first, last, samples);
        });
        base.depth = ids.depth;
    }

    //==============================================================================
    void StageRenderer::resolve (const Frame& f, int samples, Image& out)
    {
        const int w = f.width / samples, h = f.height / samples;
        if (out.isNull() || out.getWidth() != w || out.getHeight() != h)
            out = Image (Image::ARGB, w, h, false, SoftwareImageType());
        Image::BitmapData data (out, Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            auto* target = reinterpret_cast<uint32_t*> (data.getLinePointer (y));
            const uint32_t* a = f.value.data() + (size_t) (y * samples) * (size_t) f.width;
            if (samples == 1)
            {
                std::memcpy (target, a, (size_t) w * 4);
                continue;
            }
            const uint32_t* b = a + f.width;
            int x = 0;
            for (; x + 4 <= w; x += 4)
            {
                using namespace simd;
                const auto v0 = averageBytes (load (a + 2 * x), load (b + 2 * x)), v1 = averageBytes (load (a + 2 * x + 4), load (b + 2 * x + 4));
                store (target + x, averageBytes (even (v0, v1), odd (v0, v1)));
            }
            for (; x < w; ++x)
                target[x] = a[2 * x];
        }
    }

    void StageRenderer::render (const StageState& state, int width, int height, int samples, Image& out)
    {
        const double start = msNow();
        times = {};
        samples = samples >= 2 ? 2 : 1;

        const bool newHall = hall.hall != state.hall;
        const bool newSeats = ! haveShown || ! sameSeats (state, shown);
        const bool newSelection = ! haveShown || state.selected != shown.selected;
        const bool newView = ! haveShown || ! (state.view == shown.view) || width != shownWidth || height != shownHeight || samples != shownSamples;

        if (newHall)
        {
            hall = HallModel::build (state.hall);
            hall.setLights (lights);
        }
        if (newSeats)
        {
            seatMusicians (state.slots, state.layout, state.panorama, musicians, stageGroups);
            if (state.showConductor && ! state.panorama && state.layout != layoutQuartet)
            {
                Musician c;
                c.kind = Player::conductor;
                c.pos = podiumAt;
                c.turn = pi;
                c.height = 1.02f;
                c.skin = 0xe8b796;
                c.hair = 0x8d8a86;
                musicians.push_back (c);
            }
        }
        shown = state;
        haveShown = true;
        shownWidth = width;
        shownHeight = height;
        shownSamples = samples;

        if (newHall || newSeats)
        {
            const double t = msNow();
            updateShadow();
            times.shadow = msNow() - t;
        }
        if (newHall || newSeats || newSelection)
        {
            // Lichtkegel auf der gewählten Gruppe
            lights.focus.intensity = 0.0f;
            if (isPositiveAndBelow (state.selected, (int) stageGroups.size()))
                if (const auto& g = stageGroups[(size_t) state.selected]; g.count > 0)
                {
                    lights.focus.aim ({ g.centre.x * .6f, std::min (15.0f, hall.height - 1), g.centre.z + 6 }, { g.centre.x, g.centre.y + .6f, g.centre.z },
                                      std::min (.3f, .09f + .036f * std::sqrt ((float) g.count)), .6f);
                    lights.focus.colour = linear (0xfff3dc);
                    lights.focus.intensity = 150.0f;
                    lights.focus.reach = 40.0f;
                    lights.focus.decay = 1.1f;
                }
        }

        // Steil von oben: ohne Decke und was daran hängt, sonst wäre in niedrigen Sälen die Bühne verdeckt
        fromAbove = unit (state.view.target - state.view.pos).y < -.8f;
        const V3 at { std::clamp (state.view.pos.x, hall.roomLow.x, hall.roomHigh.x), std::clamp (state.view.pos.y, hall.roomLow.y, fromAbove ? 24.0f : hall.roomHigh.y),
                      std::clamp (state.view.pos.z, hall.roomLow.z, hall.roomHigh.z) };
        const float aspect = (float) width / (float) height;
        const float fov = aspect < 1.7f ? std::min (80.0f, 2 * std::atan (std::tan (state.view.fov * rad / 2) * 1.7f / aspect) / rad) : state.view.fov;
        cam = Camera::look (at, state.view.target, fov, width * samples, height * samples);

        const bool newBase = newHall || newSeats || newSelection || newView;
        if (newBase)
        {
            const double t = msNow();
            drawHall (width, height, samples);
            times.hall = msNow() - t;
        }

        // Wer spielt, bewegt sich; alle anderen stehen im gespeicherten Bild
        std::vector<uint8_t> playing (state.slots.size() + 1, 0);
        bool any = false;
        for (size_t i = 0; i < state.slots.size(); ++i)
        {
            playing[i] = i < state.levels.size() && state.levels[i] > 0.004f ? 1 : 0;
            any = any || playing[i] != 0;
        }
        playing.back() = any ? 1 : 0;

        if (newBase || playing != shownPlaying)
        {
            const double t = msNow();
            expand (musicians, state, false, playing, stillChunks);
            still.width = base.width;
            still.height = base.height;
            still.value = base.value;
            still.depth = base.depth;
            drawPolys (still, stillChunks);
            times.still = msNow() - t;
        }
        shownPlaying = playing;

        const double t = msNow();
        if (any)
        {
            expand (musicians, state, true, playing, movingChunks);
            frame.width = still.width;
            frame.height = still.height;
            frame.value = still.value;
            frame.depth = still.depth;
            drawPolys (frame, movingChunks);
            resolve (frame, samples, out);
        }
        else
        {
            for (auto& c : movingChunks)
                c.polys.clear();
            resolve (still, samples, out);
        }
        times.figures = msNow() - t;
        times.musicians = (int) musicians.size();
        for (auto* list : { &stillChunks, &movingChunks })
            for (auto& c : *list)
                times.polys += (int) c.polys.size();
        times.total = msNow() - start;
    }

    //==============================================================================
    void StageRenderer::copyPick (Pick& p) const
    {
        p.polys.clear();
        for (auto* list : { &stillChunks, &movingChunks })
            for (const auto& c : *list)
                for (const auto& s : c.polys)
                    if (s.owner >= 0)
                        p.polys.push_back (s);
        p.groups = stageGroups;
        p.cam = cam;
        p.width = shownWidth;
        p.height = shownHeight;
        p.samples = shownSamples;
    }

    int Pick::slotAt (Point<float> p, float& worldHeight) const
    {
        const float x = p.x * (float) samples, y = p.y * (float) samples;
        float best = 0.0f;
        int owner = -1;
        for (const auto& s : polys)
        {
            if (y < s.top || y > s.bottom)
                continue;
            bool inside = false;
            for (int i = 0, j = s.n - 1; i < s.n; j = i++)
                if ((s.y[i] > y) != (s.y[j] > y) && x < (s.x[j] - s.x[i]) * (y - s.y[i]) / (s.y[j] - s.y[i]) + s.x[i])
                    inside = ! inside;
            const float nearness = s.A * x + s.B * y + s.C;
            if (inside && nearness > best)
            {
                best = nearness;
                owner = s.owner;
            }
        }
        if (owner >= 0)
            worldHeight = cam.pos.y + cam.ray (x, y).y / best;
        return owner;
    }

    bool Pick::labelPoint (int slot, Point<float>& p) const
    {
        if (! isPositiveAndBelow (slot, (int) groups.size()) || groups[(size_t) slot].count == 0)
            return false;
        const auto& g = groups[(size_t) slot];
        const V3 s = cam.project ({ g.centre.x, g.centre.y + 1.95f, g.centre.z });
        if (s.z < 0.3f)
            return false;
        p = { s.x / (float) samples, s.y / (float) samples };
        return p.x > -20.0f && p.y > -20.0f && p.x < (float) width + 20.0f && p.y < (float) height + 20.0f;
    }

    bool Pick::groundAt (Point<float> p, float worldHeight, V3& hit) const
    {
        const V3 r = cam.ray (p.x * (float) samples, p.y * (float) samples);
        if (std::abs (r.y) < 1.0e-4f)
            return false;
        const float t = (worldHeight - cam.pos.y) / r.y;
        if (t <= 0.0f || t > 120.0f)
            return false;
        hit = cam.pos + r * t;
        return true;
    }
}
