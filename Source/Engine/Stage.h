#pragma once

// FH Ensemble Player - Bühne: Sektionen, Aufstellungen, Säle und die Umrechnung in die Raum-Engine
// (modules/fh-reverb-4d = FH Reverb 4D). Ohne Oberfläche, wird von Audio-Thread, Anzeige und Test benutzt.
//
// Bühnen-Koordinaten, von oben gesehen, das Publikum unten: x = links (-) / rechts (+), y = Abstand vom vorderen Rand,
// Mitte vorn (0, 0) = Dirigentenpult. 1 = Radius der Streicher und Bläser, bis 1,2 = hinterste Reihe (Chor).

#include "../../modules/fh-reverb-4d/Reverb3DDsp.h"
#include <juce_graphics/juce_graphics.h>

namespace ens
{
    enum Section
    {
        secNone = 0, secViolin1, secViolin2, secViola, secCello, secBass, secWoodwind, secHorns, secBrass, secPercussion,
        secHarpPiano, secChoir, numSections
    };

    enum StageLayout { layoutAmerican = 0, layoutGerman, layoutChamber, layoutQuartet, numLayouts };

    enum HallId { hallConcert = 0, hallAuditorium, hallChurch, hallScoring, hallChamber, hallClub, hallOpenAir, numHalls };

    constexpr float stageMaxX = 1.1f, stageMaxY = 1.2f;

    const char* sectionKey (int section);       // Wörterbuch: "section.violin1"
    const char* sectionShortKey (int section);  // "short.violin1"
    const char* layoutKey (int layout);
    const char* hallKey (int hall);

    /** Fläche einer Sektion: Ringstück um das Pult. Winkel in Grad, 0 = nach hinten, negativ = links. */
    struct Zone
    {
        float fromDeg = 0.0f, toDeg = 0.0f, inner = 0.0f, outer = 0.0f;
        juce::Point<float> centre() const;
        bool contains (juce::Point<float>) const;
    };

    Zone zoneOf (int layout, int section);
    /** Sektion unter einem Punkt, sonst secNone. */
    int sectionAt (int layout, juce::Point<float>);
    /** Platz eines Slots: Mitte seiner Sektion plus Verschiebung, auf der Bühne gehalten. */
    juce::Point<float> placeOf (int layout, int section, float offsetX, float offsetY);

    struct HallSettings
    {
        int hall = hallConcert;
        int layout = layoutAmerican;
        float size = 1.0f;          // Faktor auf die Maße des Saals, 0,5 .. 2
        float decay = 1.0f;         // Faktor auf die Nachhallzeit, 0,5 .. 2
        float distance = 6.0f;      // Hörer vor dem Bühnenrand, Meter
        float amount = 0.5f;        // Hallanteil: 0 = trocken, 0,5 = wie im echten Raum, 1 = +6 dB
        int listener = r3d::modeSpeakers;

        bool operator== (const HallSettings& o) const
        {
            return hall == o.hall && layout == o.layout && size == o.size && decay == o.decay && distance == o.distance
                && amount == o.amount && listener == o.listener;
        }
        bool operator!= (const HallSettings& o) const   { return ! operator== (o); }
    };

    /** Alles, was sich aus dem Saal ergibt - einmal rechnen, für alle Slots benutzen. */
    struct Hall
    {
        Reverb3DDsp::Settings base;     // Raum, Hörer, Pegel; ohne Ort der Quelle
        float roomW = 1.0f, roomD = 1.0f, roomH = 1.0f;
        float stageHalfWidth = 1.0f, stageDepth = 1.0f, stageFrontY = 0.0f, floorHeight = 0.0f;   // Meter
        float listenerY = 0.0f, distance = 1.0f;        // Meter (tatsächlich, im Raum begrenzt)
        float rt60 = 1.0f;                              // Sekunden, mittleres Band

        static Hall make (const HallSettings&);

        /** Ort in Metern im Raum. */
        juce::Point<float> toRoom (juce::Point<float> stage) const;
        /** Einstellungen der Raum-Engine für eine Quelle auf der Bühne. */
        Reverb3DDsp::Settings source (juce::Point<float> stage) const;
        float metresTo (juce::Point<float> stage) const;
        /** Höhen gehen über die Entfernung verloren (Luft, Leute, Stoff): Pegel über ca. 4 kHz in dB, <= 0. */
        float trebleLossDb (juce::Point<float> stage) const;
    };
}
