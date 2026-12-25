#include "StageCanvas.h"

using namespace juce;

namespace ens::ui
{
    using namespace v3;

    StageCanvas::StageCanvas() : Thread ("FH stage")
    {
        setOpaque (true);
        from = to = content.view = viewOf (Angle::hall, layoutAmerican, false);
        startThread (Thread::Priority::low);
    }

    StageCanvas::~StageCanvas()
    {
        signalThreadShouldExit();
        notify();
        stopThread (10000);
        cancelPendingUpdate();
    }

    void StageCanvas::setContent (const StageState& s)
    {
        const bool rebuilt = s.hall != content.hall || s.layout != content.layout || s.panorama != content.panorama;
        const bool seatsMoved = ! (s.slots == content.slots);
        // Pegel allein: das nächste Bild kommt über tick()
        const auto silent = [] (const std::vector<float>& l) { return std::none_of (l.begin(), l.end(), [] (float v) { return v > 0.004f; }); };
        const bool different = rebuilt || seatsMoved || s.selected != content.selected || silent (s.levels) != silent (content.levels);
        const bool newPlan = s.layout != content.layout || s.panorama != content.panorama;
        const auto view = content.view;
        content = s;
        content.view = view;
        content.showConductor = currentAngle != Angle::podium;
        if (seatsMoved && dragSlot >= 0)
            movedAt = time;
        if (newPlan)
            setAngle (currentAngle);
        if (different)
            changed();
    }

    void StageCanvas::setAngle (Angle a, bool immediately)
    {
        currentAngle = a;
        content.showConductor = a != Angle::podium;
        from = content.view;
        to = viewOf (a, content.layout, content.panorama);
        flight = immediately ? 1.0 : 0.0;
        if (immediately)
            content.view = to;
        changed();
    }

    void StageCanvas::tick (double seconds)
    {
        time += seconds;
        bool any = false;
        for (float l : content.levels)
            any = any || l > 0.004f;

        if (flight < 1.0)
        {
            flight = jmin (1.0, flight + seconds / 0.9);
            const float e = 1.0f - (float) std::pow (1.0 - flight, 3.0);
            content.view.pos = mix (from.pos, to.pos, e);
            content.view.target = mix (from.target, to.target, e);
            content.view.fov = from.fov + (to.fov - from.fov) * e;
            movedAt = time;
            changed();
        }
        else if (any && time - drawnAt > 0.045)      // spielen: 20 Bilder je Sekunde reichen, Kamera und Ziehen laufen schneller
        {
            drawnAt = time;
            content.time = (float) std::fmod (time, 3600.0);
            changed();
        }
        else if (! any && movedAt > 0.0 && time - movedAt > 0.15)
        {
            movedAt = -10.0;        // Bewegung vorbei: noch einmal in voller Güte
            changed();
        }
    }

    void StageCanvas::changed()
    {
        if (getWidth() < 8 || getHeight() < 8)
            return;
        const float scale = jlimit (0.4f, 2.0f, physicalScale * Component::getApproximateScaleFactorForComponent (this));
        // sehr große Fenster: das Bild wird höchstens 1500 Punkte breit gerechnet und dann vergrößert
        const float limit = jmin (1.0f, 1500.0f / ((float) getWidth() * scale));
        {
            const ScopedLock l (lock);
            order.state = content;
            order.width = jmax (8, roundToInt ((float) getWidth() * scale * limit));
            order.height = jmax (8, roundToInt ((float) getHeight() * scale * limit));
            order.quick = time - movedAt < 0.15;
            ++order.number;
        }
        notify();
    }

    void StageCanvas::run()
    {
        // so viele Helfer, wie der Rechner gut entbehren kann
        StageRenderer renderer (jlimit (1, 3, SystemStats::getNumCpus() / 4));
        uint32 done = 0;
        while (! threadShouldExit())
        {
            Order now;
            {
                const ScopedLock l (lock);
                if (order.number != done)
                    now = order;
            }
            if (now.width == 0)
            {
                wait (-1);
                continue;
            }
            done = now.number;

            Image image;            // jedes Bild neu: das alte wird vielleicht gerade gezeigt
            renderer.render (now.state, now.width, now.height, now.quick || now.width * now.height > 700000 ? 1 : 2, image);
            Pick p;
            renderer.copyPick (p);
            {
                const ScopedLock l (lock);
                finished = image;
                std::swap (finishedPick, p);
                finishedNumber = now.number;
                fresh = true;
                timing = renderer.timing();
            }
            triggerAsyncUpdate();
        }
    }

    void StageCanvas::handleAsyncUpdate()
    {
        {
            const ScopedLock l (lock);
            if (! std::exchange (fresh, false))
                return;
            shown = finished;
            std::swap (pick, finishedPick);
        }
        repaint();
    }

    bool StageCanvas::waitForImage (int timeoutMs)
    {
        changed();
        const auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;
        while (Time::getMillisecondCounter() < end)
        {
            {
                const ScopedLock l (lock);
                if (finishedNumber == order.number)
                    break;
            }
            Thread::sleep (5);
        }
        handleUpdateNowIfNeeded();
        return shown.isValid();
    }

    StageRenderer::Timing StageCanvas::lastTiming() const
    {
        const ScopedLock l (lock);
        return timing;
    }

    void StageCanvas::paint (Graphics& g)
    {
        const auto scale = (float) g.getInternalContext().getPhysicalPixelScaleFactor() / jmax (0.01f, Component::getApproximateScaleFactorForComponent (this));
        if (std::abs (scale - physicalScale) > 0.01f)
        {
            physicalScale = scale;          // Bildschirm mit anderer Auflösung: nächstes Bild passend
            MessageManager::callAsync ([safe = SafePointer<StageCanvas> (this)] { if (safe != nullptr) safe->changed(); });
        }
        g.fillAll (Colour (0xff0d0a09));
        if (shown.isValid())
        {
            g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
            g.drawImage (shown, getLocalBounds().toFloat());
        }
    }

    //==============================================================================
    Point<float> StageCanvas::toImage (Point<float> p) const
    {
        return { p.x * (float) pick.width / (float) jmax (1, getWidth()), p.y * (float) pick.height / (float) jmax (1, getHeight()) };
    }

    bool StageCanvas::labelPoint (int slot, Point<float>& p) const
    {
        if (pick.width == 0 || ! pick.labelPoint (slot, p))
            return false;
        p = { p.x * (float) getWidth() / (float) pick.width, p.y * (float) getHeight() / (float) pick.height };
        return true;
    }

    bool StageCanvas::stageAt (Point<float> p, Point<float>& place) const
    {
        V3 hit;
        if (pick.width == 0 || ! pick.groundAt (toImage (p), podiumAt.y, hit))
            return false;
        place = content.panorama ? Point<float> (jlimit (-1.0f, 1.0f, hit.x / panoramaHalfWidth), jlimit (-60.0f, 6.0f, 6.0f - (2.6f - hit.z) / 0.36f))
                                 : worldToStage (content.layout, hit);
        return true;
    }

    void StageCanvas::mouseMove (const MouseEvent& e)
    {
        float h = 0.0f;
        const int now = pick.slotAt (toImage (e.position), h);
        setMouseCursor (now >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::DraggingHandCursor);
        if (now != hovered)
        {
            hovered = now;
            if (auto* p = getParentComponent())
                p->repaint();
        }
    }

    void StageCanvas::mouseExit (const MouseEvent&)
    {
        hovered = -1;
        if (auto* p = getParentComponent())
            p->repaint();
    }

    void StageCanvas::mouseDown (const MouseEvent& e)
    {
        float h = 0.0f;
        const auto p = toImage (e.position);
        pressedSlot = pick.slotAt (p, h);
        lastMouse = e.position;
        orbiting = pressedSlot < 0;
        if (pressedSlot < 0)
            return;
        if (onSelect)
            onSelect (pressedSlot);
        if (e.mods.isPopupMenu())
        {
            if (onMenu)
                onMenu (pressedSlot);
            pressedSlot = -1;
            return;
        }
        grabHeight = h;
        if (! pick.groundAt (p, h, grabbed))
            pressedSlot = -1;
    }

    void StageCanvas::mouseDrag (const MouseEvent& e)
    {
        if (orbiting)
        {
            // um das Ziel kreisen
            const auto d = e.position - lastMouse;
            lastMouse = e.position;
            auto& v = content.view;
            const V3 arm = v.pos - v.target;
            const float r = length (arm);
            float phi = std::acos (jlimit (-1.0f, 1.0f, arm.y / jmax (0.1f, r))), theta = std::atan2 (arm.x, arm.z);
            theta -= d.x * 0.0075f;
            phi = jlimit (0.12f, 1.52f, phi - d.y * 0.006f);
            v.pos = v.target + V3 { std::sin (phi) * std::sin (theta), std::cos (phi), std::sin (phi) * std::cos (theta) } * r;
            flight = 1.0;
            movedAt = time;
            changed();
            return;
        }
        if (pressedSlot < 0 || (dragSlot < 0 && e.getDistanceFromDragStart() < 4))
            return;
        if (dragSlot < 0)
        {
            dragSlot = pressedSlot;
            if (onDragStart)
                onDragStart (dragSlot);
        }
        V3 hit;
        if (! pick.groundAt (toImage (e.position), grabHeight, hit))
            return;
        if (content.panorama)
        {
            if (onMoveInPanorama)
                onMoveInPanorama (dragSlot, jlimit (-1.0f, 1.0f, hit.x / panoramaHalfWidth), jlimit (-60.0f, 6.0f, 6.0f - (2.6f - hit.z) / 0.36f));
        }
        else if (onMoveOnStage)
        {
            const float k = metresPerUnit (content.layout);
            onMoveOnStage (dragSlot, { (hit.x - grabbed.x) / k, (grabbed.z - hit.z) / k });
        }
    }

    void StageCanvas::mouseUp (const MouseEvent&)
    {
        const int was = std::exchange (dragSlot, -1);
        pressedSlot = -1;
        orbiting = false;
        if (was >= 0 && onDragEnd)
            onDragEnd (was);
        changed();
    }

    void StageCanvas::mouseDoubleClick (const MouseEvent& e)
    {
        float h = 0.0f;
        const int slot = pick.slotAt (toImage (e.position), h);
        if (slot >= 0)
        {
            if (onOpen)
                onOpen (slot);
        }
        else
            setAngle (currentAngle);        // zurück zur Kamera
    }

    void StageCanvas::mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w)
    {
        content.view.fov = jlimit (12.0f, 70.0f, content.view.fov * (1.0f - w.deltaY * 0.35f));
        flight = 1.0;
        movedAt = time;
        changed();
    }
}
