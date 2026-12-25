#include "Theme.h"
#include "../Engine/Stage.h"
#include "PlayerAssets.h"

using namespace juce;

namespace ens::ui
{
    Colour colour::ofSection (int section)
    {
        switch (section)
        {
            case secViolin1:    return Colour (0xffe2574f);
            case secViolin2:    return Colour (0xfff2a08c);
            case secViola:      return Colour (0xffe8c15a);
            case secCello:      return Colour (0xff5fb0a8);
            case secBass:       return Colour (0xff5c86cf);
            default:            return Colour (0xff6a5b52);
        }
    }

    Font font (float px, Weight w, bool tabular)
    {
        auto options = ds::font (px, w == Weight::bold ? ds::Weight::bold : w == Weight::semiBold ? ds::Weight::semiBold : ds::Weight::regular);
        if (tabular)
            options = options.withFeatureEnabled ("tnum");
        return Font (options);
    }

    Font title (float px)
    {
        static const auto face = Typeface::createSystemTypefaceFor (PlayerAssets::MarcellusRegular_ttf, PlayerAssets::MarcellusRegular_ttfSize);
        return Font (FontOptions (face).withPointHeight (px));
    }

    float textWidth (const Font& f, const String& s)     { return GlyphArrangement::getStringWidth (f, s); }

    void drawText (Graphics& g, const String& s, Rectangle<float> r, const Font& f, Colour c, Justification j)
    {
        g.setColour (c);
        g.setFont (f);
        g.drawText (s, r, j, false);
    }

    String shortened (const Font& f, const String& s, float width)
    {
        if (textWidth (f, s) <= width)
            return s;
        auto t = s;
        const auto dots = String::fromUTF8 ("\xe2\x80\xa6");
        while (t.length() > 2 && textWidth (f, t + dots) > width)
            t = t.dropLastCharacters (1);
        return t.trimEnd() + dots;
    }

    void showMenu (PopupMenu& menu, Component& target, std::function<void (int)> onResult)
    {
        menu.setLookAndFeel (&target.getLookAndFeel());
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (target).withMinimumWidth (160),
                            [safe = Component::SafePointer<Component> (&target), onResult = std::move (onResult)] (int result)
        {
            if (safe != nullptr && result > 0)
                onResult (result);
        });
    }

    //==============================================================================
    LookAndFeel::LookAndFeel()
    {
        setColour (PopupMenu::textColourId, colour::text);
        setColour (AlertWindow::backgroundColourId, colour::bar);
        setColour (AlertWindow::textColourId, colour::text);
        setColour (AlertWindow::outlineColourId, colour::line);
        setColour (TextEditor::backgroundColourId, colour::well);
        setColour (TextEditor::textColourId, colour::text);
        setColour (TextEditor::outlineColourId, colour::line);
        setColour (TextEditor::focusedOutlineColourId, colour::ivory);
        setColour (TextEditor::highlightColourId, colour::ivory.withAlpha (0.3f));
        setColour (TextEditor::highlightedTextColourId, colour::text);
        setColour (CaretComponent::caretColourId, colour::ivory);
    }

    Font LookAndFeel::getPopupMenuFont()    { return font (14.0f); }

    void LookAndFeel::drawPopupMenuBackgroundWithOptions (Graphics& g, int w, int h, const PopupMenu::Options&)
    {
        g.fillAll (colour::bar);
        g.setColour (colour::line);
        g.drawRect (0, 0, w, h);
    }

    void LookAndFeel::drawPopupMenuItemWithOptions (Graphics& g, const Rectangle<int>& area, bool highlighted, const PopupMenu::Item& item, const PopupMenu::Options&)
    {
        if (item.isSeparator)
        {
            g.setColour (colour::line);
            g.fillRect (area.reduced (8, 0).withSizeKeepingCentre (area.getWidth() - 16, 1));
            return;
        }
        if (highlighted && item.isEnabled)
        {
            g.setColour (colour::row);
            g.fillRoundedRectangle (area.toFloat().reduced (4.0f, 1.0f), 4.0f);
        }
        auto r = area.toFloat().reduced (12.0f, 0.0f);
        const auto tick = r.removeFromLeft (18.0f);
        if (item.isTicked)
            ds::drawIcon (g, ds::Icon::check, tick.withSizeKeepingCentre (13.0f, 13.0f), colour::ivory);
        if (item.subMenu != nullptr)
            ds::drawIcon (g, ds::Icon::chevronRight, r.removeFromRight (14.0f).withSizeKeepingCentre (13.0f, 13.0f), colour::muted);
        const auto c = item.colour != Colour() ? item.colour : colour::text;
        drawText (g, item.text, r, getPopupMenuFont(), item.isEnabled ? c : colour::faint);
    }

    void LookAndFeel::drawTooltip (Graphics& g, const String& text, int w, int h)
    {
        const Rectangle<float> b (0.0f, 0.0f, (float) w, (float) h);
        g.setColour (colour::ivory);
        g.fillRoundedRectangle (b, 5.0f);
        AttributedString s;
        s.setJustification (Justification::centredLeft);
        s.append (text, font (13.0f), colour::ink);
        TextLayout layout;
        layout.createLayout (s, (float) w - 16.0f);
        layout.draw (g, b.reduced (8.0f, 4.0f));
    }

    //==============================================================================
    Value Value::of (AudioProcessorValueTreeState& state, const String& id)
    {
        const auto p = std::make_shared<ParamRef> (state, id);
        Value v;
        v.get = [p] { return p->value01(); };
        v.set = [p] (float x) { p->set01 (x); };
        v.begin = [p] { p->begin(); };
        v.end = [p] { p->end(); };
        v.reset = [p] { p->reset(); };
        v.text = [p] { return p->text(); };
        v.bipolar = p->isBipolar();
        return v;
    }

    Knob::Knob (Value v, const String& nameKey, Colour c) : value (std::move (v)), key (nameKey), ring (c)
    {
        setMouseCursor (MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
    }

    void Knob::setSwitch (Value v)      { power = std::move (v); hasSwitch = true; }

    void Knob::setActive (bool a)
    {
        setAlpha (a ? 1.0f : 0.4f);
        setInterceptsMouseClicks (a, a);
    }

    bool Knob::onSwitch (Point<float> p) const      { return hasSwitch && p.y >= 74.0f && p.y < 97.0f; }

    void Knob::paint (Graphics& g)
    {
        const bool on = ! hasSwitch || power.get() > 0.5f;
        const float v = jlimit (0.0f, 1.0f, value.get()), w = (float) getWidth();
        const Point<float> c (w * 0.5f, 37.0f);
        constexpr float from = -0.75f * MathConstants<float>::pi, to = -from;
        const float angle = from + (to - from) * v, origin = value.bipolar ? 0.0f : from;
        const PathStrokeType stroke (4.0f, PathStrokeType::curved, PathStrokeType::rounded);
        const float dim = on ? 1.0f : 0.45f;

        Path track, arc;
        track.addCentredArc (c.x, c.y, 33.0f, 33.0f, 0.0f, from, to, true);
        g.setColour (colour::deep);
        g.strokePath (track, stroke);
        if (std::abs (angle - origin) > 0.02f)
        {
            arc.addCentredArc (c.x, c.y, 33.0f, 33.0f, 0.0f, jmin (origin, angle), jmax (origin, angle), true);
            g.setColour (ring.withMultipliedAlpha (dim));
            g.strokePath (arc, stroke);
        }
        const auto disc = [&] (float dy, float r, uint32 rgb) { g.setColour (Colour (rgb)); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c.translated (0.0f, dy))); };
        disc (1.0f, 25.0f, 0xff0f0c0b);
        disc (-0.5f, 24.5f, 0xff423733);
        disc (0.0f, 22.0f, isMouseOver() || dragging ? 0xff3b312d : 0xff332a27);
        g.setColour (colour::ivory.withMultipliedAlpha (dim));
        const auto hub = c.translated (0.0f, -0.5f);
        Path tick;
        tick.startNewSubPath (hub.getPointOnCircumference (12.0f, angle));
        tick.lineTo (hub.getPointOnCircumference (19.0f, angle));
        g.strokePath (tick, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

        const auto name = pb::tr (key);
        const auto f = font (14.0f);
        if (hasSwitch)
        {
            const float tw = textWidth (f, name), x = (w - tw - 15.0f) * 0.5f;
            const Rectangle<float> lamp (x, 82.0f, 9.0f, 9.0f);
            if (on)
            {
                g.setColour (colour::ivory);
                g.fillEllipse (lamp);
            }
            g.setColour (colour::label);
            g.drawEllipse (lamp.reduced (0.75f), 1.5f);
            drawText (g, name, { x + 15.0f, 77.0f, tw + 4.0f, 19.0f }, f, colour::label);
        }
        else
            drawText (g, name, { 0.0f, 77.0f, w, 19.0f }, f, colour::label, Justification::centred);
        drawText (g, on ? value.text() : pb::tr ("value.off"), { -8.0f, 96.0f, w + 16.0f, 18.0f }, font (14.0f, Weight::semiBold, true), colour::text.withMultipliedAlpha (dim), Justification::centred);
    }

    void Knob::mouseDown (const MouseEvent& e)
    {
        if (onSwitch (e.position))
        {
            power.begin();
            power.set (power.get() > 0.5f ? 0.0f : 1.0f);
            power.end();
            repaint();
            return;
        }
        start = value.get();
        last = e.position;
        dragging = true;
        value.begin();
    }

    void Knob::mouseDrag (const MouseEvent& e)
    {
        if (! dragging)
            return;
        // hoch oder rechts = mehr; Umschalt = fein (auch mitten im Ziehen ohne Sprung)
        const auto d = e.position - last;
        last = e.position;
        start = jlimit (0.0f, 1.0f, start + (d.x * 0.5f - d.y) / 180.0f * (e.mods.isShiftDown() ? 0.2f : 1.0f));
        value.set (start);
        repaint();
    }

    void Knob::mouseUp (const MouseEvent&)
    {
        if (std::exchange (dragging, false))
            value.end();
    }

    void Knob::mouseDoubleClick (const MouseEvent& e)
    {
        if (! onSwitch (e.position))
            value.reset();
        repaint();
    }

    void Knob::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
    {
        value.begin();
        value.set (jlimit (0.0f, 1.0f, value.get() + interact::wheelDelta (w, e.mods.isShiftDown())));
        value.end();
        repaint();
    }

    //==============================================================================
    Stepper::Stepper (AudioProcessorValueTreeState& s, const String& id, const String& nameKey) : param (s, id), key (nameKey) { setRepaintsOnMouseActivity (true); }

    Rectangle<float> Stepper::well() const      { return getLocalBounds().toFloat().removeFromRight (82.0f); }

    void Stepper::paint (Graphics& g)
    {
        drawText (g, pb::tr (key), getLocalBounds().toFloat(), font (14.0f), colour::label);
        auto b = well();
        g.setColour (colour::well);
        g.fillRoundedRectangle (b, 5.0f);
        const auto f = font (14.0f, Weight::semiBold, true);
        const auto mouse = getMouseXYRelative().toFloat();
        for (bool right : { false, true })
        {
            const auto k = right ? b.removeFromRight (24.0f) : b.removeFromLeft (24.0f);
            drawText (g, right ? String ("+") : String::fromUTF8 ("\xe2\x88\x92"), k, f, isMouseOver() && k.contains (mouse) ? colour::ivory : colour::muted, Justification::centred);
        }
        drawText (g, param.text(), b, f, colour::text, Justification::centred);
    }

    void Stepper::step (int d)
    {
        const auto r = param.get()->getNormalisableRange();
        param.setOncePlain (jlimit (r.start, r.end, param.plain() + (float) d));
        repaint();
    }

    void Stepper::mouseDown (const MouseEvent& e)
    {
        const auto b = well();
        if (e.position.x >= b.getX() && e.position.x < b.getX() + 24.0f)     { step (-1); return; }
        if (e.position.x >= b.getRight() - 24.0f)                           { step (1); return; }
        start = param.plain();
        dragging = true;
        param.begin();
    }

    void Stepper::mouseDrag (const MouseEvent& e)
    {
        if (! dragging)
            return;
        const auto r = param.get()->getNormalisableRange();
        param.setPlain (jlimit (r.start, r.end, start - std::round ((float) e.getDistanceFromDragStartY() / 5.0f)));
        repaint();
    }

    void Stepper::mouseUp (const MouseEvent&)
    {
        if (std::exchange (dragging, false))
            param.end();
    }

    void Stepper::mouseDoubleClick (const MouseEvent& e)
    {
        if (well().reduced (24.0f, 0.0f).contains (e.position))
            param.reset();
        repaint();
    }

    //==============================================================================
    Choice::Choice (std::vector<Item> list, bool isVertical, float h, float px, Colour bg)
        : items (std::move (list)), vertical (isVertical), itemHeight (h), fontPx (px), background (bg), count ((int) items.size())
    {
        setRepaintsOnMouseActivity (true);
    }

    std::vector<Rectangle<float>> Choice::boxes() const
    {
        std::vector<Rectangle<float>> out;
        const auto f = font (fontPx, Weight::semiBold);
        float widest = 0.0f, at = 3.0f;
        for (int i = 0; i < count; ++i)
            widest = jmax (widest, textWidth (f, pb::tr (items[(size_t) i].key)));
        for (int i = 0; i < count; ++i)
        {
            const auto& item = items[(size_t) i];
            const float w = vertical ? widest + 24.0f : std::ceil (textWidth (f, pb::tr (item.key))) + (item.icon ? 49.0f : fontPx < 14.0f ? 18.0f : 24.0f);
            out.push_back (vertical ? Rectangle<float> (3.0f, at, w, itemHeight) : Rectangle<float> (at, 3.0f, w, itemHeight));
            at += vertical ? itemHeight + 3.0f : w;
        }
        return out;
    }

    Point<int> Choice::preferredSize() const
    {
        const auto b = boxes().back();
        return { (int) std::ceil (b.getRight()) + 3, (int) std::ceil (b.getBottom()) + 3 };
    }

    void Choice::paint (Graphics& g)
    {
        g.setColour (background);
        g.fillRoundedRectangle (Rectangle<int> (preferredSize().x, preferredSize().y).toFloat(), 7.0f);
        const auto list = boxes();
        const int current = get ? get() : 0;
        const auto mouse = getMouseXYRelative().toFloat();
        for (int i = 0; i < count; ++i)
        {
            auto b = list[(size_t) i];
            const bool on = i == current;
            if (on || (isMouseOver() && b.contains (mouse)))
            {
                g.setColour (on ? colour::ivory : colour::ivory.withAlpha (0.10f));
                g.fillRoundedRectangle (b, 5.0f);
            }
            const auto& item = items[(size_t) i];
            if (item.icon)
            {
                item.icon (g, b.withWidth (26.0f).translated (7.0f, 0.0f));
                b.removeFromLeft (39.0f);
                drawText (g, pb::tr (item.key), b, font (fontPx, Weight::semiBold), on ? colour::ink : colour::soft);
            }
            else
                drawText (g, pb::tr (item.key), b, font (fontPx, Weight::semiBold), on ? colour::ink : colour::soft, Justification::centred);
        }
    }

    void Choice::mouseUp (const MouseEvent& e)
    {
        const auto list = boxes();
        for (int i = 0; i < count && e.mouseWasClicked(); ++i)
            if (list[(size_t) i].contains (e.position) && set)
                set (i);
        repaint();
    }

    //==============================================================================
    int Button::preferredWidth() const
    {
        return (int) std::ceil ((text ? textWidth (font (fontPx, Weight::semiBold), text()) : 0.0f) + 28.0f + (lit ? 16.0f : 0.0f) + (chevron ? 16.0f : 0.0f) + (icon.has_value() ? 6.0f : 0.0f));
    }

    void Button::paint (Graphics& g)
    {
        auto b = getLocalBounds().toFloat();
        const bool over = isMouseOver() && isEnabled();
        if (style == Style::filled || over)
        {
            g.setColour (style == Style::filled ? (over ? colour::button.brighter (0.12f) : colour::button) : colour::ivory.withAlpha (0.08f));
            g.fillRoundedRectangle (b, 6.0f);
        }
        const auto c = ink.withMultipliedAlpha (isEnabled() ? 1.0f : 0.35f);
        if (draw)
        {
            draw (g, b, over ? colour::ivory : c);
            return;
        }
        if (icon.has_value() && ! text)
        {
            ds::drawIcon (g, *icon, b.withSizeKeepingCentre (17.0f, 17.0f), over ? colour::ivory : c);
            return;
        }
        if (align == Justification::centred || style == Style::filled)
            b.reduce (14.0f, 0.0f);
        if (lit)
        {
            const auto lamp = b.removeFromLeft (16.0f).withSizeKeepingCentre (9.0f, 9.0f).translated (-3.0f, 0.0f);
            g.setColour (lit() ? colour::ivory : colour::label.withAlpha (0.35f));
            g.fillEllipse (lamp);
        }
        if (chevron)
            ds::drawIcon (g, ds::Icon::chevronDown, b.removeFromRight (16.0f).withSizeKeepingCentre (13.0f, 13.0f), colour::muted);
        if (text)
        {
            const auto f = font (fontPx, Weight::semiBold);
            drawText (g, shortened (f, text(), b.getWidth() + 2.0f), b, f, over ? colour::ivory : c, align);
        }
    }
}
