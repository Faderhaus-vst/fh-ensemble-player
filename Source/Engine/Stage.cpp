#include "Stage.h"

using namespace juce;

namespace ens
{
    namespace
    {
        const char* const sectionKeys[numSections] = {
            "section.none", "section.violin1", "section.violin2", "section.viola", "section.cello", "section.bass", "section.woodwind",
            "section.horns", "section.brass", "section.percussion", "section.harpPiano", "section.choir" };
        const char* const shortKeys[numSections] = {
            "short.none", "short.violin1", "short.violin2", "short.viola", "short.cello", "short.bass", "short.woodwind",
            "short.horns", "short.brass", "short.percussion", "short.harpPiano", "short.choir" };
        const char* const layoutKeys[numLayouts] = { "layout.american", "layout.german", "layout.chamber", "layout.quartet" };
        const char* const hallKeys[numHalls] = { "hall.concert", "hall.auditorium", "hall.church", "hall.scoring", "hall.chamber",
                                                 "hall.club", "hall.openAir" };

        // Sitzordnungen (vom Publikum aus). Amerikanisch: hoch nach tief von links nach rechts. Deutsch: Geigen
        // gegenüber, Celli und Bratschen innen, Bässe links hinten. Kammerorchester: Celli innen, Bratschen außen.
        // Bläser in der Mitte dahinter, Hörner links, Trompeten/Posaunen rechts, Schlagwerk ganz hinten, Harfe hinter
        // den ersten Geigen (deutsch: rechts, weil dort die Bässe stehen).
        // Reihenfolge: keine, Violinen 1, Violinen 2, Bratschen, Celli, Bässe / Holz, Hörner, Blech, Schlagwerk, Harfe, Chor
        const Zone zones[numLayouts][numSections] = {
            { { -12, 12, 0.30f, 0.50f }, { -88, -46, 0.20f, 0.68f }, { -43, -3, 0.20f, 0.60f }, { 3, 43, 0.20f, 0.60f }, { 46, 88, 0.20f, 0.68f }, { 52, 86, 0.72f, 0.96f },
              { -24, 24, 0.64f, 0.80f }, { -45, -27, 0.64f, 0.84f }, { 7, 48, 0.84f, 1.01f }, { -48, 4, 0.86f, 1.03f }, { -86, -54, 0.72f, 0.96f }, { -50, 50, 1.06f, 1.20f } },
            { { -12, 12, 0.30f, 0.50f }, { -88, -46, 0.20f, 0.68f }, { 46, 88, 0.20f, 0.68f }, { 3, 43, 0.20f, 0.60f }, { -43, -3, 0.20f, 0.60f }, { -86, -52, 0.72f, 0.96f },
              { -24, 24, 0.64f, 0.80f }, { -45, -27, 0.64f, 0.84f }, { 7, 48, 0.84f, 1.01f }, { -46, 4, 0.86f, 1.03f }, { 54, 86, 0.72f, 0.96f }, { -50, 50, 1.06f, 1.20f } },
            { { -12, 12, 0.30f, 0.50f }, { -88, -46, 0.26f, 0.68f }, { -43, -3, 0.26f, 0.60f }, { 46, 88, 0.26f, 0.68f }, { 3, 43, 0.26f, 0.60f }, { 30, 60, 0.72f, 0.92f },
              { -26, 26, 0.64f, 0.82f }, { -54, -30, 0.70f, 0.90f }, { 6, 46, 0.94f, 1.08f }, { -46, 2, 0.94f, 1.08f }, { -88, -58, 0.72f, 0.94f }, { -44, 44, 1.10f, 1.20f } },
            { { -12, 12, 0.60f, 0.80f }, { -84, -48, 0.36f, 0.76f }, { -44, -4, 0.36f, 0.76f }, { 4, 44, 0.36f, 0.76f }, { 48, 84, 0.36f, 0.76f }, { 48, 76, 0.82f, 1.06f },
              { -14, 14, 0.82f, 0.98f }, { -44, -18, 0.82f, 1.02f }, { 18, 44, 0.82f, 1.02f }, { -34, 8, 1.03f, 1.15f }, { -76, -48, 0.82f, 1.06f }, { 11, 46, 1.06f, 1.19f } } };

        struct HallInfo
        {
            int scene;
            float w, d, h;
            int wall, floor, ceiling;
            float furnish;
            float podium;       // Höhe der Bühne
            float back;         // Platz hinter der letzten Reihe
        };

        using namespace r3d;
        const HallInfo halls[numHalls] = {
            { sceneConcertHall, 22.0f, 44.0f, 17.0f, matPlaster,  matParquet,  matPlaster,  1.0f, 1.0f, 1.9f },
            { sceneAuditorium,  18.0f, 20.0f,  9.0f, matWood,     matParquet,  matPlaster,  1.0f, 0.8f, 0.7f },
            { sceneChurch,      18.0f, 40.0f, 16.0f, matPlaster,  matTiles,    matPlaster,  0.0f, 0.3f, 0.8f },
            { sceneStudio,      20.0f, 26.0f,  9.0f, matWood,     matParquet,  matPlaster,  0.0f, 0.0f, 0.8f },     // Aufnahmesaal, ohne Möbel
            { sceneStudio,      12.0f, 20.0f,  6.5f, matPlaster,  matParquet,  matWood,     0.0f, 0.3f, 0.6f },
            { sceneClub,        14.0f, 20.0f,  4.5f, matConcrete, matConcrete, matConcrete, 0.0f, 0.6f, 0.6f },
            { sceneMeadow,      34.0f, 40.0f,  9.0f, matBrick,    matGrass,    matPlaster,  0.0f, 0.4f, 1.0f } };

        const float layoutRadius[numLayouts] = { 9.5f, 9.5f, 6.0f, 2.6f };      // Meter

        float limitDb (float gain)  { return gain <= 0.001f ? -60.0f : 20.0f * std::log10 (gain); }
    }

    const char* sectionKey (int s)      { return sectionKeys[jlimit (0, numSections - 1, s)]; }
    const char* sectionShortKey (int s) { return shortKeys[jlimit (0, numSections - 1, s)]; }
    const char* layoutKey (int l)       { return layoutKeys[jlimit (0, numLayouts - 1, l)]; }
    const char* hallKey (int h)         { return hallKeys[jlimit (0, numHalls - 1, h)]; }

    Point<float> Zone::centre() const
    {
        const float a = degreesToRadians (0.5f * (fromDeg + toDeg)), r = 0.5f * (inner + outer);
        return { r * std::sin (a), r * std::cos (a) };
    }

    bool Zone::contains (Point<float> p) const
    {
        const float r = std::hypot (p.x, p.y), a = radiansToDegrees (std::atan2 (p.x, p.y));
        return r >= inner && r <= outer && a >= fromDeg && a <= toDeg;
    }

    Zone zoneOf (int layout, int section)
    {
        return zones[jlimit (0, numLayouts - 1, layout)][jlimit (0, numSections - 1, section)];
    }

    int sectionAt (int layout, Point<float> p)
    {
        for (int s = secViolin1; s < numSections; ++s)
            if (zoneOf (layout, s).contains (p))
                return s;
        return secNone;
    }

    Point<float> placeOf (int layout, int section, float dx, float dy)
    {
        const auto c = zoneOf (layout, section).centre();
        return { jlimit (-stageMaxX, stageMaxX, c.x + dx), jlimit (0.0f, stageMaxY, c.y + dy) };
    }

    //==============================================================================
    Hall Hall::make (const HallSettings& s)
    {
        const auto& info = halls[jlimit (0, numHalls - 1, s.hall)];
        Hall h;
        const float size = jlimit (0.5f, 2.0f, s.size);
        h.roomW = jlimit (3.0f, 100.0f, info.w * size);
        h.roomD = jlimit (4.0f, 100.0f, info.d * size);
        h.roomH = jlimit (2.8f, 40.0f, info.h * size);
        h.floorHeight = jmin (info.podium, 0.1f * h.roomH);

        const float radius = layoutRadius[jlimit (0, numLayouts - 1, s.layout)];
        h.stageHalfWidth = jmin (radius * stageMaxX, 0.45f * h.roomW);
        h.stageDepth = jmin (radius * stageMaxY, 0.42f * h.roomD);
        const float back = jmin (info.back, 0.08f * h.roomD);
        // kleine Besetzungen sitzen vorn auf der Bühne, nicht an der Rückwand
        const float podiumDepth = jmin (9.0f, 0.42f * h.roomD);
        h.stageFrontY = h.roomD - back - jmax (h.stageDepth, 0.75f * podiumDepth);
        h.listenerY = jmax (0.6f, h.stageFrontY - jmax (0.5f, s.distance));
        h.distance = h.stageFrontY - h.listenerY;

        auto& room = h.base.room;
        room = defaultRoom (info.scene);
        room.v[fShape] = (float) shapeRect;
        room.v[fWidth] = h.roomW;
        room.v[fDepth] = h.roomD;
        room.v[fHeight] = h.roomH;
        room.v[fWall] = (float) info.wall;
        room.v[fFloor] = (float) info.floor;
        room.v[fCeiling] = (float) info.ceiling;
        room.v[fFurnish] = info.furnish;
        room.v[fLisX] = 0.5f;
        room.v[fLisY] = h.listenerY / h.roomD;
        room.v[fLisZ] = jmin (2.8f, 0.6f * h.roomH);        // Höhe eines Hauptmikrofons, über den Köpfen
        room.v[fLisDir] = 0.0f;
        room.v[fLisMode] = (float) s.listener;

        h.base.srcDirDeg = 180.0f;
        h.base.pattern = patternOmni;
        h.base.mix = 1.0f;
        h.base.decayMul = s.decay;
        h.base.modulation = 0.25f;
        const float hallGain = 2.0f * jlimit (0.0f, 1.0f, s.amount);
        h.base.earlyDb = h.base.lateDb = limitDb (hallGain);

        const auto acoustics = computeAcoustics (room);
        h.rt60 = acoustics.hasTail ? Reverb3DDsp::effectiveRt60 (h.base)[1] : 0.0f;

        // Lautheit halten: Direktschall (1/r) und Nachhall zusammen auf etwa den Pegel des trockenen Slots bringen
        const float r = jmax (1.0f, h.metresTo ({ 0.0f, 0.5f }));
        const float tail = acoustics.hasTail ? acoustics.tailEnergy[1] * jlimit (0.5f, 2.0f, s.decay) : 0.0f;
        const float makeup = 1.0f / std::sqrt (1.0f / (r * r) + hallGain * hallGain * tail);
        h.base.outputDb = 20.0f * std::log10 (jlimit (0.1f, 60.0f, makeup));
        return h;
    }

    Point<float> Hall::toRoom (Point<float> p) const
    {
        return { 0.5f * roomW + p.x / stageMaxX * stageHalfWidth, stageFrontY + p.y / stageMaxY * stageDepth };
    }

    float Hall::metresTo (Point<float> p) const
    {
        const auto m = toRoom (p);
        return std::hypot (m.x - 0.5f * roomW, m.y - listenerY);
    }

    float Hall::trebleLossDb (Point<float> p) const
    {
        return jmax (-12.0f, -0.45f * metresTo (p));
    }

    Reverb3DDsp::Settings Hall::source (Point<float> p) const
    {
        auto s = base;
        const auto m = toRoom (p);
        s.srcX = m.x / roomW;
        s.srcY = m.y / roomD;
        // hintere Reihen sitzen auf Stufen
        const float rise = jmax (0.0f, p.y - 0.6f) * 1.6f;
        s.srcZ = jmin (0.8f * roomH, floorHeight + 1.2f + rise);
        return s;
    }
}
