#pragma once

// FH Ensemble Player - kleiner Software-Zeichner mit Tiefenpuffer. Kein OpenGL.
//
// Gezeichnet werden ebene, konvexe Vielecke. Im Tiefenpuffer steht 1/Entfernung: das ist auf dem Bildschirm eine Ebene,
// also reichen drei Zahlen je Vieleck (A x + B y + C), und nah heißt groß. Jedes Vieleck schreibt einen festen
// 32-Bit-Wert: bei Figuren die fertige Farbe, beim Saal die Nummer der Fläche (die Farbe kommt danach je Bildpunkt).

#include "Math3.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace ens::v3
{
    struct Camera
    {
        V3 pos, right { 1, 0, 0 }, up { 0, 1, 0 }, forward { 0, 0, -1 };
        float focal = 500.0f, cx = 0.0f, cy = 0.0f;        // Bildpunkte
        static constexpr float nearest = 0.1f;

        /** fovDeg = senkrechter Blickwinkel. */
        static Camera look (V3 pos, V3 target, float fovDeg, int width, int height);

        float depth (V3 p) const       { return dot (p - pos, forward); }
        /** x, y = Bildpunkt, z = Entfernung. */
        V3 project (V3 p) const
        {
            const V3 v = p - pos;
            const float z = dot (v, forward), k = focal / (z > 1.0e-4f ? z : 1.0e-4f);
            return { cx + k * dot (v, right), cy - k * dot (v, up), z };
        }
        /** Richtung durch einen Bildpunkt, so lang, dass pos + ray * Entfernung der Punkt ist. */
        V3 ray (float x, float y) const { return forward + right * ((x - cx) / focal) - up * ((y - cy) / focal); }
    };

    /** Vieleck auf dem Bildschirm. */
    struct ScreenPoly
    {
        static constexpr int maxPoints = 8;
        float x[maxPoints], y[maxPoints];
        float A, B, C;          // 1/Entfernung = A x + B y + C
        uint32_t value;
        int16_t n;
        int16_t owner;          // Slot, -1 = keiner
        float top, bottom;
    };

    struct Frame
    {
        int width = 0, height = 0;
        std::vector<uint32_t> value;
        std::vector<float> depth;           // 1/Entfernung, 0 = nichts

        void setSize (int w, int h)
        {
            width = w;
            height = h;
            value.resize ((size_t) (w * h));
            depth.resize ((size_t) (w * h));
        }
    };

    /** Projiziert ein ebenes Vieleck (Normale nach außen). false = nicht zu sehen. Schneidet an der Kamera ab. */
    bool projectPoly (const Camera&, const V3* points, int n, V3 normal, bool twoSided, float width, float height, ScreenPoly& out);

    /** Zeichnet in die Zeilen von firstRow bis vor lastRow. writeValue = false: nur Tiefe. */
    void drawPoly (Frame&, const ScreenPoly&, int firstRow, int lastRow, bool writeValue = true);

    //==============================================================================
    /** Einige Helfer-Threads mit niedriger Priorität: das Bild wartet auf den Ton, nie umgekehrt. */
    class Workers
    {
    public:
        explicit Workers (int helpers);
        ~Workers();
        /** job (0 .. count-1), verteilt auf Helfer und den Aufrufer; kehrt zurück, wenn alles fertig ist. */
        void run (int count, const std::function<void (int)>& job);
        int size() const               { return (int) threads.size() + 1; }

        static void lowerPriority();

    private:
        void loop();
        std::vector<std::thread> threads;
        std::mutex lock;
        std::condition_variable wake, finished;
        const std::function<void (int)>* current = nullptr;
        int total = 0, busy = 0;
        std::atomic<int> next { 0 };
        uint64_t generation = 0;
        bool quit = false;
    };
}
