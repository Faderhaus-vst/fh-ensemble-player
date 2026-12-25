#pragma once

// FH Ensemble Player - Audio-Kern: 12 Slots an derselben MIDI-Spur.
//
// Weg eines Slots:
//   MIDI -> SlotMidi (Bereich, Transponierung, Humanize) -> Sample oder VST3 -> Enthallen (kit/FhDereverb.h)
//        -> Latenzausgleich -> Lautstärke/Ein/Solo -> Panorama  ODER  Bühne (Raum-Engine von FH Reverb 4D)
//
// Threads: der Inhalt eines Slots (SlotContent) wird außerhalb des Audio-Threads fertig gebaut und über einen
// atomaren Zeiger übergeben. Der Audio-Thread gibt den alten Inhalt über eine Warteschlange zurück, gelöscht wird er
// in collectGarbage() auf dem Message-Thread. Kein Sperren, kein Allokieren in process().

#include "SamplePlayer.h"
#include "SlotMidi.h"
#include "Stage.h"
#include "FhDereverb.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>

namespace ens
{
    constexpr int numSlots = 12;

    /** Was in einem Slot steckt: ein Sample oder ein Plugin. */
    struct SlotContent
    {
        std::shared_ptr<const SampleData> sample;
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        SamplePlayer player;
        juce::AudioBuffer<float> work;      // Kanäle des Plugins (auch zusätzliche Ausgänge)
        double sampleRate = 0.0;
        int blockSize = 0;

        ~SlotContent();
        /** Nicht auf dem Audio-Thread. */
        void prepare (double newSampleRate, int maxBlockSize, bool nonRealtime);
        int latencySamples() const noexcept;
    };

    struct SlotSettings
    {
        bool on = true, solo = false;
        float gain = 1.0f;
        float pan = 0.0f;                   // -1 .. 1
        int transpose = 0, low = 0, high = 127;
        float humanize = 1.0f;              // Anteil 0..1
        float dereverb = 0.0f;              // Hall aus dem Klang nehmen, 0 = aus (dann auch ohne Latenz) .. 1
        int section = secNone;
        float offsetX = 0.0f, offsetY = 0.0f;
        SamplePlayer::Settings sample;
    };

    struct EngineSettings
    {
        std::array<SlotSettings, numSlots> slots;
        bool orchestra = false;
        float humanizeMs = 0.0f;            // 0 = aus
        float humanizeVelocity = 0.0f;      // 0..1
        HallSettings hall;
        float outputGain = 1.0f;
    };

    /** Was die anderen Player des Ensembles für den Klang dieses Players bedeuten. */
    struct OtherPlayers
    {
        bool solo = false;      // irgendwo ist Solo an: Slots ohne Solo schweigen
        int latency = 0;        // größte Latenz der anderen: darauf gleicht sich auch dieser Player aus
    };

    class EnsembleEngine
    {
    public:
        EnsembleEngine();
        ~EnsembleEngine();

        static constexpr int maxLatency = 1 << 16;          // mehr wird nicht ausgeglichen
        static constexpr float maxHumanizeMs = 80.0f;

        /** Nicht auf dem Audio-Thread, nicht gleichzeitig mit process(). */
        void prepare (double sampleRate, int maxBlockSize, bool nonRealtime, const EngineSettings&);
        void reset();
        /** Latenz schon vor dem ersten Block kennen (nach dem Laden eines Projekts). Nicht auf dem Audio-Thread. */
        void announceLatency (const EngineSettings&, int othersLatency = 0);

        /** Neuen Inhalt übergeben (nullptr = leeren). Nicht auf dem Audio-Thread. */
        void setContent (int slot, std::unique_ptr<SlotContent>);
        /** Der zuletzt übergebene Inhalt (Message-Thread), nullptr = leer. */
        SlotContent* content (int slot) const               { return owned[(size_t) slot]; }
        /** Alte Inhalte löschen (Message-Thread). */
        void collectGarbage();
        /** Vor dem Löschen eines Plugins: Fenster schließen. */
        std::function<void (juce::AudioPluginInstance&)> onPluginAboutToBeDeleted;

        /** Audio-Thread. output: 1 oder 2 Kanäle, wird überschrieben. hostStopped: nur dann darf ein auf 0 gestellter
            Enthaller ganz ausgehen (die Latenz ändert sich nicht mitten im Lied). */
        void process (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, const EngineSettings&, juce::AudioPlayHead*, bool hostStopped,
                      const OtherPlayers& others = {});
        /** Beim nächsten Block alle Noten ausschalten (Transport-Stopp). Audio-Thread. */
        void stopAllNotes();

        /** Größte Latenz der Slots, darauf sind alle ausgeglichen. */
        int latencySamples() const noexcept                 { return latency.load(); }

        /** Nur die eigenen Slots, ohne die anderen Player (für das Ensemble). */
        int ownLatencySamples() const noexcept              { return ownLatency.load(); }
        bool isAnySolo() const noexcept                     { return anySoloHere.load(); }

        /** Start des Humanize-Zufalls: 0 = wie in Version 0.1.0, sonst je Player verschieden. Jeder Thread. */
        void setSeed (juce::uint32 s) noexcept              { wantedSeed.store (s); }

        /** Spitzenpegel eines Slots seit der letzten Abfrage. */
        float takePeak (int slot) noexcept                  { return peaks[(size_t) slot].exchange (0.0f); }

        double getSampleRate() const noexcept               { return rate; }
        int getBlockSize() const noexcept                   { return blockSize; }

    private:
        struct Slot;

        void processChunk (float* left, float* right, int num, const juce::MidiBuffer&, const EngineSettings&, juce::AudioPlayHead*);
        void renderSlot (int index, int num, const juce::MidiBuffer&, const EngineSettings&, juce::AudioPlayHead*);
        static int latencyOf (const Slot&);
        void takeNewContent (Slot&);
        void dispose (SlotContent*);

        double rate = 48000.0;
        int blockSize = 512;
        bool offline = false, mayStop = true;
        juce::int64 clock = 0;
        std::vector<std::unique_ptr<Slot>> slots;
        std::array<SlotContent*, numSlots> owned {};
        std::array<std::atomic<float>, numSlots> peaks {};
        std::atomic<int> latency { 0 }, ownLatency { 0 };
        std::atomic<bool> anySoloHere { false };
        std::atomic<juce::uint32> wantedSeed { 0 };
        juce::uint32 seed = 0;
        OtherPlayers others;

        HallSettings hallKey;
        Hall hall;
        bool hallValid = false;

        juce::AudioBuffer<float> mix;       // Summe eines Teilblocks
        juce::MidiBuffer chunkMidi;
        float outGain = 1.0f, orchestraMix = 0.0f;

        juce::AbstractFifo garbageFifo { 256 };
        std::array<SlotContent*, 256> garbage {};

        JUCE_DECLARE_NON_COPYABLE (EnsembleEngine)
    };
}
