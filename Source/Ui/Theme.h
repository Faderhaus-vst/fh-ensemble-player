#pragma once

// FH Ensemble Player - das ganze Aussehen an einer Stelle: Farben, Schrift, Maße und das Zeichnen aller Regler, Knöpfe
// und Menüs. Eigener Look des Players nach dem freigegebenen Entwurf (warmes Dunkelbraun, Elfenbein, Rot).
// Maße in Design-Pixeln 1440 x 900, das Fenster skaliert alles.

#include "DesignSystem.h"
#include "FhPro.h"

namespace ens::ui
{
    // Verhalten aus dem Kit, zeichnet nichts
    using pb::pro::ParamRef;
    using pb::pro::Session;
    namespace fmt = pb::pro::fmt;
    namespace interact = pb::pro::interact;

    namespace metrics
    {
        constexpr int designW = 1440, designH = 900, headH = 52, mainH = 536, listW = 280, panelH = 204;
        constexpr int keysY = headH + mainH + panelH, keysH = designH - keysY;
        constexpr int startW = 1200, minW = 960, maxW = 2400;
    }

    namespace colour
    {
        const juce::Colour base (0xff171312), bar (0xff231d1b), list (0xff1d1816), well (0xff151110), deep (0xff0f0c0b), edge (0xff0c0a09), line (0xff3a302c),
                           row (0xff3a2f2b), rowHover (0xff2a2322), button (0xff3a302c), ivory (0xffefe4cf), text (0xffefe8dc), soft (0xffddd0bd), label (0xffcbbda8),
                           muted (0xffb9ab98), faint (0xffa39482), ink (0xff1d1614), red (0xffd3434a), alarm (0xffff8f86), other (0xff8fb8e8);
        /** Streicher-Farben der Sitzpläne. */
        juce::Colour ofSection (int section);
    }

    enum class Weight { regular, semiBold, bold };
    juce::Font font (float px, Weight = Weight::regular, bool tabular = false);
    /** Überschriften. */
    juce::Font title (float px);
    float textWidth (const juce::Font&, const juce::String&);
    void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<float>, const juce::Font&, juce::Colour,
                   juce::Justification = juce::Justification::centredLeft);
    juce::String shortened (const juce::Font&, const juce::String&, float width);

    /** Menü im Look öffnen. */
    void showMenu (juce::PopupMenu&, juce::Component& target, std::function<void (int)> onResult);

    class LookAndFeel : public ds::LookAndFeel
    {
    public:
        LookAndFeel();
        juce::Font getPopupMenuFont() override;
        void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int, int, const juce::PopupMenu::Options&) override;
        void drawPopupMenuItemWithOptions (juce::Graphics&, const juce::Rectangle<int>&, bool, const juce::PopupMenu::Item&, const juce::PopupMenu::Options&) override;
        void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    };

    //==============================================================================
    /** Wert, den ein Regler zeigt und ändert: ein Parameter oder ein geteilter Wert des Saals. */
    struct Value
    {
        std::function<float()> get;                 // 0 .. 1
        std::function<void (float)> set;            // während des Ziehens
        std::function<void()> begin, end, reset;
        std::function<juce::String()> text;
        bool bipolar = false;

        static Value of (juce::AudioProcessorValueTreeState&, const juce::String& id);
    };

    /** Drehregler: Ring, dunkle Kappe, Name und Wert darunter. 92 breit. */
    class Knob : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Knob (Value, const juce::String& nameKey, juce::Colour ring = colour::ivory);
        /** Lampe vor dem Namen: an/aus. */
        void setSwitch (Value);
        void setActive (bool);
        void setValue (Value v)                     { value = std::move (v); repaint(); }
        /** Was zu sehen ist, als Text: gleich = kein Neuzeichnen nötig. */
        juce::String shows() const                  { return juce::String (value.get(), 4) + value.text() + (hasSwitch ? juce::String (power.get()) : juce::String()); }
        void setTooltipKey (const juce::String& k)  { tipKey = k; }
        juce::String getTooltip() override          { return tipKey.isNotEmpty() ? pb::tr (tipKey) : juce::String(); }

        static constexpr int width = 92, height = 74 + 3 + 18 + 18;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    private:
        bool onSwitch (juce::Point<float>) const;
        Value value, power;
        juce::String key, tipKey;
        juce::Colour ring;
        float start = 0.0f;
        juce::Point<float> last;
        bool dragging = false, hasSwitch = false;
    };

    /** Zahl mit - und +, auch senkrecht ziehbar. */
    class Stepper : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Stepper (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& nameKey);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        juce::String shows() const                  { return param.text(); }
    private:
        juce::Rectangle<float> well() const;
        void step (int);
        ParamRef param;
        juce::String key;
        float start = 0.0f;
        bool dragging = false;
    };

    /** Mehrere Knöpfe, von denen einer gilt. */
    class Choice : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        struct Item { juce::String key; std::function<void (juce::Graphics&, juce::Rectangle<float>)> icon; };
        Choice (std::vector<Item>, bool vertical, float itemHeight, float fontPx, juce::Colour background);
        std::function<int()> get;
        std::function<void (int)> set;
        /** Nur die ersten n Einträge zeigen. */
        void setVisibleItems (int n)                { if (std::exchange (count, n) != n) repaint(); }
        juce::Point<int> preferredSize() const;
        juce::String shows() const                  { return juce::String (get ? get() : 0); }
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
    private:
        std::vector<juce::Rectangle<float>> boxes() const;
        std::vector<Item> items;
        bool vertical;
        float itemHeight, fontPx;
        juce::Colour background;
        int count;
    };

    /** Einfacher Knopf mit Text oder Symbol. */
    class Button : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        enum class Style { plain, filled };
        explicit Button (Style s = Style::plain) : style (s)  { setRepaintsOnMouseActivity (true); }
        std::function<void()> onClick;
        std::function<juce::String()> text;
        std::optional<ds::Icon> icon;
        std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> draw;     // eigenes Zeichen
        std::function<bool()> lit;                  // Lampe links, leuchtet wenn true
        float fontPx = 14.0f;
        juce::Colour ink = colour::text;
        juce::Justification align = juce::Justification::centred;
        bool chevron = false;
        int preferredWidth() const;
        juce::String shows() const                  { return (text ? text() : juce::String()) + (lit && lit() ? "*" : ""); }
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override    { if (e.mouseWasClicked() && isEnabled() && onClick) onClick(); }
    private:
        Style style;
    };
}
