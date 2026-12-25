#pragma once

// FH Ensemble Player - die 3D-Bühne in der Oberfläche: eigener Zeichen-Thread, Kamera, Maus.
// Was gezeigt wird, sagt der Editor über setContent(); Wünsche der Maus gehen über die Callbacks zurück.

#include "../View3d/StageRenderer.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace ens::ui
{
    class StageCanvas : public juce::Component,
                        private juce::Thread,
                        private juce::AsyncUpdater
    {
    public:
        StageCanvas();
        ~StageCanvas() override;

        /** Saal, Aufstellung, Slots, Pegel. Kamera und Zeit gehören der Bühne selbst. */
        void setContent (const v3::StageState&);
        /** 30-mal je Sekunde: Kamerafahrt, Bewegung, neues Bild anstoßen. */
        void tick (double seconds);

        void setAngle (v3::Angle, bool immediately = false);
        v3::Angle angle() const                     { return currentAngle; }

        /** Punkt für das Schild über einem Slot (lokale Koordinaten). */
        bool labelPoint (int slot, juce::Point<float>&) const;
        /** Ort auf der Bühne unter einem Punkt (Bühnen-Koordinaten); im Panorama x = Pan, y = Lautstärke in dB. */
        bool stageAt (juce::Point<float> local, juce::Point<float>& place) const;
        int slotAt (juce::Point<float> local) const { float h = 0.0f; return pick.slotAt (toImage (local), h); }
        int hoveredSlot() const                     { return hovered; }
        int draggedSlot() const                     { return dragSlot; }

        /** Bis ein fertiges Bild zum jetzigen Inhalt da ist (Bildschirmfotos, Tests). */
        bool waitForImage (int timeoutMs);
        v3::StageRenderer::Timing lastTiming() const;

        std::function<void (int slot)> onSelect, onMenu, onOpen;
        std::function<void (int slot)> onDragStart, onDragEnd;
        std::function<void (int slot, juce::Point<float> moved)> onMoveOnStage;             // Verschiebung seit dem Anfassen, Bühnen-Einheiten
        std::function<void (int slot, float pan, float volumeDb)> onMoveInPanorama;

        void paint (juce::Graphics&) override;
        void resized() override                     { changed(); }
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    private:
        void run() override;
        void handleAsyncUpdate() override;
        void changed();
        juce::Point<float> toImage (juce::Point<float> local) const;

        // Message-Thread
        v3::StageState content;
        v3::Angle currentAngle = v3::Angle::hall;
        v3::View from, to;
        double flight = 1.0, time = 0.0, movedAt = -10.0, drawnAt = -10.0;
        int hovered = -1, dragSlot = -1, pressedSlot = -1;
        bool orbiting = false;
        float grabHeight = 1.0f;
        v3::V3 grabbed;
        juce::Point<float> lastMouse;
        juce::Image shown;
        v3::Pick pick;
        float physicalScale = 1.0f;

        // Übergabe an den Zeichen-Thread und zurück
        mutable juce::CriticalSection lock;
        struct Order { v3::StageState state; int width = 0, height = 0; bool quick = false; juce::uint32 number = 0; } order;
        juce::Image finished;
        v3::Pick finishedPick;
        juce::uint32 finishedNumber = 0;
        bool fresh = false;
        v3::StageRenderer::Timing timing;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StageCanvas)
    };
}
