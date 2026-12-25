#pragma once

// FH Ensemble Player - die sieben Säle als Flächenmodelle mit selbst gezeichneten Mustern.
// Größer als die Maße der Raum-Engine, weil die Figuren mehr Platz brauchen; angezeigt werden die echten Maße.

#include "../Engine/Stage.h"
#include "Light.h"

namespace ens::v3
{
    /** Muster mit kleineren Stufen, sRGB. u, v wiederholen sich; v zeigt nach unten. */
    struct Texture
    {
        struct Level { int size = 0; std::vector<uint32_t> pixels; };
        std::vector<Level> levels;
        void build (const juce::Image&);
        V3 sample (float u, float v, float lod) const;
    };

    struct Surface
    {
        Material material;
        int texture = -1;
        V3 uAxis, vAxis;            // Muster in Metern: u = uAxis . p + u0
        float u0 = 0.0f, v0 = 0.0f;
    };

    struct HallPoly
    {
        V3 p[4];
        V3 normal;
        uint16_t surface = 0;
        uint8_t n = 4;
        bool twoSided = false, casts = false, riser = false, overhead = false;     // overhead: hängt über der Bühne, im Blick von oben ausgeblendet
    };

    struct HallModel
    {
        int hall = -1;
        std::vector<HallPoly> polys;
        std::vector<Surface> surfaces;
        std::vector<Texture> textures;
        V3 background;
        float width = 30.0f, depth = 58.0f, height = 19.0f;
        bool open = false;
        V3 roomLow, roomHigh;       // darin bleibt die Kamera

        /** Dauert einige hundertstel Sekunden, nicht auf dem Message-Thread aufrufen. */
        static HallModel build (int hall);
        /** Scheinwerfer und Grundlicht dieses Saals. */
        void setLights (Lights&) const;
    };

    constexpr float stageBack = -12.6f, stageWidth = 25.0f, stageHeight = 1.0f;
}
