#pragma once

// FH Ensemble Player - MIDI eines Slots: Notenbereich, Transponierung und Humanize.
//
// Regeln, damit keine Note hängen bleibt:
//   - Verschoben wird nur nach hinten (0 ... max). Ein Note-Off bekommt denselben Versatz wie sein Note-On.
//   - Je Tonhöhe bleibt die Reihenfolge erhalten: ein neues Note-On kommt nie vor dem Note-Off der Note davor.
//   - Das Note-Off geht immer auf die Tonhöhe, mit der das Note-On hinausging (Transponierung darf sich ändern).
//   - Pedal und Note-Offs behalten ihre Reihenfolge, sonst bliebe eine losgelassene Note im Pedal liegen.
//   - stopAll() leert die Warteschlange und schaltet genau die Noten aus, die das Instrument wirklich hört.
//
// Keine Allokation nach prepare(): feste Warteschlange. Alles auf dem Audio-Thread.

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace ens
{
    class SlotMidi
    {
    public:
        struct Settings
        {
            float maxDelaySamples = 0.0f;   // größter Versatz (0 = aus)
            float velocityAmount = 0.0f;    // 0..1: Anschlag schwankt höchstens um diesen Anteil
            int transpose = 0;
            int low = 0, high = 127;        // Notenbereich (gespielte Note, vor der Transponierung)
            bool acceptNotes = true;        // false: keine neuen Noten (Slot aus)
        };

        void prepare (juce::uint32 seed);
        void setSeed (juce::uint32 seed) noexcept;
        void reset();

        /** Block umsetzen: liest die Spur, schreibt nach out (wird vorher geleert). blockStart = laufende Samplezeit. */
        void process (const juce::MidiBuffer& in, juce::int64 blockStart, int numSamples, const Settings&, juce::MidiBuffer& out);

        /** Beim nächsten process() alles ausschalten (Transport-Stopp, Slot aus). */
        void requestStop() noexcept      { stopRequested = true; }

        bool isAnythingSounding() const noexcept { return numSounding > 0; }
        int numQueued() const noexcept    { return count; }

    private:
        struct Event
        {
            juce::int64 time = 0;
            juce::uint8 data[3] {};
            juce::uint8 size = 3;
        };

        struct Note
        {
            bool down = false;
            int mapped = 0;
            juce::int64 on = 0, delay = 0;
        };

        static constexpr int capacity = 4096, refuseNotesAbove = 1500, refuseControlAbove = 3800;

        void push (juce::int64 time, juce::uint8 a, juce::uint8 b, juce::uint8 c, int size = 3);
        void emitUntil (juce::int64 end, juce::int64 blockStart, int numSamples, juce::MidiBuffer&);
        void send (const juce::uint8* data, int size, int offset, juce::MidiBuffer&);
        void stopAll (juce::int64 now, int offset, juce::MidiBuffer&);
        float random01() noexcept;

        std::vector<Event> queue;           // nach Zeit sortiert, gleich spät: in der Reihenfolge des Eintreffens
        int count = 0;
        Note notes[16][128];
        juce::int64 lastAt[16][128] {};      // spätestes Ereignis je hinausgehender Tonhöhe
        juce::int64 lastOff[16] {}, lastPedal[16] {};
        bool sounding[16][128] {};
        bool pedalDown[16] {};
        int numSounding = 0;
        bool stopRequested = false;
        juce::uint32 rng = 1;
    };
}
