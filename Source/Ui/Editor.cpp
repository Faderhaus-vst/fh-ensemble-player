// FH Ensemble Player - Aufbau und Bedienung der Oberfläche, nach dem freigegebenen Entwurf (1440 x 900 Design-Pixel):
//   oben    Name, Presets, Ensemble, A/B, Undo, Ausgang, Latenz, An
//   links   12 Slots
//   Mitte   3D-Bühne mit Saal, Aufstellung, Modus und Kamera, oder der Sitzplan
//   unten   gewählter Slot | Humanize | Saal, darunter die Klaviatur
// Aussehen: Theme.h/.cpp. 3D: StageCanvas und View3d.

#include "../Processor.h"
#include "PlayerAssets.h"
#include "StageCanvas.h"
#include "Theme.h"
#include <map>

using namespace juce;

namespace ens
{
    namespace
    {
        using namespace ui;

        const String dash = String::fromUTF8 (" \xc2\xb7 ");
        const String times = String::fromUTF8 (" \xc3\x97 ");

        String short1 (float v)     { return fmt::number (v, 1).replace (",0", "").replace (".0", ""); }

        /** Slot auf der gemeinsamen Bühne: Spieler (0 = dieser) und Nummer. */
        struct StageRef { int player = 0, slot = 0; };
        StageRef refOf (int index)  { return { index / numSlots, index % numSlots }; }
    }

    //==============================================================================
    /** Menü eines Slots: laden, scannen, Sektion, leeren. */
    class SlotMenu
    {
    public:
        explicit SlotMenu (Processor& p) : processor (p) {}

        void show (int slot, Component& target)
        {
            const auto& info = processor.slotInfo (slot);
            PopupMenu menu;
            menu.addItem (1, pb::tr ("menu.loadSample"));
            menu.addItem (2, pb::tr ("menu.loadPlugin"));

            const auto list = processor.scanner().instruments();
            if (! list.isEmpty())
            {
                PopupMenu all, maker;
                String current;
                const auto flush = [&]
                {
                    if (maker.getNumItems() > 0)
                        all.addSubMenu (current.isNotEmpty() ? current : String ("?"), maker);
                    maker = {};
                };
                for (int i = 0; i < list.size(); ++i)
                {
                    if (list[i].manufacturerName != current)
                    {
                        flush();
                        current = list[i].manufacturerName;
                    }
                    maker.addItem (1000 + i, list[i].name);
                }
                flush();
                menu.addSubMenu (pb::tr ("menu.instruments"), all);
            }
            if (processor.scanner().isBusy())   menu.addItem (4, pb::tr ("menu.scanStop"));
            else                                menu.addItem (3, pb::tr (list.isEmpty() ? "menu.scanFirst" : "menu.scan"));

            if (info.kind != SlotKind::empty)
            {
                menu.addSeparator();
                if (processor.pluginIn (slot) != nullptr)
                    menu.addItem (5, pb::tr ("menu.openEditor"));
                if (info.errorKey.isNotEmpty())
                    menu.addItem (6, pb::tr ("menu.retry"));
                PopupMenu sections;
                addSections (sections, slot);
                menu.addSubMenu (pb::tr ("param.section"), sections);
                menu.addSeparator();
                menu.addItem (7, pb::tr ("menu.clear"));
            }

            showMenu (menu, target, [this, alive = std::weak_ptr<int> (token), slot, list] (int result)
            {
                if (alive.expired())
                    return;
                if (result >= 1000)     { processor.loadPlugin (slot, list[result - 1000]); return; }
                if (result >= 100)      { assignSection (slot, result - 100); return; }
                switch (result)
                {
                    case 1: browse (slot, true);  break;
                    case 2: browse (slot, false); break;
                    case 3: processor.scanner().scanAll(); break;
                    case 4: processor.scanner().cancel(); break;
                    case 5: processor.showPluginEditor (slot); break;
                    case 6: processor.retry (slot); break;
                    case 7: processor.clearSlot (slot); break;
                    default: break;
                }
            });
        }

        void showSections (int slot, Component& target)
        {
            PopupMenu menu;
            addSections (menu, slot);
            showMenu (menu, target, [this, alive = std::weak_ptr<int> (token), slot] (int result) { if (! alive.expired()) assignSection (slot, result - 100); });
        }

        void addSections (PopupMenu& menu, int slot) const
        {
            const int section = roundToInt (processor.params.getRawParameterValue (Processor::slotId (slot, "section"))->load());
            for (int s = 0; s < numSections; ++s)
                menu.addItem (100 + s, pb::tr (sectionKey (s)), true, s == section);
        }

        void browse (int slot, bool sample)
        {
            const auto& path = processor.slotInfo (slot).path;
            File start = File::isAbsolutePath (path) ? File (path) : File();
            if (sample != SampleData::isSampleFile (start))
                start = sample ? File::getSpecialLocation (File::userMusicDirectory)
                               : pluginFolder();
            chooser = std::make_unique<FileChooser> (pb::tr (sample ? "menu.loadSample" : "menu.loadPlugin"), start,
                                                     sample ? SampleData::wildcard() : pluginWildcard);
            // VST3 sind Dateien oder Ordner mit der Endung .vst3; der Dialog öffnet auch die Datei im Ordner
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                  [this, alive = std::weak_ptr<int> (token), slot] (const FileChooser& c)
            {
                if (alive.expired() || c.getResult() == File())
                    return;
                processor.loadAnyFile (slot, bundleOf (c.getResult()));
            });
        }

       #if JUCE_LINUX || JUCE_BSD
        static constexpr const char* pluginWildcard = "*.vst3;*.so";       // dort lässt sich nur eine Datei im Ordner wählen
        static File pluginFolder()      { return File::getSpecialLocation (File::userHomeDirectory).getChildFile (".vst3"); }
       #elif JUCE_MAC
        static constexpr const char* pluginWildcard = "*.vst3";
        static File pluginFolder()      { return File ("/Library/Audio/Plug-Ins/VST3"); }
       #else
        static constexpr const char* pluginWildcard = "*.vst3";
        static File pluginFolder()      { return File::getSpecialLocation (File::globalApplicationsDirectory).getChildFile ("Common Files/VST3"); }
       #endif

        /** Aus <Name>.vst3/Contents/x86_64-win/<Name>.vst3 wird das Bundle (Linux: .../x86_64-linux/<Name>.so). */
        static File bundleOf (const File& f)
        {
            const auto contents = f.getParentDirectory().getParentDirectory();
            const auto bundle = contents.getParentDirectory();
            return f.hasFileExtension ("vst3;so") && contents.getFileName() == "Contents" && bundle.hasFileExtension ("vst3") ? bundle : f;
        }

        void assignSection (int slot, int section)
        {
            ParamRef (processor.params, Processor::slotId (slot, "section")).setOncePlain ((float) section);
            ParamRef (processor.params, Processor::slotId (slot, "dx")).setOncePlain (0.0f);
            ParamRef (processor.params, Processor::slotId (slot, "dy")).setOncePlain (0.0f);
        }

    private:
        Processor& processor;
        std::unique_ptr<FileChooser> chooser;
        std::shared_ptr<int> token { std::make_shared<int> (0) };
    };

    //==============================================================================
    /** Eine Zeile der Slot-Liste. */
    class SlotRow : public Component,
                    public SettableTooltipClient
    {
    public:
        SlotRow (Processor& p, SlotMenu& m, int index)
            : processor (p), menu (m), slot (index), on (p.params, Processor::slotId (index, "on")), solo (p.params, Processor::slotId (index, "solo"))
        {
            setRepaintsOnMouseActivity (true);
        }

        std::function<void (Point<int> screen, bool finished)> onDragToStage;
        std::function<void()> onSelect;
        bool dropTarget = false, selected = false, silenced = false;

        void paint (Graphics& g) override
        {
            const auto& info = processor.slotInfo (slot);
            const bool filled = info.kind != SlotKind::empty, failed = info.errorKey.isNotEmpty(), enabled = on.value01() > 0.5f;
            const auto h = (float) getHeight();
            if (dropTarget || selected || isMouseOver (true))
            {
                g.setColour (dropTarget ? colour::ivory.withAlpha (0.22f) : selected ? colour::row : colour::rowHover);
                g.fillAll();
            }
            const float dim = ! filled || (enabled && ! silenced) ? 1.0f : 0.55f;
            drawText (g, String (slot + 1), { 16.0f, 0.0f, 18.0f, h }, font (14.0f, Weight::bold, true), (selected ? colour::ivory : colour::faint).withMultipliedAlpha (filled ? dim : 0.6f), Justification::centredRight);
            const float x = 45.0f, w = (failed || ! filled ? 268.0f : 174.0f) - x;
            if (! filled)
            {
                drawText (g, pb::tr ("slot.empty"), { x, 0.0f, w, h }, font (14.0f), isMouseOver() ? colour::ivory : colour::faint.withAlpha (0.75f));
                return;
            }
            const auto nameFont = font (14.0f, Weight::semiBold), subFont = font (12.0f);
            const auto name = info.loading ? pb::tr ("slot.loading", info.name) : info.name;
            drawText (g, shortened (nameFont, name, w), { x, 4.0f, w, 18.0f }, nameFont, colour::text.withMultipliedAlpha (dim));
            const auto below = failed ? pb::tr (info.errorKey) : sourceText();
            drawText (g, shortened (subFont, below, w), { x, 21.0f, w, 15.0f }, subFont, failed ? colour::alarm : Colour (0xffb3a593).withMultipliedAlpha (dim));
            if (failed)
                return;

            const auto meter = Rectangle<float> (182.0f, (h - 25.0f) * 0.5f, 4.0f, 25.0f);
            g.setColour (colour::deep);
            g.fillRoundedRectangle (meter, 2.0f);
            if (const float level = processor.slotLevel (slot); level > 0.01f)
            {
                g.setColour (colour::ivory);
                g.fillRoundedRectangle (meter.withTop (meter.getBottom() - 25.0f * level), 2.0f);
            }
            const bool soloOn = solo.value01() > 0.5f;
            if (soloOn || hoverIn (soloBox()))
            {
                g.setColour (soloOn ? colour::ivory : colour::ivory.withAlpha (0.12f));
                g.fillRoundedRectangle (soloBox(), 4.0f);
            }
            drawText (g, "S", soloBox(), font (12.0f, Weight::bold), soloOn ? colour::ink : Colour (0xffb3a593), Justification::centred);
            const auto lamp = powerBox().withSizeKeepingCentre (10.0f, 10.0f);
            if (enabled)
            {
                g.setColour (colour::ivory);
                g.fillEllipse (lamp);
            }
            g.setColour (hoverIn (powerBox()) ? colour::ivory : colour::label);
            g.drawEllipse (lamp.reduced (0.75f), 1.5f);
        }

        String shows() const
        {
            const auto& info = processor.slotInfo (slot);
            String t;
            t << info.name << info.errorKey << (info.loading ? "l" : "") << (int) info.kind << (selected ? "s" : "") << (silenced ? "m" : "") << (on.value01() > 0.5f ? "1" : "0")
              << (solo.value01() > 0.5f ? "1" : "0") << roundToInt (processor.slotLevel (slot) * 50.0f) << (info.kind == SlotKind::empty ? String() : sourceText());
            return t;
        }

        String sourceText() const
        {
            const int section = roundToInt (processor.params.getRawParameterValue (Processor::slotId (slot, "section"))->load());
            return pb::tr (processor.slotInfo (slot).kind == SlotKind::plugin ? "source.plugin" : "source.sample") + dash + pb::tr (sectionKey (section));
        }

        void mouseMove (const MouseEvent& e) override
        {
            const auto& info = processor.slotInfo (slot);
            setTooltip (info.kind == SlotKind::empty ? pb::tr ("tip.slotEmpty") : info.errorKey.isNotEmpty() ? info.path
                        : soloBox().contains (e.position) ? pb::tr ("tip.solo") : powerBox().contains (e.position) ? pb::tr ("tip.slotOn") : pb::tr ("tip.slotName"));
        }

        void mouseDown (const MouseEvent& e) override
        {
            action = Action::none;
            const auto& info = processor.slotInfo (slot);
            if (onSelect)
                onSelect();
            if (e.mods.isPopupMenu() || info.kind == SlotKind::empty || info.errorKey.isNotEmpty())
                action = Action::menu;
            else if (powerBox().contains (e.position))
                on.setOnce01 (on.value01() > 0.5f ? 0.0f : 1.0f);
            else if (soloBox().contains (e.position))
                solo.setOnce01 (solo.value01() > 0.5f ? 0.0f : 1.0f);
            else
                action = Action::press;
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (action == Action::press && e.getDistanceFromDragStart() > 6)
                action = Action::drag;
            if (action == Action::drag && onDragToStage)
                onDragToStage (e.getScreenPosition(), false);
        }
        void mouseUp (const MouseEvent& e) override
        {
            const auto was = std::exchange (action, Action::none);
            if (was == Action::drag && onDragToStage)
                onDragToStage (e.getScreenPosition(), true);
            else if (was == Action::menu)
                menu.show (slot, *this);
        }
        void mouseDoubleClick (const MouseEvent& e) override
        {
            if (e.position.x < 176.0f && processor.pluginIn (slot) != nullptr)
                processor.showPluginEditor (slot);
        }

    private:
        enum class Action { none, menu, press, drag };
        Rectangle<float> soloBox() const    { return Rectangle<float> (24.0f, 24.0f).withCentre ({ 210.0f, (float) getHeight() * 0.5f }); }
        Rectangle<float> powerBox() const   { return Rectangle<float> (26.0f, 26.0f).withCentre ({ 244.0f, (float) getHeight() * 0.5f }); }
        bool hoverIn (Rectangle<float> r) const { return isMouseOver() && r.contains (getMouseXYRelative().toFloat()); }

        Processor& processor;
        SlotMenu& menu;
        int slot;
        ParamRef on, solo;
        Action action = Action::none;
    };

    //==============================================================================
    /** Sitzplan von oben: Sektionen mit Winkeln und Metern, Slots als Nummern zum Ziehen. */
    class PlanView : public Component
    {
    public:
        struct Mark { int index = 0; Point<float> place; int section = secNone; bool foreign = false; };
        std::vector<Mark> marks;
        int layout = layoutAmerican, selected = -1;
        std::function<void (int index)> onSelect, onDragStart, onDragEnd, onMenu;
        std::function<void (int index, int section, Point<float> offset)> onPlace;

        static constexpr float R = 336.0f;
        Point<float> origin() const         { return { (float) getWidth() * 0.5f, 414.0f }; }
        bool stringsOnly() const
        {
            if (layout != layoutQuartet)
                return false;
            for (auto& m : marks)
                if (m.section == secNone || m.section > secCello)
                    return false;
            return true;
        }
        float unit() const                  { return R / (stringsOnly() ? 0.86f : 1.24f); }
        Point<float> toScreen (Point<float> s) const { return origin() + Point<float> (s.x, -s.y) * unit(); }
        Point<float> toStage (Point<float> p) const  { const auto d = (p - origin()) / unit(); return { d.x, -d.y }; }

        static Path sector (Point<float> c, float inner, float outer, float from, float to)
        {
            Path p;
            p.addCentredArc (c.x, c.y, outer, outer, 0.0f, degreesToRadians (from), degreesToRadians (to), true);
            p.addCentredArc (c.x, c.y, inner, inner, 0.0f, degreesToRadians (to), degreesToRadians (from), false);
            p.closeSubPath();
            return p;
        }

        void paint (Graphics& g) override
        {
            g.fillAll (colour::base);
            const auto c = origin();
            const auto small = font (12.0f), bold = font (14.0f, Weight::bold);
            const float k = unit(), metre = k / layoutMetres (layout);

            for (int a = -90; a <= 90; a += 30)
            {
                const auto end = c.getPointOnCircumference (R, degreesToRadians ((float) a));
                g.setColour (Colour (0xff584b44));
                const float dashes[] { 2.0f, 5.0f };
                g.drawDashedLine ({ c, end }, dashes, 2, 1.0f);
                if (std::abs (a) != 90)
                    drawText (g, String (std::abs (a)) + String::fromUTF8 ("\xc2\xb0"), Rectangle<float> (40.0f, 14.0f).withCentre (c.getPointOnCircumference (R + 11.0f, degreesToRadians ((float) a))), small, colour::muted, Justification::centred);
            }
            const float step = R / metre > 8.0f ? 2.0f : R / metre > 4.0f ? 1.0f : 0.5f;
            for (int i = 1; (float) i * step * metre < R; ++i)
            {
                const float r = (float) i * step * metre;
                Path ring;
                ring.addCentredArc (c.x, c.y, r, r, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
                g.setColour (Colour (0xff4a3f3a));
                g.strokePath (ring, PathStrokeType (1.0f));
                drawText (g, short1 ((float) i * step) + " m", Rectangle<float> (50.0f, 14.0f).withCentre ({ c.x + r, c.y + 11.0f }), small, colour::muted, Justification::centred);
            }

            const int chosen = [&] { for (auto& m : marks) if (m.index == selected) return m.section; return (int) secNone; }();
            for (int s = secViolin1; s < numSections; ++s)
            {
                if (stringsOnly() && s > secCello)
                    continue;
                const auto z = zoneOf (layout, s);
                const auto shape = sector (c, z.inner * k, z.outer * k, z.fromDeg + 0.5f, z.toDeg - 0.5f);
                const bool strings = s <= secBass, on = s == chosen, hot = s == hotSection;
                const auto fill = strings ? colour::ofSection (s) : Colour (0xff3b332f);
                g.setColour (hot ? fill.brighter (0.35f) : fill.withAlpha (on ? 1.0f : strings ? 0.88f : 0.75f));
                g.fillPath (shape);
                g.setColour (on || hot ? Colours::white : strings ? fill : colour::faint);
                g.strokePath (shape, PathStrokeType (on || hot ? 3.0f : 1.2f, PathStrokeType::curved));

                const auto ink = strings ? Colour (0xff17110f) : colour::text;
                const auto middle = z.centre();
                const float r = middle.getDistanceFromOrigin(), deg = 0.5f * (z.fromDeg + z.toDeg), depth = (z.outer - z.inner) * k;
                const auto name = pb::tr (sectionShortKey (s));
                const auto meta = String (roundToInt (std::abs (deg))) + String::fromUTF8 ("\xc2\xb0, ") + short1 (r * layoutMetres (layout)) + " m";
                // Name neben die Mitte: dort sitzt die Nummer
                auto at = toScreen (middle);
                const float w = textWidth (bold, name);
                if (depth <= 70.0f && std::abs (deg) <= 45.0f)
                {
                    // schmaler Ring: links der Name, rechts das Maß, beide folgen dem Ring
                    const auto along = [&] (const String& t, const Font& f, float side)
                    {
                        const float tw = textWidth (f, t), a = degreesToRadians (deg) + side * (15.0f + tw * 0.5f) / (r * k);
                        const auto p = c.getPointOnCircumference (r * k, a);
                        Graphics::ScopedSaveState state (g);
                        g.addTransform (AffineTransform::rotation (a, p.x, p.y));
                        drawText (g, t, Rectangle<float> (tw + 6.0f, 18.0f).withCentre (p), f, ink, Justification::centred);
                    };
                    const float half = degreesToRadians (z.toDeg - z.fromDeg) * 0.5f * r * k - 19.0f;
                    if (half > jmax (w, textWidth (small, meta)))
                    {
                        along (name, bold, -1.0f);
                        along (meta, small, 1.0f);
                    }
                    else        // zu schmal: Name über, Maß unter die Nummer
                        for (bool upper : { true, false })
                        {
                            const auto p = c.getPointOnCircumference (r * k + (upper ? 18.0f : -17.5f), degreesToRadians (deg));
                            Graphics::ScopedSaveState state (g);
                            g.addTransform (AffineTransform::rotation (degreesToRadians (deg), p.x, p.y));
                            drawText (g, upper ? name : meta, Rectangle<float> (120.0f, 14.0f).withCentre (p), font (upper ? 12.0f : 11.0f, upper ? Weight::bold : Weight::regular), ink, Justification::centred);
                        }
                    continue;
                }
                if (std::abs (deg) > 45.0f) at.y += 26.0f;
                else                        at.y -= 34.0f;
                drawText (g, name, Rectangle<float> (w + 6.0f, 17.0f).withCentre (at.translated (0.0f, -7.0f)), bold, ink, Justification::centred);
                drawText (g, meta, Rectangle<float> (100.0f, 14.0f).withCentre (at.translated (0.0f, 7.0f)), small, ink, Justification::centred);
            }

            g.setColour (colour::ivory);
            g.fillRoundedRectangle (Rectangle<float> (22.0f, 16.0f).withCentre (c), 2.0f);
            drawText (g, pb::tr ("plan.podium"), Rectangle<float> (80.0f, 14.0f).withCentre (c.translated (0.0f, 18.0f)), font (12.0f, Weight::semiBold), colour::text, Justification::centred);

            for (auto& m : marks)
            {
                const auto p = toScreen (m.place);
                const bool on = m.index == selected;
                const auto r = Rectangle<float> (24.0f, 24.0f).withCentre (p);
                g.setColour (on ? colour::ivory : Colour (0xff1d1614));
                g.fillEllipse (r);
                g.setColour (m.foreign ? colour::other : on ? Colour (0xff1d1614) : colour::ivory);
                g.drawEllipse (r.reduced (0.75f), 1.5f);
                drawText (g, String (refOf (m.index).slot + 1), r, font (12.5f, Weight::bold, true), on ? colour::ink : m.foreign ? colour::other : colour::ivory, Justification::centred);
            }
        }

        static float layoutMetres (int l)
        {
            static const float r[numLayouts] = { 9.5f, 9.5f, 6.0f, 2.6f };
            return r[jlimit (0, numLayouts - 1, l)];
        }

        int markAt (Point<float> p) const
        {
            int best = -1;
            float nearest = 16.0f;
            for (size_t i = 0; i < marks.size(); ++i)
                if (const float d = toScreen (marks[i].place).getDistanceFrom (p); d < nearest)
                {
                    nearest = d;
                    best = (int) i;
                }
            return best;
        }

        void mouseMove (const MouseEvent& e) override   { setMouseCursor (markAt (e.position) >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor); }
        void mouseDown (const MouseEvent& e) override
        {
            const int i = markAt (e.position);
            drag = i >= 0 ? marks[(size_t) i] : Mark { -1, {}, 0, false };
            if (i < 0)
                return;
            if (onSelect) onSelect (drag.index);
            if (e.mods.isPopupMenu())
            {
                if (onMenu) onMenu (drag.index);
                drag.index = -1;
            }
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (drag.index < 0 || (! moving && e.getDistanceFromDragStart() < 3))
                return;
            if (! moving)
            {
                moving = true;
                if (onDragStart) onDragStart (drag.index);
            }
            place (drag.index, drag.section, e.position);
        }
        void mouseUp (const MouseEvent&) override
        {
            if (std::exchange (moving, false) && onDragEnd)
                onDragEnd (drag.index);
            hotSection = secNone;
            repaint();
        }

        /** Einen Slot an einen Punkt setzen; die Fläche darunter wird seine Sektion. */
        void place (int index, int section, Point<float> p)
        {
            auto s = toStage (p);
            s = { jlimit (-stageMaxX, stageMaxX, s.x), jlimit (0.0f, stageMaxY, s.y) };
            hotSection = sectionAt (layout, s);
            const int now = hotSection != secNone ? hotSection : section;
            drag.section = now;
            if (onPlace)
                onPlace (index, now, s - zoneOf (layout, now).centre());
        }

    private:
        Mark drag;
        bool moving = false;
        int hotSection = secNone;
    };

    //==============================================================================
    /** Klaviatur A0 bis C8: spielt die Slots, zeigt Noten und den Tonumfang des gewählten Slots (Balken: Enden ziehen). */
    class KeyboardView : public Component, public SettableTooltipClient
    {
    public:
        explicit KeyboardView (Processor& p) : processor (p) {}
        int slot = 0;

        static constexpr int first = 21, last = 108, whites = 52;
        static bool isBlack (int n)         { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
        static int whitesBelow (int n)      { int c = 0; for (int i = first; i < n; ++i) c += isBlack (i) ? 0 : 1; return c; }
        float whiteWidth() const            { return (float) getWidth() / (float) whites; }
        Rectangle<float> keyBox (int n) const
        {
            const float x = (float) whitesBelow (n) * whiteWidth();
            return isBlack (n) ? Rectangle<float> (x - 8.0f, 6.0f, 16.0f, 62.0f) : Rectangle<float> (x + 0.75f, 6.0f, whiteWidth() - 1.5f, (float) getHeight() - 10.0f);
        }
        int plain (const char* n) const     { return roundToInt (processor.params.getRawParameterValue (Processor::slotId (slot, n))->load()); }

        void paint (Graphics& g) override
        {
            g.fillAll (colour::deep);
            const int lo = plain ("low"), hi = plain ("high");
            g.setColour (colour::list);
            g.fillRect (0, 0, getWidth(), 6);
            g.setColour (hotEdge != 0 || isMouseOver() ? colour::red.brighter (0.15f) : colour::red);
            const float x0 = (float) whitesBelow (jlimit (first, last + 1, lo)) * whiteWidth(), x1 = (float) whitesBelow (jlimit (first, last + 1, hi + 1)) * whiteWidth();
            g.fillRect (Rectangle<float> (x0, 0.0f, jmax (3.0f, x1 - x0), 6.0f));
            for (bool black : { false, true })
                for (int n = first; n <= last; ++n)
                {
                    if (isBlack (n) != black)
                        continue;
                    const bool in = n >= lo && n <= hi, held = processor.isNoteHeld (n) || n == playing;
                    g.setColour (Colour (black ? held ? 0xffd3434a : in ? 0xff1c1715 : 0xff2c2624 : held ? 0xffe8777b : in ? 0xfff3ecdf : 0xff8b8178));
                    g.fillRoundedRectangle (keyBox (n), 2.0f);
                    if (! black && n % 12 == 0)
                        drawText (g, pb::noteText (n), keyBox (n).removeFromBottom (18.0f), font (11.0f), Colour (0xff6b6058), Justification::centred);
                }
        }

        String shows() const
        {
            String t = String (plain ("low")) + "," + String (plain ("high"));
            for (int n = first; n <= last; ++n)
                if (processor.isNoteHeld (n))
                    t << "," << n;
            return t;
        }

        int noteAt (Point<float> p) const
        {
            for (bool black : { true, false })
                for (int n = first; n <= last; ++n)
                    if (isBlack (n) == black && keyBox (n).contains (p))
                        return n;
            return -1;
        }
        int edgeAt (Point<float> p) const       // -1 = unteres Ende, 1 = oberes, 0 = keins
        {
            if (p.y > 10.0f)
                return 0;
            const float x0 = keyBox (jlimit (first, last, plain ("low"))).getX(), x1 = keyBox (jlimit (first, last, plain ("high"))).getRight();
            return std::abs (p.x - x0) <= std::abs (p.x - x1) ? -1 : 1;
        }

        void mouseMove (const MouseEvent& e) override
        {
            setMouseCursor (edgeAt (e.position) != 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
            setTooltip (edgeAt (e.position) != 0 ? pb::tr ("tip.range") : String());
        }
        void mouseDown (const MouseEvent& e) override
        {
            hotEdge = edgeAt (e.position);
            if (hotEdge != 0)
            {
                range = std::make_unique<ParamRef> (processor.params, Processor::slotId (slot, hotEdge < 0 ? "low" : "high"));
                range->begin();
                mouseDrag (e);
                return;
            }
            press (noteAt (e.position));
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (hotEdge != 0 && range != nullptr)
            {
                const int n = noteAt ({ jlimit (0.0f, (float) getWidth() - 1.0f, e.position.x), 80.0f });
                if (n >= 0)
                    range->setPlain ((float) (hotEdge < 0 ? jmin (n == first ? 0 : n, plain ("high")) : jmax (n == last ? 127 : n, plain ("low"))));
                repaint();
                return;
            }
            press (noteAt (e.position));
        }
        void mouseUp (const MouseEvent&) override
        {
            if (hotEdge != 0 && range != nullptr)
                range->end();
            range = nullptr;
            hotEdge = 0;
            press (-1);
        }
        void press (int n)
        {
            if (n == playing)
                return;
            if (playing >= 0) processor.playNote (playing, false);
            playing = n;
            if (playing >= 0) processor.playNote (playing, true);
            repaint();
        }

    private:
        Processor& processor;
        int playing = -1, hotEdge = 0;
        std::unique_ptr<ParamRef> range;
    };

    //==============================================================================
    /** Ein Saal zum Auswählen: kleines Bild und Name. */
    class HallThumb : public Component
    {
    public:
        explicit HallThumb (int h) : hall (h)
        {
            static const char* const names[numHalls] = { "thumbconcert_jpg", "thumbauditorium_jpg", "thumbchurch_jpg", "thumbscoring_jpg", "thumbchamber_jpg", "thumbclub_jpg", "thumbopenair_jpg" };
            int size = 0;
            if (const auto* data = PlayerAssets::getNamedResource (names[h], size))
                image = ImageFileFormat::loadFrom (data, (size_t) size);
            setRepaintsOnMouseActivity (true);
        }
        bool on = false;
        std::function<void()> onClick;

        void paint (Graphics& g) override
        {
            const auto b = getLocalBounds().toFloat().reduced (2.0f);
            Path shape;
            shape.addRoundedRectangle (b, 6.0f);
            {
                Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (shape);
                g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
                g.drawImage (image, b, RectanglePlacement::fillDestination);
                if (isMouseOver() && ! on)
                    g.fillAll (Colours::white.withAlpha (0.10f));
                g.setGradientFill (ColourGradient (Colour (0x000a0706), 0.0f, b.getBottom() - 34.0f, Colour (0xe00a0706), 0.0f, b.getBottom(), false));
                g.fillRect (b.withTop (b.getBottom() - 34.0f));
            }
            drawText (g, pb::tr (hallKey (hall)), b.withTrimmedLeft (9.0f).removeFromBottom (23.0f), font (13.0f, Weight::semiBold), colour::text);
            g.setColour (on ? colour::ivory : colour::ivory.withAlpha (0.28f));
            g.drawRoundedRectangle (b.expanded (on ? 0.5f : 0.0f), 6.0f, on ? 2.0f : 1.0f);
        }
        void mouseUp (const MouseEvent& e) override     { if (e.mouseWasClicked() && onClick) onClick(); }

    private:
        int hall;
        Image image;
    };

    //==============================================================================
    /** Über der Bühne: Verlauf, Name des Saals, Player des Ensembles, Schilder. Klicks gehen durch. */
    class StageOverlay : public Component
    {
    public:
        struct Label { String text; Point<float> at; bool selected = false, foreign = false; };
        struct Row { String name; bool self = false, leads = false; };
        std::vector<Label> labels;
        std::vector<Row> players;
        String hallName, facts, hint;
        bool plan = false;

        StageOverlay()      { setInterceptsMouseClicks (false, false); }

        void paint (Graphics& g) override
        {
            const auto w = (float) getWidth(), h = (float) getHeight();
            if (! plan)
            {
                g.setGradientFill (ColourGradient (Colour (0xbd0d0908), 0.0f, 0.0f, Colour (0x000d0908), 0.0f, 108.0f, false));
                g.fillRect (0.0f, 0.0f, w, 108.0f);
                g.setGradientFill (ColourGradient (Colour (0x000d0908), 0.0f, h * 0.70f, Colour (0xcc0d0908), 0.0f, h, false));
                g.fillRect (0.0f, h * 0.70f, w, h * 0.30f);

                for (auto& l : labels)
                {
                    const auto f = font (13.0f, Weight::semiBold);
                    const float tw = textWidth (f, l.text) + 18.0f;
                    const auto b = Rectangle<float> (jlimit (4.0f, jmax (4.0f, w - tw - 4.0f), l.at.x - tw * 0.5f), jmax (4.0f, l.at.y - 29.0f), tw, 23.0f);
                    if (b.getBottom() > h - 92.0f)
                        continue;
                    g.setColour (l.selected ? colour::ivory : Colour (0xd1140f0d));
                    g.fillRoundedRectangle (b, 5.0f);
                    if (l.foreign)
                    {
                        g.setColour (colour::other);
                        g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.2f);
                    }
                    drawText (g, l.text, b, f, l.selected ? colour::ink : l.foreign ? colour::other : colour::text, Justification::centred);
                }
            }
            drawText (g, hallName, { 20.0f, 12.0f, 330.0f, 34.0f }, title (30.0f), colour::text);
            drawText (g, facts, { 20.0f, 47.0f, 330.0f, 19.0f }, font (14.0f), colour::soft);
            float y = 78.0f;
            if (hint.isNotEmpty())
            {
                g.setColour (colour::text);
                g.setFont (font (15.0f));
                g.drawFittedText (hint, 20, 80, 200, 84, Justification::topLeft, 4, 1.0f);
                y = 170.0f;
            }
            if (players.size() > 1)
            {
                const auto f = font (13.0f, Weight::semiBold);
                float widest = 0.0f;
                for (auto& p : players)
                    widest = jmax (widest, textWidth (f, p.name) + (p.leads ? 20.0f : 0.0f));
                g.setColour (Colour (0xd1140f0d));
                g.fillRoundedRectangle (16.0f, y, jmin (300.0f, widest + 40.0f), 8.0f + 21.0f * (float) players.size(), 7.0f);
                y += 4.0f;
                for (auto& p : players)
                {
                    g.setColour (p.self ? colour::ivory : colour::other);
                    g.fillEllipse (27.0f, y + 6.5f, 8.0f, 8.0f);
                    drawText (g, shortened (f, p.name, 240.0f), { 43.0f, y, 250.0f, 21.0f }, f, p.self ? colour::text : colour::other);
                    if (p.leads)
                        ds::drawIcon (g, ds::Icon::star, Rectangle<float> (13.0f, 13.0f).withPosition (48.0f + jmin (240.0f, textWidth (f, p.name)), y + 4.0f), colour::ivory);
                    y += 21.0f;
                }
            }
        }
    };

    //==============================================================================
    class MainView : public Component,
                     public FileDragAndDropTarget
    {
    public:
        explicit MainView (Processor& p) : processor (p), session (Session::of (p)), menu (p), presetMenu (p.presets(), presetName), output (p.params, "output"), keys (p)
        {
            setSize (metrics::designW, metrics::designH);
            buildHeader();
            buildList();
            buildStage();
            buildPanels();
            addAndMakeVisible (keys);
            keys.setBounds (0, metrics::keysY, metrics::designW, metrics::keysH);
            processor.scanner().onChange = [this] { repaint (0, metrics::headH, metrics::listW, 40); };
            for (auto& t : thumbs)
                t->setBufferedToImage (true);       // liegen über der Bühne, die sich ständig ändert
            for (auto* c : { &layout, &mode, &views })
                c->setBufferedToImage (true);
            languageChanged();
            refresh();
        }

        ~MainView() override                    { processor.scanner().onChange = nullptr; }

        StageCanvas& stage()                    { return canvas; }

        void showPage (int p)                   { page = p; rebuildSlotPanel(); }

        void languageChanged()
        {
            presetPrevious.setTooltip (pb::tr ("preset.prev.tip"));
            presetNext.setTooltip (pb::tr ("preset.next.tip"));
            presetName.setTooltip (pb::tr ("preset.bar.tip"));
            undo.setTooltip (pb::tr ("pro.undo"));
            redo.setTooltip (pb::tr ("pro.redo"));
            settings.setTooltip (pb::tr ("kit.settings.language"));
            power.setTooltip (pb::tr ("kit.bypass"));
            slotAB.setTooltip (pb::tr ("pro.ab.tip"));
            ensemble.setTooltip (pb::tr ("tip.ensemble"));
            humanMenu.setTooltip (pb::tr ("tip.humanizePresets"));
            mode.setTooltip (pb::tr ("tip.mode"));
            layout.setTooltip (pb::tr ("tip.layout"));
            listener.setTooltip (pb::tr ("tip.listener"));
            sectionButton.setTooltip (pb::tr ("tip.section"));
            placeChoices();
            repaint();
        }

        /** 30-mal je Sekunde. */
        void tick (double seconds)
        {
            refresh();
            canvas.tick (seconds);
        }

        //--- Dateien ablegen --------------------------------------------------------------
        bool isInterestedInFileDrag (const StringArray& files) override
        {
            for (auto& f : files)
                if (Processor::canLoad (File (f)))
                    return true;
            return false;
        }
        void fileDragMove (const StringArray&, int x, int y) override
        {
            const int row = rowAt (x, y);
            showDropTarget (row >= 0 ? row : processor.firstEmptySlot());
        }
        void fileDragExit (const StringArray&) override     { showDropTarget (-1); }
        void filesDropped (const StringArray& files, int x, int y) override
        {
            showDropTarget (-1);
            int slot = rowAt (x, y);
            const Point<float> drop ((float) x, (float) y);
            const bool onStage = slot < 0 && canvas.getBounds().toFloat().contains (drop);
            bool first = true;
            for (auto& path : files)
            {
                const auto f = SlotMenu::bundleOf (File (path));
                if (! Processor::canLoad (f))
                    continue;
                if (! first || slot < 0)
                    slot = processor.firstEmptySlot();      // weitere Dateien in die nächsten freien Slots
                if (slot < 0)
                    break;
                processor.loadAnyFile (slot, f);
                if (first && onStage)
                    placeAt (slot, drop, true);
                select (slot);
                first = false;
            }
        }

    private:
        //--- Kopf ------------------------------------------------------------------------
        void buildHeader()
        {
            presetPrevious.icon = ds::Icon::chevronLeft;
            presetNext.icon = ds::Icon::chevronRight;
            presetPrevious.ink = presetNext.ink = colour::text;
            presetPrevious.onClick = [this] { session.perform ([this] { processor.presets().step (-1); }); };
            presetNext.onClick = [this] { session.perform ([this] { processor.presets().step (1); }); };
            presetName.text = [this] { auto& p = processor.presets(); return p.getCurrentDisplayName() + (p.isModified() ? " *" : ""); };
            presetName.onClick = [this] { presetMenu.show (PopupMenu::Options().withTargetComponent (presetName).withMinimumWidth (260), {}, &getLookAndFeel()); };
            ensemble.text = [this]
            {
                const int n = (int) processor.ensemblePlayers().size();
                return processor.isInEnsemble() ? pb::tr ("ensemble.connected", n) : pb::tr ("ensemble.alone");
            };
            ensemble.lit = [this] { return processor.isInEnsemble(); };
            ensemble.chevron = true;
            ensemble.onClick = [this] { showEnsembleMenu(); };
            slotAB.get = [this] { return session.activeSlot(); };
            slotAB.set = [this] (int i) { session.selectSlot (i); };
            undo.onClick = [this] { session.undo(); };
            redo.onClick = [this] { session.redo(); };
            undo.draw = [] (Graphics& g, Rectangle<float> r, Colour c) { drawTurn (g, r, c, false); };
            redo.draw = [] (Graphics& g, Rectangle<float> r, Colour c) { drawTurn (g, r, c, true); };
            settings.icon = ds::Icon::settings;
            settings.ink = colour::muted;
            settings.onClick = [this] { pb::showLanguageMenu (settings); };
            power.onClick = [this] { ParamRef (processor.params, "bypass").setOnce01 (isBypassed() ? 0.0f : 1.0f); };

            for (auto* c : std::initializer_list<Component*> { &presetPrevious, &presetName, &presetNext, &ensemble, &slotAB, &undo, &redo, &outputBar, &settings, &power })
                addAndMakeVisible (c);
            presetPrevious.setBounds (306, 9, 32, 34);
            presetName.setBounds (338, 9, 316, 34);
            presetNext.setBounds (654, 9, 32, 34);
            ensemble.setBounds (704, 9, 210, 34);
            slotAB.setBounds (932, 9, slotAB.preferredSize().x, 34);
            undo.setBounds (1004, 9, 32, 34);
            redo.setBounds (1036, 9, 32, 34);
            outputBar.setBounds (1078, 9, 218, 34);
            settings.setBounds (1354, 10, 32, 32);
            power.setBounds (1390, 9, 34, 34);
            outputBar.view = power.view = this;
        }

        /** Bogen mit Pfeil: Rückgängig (nach links) oder Wiederholen. */
        static void drawTurn (Graphics& g, Rectangle<float> r, Colour c, bool forward)
        {
            Path p;
            p.startNewSubPath (4.0f, 7.0f);
            p.lineTo (11.0f, 7.0f);
            p.cubicTo (17.5f, 7.0f, 17.5f, 15.5f, 11.0f, 15.5f);
            p.lineTo (7.5f, 15.5f);
            p.startNewSubPath (7.5f, 3.5f);
            p.lineTo (4.0f, 7.0f);
            p.lineTo (7.5f, 10.5f);
            auto t = AffineTransform::translation (r.getCentreX() - 10.0f, r.getCentreY() - 10.0f);
            if (forward)
                t = AffineTransform::scale (-1.0f, 1.0f, 10.0f, 10.0f).followedBy (t);
            g.setColour (c);
            g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded), t);
        }

        bool isBypassed() const     { return processor.getBypassParameter()->getValue() > 0.5f; }

        void showEnsembleMenu()
        {
            PopupMenu m;
            const auto open = processor.openEnsembles();
            const auto own = processor.getLink().ensemble();
            if (! processor.getLink().isShared())
                m.addItem (99, pb::tr ("ensemble.notShared"), false);
            if (own == 0)
                m.addItem (1, pb::tr ("ensemble.start"));
            for (int i = 0; i < (int) open.size(); ++i)
                if (open[(size_t) i].id != own)
                    m.addItem (100 + i, pb::tr ("ensemble.join", String::fromUTF8 (open[(size_t) i].name), open[(size_t) i].players));
            if (own != 0)
            {
                m.addSectionHeader (pb::tr (processor.leadsEnsemble() ? "ensemble.leading" : "ensemble.following"));
                m.addItem (2, pb::tr ("ensemble.leave"));
            }
            m.addSeparator();
            m.addItem (3, pb::tr ("ensemble.rename"));
            showMenu (m, ensemble, [safe = SafePointer<MainView> (this), open] (int r)
            {
                if (safe == nullptr)
                    return;
                auto& p = safe->processor;
                if (r >= 100)       p.joinEnsemble (open[(size_t) (r - 100)].id);
                else if (r == 1)    p.startEnsemble();
                else if (r == 2)    p.leaveEnsemble();
                else if (r == 3)    safe->renamePlayer();
                safe->foreignSelected = -1;
            });
        }

        void renamePlayer()
        {
            auto* w = new AlertWindow (pb::tr ("ensemble.rename"), pb::tr ("ensemble.renameText"), MessageBoxIconType::NoIcon, this);
            w->setLookAndFeel (&getLookAndFeel());
            w->addTextEditor ("name", processor.playerName());
            w->addButton (pb::tr ("ensemble.ok"), 1, KeyPress (KeyPress::returnKey));
            w->addButton (pb::tr ("kit.cancel"), 0, KeyPress (KeyPress::escapeKey));
            w->enterModalState (true, ModalCallbackFunction::create ([safe = SafePointer<MainView> (this), w] (int r)
            {
                if (r == 1 && safe != nullptr)
                    safe->processor.setPlayerName (w->getTextEditorContents ("name"));
            }), true);
        }

        /** Ausgangspegel mit Anzeige. */
        struct OutputBar : Component
        {
            MainView* view = nullptr;
            OutputBar()                         { setRepaintsOnMouseActivity (true); setMouseCursor (MouseCursor::LeftRightResizeCursor); }
            Rectangle<float> bar() const        { return { 54.0f, 15.0f, 100.0f, 4.0f }; }
            void paint (Graphics& g) override
            {
                const auto f = font (14.0f);
                drawText (g, view->output.name(), { 0.0f, 0.0f, 54.0f, 34.0f }, f, colour::muted);
                const auto b = bar();
                g.setColour (colour::deep);
                g.fillRoundedRectangle (b, 2.0f);
                const float x = b.getX() + b.getWidth() * view->output.value01();
                g.setColour (colour::ivory);
                g.fillRoundedRectangle (b.withRight (x), 2.0f);
                if (view->meter > 0.01f)
                {
                    g.setColour (view->clipped ? colour::red : colour::label);
                    g.fillRoundedRectangle (b.translated (0.0f, 9.0f).withHeight (2.0f).withWidth (b.getWidth() * view->meter), 1.0f);
                }
                g.setColour (colour::ivory);
                g.fillEllipse (Rectangle<float> (12.0f, 12.0f).withCentre ({ x, b.getCentreY() }));
                drawText (g, view->output.text(), { 160.0f, 0.0f, 62.0f, 34.0f }, font (14.0f, Weight::semiBold, true), colour::text);
            }
            void mouseDown (const MouseEvent&) override         { start = view->output.value01(); view->output.begin(); }
            void mouseDrag (const MouseEvent& e) override       { view->output.set01 (jlimit (0.0f, 1.0f, start + (float) e.getDistanceFromDragStartX() / 100.0f * (e.mods.isShiftDown() ? 0.2f : 1.0f))); repaint(); }
            void mouseUp (const MouseEvent&) override           { view->output.end(); }
            void mouseDoubleClick (const MouseEvent&) override  { view->output.reset(); repaint(); }
            float start = 0.0f;
        };

        struct PowerButton : Component, SettableTooltipClient
        {
            MainView* view = nullptr;
            std::function<void()> onClick;
            PowerButton()                       { setRepaintsOnMouseActivity (true); }
            void paint (Graphics& g) override
            {
                const auto c = view->isBypassed() ? Colour (0xff85786a) : colour::ivory;
                const auto b = getLocalBounds().toFloat().reduced (0.75f);
                if (isMouseOver())
                {
                    g.setColour (colour::ivory.withAlpha (0.10f));
                    g.fillEllipse (b);
                }
                g.setColour (c);
                g.drawEllipse (b, 1.5f);
                ds::drawIcon (g, ds::Icon::power, b.withSizeKeepingCentre (18.0f, 18.0f), c);
            }
            void mouseUp (const MouseEvent& e) override         { if (e.mouseWasClicked()) onClick(); }
        };

        //--- Liste -----------------------------------------------------------------------
        void buildList()
        {
            for (int i = 0; i < numSlots; ++i)
            {
                auto row = std::make_unique<SlotRow> (processor, menu, i);
                row->setBounds (0, metrics::headH + 40 + i * 41, metrics::listW - 1, 41);
                row->onSelect = [this, i] { select (i); };
                row->onDragToStage = [this, i] (Point<int> screen, bool finished)
                {
                    const auto at = getLocalPoint (nullptr, screen.toFloat());
                    if (canvas.getBounds().toFloat().contains (at))
                        placeAt (i, at, finished);
                    else if (finished)
                        endPlace();
                };
                addAndMakeVisible (*row);
                rows.push_back (std::move (row));
            }
        }

        int rowAt (int x, int y) const
        {
            for (int i = 0; i < numSlots; ++i)
                if (rows[(size_t) i]->getBounds().contains (x, y))
                    return i;
            return -1;
        }
        void showDropTarget (int row)
        {
            for (int i = 0; i < numSlots; ++i)
                if (std::exchange (rows[(size_t) i]->dropTarget, i == row) != (i == row))
                    rows[(size_t) i]->repaint();
        }

        /** Slot an einen Punkt der Bühne oder des Plans setzen (Koordinaten dieser Ansicht). */
        void placeAt (int slot, Point<float> at, bool finished)
        {
            const bool panorama = processor.hallValue (fieldMode) < 0.5f;
            if (placing != slot)
            {
                endPlace();
                beginMove (slot);
                placing = slot;
            }
            if (planView.isVisible())
                planView.place (slot, sectionOf (slot), at - planView.getPosition().toFloat());
            else if (Point<float> p; canvas.stageAt (at - canvas.getPosition().toFloat(), p))
            {
                if (panorama)
                    setPanorama (slot, p.x, p.y, false);
                else
                {
                    const int layoutNow = roundToInt (processor.hallValue (fieldLayout));
                    p = { jlimit (-stageMaxX, stageMaxX, p.x), jlimit (0.0f, stageMaxY, p.y) };
                    const int found = sectionAt (layoutNow, p), section = found != secNone ? found : sectionOf (slot);
                    setPlace (slot, section, p - zoneOf (layoutNow, section).centre(), false);
                }
            }
            if (finished)
                endPlace();
        }
        void endPlace()
        {
            if (placing >= 0)
                endMove (placing);
            placing = -1;
        }

        //--- Bühne -----------------------------------------------------------------------
        void buildStage()
        {
            const Rectangle<int> area (metrics::listW, metrics::headH, metrics::designW - metrics::listW, metrics::mainH);
            for (auto* c : std::initializer_list<Component*> { &canvas, &planView, &overlay })
            {
                addAndMakeVisible (c);
                c->setBounds (area);
            }
            planView.setVisible (false);

            canvas.onSelect = [this] (int i) { select (i); };
            canvas.onMenu = [this] (int i) { if (i < numSlots) menu.show (i, *rows[(size_t) i]); };
            canvas.onOpen = [this] (int i) { if (i < numSlots) openSound (i); };
            canvas.onDragStart = [this] (int i)
            {
                const auto& s = content.slots[(size_t) i];
                dragFrom = s.offset;
                beginMove (i);
            };
            canvas.onMoveOnStage = [this] (int i, Point<float> d) { setPlace (i, content.slots[(size_t) i].section, dragFrom + d, false); };
            canvas.onMoveInPanorama = [this] (int i, float pan, float volume) { setPanorama (i, pan, volume, false); };
            canvas.onDragEnd = [this] (int i) { endMove (i); };

            planView.onSelect = canvas.onSelect;
            planView.onMenu = canvas.onMenu;
            planView.onDragStart = [this] (int i) { beginMove (i); };
            planView.onDragEnd = canvas.onDragEnd;
            planView.onPlace = [this] (int i, int section, Point<float> offset) { setPlace (i, section, offset, false); };

            const auto field = [this] (Choice& c, HallField f)
            {
                c.get = [this, f] { return roundToInt (processor.hallValue (f)); };
                c.set = [this, f] (int i) { processor.setHallValue (f, (float) i); };
                addAndMakeVisible (c);
            };
            field (layout, fieldLayout);
            field (mode, fieldMode);
            views.get = [this] { return view; };
            views.set = [this] (int i) { showView (i); };
            addAndMakeVisible (views);

            for (int i = 0; i < numHalls; ++i)
            {
                auto t = std::make_unique<HallThumb> (i);
                const int w = (area.getWidth() - 32 - 6 * 8) / numHalls;
                t->setBounds (area.getX() + 14 + i * (w + 8), area.getBottom() - 88, w + 4, 78);
                t->onClick = [this, i] { processor.setHallValue (fieldHall, (float) i); };
                addAndMakeVisible (*t);
                thumbs.push_back (std::move (t));
            }
        }

        void placeChoices()
        {
            const int right = metrics::designW - 16, top = metrics::headH + 14;
            const auto m = mode.preferredSize(), l = layout.preferredSize(), v = views.preferredSize(), e = listener.preferredSize();
            mode.setBounds (right - m.x, top, m.x, m.y);
            layout.setBounds (right - m.x - 10 - l.x, top, l.x, l.y);
            views.setBounds (right - v.x, top + 50, v.x, v.y);
            listener.setBounds (metrics::designW - 22 - e.x, panelTop + 18, e.x, e.y);
        }

    public:
        void showView (int v)
        {
            view = v;
            const bool plan = v == 5;
            planView.setVisible (plan);
            canvas.setVisible (! plan);
            if (! plan)
                canvas.setAngle ((v3::Angle) v);
            refresh();
            overlay.repaint();
        }

    private:
        //--- Verschieben: eigene Slots direkt, fremde als Bitte ---------------------------------
        void beginMove (int i)
        {
            const auto r = refOf (i);
            moveStage = processor.hallValue (fieldMode) > 0.5f;
            if (r.player > 0)
            {
                dragId = (uint32) Random::getSystemRandom().nextInt() | 1u;
                lastMove.slot = -1;         // noch nichts bewegt
                return;
            }
            for (auto* n : { "section", "dx", "dy", "pan", "vol" })
                if (moveStage == (n[0] == 's' || n[0] == 'd'))
                    ParamRef (processor.params, Processor::slotId (r.slot, n)).begin();
        }
        void endMove (int i)
        {
            const auto r = refOf (i);
            if (r.player > 0)
            {
                lastMove.last = true;
                sendMove (r);
                return;
            }
            for (auto* n : { "section", "dx", "dy", "pan", "vol" })
                if (moveStage == (n[0] == 's' || n[0] == 'd'))
                    ParamRef (processor.params, Processor::slotId (r.slot, n)).end();
        }
        void sendMove (StageRef r)
        {
            const auto& players = processor.ensemblePlayers();
            int k = 0;
            for (auto& p : players)
                if (! p.self && ++k == r.player)
                    processor.requestMove (p.id, lastMove);
        }
        void setPlace (int i, int section, Point<float> offset, bool last)
        {
            const auto r = refOf (i);
            offset = { jlimit (-2.2f, 2.2f, offset.x), jlimit (-1.2f, 1.2f, offset.y) };
            if (r.player > 0)
            {
                lastMove = { r.slot, true, section, offset.x, offset.y, dragId, last };
                sendMove (r);
                return;
            }
            const auto set = [&] (const char* n, float v) { ParamRef (processor.params, Processor::slotId (r.slot, n)).setPlain (v); };
            set ("section", (float) section);
            set ("dx", offset.x);
            set ("dy", offset.y);
        }
        void setPanorama (int i, float pan, float volumeDb, bool last)
        {
            const auto r = refOf (i);
            if (std::abs (pan) < 0.025f)
                pan = 0.0f;
            ParamRef volume (processor.params, Processor::slotId (r.slot, "vol"));
            const float v = volume.get()->convertTo0to1 (volumeDb);
            if (r.player > 0)
            {
                lastMove = { r.slot, false, 0, pan, v, dragId, last };
                sendMove (r);
                return;
            }
            ParamRef (processor.params, Processor::slotId (r.slot, "pan")).setPlain (pan * 100.0f);
            volume.set01 (v);
        }
        int sectionOf (int i) const         { return i < (int) content.slots.size() ? content.slots[(size_t) i].section : (int) secNone; }

        //--- Unten -----------------------------------------------------------------------
        void buildPanels()
        {
            sectionButton.chevron = true;
            sectionButton.fontPx = 13.0f;
            sectionButton.ink = colour::soft;
            sectionButton.text = [this] { return pb::tr (sectionKey (sectionOf (processor.selectedSlot()))); };
            sectionButton.onClick = [this] { menu.showSections (processor.selectedSlot(), sectionButton); };
            pageButton.fontPx = 13.0f;
            pageButton.ink = colour::soft;
            pageButton.text = [this]
            {
                const int s = processor.selectedSlot();
                return pb::tr (processor.pluginIn (s) != nullptr ? "menu.openEditor" : page == 0 ? "slot.envelope" : "slot.back");
            };
            pageButton.onClick = [this] { openSound (processor.selectedSlot()); };
            loadButton.text = [] { return pb::tr ("slot.load"); };
            loadButton.onClick = [this] { menu.show (processor.selectedSlot(), loadButton); };
            loopButton.text = [] { return pb::tr ("param.loop"); };
            loopButton.lit = [this] { return processor.params.getRawParameterValue (Processor::slotId (shownSlot, "loop"))->load() > 0.5f; };
            loopButton.onClick = [this] { ParamRef r (processor.params, Processor::slotId (shownSlot, "loop")); r.setOnce01 (r.value01() > 0.5f ? 0.0f : 1.0f); };
            for (auto* c : { &sectionButton, &pageButton, &loadButton, &loopButton })
                addChildComponent (c);

            timing = std::make_unique<Knob> (Value::of (processor.params, "htime"), "short.time");
            timing->setSwitch (Value::of (processor.params, "hton"));
            timing->setTooltipKey ("tip.humanizeTime");
            velocity = std::make_unique<Knob> (Value::of (processor.params, "hvel"), "short.velocity");
            velocity->setSwitch (Value::of (processor.params, "hvon"));
            velocity->setTooltipKey ("tip.humanizeVelocity");
            timing->setBounds (610 + 24, panelTop + 55, Knob::width, Knob::height);
            velocity->setBounds (610 + 262 - 24 - Knob::width, panelTop + 55, Knob::width, Knob::height);
            addAndMakeVisible (*timing);
            addAndMakeVisible (*velocity);
            humanMenu.icon = ds::Icon::menu;
            humanMenu.ink = colour::muted;
            humanMenu.onClick = [this] { showHumanizePresets(); };
            humanMenu.setBounds (610 + 262 - 24 - 28, panelTop + 18, 30, 28);
            addAndMakeVisible (humanMenu);

            listener.get = [this] { return roundToInt (processor.hallValue (fieldListener)); };
            listener.set = [this] (int i) { processor.setHallValue (fieldListener, (float) i); };
            addAndMakeVisible (listener);

            static const HallField fields[] = { fieldSize, fieldDecay, fieldDistance, fieldAmount };
            static const char* const names[] = { "param.size", "param.decay", "param.distance", "param.amount" };
            static const char* const tips[] = { "tip.size", "tip.decay", "tip.distance", "tip.amount" };
            for (int i = 0; i < 4; ++i)
            {
                hallKnobs[(size_t) i] = std::make_unique<Knob> (sharedValue (fields[i]), names[i], colour::red);
                hallKnobs[(size_t) i]->setTooltipKey (tips[i]);
                hallKnobs[(size_t) i]->setBounds (872 + 22 + i * (568 - 44 - Knob::width) / 3, panelTop + 55, Knob::width, Knob::height);
                addAndMakeVisible (*hallKnobs[(size_t) i]);
            }
        }

        /** Regler des Saals: zeigt den geltenden Wert, ändert ihn hier oder beim führenden Player. */
        Value sharedValue (HallField f)
        {
            const auto p = std::make_shared<ParamRef> (processor.params, hallFieldIds[f]);
            Value v;
            v.get = [this, f, p] { return p->get()->convertTo0to1 (processor.hallValue (f)); };
            v.set = [this, f, p] (float x)
            {
                if (processor.isInEnsemble() && ! processor.leadsEnsemble())
                    processor.setHallValue (f, p->get()->convertFrom0to1 (x));
                else
                    p->set01 (x);
            };
            v.begin = [this, p] { if (! processor.isInEnsemble() || processor.leadsEnsemble()) { p->begin(); shared = true; } };
            v.end = [this, p] { if (std::exchange (shared, false)) p->end(); };
            v.reset = [this, f, p] { processor.setHallValue (f, p->get()->convertFrom0to1 (p->get()->getDefaultValue())); };
            v.text = [this, f]
            {
                const float x = processor.hallValue (f);
                if (f == fieldDistance)
                    return fmt::number (x, 1) + " m";
                if (f == fieldDecay)
                    return hallNow.rt60 > 0.0f ? fmt::seconds (hallNow.rt60) : fmt::percent (x);
                return fmt::percent (f == fieldAmount ? x * 100.0f : x);
            };
            return v;
        }

        void openSound (int slot)
        {
            select (slot);
            if (processor.pluginIn (slot) != nullptr)
                processor.showPluginEditor (slot);
            else if (processor.slotInfo (slot).kind == SlotKind::sample)
                showPage (1 - page);
        }

        void rebuildSlotPanel()
        {
            shownSlot = processor.selectedSlot();
            shownKind = processor.slotInfo (shownSlot).kind;
            for (auto& k : slotKnobs) shownNow.erase (k.get());
            for (auto& k : steppers) shownNow.erase (k.get());
            slotKnobs.clear();
            steppers.clear();
            const bool filled = shownKind != SlotKind::empty, sample = shownKind == SlotKind::sample;
            if (! sample)
                page = 0;
            sectionButton.setVisible (filled);
            pageButton.setVisible (filled && (sample || processor.pluginIn (shownSlot) != nullptr));
            loadButton.setVisible (! filled);
            loopButton.setVisible (filled && page == 1);
            loadButton.setBounds (20, panelTop + 92, jmin (560, loadButton.preferredWidth() + 10), 36);

            if (filled)
            {
                const auto knob = [&] (const char* id, const char* name, const char* tip = "")
                {
                    auto k = std::make_unique<Knob> (Value::of (processor.params, Processor::slotId (shownSlot, id)), name);
                    k->setTooltipKey (tip);
                    k->setBounds (14 + (int) slotKnobs.size() * 103, panelTop + 55, Knob::width, Knob::height);
                    addAndMakeVisible (*k);
                    slotKnobs.push_back (std::move (k));
                };
                const auto stepper = [&] (const char* id, const char* name)
                {
                    auto s = std::make_unique<Stepper> (processor.params, Processor::slotId (shownSlot, id), name);
                    s->setBounds (610 - 20 - 158, panelTop + 55 + (int) steppers.size() * 29, 158, 26);
                    addAndMakeVisible (*s);
                    steppers.push_back (std::move (s));
                };
                if (page == 0)
                {
                    knob ("vol", "param.volume");
                    knob ("pan", "param.panorama");
                    knob ("derev", "param.dereverb", "tip.dereverb");
                    knob ("human", "group.humanize", "tip.humanizeShare");
                    stepper ("oct", "param.octave");
                    stepper ("semi", "param.semitones");
                    stepper ("low", "param.low");
                    stepper ("high", "param.high");
                }
                else
                {
                    knob ("att", "param.attack");
                    knob ("dec", "param.decayTime");
                    knob ("sus", "param.sustain");
                    knob ("rel", "param.release");
                    stepper ("root", "param.root");
                    loopButton.setBounds (610 - 20 - 158, panelTop + 55 + 38, loopButton.preferredWidth() + 4, 30);
                    loopButton.setTooltip (pb::tr ("tip.loop"));
                }
            }
            repaint (0, panelTop, 610, metrics::panelH);
        }

        void showHumanizePresets()
        {
            struct Entry { const char* key; float on, ms, velocity; };
            static const Entry entries[] = { { "human.off", 0, 12, 10 }, { "human.tight", 1, 5, 6 }, { "human.natural", 1, 14, 14 },
                                             { "human.loose", 1, 30, 25 }, { "human.sloppy", 1, 55, 40 } };
            PopupMenu m;
            for (int i = 0; i < (int) std::size (entries); ++i)
                m.addItem (i + 1, pb::tr (entries[i].key));
            showMenu (m, humanMenu, [safe = SafePointer<MainView> (this)] (int r)
            {
                if (safe == nullptr)
                    return;
                const auto& e = entries[r - 1];
                safe->session.perform ([&]
                {
                    const auto set = [&] (const char* id, float v) { ParamRef (safe->processor.params, id).setOncePlain (v); };
                    set ("hton", e.on);
                    set ("hvon", e.on);
                    set ("htime", e.ms);
                    set ("hvel", e.velocity / 100.0f);
                });
            });
        }

        //--- laufend ----------------------------------------------------------------------
        /** Neu zeichnen nur, wenn etwas anders aussieht: 30-mal je Sekunde alles zu zeichnen kostet unnötig Rechenzeit. */
        void repaintIfNew (Component& c, const String& shows)
        {
            if (auto& last = shownNow[&c]; last != shows)
            {
                last = shows;
                c.repaint();
            }
        }

        void select (int index)
        {
            if (index < numSlots)
            {
                foreignSelected = -1;
                processor.selectSlot (index);
            }
            else
                foreignSelected = index;
            refresh();
        }

        void refresh()
        {
            const auto& all = processor.ensemblePlayers();
            const bool panorama = processor.hallValue (fieldMode) < 0.5f, bypassed = isBypassed();
            const int layoutNow = roundToInt (processor.hallValue (fieldLayout)), hallId = roundToInt (processor.hallValue (fieldHall));

            // eigene Slots zuerst, danach die der anderen in fester Reihenfolge
            v3::StageState s;
            s.hall = hallId;
            s.layout = layoutNow;
            s.panorama = panorama;
            bool anySolo = false;
            std::vector<const EnsembleLink::Player*> order;
            for (auto& p : all) if (p.self) order.push_back (&p);
            for (auto& p : all) if (! p.self) order.push_back (&p);
            for (auto* p : order)
                for (auto& q : p->slots)
                    anySolo = anySolo || (q.used && q.solo);
            for (auto* p : order)
                for (auto& q : p->slots)
                {
                    v3::StageSlot t;
                    t.shown = q.used && q.on && (! anySolo || q.solo);
                    t.section = jlimit (0, numSections - 1, (int) q.section);
                    t.offset = { q.x, q.y };
                    t.name = String::fromUTF8 (q.name);
                    t.pan = q.pan;
                    t.volumeDb = q.volumeDb;
                    t.foreign = ! p->self;
                    s.slots.push_back (t);
                    s.levels.push_back (bypassed && p->self ? 0.0f : q.level > 0.02f ? jlimit (0.0f, 1.0f, 0.35f + q.level) : 0.0f);
                }
            if (s.slots.empty())
            {
                s.slots.resize (numSlots);
                s.levels.resize (numSlots);
            }
            // der eigene Zug soll ohne Umweg über den gemeinsamen Speicher zu sehen sein
            for (int i = 0; i < numSlots; ++i)
            {
                auto& t = s.slots[(size_t) i];
                const auto value = [&] (const char* n) { return processor.params.getRawParameterValue (Processor::slotId (i, n))->load(); };
                t.section = roundToInt (value ("section"));
                t.offset = { value ("dx"), value ("dy") };
                t.pan = value ("pan") / 100.0f;
                t.volumeDb = value ("vol");
            }
            if (foreignSelected >= (int) s.slots.size())
                foreignSelected = -1;
            s.selected = foreignSelected >= 0 ? foreignSelected : processor.selectedSlot();
            content = s;
            canvas.setContent (s);

            // Schilder
            overlay.labels.clear();
            for (int i = 0; i < (int) s.slots.size(); ++i)
            {
                const auto& t = s.slots[(size_t) i];
                const bool selected = i == s.selected, hovered = i == canvas.hoveredSlot();
                Point<float> at;
                if (! t.shown || ! (selected || hovered || panorama) || ! canvas.labelPoint (i, at))
                    continue;
                const auto r = refOf (i);
                auto text = String (r.slot + 1);
                if (selected || hovered)
                {
                    text += "  " + (t.name.length() > 30 ? t.name.substring (0, 29) + String::fromUTF8 ("\xe2\x80\xa6") : t.name);
                    if (t.foreign && r.player < (int) order.size())
                        text += dash + String::fromUTF8 (order[(size_t) r.player]->name);
                }
                overlay.labels.push_back ({ text, at, selected, t.foreign });
            }
            std::stable_sort (overlay.labels.begin(), overlay.labels.end(), [] (auto& a, auto& b) { return a.selected < b.selected; });

            const auto hallSettings = processor.readHall();
            if (hallSettings != hallSettingsNow || hallNow.roomW <= 1.0f)
            {
                hallSettingsNow = hallSettings;
                hallNow = Hall::make (hallSettings);
            }
            overlay.plan = planView.isVisible();
            overlay.hallName = pb::tr (hallKey (hallId));
            overlay.facts = short1 (hallNow.roomW) + times + short1 (hallNow.roomD) + times + short1 (hallNow.roomH) + " m, " + pb::tr ("facts." + String (hallKey (hallId)).fromFirstOccurrenceOf (".", false, false));
            static const char* const hints[] = { "plan.american", "plan.german", "plan.chamber", "plan.quartet" };
            overlay.hint = overlay.plan ? pb::tr (hints[jlimit (0, 3, layoutNow)]) : String();
            overlay.players.clear();
            int unnamed = 0;
            for (auto& p : all)
            {
                auto name = String::fromUTF8 (p.name);
                ++unnamed;
                if (name == pb::tr ("ensemble.player"))
                    name += " " + String (unnamed);
                overlay.players.push_back ({ p.self ? name + "  " + pb::tr ("ensemble.this") : name, p.self, p.leads });
            }
            {
                String seen = overlay.hallName + overlay.facts + overlay.hint + String ((int) overlay.plan);
                for (auto& l : overlay.labels)
                    seen << l.text << roundToInt (l.at.x) << "," << roundToInt (l.at.y) << (l.selected ? "+" : "-");
                for (auto& q : overlay.players)
                    seen << q.name << (q.leads ? "*" : "/");
                repaintIfNew (overlay, seen);
            }

            if (planView.isVisible())
            {
                planView.layout = layoutNow;
                planView.selected = s.selected;
                planView.marks.clear();
                for (int i = 0; i < (int) s.slots.size(); ++i)
                    if (const auto& t = s.slots[(size_t) i]; t.shown || (i < numSlots && processor.slotInfo (i).kind != SlotKind::empty))
                        planView.marks.push_back ({ i, placeOf (layoutNow, t.section, t.offset.x, t.offset.y), t.section, t.foreign });
                String seen = String (planView.layout) + "," + String (planView.selected);
                for (auto& m : planView.marks)
                    seen << "|" << m.index << "," << m.section << "," << String (m.place.x, 3) << "," << String (m.place.y, 3) << (m.foreign ? "f" : "");
                repaintIfNew (planView, seen);
            }

            // im Panorama gibt es keinen Sitzplan und keine Aufstellung
            layout.setVisible (! panorama);
            views.setVisibleItems (panorama ? 5 : 6);
            placeChoices();
            if (panorama && view == 5)
                showView ((int) v3::Angle::top);
            for (int i = 0; i < numHalls; ++i)
                if (std::exchange (thumbs[(size_t) i]->on, i == hallId) != (i == hallId))
                    thumbs[(size_t) i]->repaint();
            for (auto& k : hallKnobs)
            {
                k->setActive (! panorama);
                repaintIfNew (*k, k->shows());
            }
            listener.setAlpha (panorama ? 0.45f : 1.0f);
            listener.setInterceptsMouseClicks (! panorama, ! panorama);

            // Slot-Teil
            if (shownSlot != processor.selectedSlot() || shownKind != processor.slotInfo (processor.selectedSlot()).kind || shownVersion != processor.version())
            {
                shownVersion = processor.version();
                rebuildSlotPanel();
            }
            if (page == 0 && slotKnobs.size() > 1)
                slotKnobs[1]->setActive (panorama);
            const int right = 610 - 20;
            pageButton.setBounds (right - (pageButton.isVisible() ? pageButton.preferredWidth() : 0), panelTop + 16, pageButton.preferredWidth(), 28);
            sectionButton.setBounds (pageButton.getX() - sectionButton.preferredWidth() - 6, panelTop + 16, sectionButton.preferredWidth(), 28);

            int active = 0, used = 0;
            for (int i = 0; i < numSlots; ++i)
            {
                auto& r = *rows[(size_t) i];
                const bool filled = processor.slotInfo (i).kind != SlotKind::empty;
                const bool isOn = processor.params.getRawParameterValue (Processor::slotId (i, "on"))->load() > 0.5f;
                used += filled ? 1 : 0;
                active += filled && isOn ? 1 : 0;
                r.selected = foreignSelected < 0 && i == processor.selectedSlot();
                r.silenced = anySolo && processor.params.getRawParameterValue (Processor::slotId (i, "solo"))->load() < 0.5f;
                repaintIfNew (r, r.shows());
            }
            countText = used == 0 ? String() : pb::tr ("list.count", active, used);
            keys.slot = processor.selectedSlot();

            // Kopf
            undo.setEnabled (session.canUndo());
            redo.setEnabled (session.canRedo());
            const auto sr = processor.getProcessingSampleRate();
            latencyText = fmt::latency (sr > 0.0 ? processor.getLatencySamples() * 1000.0 / sr : 0.0);
            processor.getAndResetInputPeak();
            const float db = Decibels::gainToDecibels (processor.getAndResetOutputPeak(), -100.0f);
            clipped = db > -0.1f;
            meter = jmax (jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f), meter - 0.03f);
            for (auto* c : { &presetName, &ensemble, &sectionButton, &pageButton, &loopButton })
                repaintIfNew (*c, c->shows());
            for (auto* c : { &slotAB, &layout, &mode, &views, &listener })
                repaintIfNew (*c, c->shows());
            for (auto& k : slotKnobs) repaintIfNew (*k, k->shows());
            for (auto& k : steppers) repaintIfNew (*k, k->shows());
            repaintIfNew (*timing, timing->shows());
            repaintIfNew (*velocity, velocity->shows());
            repaintIfNew (keys, keys.shows());
            repaintIfNew (outputBar, output.text() + String (roundToInt (meter * 100.0f)) + (clipped ? "!" : ""));
            repaintIfNew (power, String ((int) bypassed));

            const auto& info = processor.slotInfo (processor.selectedSlot());
            const auto texts = latencyText + countText + String (processor.selectedSlot()) + info.name + (processor.scanner().isBusy() ? processor.scanner().progressText() : String());
            if (std::exchange (textsShown, texts) != texts)
            {
                repaint (1290, 0, 64, metrics::headH);
                repaint (0, metrics::headH, metrics::listW, 40);
                repaint (0, panelTop, 610, 90);
            }
        }

    public:
        void paint (Graphics& g) override
        {
            g.fillAll (colour::base);
            g.setColour (colour::bar);
            g.fillRect (0, 0, metrics::designW, metrics::headH);
            g.setColour (colour::edge);
            g.fillRect (0, metrics::headH - 1, metrics::designW, 1);
            drawText (g, "FH", { 18.0f, 4.0f, 24.0f, 46.0f }, font (13.0f, Weight::bold), colour::muted);
            drawText (g, "Ensemble Player", { 44.0f, 0.0f, 240.0f, 52.0f }, title (23.0f), colour::text);
            g.setColour (colour::well);
            g.fillRoundedRectangle (306.0f, 9.0f, 380.0f, 34.0f, 6.0f);
            drawText (g, latencyText, { 1298.0f, 0.0f, 52.0f, 52.0f }, font (14.0f, Weight::regular, true), colour::muted, Justification::centredRight);

            // Liste
            g.setColour (colour::list);
            g.fillRect (0, metrics::headH, metrics::listW, metrics::mainH);
            g.setColour (colour::edge);
            g.fillRect (metrics::listW - 1, metrics::headH, 1, metrics::mainH);
            const auto head = Rectangle<float> (16.0f, (float) metrics::headH, (float) metrics::listW - 30.0f, 40.0f);
            const auto f = font (14.0f);
            if (processor.scanner().isBusy())
                drawText (g, shortened (f, pb::tr ("list.scanning", processor.scanner().progressText()), head.getWidth()), head, f, colour::ivory);
            else
            {
                drawText (g, pb::tr ("list.title"), head, f, colour::muted);
                drawText (g, countText, head, f, colour::muted, Justification::centredRight);
            }

            // unten
            g.setColour (colour::bar);
            g.fillRect (0, panelTop, metrics::designW, metrics::panelH);
            g.setColour (colour::line);
            g.fillRect (0, panelTop, metrics::designW, 1);
            g.setColour (Colour (0xff100d0c));
            g.fillRect (609, panelTop + 1, 1, metrics::panelH);
            g.fillRect (871, panelTop + 1, 1, metrics::panelH);
            const auto h3 = title (20.0f);
            const int slot = processor.selectedSlot();
            const auto& info = processor.slotInfo (slot);
            const float room = (float) (sectionButton.isVisible() ? sectionButton.getX() : 590) - 30.0f;
            drawText (g, shortened (h3, String (slot + 1) + "  " + (info.kind == SlotKind::empty ? pb::tr ("slot.none") : info.name), room), { 20.0f, (float) panelTop + 18.0f, room + 6.0f, 26.0f }, h3, colour::text);
            if (info.kind == SlotKind::empty)
                drawText (g, pb::tr ("slot.hint"), { 20.0f, (float) panelTop + 56.0f, 570.0f, 22.0f }, font (14.0f), colour::muted);
            drawText (g, pb::tr ("group.humanize"), { 634.0f, (float) panelTop + 18.0f, 200.0f, 26.0f }, h3, colour::text);
            drawText (g, pb::tr ("group.hall"), { 894.0f, (float) panelTop + 18.0f, 200.0f, 26.0f }, h3, colour::text);
        }

    private:
        static constexpr int panelTop = metrics::headH + metrics::mainH;

        /** Zeichen einer Aufstellung: die vier Streichergruppen in ihrer Reihenfolge. */
        static Choice::Item layoutItem (int l)
        {
            return { String (layoutKey (l)), [l] (Graphics& g, Rectangle<float> r)
            {
                const Point<float> c (r.getCentreX(), r.getCentreY() + 7.0f);
                for (int s : { secViolin1, secViolin2, secViola, secCello })
                {
                    const auto z = zoneOf (l, s);
                    const float a = 0.5f * (z.fromDeg + z.toDeg);
                    const auto p = PlanView::sector (c, 4.0f, 12.5f, a - 20.0f, a + 20.0f);
                    g.setColour (colour::ofSection (s));
                    g.fillPath (p);
                    g.setColour (colour::ink);
                    g.strokePath (p, PathStrokeType (0.7f));
                }
            } };
        }

        Processor& processor;
        Session& session;
        SlotMenu menu;

        Button presetPrevious, presetName, presetNext, ensemble { Button::Style::filled }, undo, redo, settings;
        pb::PresetMenu presetMenu;
        Choice slotAB { { { "A", {} }, { "B", {} } }, false, 28.0f, 14.0f, colour::well };
        ParamRef output;
        OutputBar outputBar;
        PowerButton power;
        float meter = 0.0f;
        bool clipped = false;
        String latencyText, countText, textsShown;
        std::map<Component*, String> shownNow;

        std::vector<std::unique_ptr<SlotRow>> rows;

        StageCanvas canvas;
        PlanView planView;
        StageOverlay overlay;
        Choice layout { { layoutItem (0), layoutItem (1), layoutItem (2), layoutItem (3) }, false, 30.0f, 14.0f, Colour (0xd1140f0d) };
        Choice mode { { { "mode.pan", {} }, { "mode.orchestra", {} } }, false, 30.0f, 14.0f, Colour (0xd1140f0d) };
        Choice views { { { "view.hall", {} }, { "view.side", {} }, { "view.podium", {} }, { "view.stage", {} }, { "view.top", {} }, { "view.plan", {} } }, true, 28.0f, 14.0f, Colour (0xd1140f0d) };
        std::vector<std::unique_ptr<HallThumb>> thumbs;
        v3::StageState content;
        int view = 0, foreignSelected = -1, placing = -1;
        Point<float> dragFrom;
        bool moveStage = true, shared = false;
        uint32 dragId = 1;
        EnsembleLink::Move lastMove;

        int shownSlot = -1, shownVersion = -1, page = 0;
        SlotKind shownKind = SlotKind::empty;
        std::vector<std::unique_ptr<Knob>> slotKnobs;
        std::vector<std::unique_ptr<Stepper>> steppers;
        Button sectionButton, pageButton { Button::Style::filled }, loadButton { Button::Style::filled }, loopButton { Button::Style::filled }, humanMenu;
        std::unique_ptr<Knob> timing, velocity;
        std::array<std::unique_ptr<Knob>, 4> hallKnobs;
        Choice listener { { { "listener.speakers", {} }, { "listener.headphones", {} }, { "listener.xy", {} }, { "listener.ab", {} } }, false, 24.0f, 13.0f, colour::well };
        HallSettings hallSettingsNow;
        Hall hallNow;
        KeyboardView keys;
    };

    //==============================================================================
    class Editor : public AudioProcessorEditor,
                   private Timer,
                   private pb::i18n::Listener
    {
    public:
        explicit Editor (Processor& p) : AudioProcessorEditor (p), processor (p)
        {
            ds::Theme::get().setMode (ds::ThemeMode::dark);     // der Player hat nur einen Look
            setLookAndFeel (&lookAndFeel);
            view = std::make_unique<MainView> (p);
            addAndMakeVisible (*view);
            setResizable (true, true);
            getConstrainer()->setFixedAspectRatio ((double) metrics::designW / metrics::designH);
            setResizeLimits (metrics::minW, metrics::minW * metrics::designH / metrics::designW, metrics::maxW, metrics::maxW * metrics::designH / metrics::designW);
            const int w = jlimit (metrics::minW, metrics::maxW, (int) p.params.state.getProperty ("windowWidth", metrics::startW));
            setSize (w, w * metrics::designH / metrics::designW);
            ready = true;
            startTimerHz (30);
        }

        ~Editor() override
        {
            stopTimer();
            processor.closePluginEditors();
            view = nullptr;
            setLookAndFeel (nullptr);
        }

        void paint (Graphics& g) override       { g.fillAll (colour::base); }
        void resized() override
        {
            if (view != nullptr)
                view->setTransform (AffineTransform::scale ((float) getWidth() / (float) metrics::designW));
            if (ready)
                processor.params.state.setProperty ("windowWidth", getWidth(), nullptr);
        }
        MainView& mainView()                    { return *view; }

    private:
        void timerCallback() override
        {
            const double now = Time::getMillisecondCounterHiRes() * 0.001;
            view->tick (jlimit (0.001, 0.1, now - last));
            last = now;
        }
        void languageChanged() override
        {
            pb::applyLanguage (*this);
            view->languageChanged();
        }

        Processor& processor;
        ui::LookAndFeel lookAndFeel;
        std::unique_ptr<MainView> view;
        TooltipWindow tooltips { this, 600 };
        double last = 0.0;
        bool ready = false;
    };

    AudioProcessorEditor* Processor::createEditor()     { return new Editor (*this); }

    void Processor::showForShots (AudioProcessorEditor& e, int view, int page)
    {
        if (auto* editor = dynamic_cast<Editor*> (&e))
        {
            editor->mainView().showView (view);
            if (view < 5)
                editor->mainView().stage().setAngle ((v3::Angle) view, true);
            editor->mainView().showPage (page);
        }
    }

    ui::StageCanvas* Processor::stageOf (AudioProcessorEditor& e)
    {
        auto* editor = dynamic_cast<Editor*> (&e);
        return editor != nullptr ? &editor->mainView().stage() : nullptr;
    }
}
