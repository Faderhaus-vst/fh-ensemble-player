#pragma once

// FH Ensemble Player - Licht der 3D-Bühne: Himmel/Boden, Scheinwerfer, Punktlichter, ein Schattenbild für das Hauptlicht,
// eine einfache Umgebung für Glanz und die Umrechnung in Bildschirmfarben. Alles in linearem Licht.

#include "Raster.h"

namespace ens::v3
{
    struct Material
    {
        V3 albedo { 0.5f, 0.5f, 0.5f };
        V3 emissive;
        float roughness = 0.8f, metalness = 0.0f, environment = 1.0f;
        bool unlit = false;                 // leuchtet selbst: nur emissive
    };

    struct SpotLight
    {
        V3 pos, dir { 0, -1, 0 }, colour { 1, 1, 1 };
        float intensity = 0.0f, reach = 60.0f, decay = 1.2f, cosOuter = 0.7f, cosInner = 0.9f;

        void aim (V3 from, V3 to, float angle, float penumbra)
        {
            pos = from;
            dir = unit (to - from);
            cosOuter = std::cos (angle);
            cosInner = std::cos (angle * (1.0f - penumbra));
        }
    };

    struct PointLight
    {
        V3 pos, colour { 1, 1, 1 };
        float intensity = 0.0f, reach = 60.0f, decay = 1.4f;
    };

    /** Tiefenbild aus Sicht des Hauptlichts. */
    struct ShadowMap
    {
        static constexpr int size = 1280;
        Camera cam;
        Frame frame;
        void begin (V3 pos, V3 target, float angle);
        /** 0 = im Schatten, 1 = im Licht; weiche Kante. wide = größerer Rand (Boden). */
        float lit (V3 p, V3 normal, bool wide) const;
    };

    struct Lights
    {
        V3 sky { 1, 1, 1 }, ground { 0.2f, 0.2f, 0.2f };        // Farbe mal Stärke
        SpotLight key, fill, rim, focus;
        PointLight points[3];
        int numPoints = 0;
        V3 fog;
        float fogNear = 34.0f, fogFar = 95.0f;
        ShadowMap shadow;

        /** Licht auf einem Punkt, Richtung Kamera; ohne Nebel und Bildschirm-Umrechnung. */
        V3 shade (V3 point, V3 normal, V3 toCamera, const Material&, float keyLit) const;
        V3 withFog (V3 colour, float distance) const
        {
            const float f = clamp01 ((distance - fogNear) / (fogFar - fogNear));
            return mix (colour, fog, f);
        }
    };

    /** Lineares Licht -> 0xffRRGGBB (Filmkurve, sRGB). */
    uint32_t toScreen (V3 linearColour);
}
