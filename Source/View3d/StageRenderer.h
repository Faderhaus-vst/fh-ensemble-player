#pragma once

// FH Ensemble Player - zeichnet die Bühne: Saal (zwischengespeichert), Schatten (vorgerechnet), Musiker (je Bild).
// Kennt keine Oberfläche; render() läuft auf dem Zeichen-Thread (Ui/StageCanvas) oder in Tests.

#include "Halls.h"
#include "Players.h"
#include <memory>

namespace ens::v3
{
    struct View
    {
        V3 pos, target;
        float fov = 39.0f;
        bool operator== (const View& o) const
        {
            return pos.x == o.pos.x && pos.y == o.pos.y && pos.z == o.pos.z && target.x == o.target.x && target.y == o.target.y && target.z == o.target.z && fov == o.fov;
        }
    };

    enum class Angle { hall, side, podium, stage, top, count };
    View viewOf (Angle, int layout, bool panorama);

    /** Alles, was ein Bild ausmacht. */
    struct StageState
    {
        int hall = hallConcert, layout = layoutAmerican;
        bool panorama = false, showConductor = true;
        int selected = -1;
        std::vector<StageSlot> slots;
        std::vector<float> levels;          // 0 .. 1 je Slot: so stark spielen die Figuren
        View view;
        float time = 0.0f;
    };

    /** Das letzte Bild aus Sicht der Maus: welcher Slot liegt wo, wohin zeigt ein Punkt. Punkte in Bildpunkten des Ergebnisses. */
    struct Pick
    {
        std::vector<ScreenPoly> polys;
        std::vector<Group> groups;
        Camera cam;
        int width = 0, height = 0, samples = 1;

        /** Slot unter einem Punkt, -1 = keiner. */
        int slotAt (juce::Point<float> p, float& worldHeight) const;
        /** Punkt über einer Gruppe (Schild); false = nicht zu sehen. */
        bool labelPoint (int slot, juce::Point<float>& p) const;
        /** Wo der Blick durch einen Punkt eine Höhe trifft. */
        bool groundAt (juce::Point<float> p, float worldHeight, V3& hit) const;
    };

    class StageRenderer
    {
    public:
        explicit StageRenderer (int helperThreads = 3);

        /** Zeichnet in out (wird passend angelegt). samples = 1 oder 2 (Kantenglättung 2 x 2). */
        void render (const StageState&, int width, int height, int samples, juce::Image& out);

        /** Kopie dessen, was die Maus vom letzten Bild wissen muss. */
        void copyPick (Pick&) const;

        struct Timing { double hall = 0, shadow = 0, still = 0, figures = 0, total = 0; int polys = 0, musicians = 0; };
        const Timing& timing() const                    { return times; }

    private:
        struct Chunk { std::vector<Part> parts; std::vector<ScreenPoly> polys; };

        void updateShadow();
        void drawHall (int width, int height, int samples);
        void shadeRows (int first, int last, int samples);
        V3 shadeAt (int x, int y, uint32_t id) const;
        void expand (const std::vector<Musician>&, const StageState&, bool moving, const std::vector<uint8_t>& playing, std::vector<Chunk>&);
        void addPart (const Part&, int owner, std::vector<ScreenPoly>&) const;
        void addRing (const Musician&, V3 colour, float inner, float outer, std::vector<ScreenPoly>&) const;
        void drawPolys (Frame&, const std::vector<Chunk>&);
        void resolve (const Frame&, int samples, juce::Image&);

        Workers workers;
        HallModel hall;
        Lights lights;
        Camera cam;
        std::vector<Musician> musicians;
        std::vector<Group> stageGroups;

        // Schlüssel der gespeicherten Schichten
        StageState shown;
        bool haveShown = false, fromAbove = false;
        int shownWidth = 0, shownHeight = 0, shownSamples = 0;
        std::vector<uint8_t> shownPlaying;

        Frame ids, base, still, frame;                  // Flächennummern; Saal; dazu stille Musiker; fertiges Bild
        std::vector<Chunk> stillChunks, movingChunks;
        std::vector<int> visible;
        std::vector<ScreenPoly> hallPolys;
        Timing times;

        JUCE_DECLARE_NON_COPYABLE (StageRenderer)
    };
}
