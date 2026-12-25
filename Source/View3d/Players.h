#pragma once

// FH Ensemble Player - die Musiker: Block-Figuren aus Quadern mit einfachen Instrumenten, und wer wo sitzt.
// Die Sitzplätze kommen aus den Flächen der Sektionen (Engine/Stage), nur der Maßstab ist größer: Figuren brauchen Platz.

#include "../Engine/Stage.h"
#include "Light.h"

namespace ens::v3
{
    /** Pult auf der Bühne; y = Höhe des Bühnenbodens. */
    constexpr V3 podiumAt { 0.0f, 1.0f, 3.4f };

    enum class Shape : uint8_t { box, cylinder, bell, ring, kettle };
    enum class Finish : uint8_t { cloth, gloss, metal };

    /** Ein Teil einer Figur: Grundkörper (Größe 1) in einer Lage. */
    struct Part
    {
        M34 at;
        V3 colour;
        Shape shape = Shape::box;
        Finish finish = Finish::cloth;
    };

    enum class Player : uint8_t
    {
        violin, viola, cello, bass, flute, oboe, clarinet, bassoon, horn, trumpet, trombone, tuba, timpani, bassDrum, harp, piano, choir, conductor, count
    };

    struct Musician
    {
        int slot = -1;              // Slot in der Anzeige, -1 = Dirigent
        Player kind = Player::violin;
        V3 pos;
        float turn = 0.0f, height = 1.0f, phase = 0.0f;
        uint32_t skin = 0, hair = 0, dress = 0;         // dress 0 = Frack
        bool longHair = false;
    };

    /** Baut die Teile einer Figur. swing = -1 .. 1 (Bogen, Schlägel, Kopf), time in Sekunden (Dirigent). */
    void buildMusician (const Musician&, float swing, float time, std::vector<Part>& out);
    /** Wie schnell diese Figur beim Spielen schwingt (Bogenmaß je Sekunde). */
    float swingSpeed (Player);

    //==============================================================================
    /** Was die Bühne über einen Slot wissen muss. */
    struct StageSlot
    {
        bool shown = false;         // belegt und zu hören
        int section = secNone;
        juce::Point<float> offset;  // Verschiebung gegen die Mitte der Sektion (Bühnen-Koordinaten)
        juce::String name;          // hilft, das Instrument zu raten
        float pan = 0.0f, volumeDb = 0.0f;
        bool foreign = false;       // gehört einem anderen Player des Ensembles

        bool operator== (const StageSlot& o) const
        {
            return shown == o.shown && section == o.section && offset == o.offset && name == o.name && pan == o.pan && volumeDb == o.volumeDb && foreign == o.foreign;
        }
    };

    /** Meter je Bühnen-Einheit: so weit auseinander stehen die Figuren. */
    float metresPerUnit (int layout);
    V3 stageToWorld (int layout, juce::Point<float> stage);
    juce::Point<float> worldToStage (int layout, V3 world);
    /** Podeste hinten: innerer Radius um das Pult, Höhe, halber Winkel in Grad. */
    constexpr float risers[4][3] = { { 6.9f, 0.20f, 50 }, { 8.3f, 0.42f, 46 }, { 9.6f, 0.66f, 42 }, { 11.3f, 1.0f, 37 } };
    constexpr float riserOuter = 13.9f;
    /** Höhe des Bodens (Podeste hinten). */
    float floorAt (int layout, bool panorama, float x, float z);
    constexpr float panoramaHalfWidth = 10.4f;

    struct Group { V3 centre; int count = 0; };

    /** Setzt die Musiker aller Slots. Teilen sich mehrere Slots eine Sektion, teilen sie sich deren Plätze;
        insgesamt höchstens maxMusicians. */
    void seatMusicians (const std::vector<StageSlot>&, int layout, bool panorama, std::vector<Musician>& out, std::vector<Group>& groups);
    constexpr int maxMusicians = 120;

    /** Instrument eines Slots, aus der Sektion und dem Namen. */
    Player playerFor (int section, const juce::String& name, int index);
}
