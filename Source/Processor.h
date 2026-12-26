#pragma once

// FH Ensemble Player - Instrument: bis zu 12 Klänge (Samples oder VST3-Instrumente) an einer MIDI-Spur.
//
// Einstellungen der Slots sind Parameter (slotId (n, "vol") -> "s1_vol" ...), geladene Dateien und Plugins stehen
// daneben im Zustand. Presets betreffen nur Humanize, Aufstellung und Saal (isPresetParameter), nie die Slots.

#include "Engine/EnsembleEngine.h"
#include "Engine/EnsembleLink.h"
#include "PbPlugin.h"
#include "PluginScanner.h"

namespace ens::ui { class StageCanvas; }

namespace ens
{
    enum class SlotKind { empty, sample, plugin };

    /** Was die Oberfläche über einen Slot wissen muss. */
    struct SlotInfo
    {
        SlotKind kind = SlotKind::empty;
        juce::String name;              // Datei- oder Pluginname
        juce::String errorKey;          // Wörterbuch; leer = geladen
        juce::String path;
        bool loading = false;
        bool hasEditor = false;
    };

    /** Werte des Saals, die ein Ensemble teilt; Reihenfolge = Reihenfolge im gemeinsamen Speicher, nur anhängen. */
    enum HallField { fieldMode = 0, fieldLayout, fieldHall, fieldSize, fieldDecay, fieldDistance, fieldAmount, fieldListener, numHallFields };
    inline constexpr const char* hallFieldIds[numHallFields] { "mode", "layout", "hall", "size", "decay", "distance", "amount", "listener" };

    class Processor : public pb::Processor,
                      private juce::Timer,
                      private juce::AsyncUpdater
    {
    public:
        Processor();
        ~Processor() override;

        static juce::String slotId (int slot, const char* name)     { return "s" + juce::String (slot + 1) + "_" + name; }

        //--- Slots (Message-Thread) ---------------------------------------------------
        const SlotInfo& slotInfo (int slot) const                   { return infos[(size_t) slot]; }
        void loadSample (int slot, const juce::File&);
        /** Datei im Hilfsprogramm prüfen, dann laden. */
        void loadPluginFile (int slot, const juce::File&);
        void loadPlugin (int slot, const juce::PluginDescription&);
        /** Sample oder VST3, je nach Endung. false = unbekannte Art. */
        bool loadAnyFile (int slot, const juce::File&);
        static bool canLoad (const juce::File&);
        void clearSlot (int slot);
        /** Noch einmal versuchen (fehlende Datei ist wieder da). */
        void retry (int slot);
        int firstEmptySlot() const;                                  // -1 = alle belegt

        juce::AudioPluginInstance* pluginIn (int slot) const;
        void showPluginEditor (int slot);
        void closePluginEditors();

        /** Beim ersten Laden bekommt ein Slot eine passende Sektion (nach dem Namen), solange er keine hat. */
        static int guessSection (const juce::String& name);

        int selectedSlot() const                                     { return selected; }
        void selectSlot (int slot);

        PluginScanner& scanner()                                     { return pluginScanner; }
        EnsembleEngine& getEngine()                                  { return engine; }
        /** Zählt bei jeder Änderung an den Slots hoch. */
        int version() const                                          { return changeCount; }

        EngineSettings readSettings() const;
        HallSettings readHall() const;

        //--- Ensemble: mehrere Player auf einer Bühne (Message-Thread) ------------------
        /** Wert des Saals, der gerade gilt: der eigene oder der des führenden Players. Jeder Thread. */
        float hallValue (HallField) const;
        /** Saal ändern: führt ein anderer Player, bekommt er die Bitte. */
        void setHallValue (HallField, float plain);
        bool isInEnsemble() const                                    { return link->ensemble() != 0; }
        bool leadsEnsemble() const                                   { return link->leads(); }
        void startEnsemble();
        void joinEnsemble (juce::uint64 id);
        void leaveEnsemble();
        std::vector<EnsembleLink::Listed> openEnsembles() const      { return link->openEnsembles(); }
        /** Player des Ensembles nach Beitritt, der eigene eingeschlossen; allein: nur der eigene. */
        const std::vector<EnsembleLink::Player>& ensemblePlayers() const { return players; }
        EnsembleLink& getLink()                                      { return *link; }
        juce::String playerName() const;
        void setPlayerName (const juce::String&);
        void updateTrackProperties (const TrackProperties&) override;

        //--- Klaviatur -------------------------------------------------------------------
        /** Bittet einen anderen Player, eine Gruppe zu verschieben. */
        void requestMove (uint32_t player, const EnsembleLink::Move&);
        void playNote (int note, bool on);
        bool isNoteHeld (int note) const                             { return ((held[(size_t) (note >> 6) & 1].load() >> (note & 63)) & 1) != 0; }
        /** Pegel eines Slots für Anzeige und Figuren, 0 .. 1. */
        float slotLevel (int slot) const                             { return shownLevels[(size_t) slot]; }

        /** Nur für Tests: eigener Speicherbereich, damit laufende Player nicht gestört werden. */
        static juce::String& linkNameForTests();

        //--- AudioProcessor -----------------------------------------------------------
        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override                             {}
        void reset() override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        using pb::Processor::processBlock;
        void setNonRealtime (bool) noexcept override;
        bool isBusesLayoutSupported (const BusesLayout&) const override;
        bool acceptsMidi() const override                            { return true; }
        double getTailLengthSeconds() const override;
        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void*, int) override;
        juce::AudioProcessorEditor* createEditor() override;
        /** Die 3D-Bühne eines Editors (Bildschirmfotos, Tests). */
        static ui::StageCanvas* stageOf (juce::AudioProcessorEditor&);
        static void showForShots (juce::AudioProcessorEditor&, int view, int page);

        //--- pb::Processor ------------------------------------------------------------
        void prepareDsp (double, int, int) override                  {}
        void processDsp (juce::AudioBuffer<float>&) override         {}
        juce::StringArray getEditorParameters() const override       { return {}; }
        std::vector<pb::Preset> getFactoryPresets() const override;
        bool isPresetParameter (const juce::String& id) const override;
        bool isControlActive (const juce::String& id) const override;

    protected:
        bool canRemoveBus (bool isInput) const override              { return isInput; }

    private:
        class PluginWindow;

        static pb::Layout createLayout();
        void cacheParameters();
        void timerCallback() override;
        void handleAsyncUpdate() override;
        void restoreSlots (const juce::XmlElement& root);
        void restoreSlot (int slot, const juce::XmlElement&);
        std::unique_ptr<juce::XmlElement> slotXml (int slot);
        bool createPlugin (int slot, juce::PluginDescription, const juce::MemoryBlock& state);
        void setError (int slot, SlotKind, const juce::String& name, const juce::String& path, const juce::String& errorKey);
        void changed();
        void setPlain (const juce::String& id, float value);
        EnsembleLink::Hall ownHall() const;
        void adoptHall (const EnsembleLink::Hall&);
        void updateEnsemble();
        void publishPlayer();
        void applyMove (const EnsembleLink::Move&);
        void endMove();

        // Bitten an andere Player laufen über Briefkästen mit begrenztem Platz: eine neuere kann eine ältere verdrängen, und
        // stürzt der führende ab, liest niemand sie. Deshalb hier merken, bis das Ergebnis zu sehen ist; ging sie verloren, noch
        // einmal schicken. Hat inzwischen jemand dasselbe anders gewünscht, gilt der neuere Wunsch.
        void checkRequests();
        struct OpenMove { uint32_t player = 0; EnsembleLink::Move move; juce::uint32 sent = 0, until = 0; uint32_t number = 0; };
        struct OpenHall { bool open = false; float value = 0.0f; juce::uint32 sent = 0, until = 0; uint32_t number = 0, leader = 0; };
        std::vector<OpenMove> openMoves;
        std::array<OpenHall, EnsembleLink::hallValues> openHall {};
        static constexpr juce::uint32 askAgainMs = 150, giveUpMs = 8000;    // länger als ein abgestürzter Player als lebend gilt

        struct SlotParams
        {
            std::atomic<float>*on, *solo, *vol, *pan, *dereverb, *oct, *semi, *low, *high, *human, *section, *dx, *dy, *root, *attack, *decay,
                              *sustain, *release, *loop;
        };
        std::array<SlotParams, numSlots> slotParams {};
        struct
        {
            std::atomic<float>*mode, *timeOn, *time, *velOn, *vel, *layout, *hall, *size, *decay, *distance, *amount, *listener, *output, *bypass;
        } global {};

        std::unique_ptr<EnsembleLink> link;
        std::vector<EnsembleLink::Player> players;
        EnsembleLink::Hall hallBefore;                              // eigener Saal beim letzten Takt: hat ein Preset ihn geändert?
        bool restoring = false;
        EnsembleLink::Hall lastShared;                              // zuletzt geteilter Saal, wird mitgespeichert
        bool haveShared = false, restoredAsLeader = false;
        juce::uint32 restoredAt = 0;
        juce::uint64 projectId = 0;                                 // 0 = Projekt aus Version 0.1.0 (Humanize wie dort)
        juce::String trackName;
        mutable juce::SpinLock trackLock;
        uint32_t movingDrag = 0;
        juce::uint32 movedAt = 0;
        EnsembleLink::Move moving;
        std::array<float, numSlots> shownLevels {};
        std::array<std::atomic<juce::uint64>, 2> held {};
        juce::AbstractFifo keyFifo { 128 };
        std::array<int, 128> keyEvents {};                          // Note, +256 = an

        EnsembleEngine engine;
        juce::AudioPluginFormatManager formats;
        PluginScanner pluginScanner;

        std::array<SlotInfo, numSlots> infos;
        std::array<juce::PluginDescription, numSlots> descriptions;
        // Zustand eines Slots, der gerade nicht geladen ist (fehlt, wird geladen): geht beim Speichern nicht verloren
        std::array<std::unique_ptr<juce::XmlElement>, numSlots> stored;
        std::array<std::unique_ptr<PluginWindow>, numSlots> windows;
        std::array<int, numSlots> loadTicket {};
        int selected = 0;
        std::atomic<int> changeCount { 0 };

        juce::CriticalSection pendingLock;
        std::unique_ptr<juce::XmlElement> pendingState;             // setState kam nicht auf dem Message-Thread

        bool wasPlaying = false;                                    // Audio-Thread
        float bypassGain = 1.0f;

        JUCE_DECLARE_WEAK_REFERENCEABLE (Processor)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
    };
}
