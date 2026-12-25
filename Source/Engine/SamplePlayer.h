#pragma once

// FH Ensemble Player - ein Sample chromatisch spielen: Grundton, ADSR, Schleife, Pedal, Pitchbend, Vibrato.

#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <vector>

namespace ens
{
    /** Geladene Datei. Nach dem Laden unveränderlich, darf von mehreren Threads gelesen werden. */
    struct SampleData
    {
        juce::AudioBuffer<float> audio;     // immer 2 Kanäle, mit guard Samples Stille vorn und hinten
        static constexpr int guard = 4;
        double sampleRate = 44100.0;
        int length = 0;                     // ohne guard
        int rootNote = 60;                  // aus dem Dateinamen, der Datei oder 60
        int loopStart = 0, loopEnd = 0;     // Samples; aus der Datei oder geschätzt

        /** Liest WAV, AIFF, FLAC. Fehler: nullptr und ein Wörterbuch-Schlüssel in errorKey. */
        static std::shared_ptr<const SampleData> load (const juce::File&, juce::String& errorKey);
        /** Aus einem Puffer (Tests). */
        static std::shared_ptr<const SampleData> fromBuffer (const juce::AudioBuffer<float>&, double sampleRate, int rootNote);

        /** Tonhöhe in einem Dateinamen ("Cello_A#3.wav", "flute c4"), -1 = keine. C4 = 60. */
        static int noteFromName (const juce::String& fileName);
        static juce::String wildcard()                  { return "*.wav;*.aif;*.aiff;*.flac"; }
        static bool isSampleFile (const juce::File& f)  { return f.hasFileExtension ("wav;aif;aiff;flac"); }
    };

    class SamplePlayer
    {
    public:
        struct Settings
        {
            int rootNote = 60;
            float attackMs = 2.0f, decayMs = 200.0f, sustain = 1.0f, releaseMs = 150.0f;
            bool loop = false;
        };

        SamplePlayer();
        void prepare (double sampleRate);
        void reset();

        /** Addiert auf left/right. */
        void render (const SampleData&, const Settings&, const juce::MidiBuffer&, float* left, float* right, int numSamples);
        int numActiveVoices() const noexcept;

        static constexpr int maxVoices = 48;
        static constexpr float bendRange = 2.0f;        // Halbtöne

    private:
        enum class Stage { off, attack, decay, release, kill };

        struct Voice
        {
            Stage stage = Stage::off;
            int note = 0, channel = 0;
            bool keyDown = false;
            double pos = 0.0;
            float env = 0.0f, velocity = 1.0f;
            juce::uint32 order = 0;
        };

        void noteOn (int channel, int note, float velocity);
        void noteOff (int channel, int note);
        void handle (const juce::uint8* data, int size);
        void renderPart (const SampleData&, const Settings&, float* left, float* right, int num);

        double rate = 48000.0;
        std::vector<Voice> voices;
        juce::uint32 counter = 0;
        float bend[16] {}, bendNow[16] {}, mod[16] {};
        bool pedal[16] {};
        double vibratoPhase = 0.0;
    };
}
