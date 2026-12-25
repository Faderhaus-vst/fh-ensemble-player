#include "Raster.h"
#include "Simd.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef near
 #undef far
#endif

namespace ens::v3
{
    Camera Camera::look (V3 pos, V3 target, float fovDeg, int width, int height)
    {
        Camera c;
        c.pos = pos;
        c.forward = unit (target - pos);
        c.right = cross (c.forward, { 0.0f, 1.0f, 0.0f });
        c.right = length (c.right) > 1.0e-4f ? unit (c.right) : V3 { 1.0f, 0.0f, 0.0f };
        c.up = cross (c.right, c.forward);
        c.focal = 0.5f * (float) height / std::tan (0.5f * fovDeg * rad);
        c.cx = 0.5f * (float) width;
        c.cy = 0.5f * (float) height;
        return c;
    }

    bool projectPoly (const Camera& cam, const V3* p, int n, V3 normal, bool twoSided, float width, float height, ScreenPoly& out)
    {
        const float facing = dot (normal, p[0] - cam.pos);       // < 0: zeigt zur Kamera
        if (! twoSided && facing >= -1.0e-6f)
            return false;
        if (std::abs (facing) < 1.0e-6f)
            return false;

        V3 clipped[ScreenPoly::maxPoints + 2];
        float z[ScreenPoly::maxPoints];
        bool anyBehind = false, anyBefore = false;
        for (int i = 0; i < n; ++i)
        {
            z[i] = cam.depth (p[i]);
            anyBehind = anyBehind || z[i] < Camera::nearest;
            anyBefore = anyBefore || z[i] >= Camera::nearest;
        }
        if (! anyBefore)
            return false;
        if (anyBehind)
        {
            int m = 0;
            for (int i = 0; i < n; ++i)
            {
                const int j = (i + 1) % n;
                const bool in = z[i] >= Camera::nearest, nextIn = z[j] >= Camera::nearest;
                if (in)
                    clipped[m++] = p[i];
                if (in != nextIn)
                    clipped[m++] = mix (p[i], p[j], (Camera::nearest - z[i]) / (z[j] - z[i]));
            }
            if (m < 3)
                return false;
            n = std::min (m, (int) ScreenPoly::maxPoints);
            p = clipped;
        }

        float left = 1.0e9f, right = -1.0e9f;
        out.top = 1.0e9f;
        out.bottom = -1.0e9f;
        for (int i = 0; i < n; ++i)
        {
            const V3 s = cam.project (p[i]);
            out.x[i] = s.x;
            out.y[i] = s.y;
            left = std::min (left, s.x);
            right = std::max (right, s.x);
            out.top = std::min (out.top, s.y);
            out.bottom = std::max (out.bottom, s.y);
        }
        if (right <= 0.0f || left >= width || out.bottom <= 0.0f || out.top >= height)
            return false;

        out.n = (int16_t) n;
        // 1/Entfernung: Sehstrahl in die Ebene des Vielecks eingesetzt
        const float k = 1.0f / facing, f = 1.0f / cam.focal;
        out.A = k * f * dot (normal, cam.right);
        out.B = -k * f * dot (normal, cam.up);
        out.C = k * dot (normal, cam.forward) - out.A * cam.cx - out.B * cam.cy;
        return true;
    }

    void drawPoly (Frame& frame, const ScreenPoly& s, int firstRow, int lastRow, bool writeValue)
    {
        const int y0 = std::max (firstRow, (int) std::ceil (s.top - 0.5f)), y1 = std::min (lastRow, (int) std::ceil (s.bottom - 0.5f));
        if (y0 >= y1)
            return;

        const auto fill = simd::all (s.value);
        const auto stepFour = simd::all (4.0f * s.A), ramp = simd::floats (0.0f, s.A, 2.0f * s.A, 3.0f * s.A);

        for (int y = y0; y < y1; ++y)
        {
            // konvex: linker und rechter Schnitt der Zeile mit den Kanten
            const float py = (float) y + 0.5f;
            float xl = 1.0e9f, xr = -1.0e9f;
            for (int i = 0, j = s.n - 1; i < s.n; j = i++)
            {
                const float ya = s.y[j], yb = s.y[i];
                if ((ya <= py) == (yb <= py))
                    continue;
                const float x = s.x[j] + (py - ya) / (yb - ya) * (s.x[i] - s.x[j]);
                xl = std::min (xl, x);
                xr = std::max (xr, x);
            }
            int x0 = std::max (0, (int) std::ceil (xl - 0.5f));
            const int x1 = std::min (frame.width, (int) std::ceil (std::min (xr, 1.0e6f) - 0.5f));
            if (x0 >= x1)
                continue;

            float* depth = frame.depth.data() + (size_t) y * (size_t) frame.width;
            uint32_t* value = frame.value.data() + (size_t) y * (size_t) frame.width;
            const float rowStart = s.B * py + s.C + 0.5f * s.A;

            auto iz = simd::add (simd::all (rowStart + s.A * (float) x0), ramp);
            for (; x0 + 4 <= x1; x0 += 4)
            {
                const auto old = simd::load (depth + x0);
                const auto nearer = simd::greater (iz, old);
                if (simd::any (nearer))
                {
                    simd::store (depth + x0, simd::choose (nearer, iz, old));
                    if (writeValue)
                        simd::store (value + x0, simd::choose (nearer, fill, simd::load (value + x0)));
                }
                iz = simd::add (iz, stepFour);
            }
            for (; x0 < x1; ++x0)
            {
                const float d = rowStart + s.A * (float) x0;
                if (d > depth[x0])
                {
                    depth[x0] = d;
                    if (writeValue)
                        value[x0] = s.value;
                }
            }
        }
    }

    //==============================================================================
    void Workers::lowerPriority()
    {
       #ifdef _WIN32
        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
       #endif
    }

    Workers::Workers (int helpers)
    {
        for (int i = 0; i < helpers; ++i)
            threads.emplace_back ([this] { lowerPriority(); loop(); });
    }

    Workers::~Workers()
    {
        {
            const std::lock_guard<std::mutex> l (lock);
            quit = true;
        }
        wake.notify_all();
        for (auto& t : threads)
            t.join();
    }

    void Workers::loop()
    {
        uint64_t seen = 0;
        std::unique_lock<std::mutex> l (lock);
        for (;;)
        {
            wake.wait (l, [&] { return quit || generation != seen; });
            if (quit)
                return;
            seen = generation;
            if (current == nullptr)
                continue;
            const auto* job = current;
            const int count = total;
            ++busy;
            l.unlock();
            for (int i; (i = next.fetch_add (1)) < count;)
                (*job) (i);
            l.lock();
            if (--busy == 0)
                finished.notify_all();
        }
    }

    void Workers::run (int count, const std::function<void (int)>& job)
    {
        if (threads.empty() || count <= 1)
        {
            for (int i = 0; i < count; ++i)
                job (i);
            return;
        }
        {
            const std::lock_guard<std::mutex> l (lock);
            current = &job;
            total = count;
            next.store (0);
            ++generation;
        }
        wake.notify_all();
        for (int i; (i = next.fetch_add (1)) < count;)
            job (i);
        std::unique_lock<std::mutex> l (lock);
        current = nullptr;      // wer jetzt erst aufwacht, findet nichts mehr
        finished.wait (l, [&] { return busy == 0; });
    }
}
