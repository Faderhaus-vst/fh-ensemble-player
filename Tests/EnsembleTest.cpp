// FH Ensemble Player - Testprogramm.
//
//   PbEnsemblePlayerTest.exe                       Kern, Processor, Zustand (ohne fremde Plugins)
//   PbEnsemblePlayerTest.exe <a.vst3> <b.vst3> ... echte VST3-Instrumente in den Slots
//   ... --ensemble | --link | --settling | --editor | --load | --cpu     nur dieser Teil (--cpu öffnet kurz ein Fenster)
//
// Exit-Code 0 = alles bestanden.

#include "../Source/Processor.h"
#include "../Source/Ui/StageCanvas.h"
#include "FhPro.h"
#include "PbTest.h"
#include "Pump.h"
#include <map>
#include <thread>

using namespace juce;
using namespace ens;
using pbtest::fmt;

namespace
{
    pbtest::Report* report = nullptr;
    void check (bool ok, const String& what)    { report->check (ok, what); }
    bool check2 (bool ok, const String& what)   { return report->check (ok, what); }
    void title (const char* t)                  { std::printf ("\n%s\n", t); }

    struct Out { int64 time; int status, a, b; };

    /** Spielt Ereignisse durch SlotMidi, in Blöcken wechselnder Größe. */
    std::vector<Out> runMidi (SlotMidi& m, const std::vector<std::pair<int64, MidiMessage>>& events, int64 length, int maxBlock,
                              std::function<SlotMidi::Settings (int64)> settings, std::function<void (int64)> beforeBlock = {})
    {
        std::vector<Out> out;
        MidiBuffer in, o;
        Random rng (3);
        size_t next = 0;
        for (int64 t = 0; t < length;)
        {
            const int n = maxBlock <= 1 ? 1 : 1 + rng.nextInt (maxBlock);
            in.clear();
            while (next < events.size() && events[next].first < t + n)
            {
                in.addEvent (events[next].second, (int) (events[next].first - t));
                ++next;
            }
            if (beforeBlock)
                beforeBlock (t);
            m.process (in, t, n, settings (t), o);
            int last = 0;
            for (const auto e : o)
            {
                if (e.samplePosition < last || e.samplePosition >= n)
                    out.push_back ({ -1, 0, 0, 0 });    // falsche Reihenfolge
                last = e.samplePosition;
                out.push_back ({ t + e.samplePosition, e.data[0], e.data[1], e.numBytes > 2 ? e.data[2] : 0 });
            }
            t += n;
        }
        return out;
    }

    /** Prüft, dass sich je Tonhöhe Note-On und Note-Off abwechseln und am Ende alles aus ist. */
    bool pairsAreClean (const std::vector<Out>& out, int& notes)
    {
        std::map<int, bool> on;
        notes = 0;
        for (auto& e : out)
        {
            if (e.time < 0)
                return false;
            const int key = (e.status & 15) * 128 + e.a, kind = e.status & 0xf0;
            if (kind == 0x90 && e.b > 0)
            {
                if (on[key]) return false;
                on[key] = true;
                ++notes;
            }
            else if (kind == 0x80 || kind == 0x90)
            {
                if (! on[key]) return false;
                on[key] = false;
            }
        }
        for (auto& [k, v] : on)
            if (v) return false;
        return true;
    }

    void testMidi()
    {
        title ("Humanize: Note-On und Note-Off");
        const auto settings = [] (float maxDelay, float vel) { SlotMidi::Settings s; s.maxDelaySamples = maxDelay; s.velocityAmount = vel; return s; };

        for (int block : { 1, 32, 480, 4096 })
        {
            Random rng (block);
            std::vector<std::pair<int64, MidiMessage>> ev;
            int64 t = 100;
            int sent = 0;
            for (int i = 0; i < 1500; ++i)
            {
                // sehr kurze, sofort wiederholte und lange Noten, viele auf denselben Tasten
                const int note = 60 + rng.nextInt (6);
                const int length = rng.nextInt (3) == 0 ? rng.nextInt (3) : rng.nextInt (3000);
                ev.push_back ({ t, MidiMessage::noteOn (1, note, (uint8) (1 + rng.nextInt (127))) });
                ev.push_back ({ t + length, MidiMessage::noteOff (1, note) });
                ++sent;
                t += length + (rng.nextBool() ? 0 : rng.nextInt (400));
            }
            SlotMidi m;
            m.prepare (5);
            int notes = 0;
            const auto out = runMidi (m, ev, t + 10000, block, [&] (int64) { return settings (2400.0f, 0.3f); });
            const bool clean = pairsAreClean (out, notes);
            check (clean && notes == sent, "Blöcke bis " + String (block) + ": " + String (notes) + " von " + String (sent) + " Noten, jede sauber beendet");
        }

        {
            // Grenzen: Versatz 0 ... max, gleiche Länge, Anschlag im erlaubten Bereich
            std::vector<std::pair<int64, MidiMessage>> ev;
            for (int i = 0; i < 2000; ++i)
            {
                ev.push_back ({ i * 5000, MidiMessage::noteOn (1, 30 + i % 60, (uint8) 80) });
                ev.push_back ({ i * 5000 + 2500, MidiMessage::noteOff (1, 30 + i % 60) });
            }
            SlotMidi m;
            m.prepare (9);
            const auto out = runMidi (m, ev, 2000 * 5000 + 10000, 512, [&] (int64) { return settings (960.0f, 0.2f); });
            int64 lo = 1 << 30, hi = -1;
            int vLo = 127, vHi = 0;
            double sum = 0.0;
            bool sameLength = true;
            for (size_t i = 0; i + 1 < out.size(); i += 2)
            {
                const int64 d = out[i].time - (int64) (i / 2) * 5000;
                lo = jmin (lo, d); hi = jmax (hi, d); sum += (double) d;
                vLo = jmin (vLo, out[i].b); vHi = jmax (vHi, out[i].b);
                sameLength = sameLength && out[i + 1].time - out[i].time == 2500;
            }
            check (out.size() == 4000 && lo >= 0 && hi <= 960, "Versatz zwischen " + String (lo) + " und " + String (hi) + " Samples (erlaubt 0 bis 960)");
            check (hi > 800 && lo < 160, "der ganze Bereich wird genutzt, im Mittel " + String (sum / 2000.0, 0));
            check (sameLength, "die Notenlänge bleibt auf das Sample gleich");
            check (vLo >= 64 && vHi <= 96 && vLo < 70 && vHi > 90, "Anschlag 80 +/- 20 %: " + String (vLo) + " bis " + String (vHi));
        }

        {
            std::vector<std::pair<int64, MidiMessage>> ev { { 10, MidiMessage::noteOn (1, 60, (uint8) 77) }, { 500, MidiMessage::noteOff (1, 60) } };
            SlotMidi m;
            m.prepare (1);
            const auto out = runMidi (m, ev, 1000, 64, [&] (int64) { return settings (0.0f, 0.0f); });
            check (out.size() == 2 && out[0].time == 10 && out[0].b == 77 && out[1].time == 500, "ausgeschaltet: Noten gehen unverändert durch");
        }

        {
            // Transport-Stopp mitten im Spiel, das Note-Off kommt nie
            std::vector<std::pair<int64, MidiMessage>> ev;
            for (int i = 0; i < 40; ++i)
                ev.push_back ({ 100 + i * 50, MidiMessage::noteOn (1, 40 + i, (uint8) 100) });
            ev.push_back ({ 150, MidiMessage::controllerEvent (1, 64, 127) });
            std::sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.first < b.first; });
            SlotMidi m;
            m.prepare (2);
            bool stopped = false;
            const auto out = runMidi (m, ev, 12000, 128, [&] (int64) { return settings (2000.0f, 0.0f); },
                                      [&] (int64 t) { if (t > 2100 && ! stopped) { stopped = true; m.requestStop(); } });
            int notes = 0;
            const bool clean = pairsAreClean (out, notes);
            bool pedalUp = false;
            for (auto& e : out)
                if ((e.status & 0xf0) == 0xb0 && e.a == 64)
                    pedalUp = e.b == 0;
            check (clean && notes > 0 && notes < 40 && ! m.isAnythingSounding() && m.numQueued() == 0, "Transport-Stopp: alle " + String (notes) + " klingenden Noten aus, wartende verworfen");
            check (pedalUp, "Transport-Stopp löst auch das Pedal");
        }

        {
            // Transponierung ändert sich, während die Taste liegt; Slot geht aus, während die Taste liegt
            std::vector<std::pair<int64, MidiMessage>> ev { { 0, MidiMessage::noteOn (1, 60, (uint8) 90) }, { 2000, MidiMessage::noteOff (1, 60) },
                                                            { 3000, MidiMessage::noteOn (1, 62, (uint8) 90) }, { 5000, MidiMessage::noteOff (1, 62) } };
            SlotMidi m;
            m.prepare (4);
            const auto out = runMidi (m, ev, 8000, 100, [&] (int64 t) { auto s = settings (300.0f, 0.0f); s.transpose = t < 1000 ? 12 : -5; s.acceptNotes = t < 4000; return s; });
            int notes = 0;
            check (pairsAreClean (out, notes) && notes == 2 && out[0].a == 72 && out[1].a == 72, "Transponierung während der Note: das Note-Off trifft die richtige Taste");
            SlotMidi::Settings range;
            range.low = 61;
            range.high = 70;
            const auto limited = runMidi (m, ev, 8000, 100, [&] (int64) { return range; });
            check (limited.size() == 2 && limited[0].a == 62, "Notenbereich: nur Noten darin erklingen");
        }

        {
            // Pedal: losgelassen vor dem Pedal -> darf nicht im Pedal hängen; losgelassen danach -> muss gehalten werden
            bool ok = true;
            for (uint32 seed = 1; seed < 200 && ok; ++seed)
            {
                std::vector<std::pair<int64, MidiMessage>> ev { { 0, MidiMessage::noteOn (1, 60, (uint8) 90) }, { 10, MidiMessage::noteOn (1, 64, (uint8) 90) },
                    { 1000, MidiMessage::noteOff (1, 60) }, { 1005, MidiMessage::controllerEvent (1, 64, 127) }, { 1010, MidiMessage::noteOff (1, 64) },
                    { 5000, MidiMessage::controllerEvent (1, 64, 0) } };
                SlotMidi m;
                m.prepare (seed);
                const auto out = runMidi (m, ev, 9000, 256, [&] (int64) { return settings (1500.0f, 0.0f); });
                int pedal = -1, off60 = -1, off64 = -1;
                for (int i = 0; i < (int) out.size(); ++i)
                {
                    if ((out[(size_t) i].status & 0xf0) == 0xb0 && out[(size_t) i].b > 0) pedal = i;
                    if ((out[(size_t) i].status & 0xf0) == 0x80 && out[(size_t) i].a == 60) off60 = i;
                    if ((out[(size_t) i].status & 0xf0) == 0x80 && out[(size_t) i].a == 64) off64 = i;
                }
                ok = off60 >= 0 && off60 < pedal && pedal < off64;
            }
            check (ok, "Pedal und Note-Offs behalten ihre Reihenfolge");
        }

        {
            // Flut: mehr Noten als in die Warteschlange passen
            std::vector<std::pair<int64, MidiMessage>> ev;
            for (int i = 0; i < 20000; ++i)
                ev.push_back ({ i / 8, i % 2 == 0 ? MidiMessage::noteOn (1 + i / 2 % 16, i / 32 % 128, (uint8) 90) : MidiMessage::noteOff (1 + i / 2 % 16, i / 32 % 128) });
            SlotMidi m;
            m.prepare (8);
            int notes = 0;
            const auto out = runMidi (m, ev, 20000, 512, [&] (int64) { return settings (8000.0f, 0.0f); });
            const bool clean = pairsAreClean (out, notes);
            check (clean && notes > 500, "Überlast: " + String (notes) + " Noten gespielt, keine hängt");
        }
    }

    //==============================================================================
    /** Nachgemachtes Plugin: spielt einen Impuls je Note, mit einstellbarer Latenz oder kaputter Ausgabe. */
    class FakePlugin : public AudioPluginInstance
    {
    public:
        explicit FakePlugin (int latencyInSamples, bool broken = false)
            : AudioPluginInstance (BusesProperties().withOutput ("Out", AudioChannelSet::stereo(), true)), lat (latencyInSamples), isBroken (broken)
        {
            setLatencySamples (latencyInSamples);
        }
        void fillInPluginDescription (PluginDescription& d) const override { d.name = "Fake"; }
        const String getName() const override               { return "Fake"; }
        void prepareToPlay (double, int) override           { wait.clear(); }
        void releaseResources() override                    {}
        void processBlock (AudioBuffer<float>& b, MidiBuffer& midi) override
        {
            b.clear();
            if (isBroken)
            {
                b.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
                return;
            }
            for (const auto m : midi)
                if (m.getMessage().isNoteOn())
                    wait.push_back (m.samplePosition + lat);
            for (auto& w : wait)
            {
                if (w >= 0 && w < b.getNumSamples())
                    for (int ch = 0; ch < 2; ++ch)
                        b.setSample (ch, w, 0.5f);
                w -= b.getNumSamples();
            }
        }
        using AudioPluginInstance::processBlock;
        double getTailLengthSeconds() const override        { return 0.0; }
        bool acceptsMidi() const override                   { return true; }
        bool producesMidi() const override                  { return false; }
        AudioProcessorEditor* createEditor() override       { return nullptr; }
        bool hasEditor() const override                     { return false; }
        int getNumPrograms() override                       { return 1; }
        int getCurrentProgram() override                    { return 0; }
        void setCurrentProgram (int) override               {}
        const String getProgramName (int) override          { return {}; }
        void changeProgramName (int, const String&) override {}
        void getStateInformation (MemoryBlock&) override    {}
        void setStateInformation (const void*, int) override {}
    private:
        int lat;
        bool isBroken;
        std::vector<int> wait;
    };

    std::unique_ptr<SlotContent> sampleContent (const AudioBuffer<float>& b, double sr, int root = 69)
    {
        auto c = std::make_unique<SlotContent>();
        c->sample = SampleData::fromBuffer (b, sr, root);
        return c;
    }

    std::unique_ptr<SlotContent> pluginContent (int latency, bool broken = false)
    {
        auto c = std::make_unique<SlotContent>();
        c->plugin = std::make_unique<FakePlugin> (latency, broken);
        return c;
    }

    EngineSettings plainSettings()
    {
        EngineSettings s;
        for (auto& slot : s.slots)
        {
            slot.sample.rootNote = 69;
            slot.sample.attackMs = 1.0f;
        }
        return s;
    }

    /** Spielt eine Note (69) ab Sample 0 und liefert den ganzen Ausgang. */
    AudioBuffer<float> play (EnsembleEngine& e, const EngineSettings& s, double seconds, double noteSeconds, int block, double sr, int note = 69)
    {
        const int total = (int) (seconds * sr);
        AudioBuffer<float> out (2, total);
        MidiBuffer midi;
        for (int t = 0; t < total;)
        {
            const int n = jmin (block, total - t);
            midi.clear();
            if (t == 0)
                midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 127), 0);
            const int off = (int) (noteSeconds * sr);
            if (off >= t && off < t + n)
                midi.addEvent (MidiMessage::noteOff (1, note), off - t);
            AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, t, n);
            e.process (view, midi, s, nullptr, true);
            t += n;
        }
        return out;
    }

    void testSample()
    {
        title ("Sample-Wiedergabe");
        const double sr = 48000.0;
        const auto sine = pbtest::sine (440.0, 2.0, 44100.0, 0.5f);
        EnsembleEngine e;
        e.prepare (sr, 512, false, plainSettings());
        e.setContent (0, sampleContent (sine, 44100.0));
        auto s = plainSettings();

        for (auto [note, hz] : { std::pair<int, double> { 69, 440.0 }, { 81, 880.0 }, { 57, 220.0 }, { 76, 659.255 } })
        {
            const auto out = play (e, s, 1.0, 0.9, 512, sr, note);
            const float level = pbtest::magnitudeAt (out, hz, sr, 0, 9600, 19200);
            check (pbtest::near (level, 0.5f, 0.02f), "Note " + String (note) + " klingt mit " + String (hz, 1) + " Hz (Pegel " + fmt (level, 3) + ")");
            e.reset();
        }

        {
            auto l = s;
            l.slots[0].sample.loop = true;
            l.slots[0].sample.releaseMs = 50.0f;
            const auto out = play (e, l, 5.0, 4.5, 512, sr, 81);      // die Datei wäre nach 1 s zu Ende
            check (pbtest::rms (out, (int) (3.5 * sr), 9600) > 0.3f, "Schleife: der Ton hält länger als die Datei");
            check (pbtest::peak (out, (int) (4.8 * sr)) < 1.0e-3f, "nach dem Loslassen klingt er aus");
            check (pbtest::maxStep (out) < 0.12f, "Übergang der Schleife ohne Knackser (größter Sprung " + fmt (pbtest::maxStep (out), 3) + ")");
            e.reset();
        }

        const std::pair<const char*, int> names[] = { { "Cello_A#3.wav", 58 }, { "flute c4.wav", 60 }, { "Bb2 Tuba.aif", 46 }, { "Violin Section 2.wav", -1 },
                                                      { "Cs5.flac", 73 }, { "Take 12.wav", -1 }, { "Bass-C-1.wav", 0 }, { "Pad.v2.G3.wav", 55 } };
        bool ok = true;
        for (auto& [name, note] : names)
            ok = ok && SampleData::noteFromName (name) == note;
        check (ok, "Grundton aus dem Dateinamen");
    }

    void testPan()
    {
        title ("Panorama");
        const double sr = 48000.0;
        EnsembleEngine e;
        e.prepare (sr, 256, false, plainSettings());
        e.setContent (0, sampleContent (pbtest::sine (440.0, 2.0, sr, 0.5f), sr));
        auto s = plainSettings();
        const auto levels = [&] (float pan)
        {
            s.slots[0].pan = pan;
            e.reset();
            const auto out = play (e, s, 0.5, 0.45, 256, sr);
            return std::pair<float, float> { pbtest::rmsDb (out, 7200, 9600, 0), pbtest::rmsDb (out, 7200, 9600, 1) };
        };
        const auto c = levels (0.0f), l = levels (-1.0f), r = levels (1.0f), half = levels (0.5f);
        check (pbtest::near (c.first, c.second, 0.01f) && pbtest::near (c.first, pbtest::toDb (0.35355f), 0.2f), "Mitte: beide Seiten gleich, Pegel unverändert (" + fmt (c.first) + " dB)");
        check (l.first > -9.0f && l.second < -80.0f, "ganz links: rechts ist still");
        check (r.second > -9.0f && r.first < -80.0f, "ganz rechts: links ist still");
        check (half.second > half.first + 3.0f && half.first > -40.0f, "halb rechts: rechts lauter (" + fmt (half.second - half.first, 1) + " dB)");

        s.slots[1] = s.slots[0];
        s.slots[0].pan = 0.0f;
        s.slots[0].on = false;
        e.reset();
        check (pbtest::peak (play (e, s, 0.3, 0.2, 256, sr)) < 1.0e-6f, "Slot aus: still");
        s.slots[0].on = true;
        s.slots[1].solo = true;
        e.setContent (1, sampleContent (pbtest::silence (1.0, sr), sr));
        e.reset();
        check (pbtest::peak (play (e, s, 0.3, 0.2, 256, sr)) < 1.0e-6f, "Solo auf einem anderen Slot: still");
    }

    void testStage()
    {
        title ("Bühne");
        for (int layout = 0; layout < numLayouts; ++layout)
        {
            bool inside = true, separate = true;
            for (int s = secViolin1; s < numSections; ++s)
            {
                inside = inside && sectionAt (layout, zoneOf (layout, s).centre()) == s;
                for (int o = s + 1; o < numSections; ++o)
                {
                    const auto a = zoneOf (layout, s), b = zoneOf (layout, o);
                    const bool overlap = a.fromDeg < b.toDeg && b.fromDeg < a.toDeg && a.inner < b.outer && b.inner < a.outer;
                    if (overlap)
                        std::printf ("      %s / %s\n", sectionKey (s), sectionKey (o));
                    separate = separate && ! overlap;
                }
            }
            check (inside && separate, String (layoutKey (layout)) + ": alle Sektionen getrennt und an ihrem Platz");
        }
        const auto x = [] (int layout, int section) { return zoneOf (layout, section).centre().x; };
        check (x (layoutAmerican, secViolin1) < x (layoutAmerican, secViolin2) && x (layoutAmerican, secViolin2) < 0.0f && x (layoutAmerican, secViola) > 0.0f
                   && x (layoutAmerican, secCello) > x (layoutAmerican, secViola) && x (layoutAmerican, secBass) > 0.3f, "amerikanisch: hoch nach tief von links nach rechts");
        check (x (layoutGerman, secViolin1) < -0.3f && x (layoutGerman, secViolin2) > 0.3f && x (layoutGerman, secBass) < -0.3f && x (layoutGerman, secCello) < 0.0f && x (layoutGerman, secViola) > 0.0f,
               "deutsch: Violinen gegenüber, Bässe links");

        for (int h : { hallConcert, hallAuditorium, hallChurch, hallChamber, hallClub, hallOpenAir })
        {
            // zwischen Bühnenboden und Deckenteilen darf nichts vom Saal auf der Bühne stehen
            const auto model = v3::HallModel::build (h);
            int inside = 0;
            for (auto& q : model.polys)
                for (auto& c : q.p)
                    inside += ! q.riser && ! q.overhead && std::abs (c.x) < 12.4f && c.z > v3::stageBack + 0.1f && c.z < 2.5f && c.y > v3::stageHeight + 0.05f && c.y < 9.0f ? 1 : 0;
            check (inside == 0, String (hallKey (h)) + ": Pfeiler und Einbauten stehen neben der Bühne");
        }

        const double sr = 48000.0;
        AudioBuffer<float> click (2, 4800);
        click.clear();
        for (int ch = 0; ch < 2; ++ch)
        {
            Random rng (4);
            for (int i = 0; i < 480; ++i)
                click.setSample (ch, i, 0.8f * (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / 100.0f));
        }

        struct Measured { float left, right, direct, tail, bright; int arrival; bool finite; };
        const auto measure = [&] (EngineSettings s, float dx, float dy)
        {
            EnsembleEngine e;
            e.prepare (sr, 512, false, plainSettings());
            e.setContent (0, sampleContent (click, sr));
            s.orchestra = true;
            s.slots[0].section = secNone;
            const auto c = zoneOf (s.hall.layout, secNone).centre();
            s.slots[0].offsetX = dx - c.x;
            s.slots[0].offsetY = dy - c.y;
            const auto out = play (e, s, 2.5, 0.05, 512, sr);
            Measured m {};
            m.finite = pbtest::allFinite (out);
            const float top = pbtest::peak (out, 0, 9600);
            for (int i = 0; i < 9600; ++i)
                if (jmax (std::abs (out.getSample (0, i)), std::abs (out.getSample (1, i))) > 0.15f * top) { m.arrival = i; break; }
            const int n = (int) (0.006 * sr);
            m.left = pbtest::rmsDb (out, m.arrival, n, 0);
            m.right = pbtest::rmsDb (out, m.arrival, n, 1);
            m.direct = jmax (m.left, m.right);
            m.tail = pbtest::rmsDb (out, (int) (0.4 * sr), (int) (0.6 * sr), 0);
            double hi = 0.0, lo = 0.0;
            for (double f = 6000.0; f < 12000.0; f += 250.0) hi += pbtest::magnitudeAt (out, f, sr, 0, m.arrival, n) + pbtest::magnitudeAt (out, f, sr, 1, m.arrival, n);
            for (double f = 500.0; f < 2000.0; f += 250.0)   lo += pbtest::magnitudeAt (out, f, sr, 0, m.arrival, n) + pbtest::magnitudeAt (out, f, sr, 1, m.arrival, n);
            m.bright = pbtest::toDb ((float) (hi / jmax (1.0e-9, lo)));
            return m;
        };

        auto s = plainSettings();
        const auto left = measure (s, -0.9f, 0.25f), right = measure (s, 0.9f, 0.25f), near = measure (s, 0.0f, 0.1f), far = measure (s, 0.0f, 1.15f);
        check (left.left > left.right + 3.0f && right.right > right.left + 3.0f, "links/rechts: " + fmt (left.left - left.right, 1) + " dB nach links, " + fmt (right.right - right.left, 1) + " dB nach rechts");
        check (pbtest::near (near.left, near.right, 0.5f), "Mitte: beide Seiten gleich");
        check (near.direct > far.direct + 4.0f, "nah/fern: Direktschall " + fmt (near.direct - far.direct, 1) + " dB leiser");
        const float expected = (float) (10.0 * sr / 343.0);
        check (far.arrival > near.arrival + 200 && (float) (far.arrival - near.arrival) < 1.3f * expected, "nah/fern: kommt " + fmt ((float) (far.arrival - near.arrival) * 1000.0f / (float) sr, 1) + " ms später an");
        check (far.bright < near.bright - 1.5f, "nah/fern: Höhen " + fmt (near.bright - far.bright, 1) + " dB schwächer");
        check ((far.tail - far.direct) > (near.tail - near.direct) + 3.0f, "nah/fern: der Hallanteil ist hinten größer");

        auto dry = s, wet = s, big = s, small = s, longer = s;
        dry.hall.amount = 0.0f;
        wet.hall.amount = 1.0f;
        longer.hall.decay = 2.0f;
        const auto d = measure (dry, 0.0f, 0.5f), w = measure (wet, 0.0f, 0.5f), m = measure (s, 0.0f, 0.5f), lg = measure (longer, 0.0f, 0.5f);
        check (d.tail < -90.0f && w.tail > m.tail + 1.0f, "Hallanteil: 0 % trocken, 100 % mehr Hall als 50 %");
        check (lg.tail > m.tail + 3.0f, "Nachhallzeit: länger klingt lauter nach (" + fmt (lg.tail - m.tail, 1) + " dB)");
        big.hall.size = 1.6f;
        small.hall.size = 0.6f;
        const float bigTime = Hall::make (big.hall).rt60, smallTime = Hall::make (small.hall).rt60;
        check (bigTime > smallTime * 1.3f, "Größe: Nachhall " + fmt (smallTime) + " s im kleinen, " + fmt (bigTime) + " s im großen Saal");
        auto away = s;
        away.hall.distance = 18.0f;
        const auto a = measure (away, 0.0f, 0.5f);
        check (a.arrival > m.arrival + 1000 && (a.tail - a.direct) > (m.tail - m.direct) + 3.0f, "Abstand: weiter weg = später und halliger");

        bool finite = true, sane = true;
        float quietest = 100.0f, loudest = -100.0f;
        for (int h = 0; h < numHalls; ++h)
            for (float size : { 0.5f, 1.0f, 2.0f })
                for (int layout = 0; layout < numLayouts; ++layout)
                {
                    auto t = s;
                    t.hall.hall = h;
                    t.hall.size = size;
                    t.hall.layout = layout;
                    const auto hall = Hall::make (t.hall);
                    sane = sane && hall.listenerY > 0.3f && hall.stageFrontY > hall.listenerY && hall.toRoom ({ 0.0f, stageMaxY }).y < hall.roomD
                                && hall.toRoom ({ stageMaxX, 0.0f }).x < hall.roomW;
                    if (layout == layoutAmerican)
                    {
                        // gehaltener Klang, so wie man die Lautstärke hört
                        EnsembleEngine e;
                        e.prepare (sr, 512, false, t);
                        e.setContent (0, sampleContent (pbtest::noise (3.0, sr, 0.3f), sr));
                        t.orchestra = true;
                        const auto out = play (e, t, 2.5, 2.4, 512, sr);
                        finite = finite && pbtest::allFinite (out);
                        const float level = pbtest::rmsDb (out, (int) (1.5 * sr), (int) (0.8 * sr));
                        quietest = jmin (quietest, level);
                        loudest = jmax (loudest, level);
                    }
                }
        check (sane, "alle Säle, Größen und Aufstellungen: Bühne und Hörer im Raum");
        check (finite && loudest < -9.0f && loudest - quietest < 8.0f, "alle Säle klingen, Pegel vergleichbar (" + fmt (quietest, 1) + " bis " + fmt (loudest, 1) + " dB)");
    }

    void testLatency()
    {
        title ("Latenzausgleich");
        const double sr = 48000.0;
        for (int block : { 64, 441, 2048 })
        {
            EnsembleEngine e;
            e.prepare (sr, block, false, plainSettings());
            const int latencies[] = { 0, 100, 1024, 3333 };
            for (int i = 0; i < 4; ++i)
                e.setContent (i, pluginContent (latencies[i]));
            auto s = plainSettings();
            const auto all = play (e, s, 0.5, 0.1, block, sr);
            const int at = pbtest::indexOfPeak (all);
            check (e.latencySamples() == 3333 && at == 3333 && pbtest::near (all.getSample (0, at), 2.0f, 0.05f), "Block " + String (block) + ": vier Slots mit 0/100/1024/3333 Samples Latenz treffen sich bei " + String (at));
        }
        EnsembleEngine e;
        e.prepare (sr, 512, false, plainSettings());
        e.setContent (0, pluginContent (500));
        auto s = plainSettings();
        play (e, s, 0.1, 0.05, 512, sr);
        e.setContent (0, nullptr);
        play (e, s, 0.1, 0.05, 512, sr);
        e.collectGarbage();
        check (e.latencySamples() == 0, "Slot geleert: keine Latenz mehr");
    }

    void testDereverb()
    {
        title ("Enthallen");
        const double sr = 48000.0;
        const auto tone = pbtest::noise (0.5, sr, 0.3f);

        {
            EnsembleEngine a;
            a.prepare (sr, 512, false, plainSettings());
            a.setContent (0, sampleContent (tone, sr));
            const auto out = play (a, plainSettings(), 0.4, 0.35, 512, sr);
            bool same = true;
            for (int i = 200; i < 14000; ++i)       // nach dem Attack, Tonhöhe unverändert: das Sample selbst
                same = same && std::abs (out.getSample (0, i) - tone.getSample (0, i)) < 1.0e-4f;
            check (same && a.latencySamples() == 0, "0 %: Signal unverändert, Latenz 0");
        }

        for (auto [rate, expected] : { std::pair<double, int> { 44100.0, 2048 }, { 48000.0, 2048 }, { 96000.0, 4096 }, { 192000.0, 8192 } })
        {
            // ein Slot mit, einer ohne Enthallen, dazu einer mit eigener Latenz
            auto s = plainSettings();
            s.slots[1].dereverb = 0.6f;
            s.slots[2].dereverb = 0.6f;
            int at[3] {};
            for (int solo = 0; solo < 3; ++solo)
            {
                EnsembleEngine e;
                e.prepare (rate, 512, false, s);
                e.setContent (0, pluginContent (0));
                e.setContent (1, pluginContent (0));
                e.setContent (2, pluginContent (300));
                auto t = s;
                t.slots[(size_t) solo].solo = true;
                at[solo] = pbtest::indexOfPeak (play (e, t, 0.3, 0.1, 512, rate));
                if (solo == 2)
                    check (e.latencySamples() == expected + 300 && at[0] == expected + 300 && at[1] == at[0] && at[2] == at[0],
                           String (rate, 0) + " Hz: alle Slots treffen sich bei " + String (at[0]) + " Samples (" + String (at[1]) + ", " + String (at[2]) + ")");
            }
        }

        {
            // im laufenden Betrieb ein- und ausschalten
            EnsembleEngine e;
            auto s = plainSettings();
            e.prepare (sr, 256, false, s);
            const auto sine = pbtest::sine (220.0, 6.0, sr, 0.3f);
            e.setContent (0, sampleContent (sine, sr));
            e.setContent (1, sampleContent (sine, sr));
            AudioBuffer<float> out (2, 256 * 900);
            MidiBuffer midi;
            midi.addEvent (MidiMessage::noteOn (1, 69, (uint8) 127), 0);
            int during = -1, held = -1;
            for (int b = 0; b < 900; ++b)
            {
                s.slots[1].dereverb = b >= 200 && b < 500 ? 0.3f : 0.0f;
                AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, b * 256, 256);
                e.process (view, midi, s, nullptr, b > 700);        // bis 700 spielt der Host
                midi.clear();
                if (b == 400) during = e.latencySamples();
                if (b == 690) held = e.latencySamples();
            }
            check (during == 2048 && held == 2048 && e.latencySamples() == 0, "einschalten: 2048 Samples Latenz; auf 0 gestellt geht sie erst weg, wenn der Host steht");
            check (pbtest::maxStep (out) < 0.05f && pbtest::allFinite (out), "ein- und ausschalten ohne Knackser (größter Sprung " + fmt (pbtest::maxStep (out), 3) + ")");
        }

        {
            // kurze Klänge in einem künstlichen Raum (RT60 1,2 s): Fahne zwischen den Klängen gegen den Klang selbst
            AudioBuffer<float> dry (2, (int) (12.0 * sr)), wet;
            dry.clear();
            Random rng (6);
            for (int hit = 0; hit < 12; ++hit)
                for (int i = 0; i < 4800; ++i)
                {
                    const float v = 0.5f * (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / 700.0f);
                    for (int ch = 0; ch < 2; ++ch)
                        dry.setSample (ch, (int) (hit * sr) + i, v);
                }
            const int irLength = (int) (1.4 * sr);
            AudioBuffer<float> ir (2, irLength);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < irLength; ++i)
                    ir.setSample (ch, i, 0.02f * (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-6.9078f * (float) i / (float) (1.2 * sr)));
            wet.makeCopyOf (dry);
            dsp::Convolution convolution (dsp::Convolution::NonUniform { 1024 });
            convolution.prepare ({ sr, 512, 2 });
            convolution.loadImpulseResponse (std::move (ir), sr, dsp::Convolution::Stereo::yes, dsp::Convolution::Trim::no, dsp::Convolution::Normalise::no);
            for (int tries = 0; tries < 200 && convolution.getCurrentIRSize() < irLength / 2; ++tries)
            {
                AudioBuffer<float> nothing (2, 512);
                nothing.clear();
                dsp::AudioBlock<float> b (nothing);
                convolution.process (dsp::ProcessContextReplacing<float> (b));
                Thread::sleep (10);
            }
            convolution.reset();
            AudioBuffer<float> tail;
            tail.makeCopyOf (dry);
            for (int t = 0; t + 512 <= tail.getNumSamples(); t += 512)
            {
                AudioBuffer<float> v (tail.getArrayOfWritePointers(), 2, t, 512);
                dsp::AudioBlock<float> b (v);
                convolution.process (dsp::ProcessContextReplacing<float> (b));
            }
            for (int ch = 0; ch < 2; ++ch)
                wet.addFrom (ch, 0, tail, ch, 0, tail.getNumSamples());

            const auto measure = [&] (float amount, bool orchestra)
            {
                auto s = plainSettings();
                s.slots[0].dereverb = amount;
                s.orchestra = orchestra;
                s.hall.amount = 0.0f;       // nur der Klang selbst, kein neuer Hall
                EnsembleEngine e;
                e.prepare (sr, 512, false, s);
                e.setContent (0, sampleContent (wet, sr));
                const auto out = play (e, s, 11.9, 11.8, 512, sr);
                float hits = 0.0f, tails = 0.0f;
                for (int hit = 6; hit < 11; ++hit)
                {
                    const int from = (int) (hit * sr) + e.latencySamples() + (orchestra ? 1700 : 0);
                    hits += pbtest::rms (out, from, 1500);
                    tails += pbtest::rms (out, from + (int) (0.25 * sr), (int) (0.4 * sr));
                }
                return pbtest::toDb (tails / hits);
            };
            const float before = measure (0.0f, false), half = measure (0.5f, false), full = measure (1.0f, false), stage = measure (1.0f, true), stageBefore = measure (0.0f, true);
            check (half < before - 3.0f && full < half - 2.0f, "verhallter Klang: Fahne " + fmt (before - half, 1) + " dB leiser bei 50 %, " + fmt (before - full, 1) + " dB bei 100 %");
            check (stage < stageBefore - 6.0f, "wirkt auch im Orchester-Modus (" + fmt (stageBefore - stage, 1) + " dB)");
        }
    }

    void testRobustness()
    {
        title ("Robustheit");
        bool finite = true, loud = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int block : { 1, 17, 512, 4096 })
            {
                if (block == 1 && sr > 50000.0)
                    continue;
                EnsembleEngine e;
                e.prepare (sr, block, false, plainSettings());
                for (int i = 0; i < 3; ++i)
                    e.setContent (i, sampleContent (pbtest::noise (1.0, 44100.0, 0.5f, 2, i + 1), 44100.0));
                auto s = plainSettings();
                s.humanizeMs = 10.0f;
                s.humanizeVelocity = 0.2f;
                for (bool orchestra : { false, true })
                {
                    s.orchestra = orchestra;
                    const auto out = play (e, s, 0.4, 0.3, block, sr);
                    finite = finite && pbtest::allFinite (out) && pbtest::peak (out) < 8.0f;
                    loud = loud && pbtest::rms (out, (int) (0.1 * sr), (int) (0.15 * sr)) > 0.05f;
                }
            }
        check (finite && loud, "44.1 bis 192 kHz, Blöcke von 1 bis 4096: Ton kommt, keine ungültigen Werte");

        {
            EnsembleEngine e;
            e.prepare (48000.0, 256, false, plainSettings());
            e.setContent (0, sampleContent (pbtest::sine (440.0, 1.0, 48000.0, 0.5f), 48000.0));
            const auto out = play (e, plainSettings(), 0.3, 0.2, 1000, 48000.0);
            check (pbtest::near (pbtest::magnitudeAt (out, 440.0, 48000.0, 0, 2400, 4800), 0.5f, 0.02f), "Host schickt größere Blöcke als angekündigt: richtig gespielt");
        }
        {
            EnsembleEngine e;
            e.prepare (48000.0, 256, false, plainSettings());
            e.setContent (0, pluginContent (0, true));
            e.setContent (1, sampleContent (pbtest::sine (440.0, 1.0, 48000.0, 0.5f), 48000.0));
            auto s = plainSettings();
            bool ok = true;
            for (bool orchestra : { false, true })
            {
                s.orchestra = orchestra;
                const auto out = play (e, s, 0.3, 0.25, 256, 48000.0);
                ok = ok && pbtest::allFinite (out) && pbtest::rms (out, 4800, 4800) > 0.05f;
            }
            check (ok, "ein Plugin mit kaputter Ausgabe stört die anderen Slots nicht");
        }
        {
            // Umschalten im laufenden Ton
            EnsembleEngine e;
            const double sr = 48000.0;
            e.prepare (sr, 128, false, plainSettings());
            e.setContent (0, sampleContent (pbtest::sine (220.0, 4.0, sr, 0.4f), sr, 57));
            auto s = plainSettings();
            s.slots[0].sample.rootNote = 57;
            AudioBuffer<float> out (2, 128 * 1200);
            MidiBuffer midi;
            midi.addEvent (MidiMessage::noteOn (1, 57, (uint8) 127), 0);
            for (int b = 0; b < 1200; ++b)
            {
                s.orchestra = (b / 200) % 2 == 1;
                s.slots[0].pan = b % 300 < 150 ? -1.0f : 1.0f;
                s.hall.layout = b / 400;
                AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, b * 128, 128);
                e.process (view, midi, s, nullptr, true);
                midi.clear();
            }
            check (pbtest::maxStep (out) < 0.08f, "Umschalten von Modus, Pan und Aufstellung ohne Knackser (größter Sprung " + fmt (pbtest::maxStep (out), 3) + ")");
        }

    }

    void testLoad()
    {
        title ("Rechenzeit");
        {
            EnsembleEngine e;
            e.prepare (48000.0, 512, false, plainSettings());
            for (int i = 0; i < numSlots; ++i)
                e.setContent (i, sampleContent (pbtest::sine (440.0, 10.0, 48000.0, 0.1f), 48000.0));
            auto s = plainSettings();
            for (int i = 0; i < numSlots; ++i)
                s.slots[(size_t) i].section = i;
            for (int variant = 0; variant < 4; ++variant)
            {
                const bool orchestra = variant % 2 == 1, dereverb = variant >= 2;
                s.orchestra = orchestra;
                for (auto& slot : s.slots)
                    slot.dereverb = dereverb ? 0.7f : 0.0f;
                e.reset();
                double load = 1000.0;       // bester von vier Läufen: andere Programme sollen nicht mitzählen
                for (int run = 0; run < 4; ++run)
                {
                    const auto start = Time::getMillisecondCounterHiRes();
                    play (e, s, 4.0, 3.9, 512, 48000.0);
                    load = jmin (load, (Time::getMillisecondCounterHiRes() - start) / 40.0);
                }
                // nur eine Angabe: auf einem ausgelasteten Rechner sagt die Zahl nichts über Fehler
                std::printf ("  [INFO] %s\n", (String (orchestra ? "Orchester" : "Panorama") + (dereverb ? " mit Enthallen" : "") + ", 12 Slots: " + String (load, 1) + " % eines Kerns").toRawUTF8());
            }
        }
    }

    //==============================================================================
    File writeWav (const File& folder, const String& name, double hz)
    {
        const auto f = folder.getChildFile (name);
        f.deleteFile();
        WavAudioFormat wav;
        const auto b = pbtest::sine (hz, 1.0, 44100.0, 0.5f);
        auto stream = std::make_unique<FileOutputStream> (f);
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100.0, 2, 24, {}, 0));
        stream.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return f;
    }

    void set (ens::Processor& p, const String& id, float plain)
    {
        auto* x = p.params.getParameter (id);
        jassert (x != nullptr);
        x->setValueNotifyingHost (x->convertTo0to1 (plain));
    }
    float get (ens::Processor& p, const String& id)     { return p.params.getRawParameterValue (id)->load(); }

    AudioBuffer<float> playProcessor (AudioProcessor& p, double seconds, double noteSeconds, int note = 60, int block = 512)
    {
        const double sr = p.getSampleRate();
        AudioBuffer<float> out (2, (int) (seconds * sr) / block * block);
        MidiBuffer midi;
        for (int t = 0; t < out.getNumSamples(); t += block)
        {
            midi.clear();
            if (t == 0) midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 110), 0);
            const int off = (int) (noteSeconds * sr);
            if (off >= t && off < t + block) midi.addEvent (MidiMessage::noteOff (1, note), off - t);
            AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, t, block);
            p.processBlock (view, midi);
        }
        return out;
    }

    bool waitFor (std::function<bool()> done, int ms)
    {
        const auto end = Time::getMillisecondCounter() + (uint32) ms;
        while (! done() && Time::getMillisecondCounter() < end)
            pumpMessages (20);
        return done();
    }

    void testProcessor (const File& folder)
    {
        title ("Plugin und Projektzustand");
        const auto cello = writeWav (folder, "Cello A3.wav", 220.0), flute = writeWav (folder, "Flute A4.wav", 440.0);

        ens::Processor p;
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        check (p.getBusCount (true) == 0 && p.getTotalNumOutputChannels() == 2 && p.acceptsMidi(), "Instrument: kein Eingang, Stereo-Ausgang, MIDI");

        p.loadSample (0, cello);
        p.loadSample (4, flute);
        check (p.slotInfo (0).kind == SlotKind::sample && p.slotInfo (0).errorKey.isEmpty() && get (p, "s1_root") == 57.0f, "Sample geladen, Grundton A3 erkannt");
        check (roundToInt (get (p, "s1_section")) == secCello && roundToInt (get (p, "s5_section")) == secWoodwind, "Sektion aus dem Namen: Celli und Holz");
        float level[2] {};
        for (int i : { 0, 1 })      // einzeln, weil sich zwei gleiche Töne mit Versatz auslöschen können
        {
            set (p, i == 0 ? "s1_solo" : "s5_solo", 1.0f);
            level[i] = pbtest::magnitudeAt (playProcessor (p, 0.6, 0.5, 69), 440.0, 48000.0, 0, 9600, 9600);
            set (p, i == 0 ? "s1_solo" : "s5_solo", 0.0f);
        }
        check (level[0] > 0.25f && level[1] > 0.25f, "beide Slots spielen dieselbe Note");

        set (p, "s1_pan", -60.0f);
        set (p, "s1_dx", 0.31f);
        set (p, "s5_oct", 1.0f);
        set (p, "s5_derev", 0.65f);
        set (p, "mode", 1.0f);
        set (p, "layout", 1.0f);
        set (p, "hvel", 0.33f);
        p.selectSlot (4);
        MemoryBlock state;
        p.getStateInformation (state);

        {
            ens::Processor q;
            q.setPlayConfigDetails (0, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            q.loadSample (7, flute);            // muss durch das Laden verschwinden
            q.setStateInformation (state.getData(), (int) state.getSize());
            check (q.slotInfo (0).name == "Cello A3" && q.slotInfo (4).name == "Flute A4" && q.slotInfo (7).kind == SlotKind::empty && q.selectedSlot() == 4, "Zustand geladen: Slots stimmen");
            bool same = true;
            for (int i = 0; i < p.getParameters().size(); ++i)
                same = same && std::abs (p.getParameters()[i]->getValue() - q.getParameters()[i]->getValue()) < 1.0e-5f;
            check (same, "Zustand geladen: alle " + String (p.getParameters().size()) + " Parameter gleich");
            check (std::abs (get (q, "s5_derev") - 0.65f) < 0.001f && q.getLatencySamples() == 2048, "Zustand geladen: Enthallen und seine Latenz sind sofort da (" + String (q.getLatencySamples()) + ")");
            check (pbtest::rms (playProcessor (q, 1.0, 0.8, 69), 9600, 19200) > 0.01f, "Zustand geladen: es klingt");

            q.presets().loadFactory (0);
            check (get (q, "s1_pan") == -60.0f && q.slotInfo (0).kind == SlotKind::sample && get (q, "mode") == 0.0f, "Preset ändert Humanize und Saal, aber keine Slots");
            q.clearSlot (0);
            check (q.slotInfo (0).kind == SlotKind::empty && get (q, "s1_pan") == 0.0f, "Slot leeren setzt ihn zurück");
        }

        // Zustand auf einem anderen Thread setzen: geht nicht verloren
        {
            ens::Processor q;
            q.setPlayConfigDetails (0, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            MemoryBlock again;
            std::thread ([&] { q.setStateInformation (state.getData(), (int) state.getSize()); q.getStateInformation (again); }).join();
            const auto xml = AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
            check (xml != nullptr && xml->getChildByName ("SLOT") != nullptr, "Speichern vor dem Einlesen behält die Slots");
            check (waitFor ([&] { return q.slotInfo (0).kind == SlotKind::sample; }, 3000), "Zustand von einem anderen Thread kommt an");
        }

        // fehlende Datei, fehlendes Plugin, Unsinn
        {
            cello.moveFileTo (folder.getChildFile ("weg.wav"));
            auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            auto* e = xml->createNewChildElement ("SLOT");
            e->setAttribute ("index", 2);
            e->setAttribute ("kind", "plugin");
            e->setAttribute ("name", "Ghost");
            PluginDescription ghost;
            ghost.name = "Ghost";
            ghost.pluginFormatName = "VST3";
            ghost.fileOrIdentifier = folder.getChildFile ("Ghost.vst3").getFullPathName();
            e->setAttribute ("path", ghost.fileOrIdentifier);
            e->addChildElement (ghost.createXml().release());
            e->createNewChildElement ("STATE")->addTextElement ("12.abcdefgh");
            MemoryBlock withGhost;
            AudioProcessor::copyXmlToBinary (*xml, withGhost);

            ens::Processor q;
            q.setPlayConfigDetails (0, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            q.setStateInformation (withGhost.getData(), (int) withGhost.getSize());
            check (q.slotInfo (0).errorKey == "error.sampleMissing" && q.slotInfo (2).errorKey == "error.pluginMissing" && q.slotInfo (4).errorKey.isEmpty(), "fehlende Datei und fehlendes Plugin werden angezeigt, der Rest lädt");
            check (pbtest::rms (playProcessor (q, 0.6, 0.5, 69), 9600, 9600) > 0.003f, "der Rest klingt weiter");
            MemoryBlock saved;
            q.getStateInformation (saved);
            const auto text = AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize())->toString();
            check (text.contains ("12.abcdefgh") && text.contains ("Cello A3"), "erneutes Speichern behält das Fehlende samt Plugin-Zustand");
            folder.getChildFile ("weg.wav").moveFileTo (cello);
            q.retry (0);
            check (q.slotInfo (0).errorKey.isEmpty() && get (q, "s1_dx") == get (p, "s1_dx"), "Datei wieder da: noch einmal versuchen lädt sie, der Platz bleibt");

            MemoryBlock junk ("kein Zustand", 12);
            q.setStateInformation (junk.getData(), (int) junk.getSize());
            check (q.slotInfo (4).kind == SlotKind::sample, "unlesbarer Zustand ändert nichts");
        }

        {
            const auto broken = folder.getChildFile ("kaputt.wav");
            broken.replaceWithText ("das ist kein Ton");
            p.loadSample (1, broken);
            check (p.slotInfo (1).errorKey == "error.sampleRead", "kaputte Datei: Fehler statt Absturz");
            const auto own = folder.getChildFile ("FH Ensemble Player (test).vst3");
            own.createDirectory();
            p.loadPluginFile (1, own);
            check (p.slotInfo (1).errorKey == "error.self", "lädt sich nicht selbst");
            PluginDescription renamed;
            renamed.name = "FH Ensemble Player";
            renamed.fileOrIdentifier = folder.getChildFile ("Anders.vst3").getFullPathName();
            p.loadPlugin (1, renamed);
            check (p.slotInfo (1).errorKey == "error.self", "auch nicht unter anderem Dateinamen");
        }

        {
            const auto fake = folder.getChildFile ("Fake.vst3");
            fake.replaceWithText ("MZ kein Plugin");
            p.loadPluginFile (3, fake);
            const bool answered = waitFor ([&] { return ! p.slotInfo (3).loading; }, 30000);
            check (answered && p.slotInfo (3).errorKey == "error.pluginUnknown", "Datei, die kein Plugin ist: Prüfprogramm meldet \"" + pb::tr (p.slotInfo (3).errorKey) + "\"");
        }

        // Transport-Stopp über den PlayHead
        {
            struct Head : AudioPlayHead
            {
                bool playing = true;
                Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setIsPlaying (playing); return i; }
            } head;
            ens::Processor q;
            q.setPlayConfigDetails (0, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            q.setPlayHead (&head);
            q.loadSample (0, flute);
            set (q, "s1_loop", 1.0f);
            set (q, "s1_rel", 20.0f);
            MidiBuffer midi;
            midi.addEvent (MidiMessage::noteOn (1, 69, (uint8) 110), 0);
            AudioBuffer<float> b (2, 512);
            for (int i = 0; i < 100; ++i) { q.processBlock (b, midi); midi.clear(); }
            const float before = pbtest::rms (b);
            head.playing = false;
            for (int i = 0; i < 40; ++i) q.processBlock (b, midi);
            check (before > 0.1f && pbtest::peak (b) < 1.0e-4f, "Transport-Stopp ohne Note-Off: der Ton endet");
            q.setPlayHead (nullptr);

            midi.addEvent (MidiMessage::noteOn (1, 69, (uint8) 110), 0);
            set (q, "bypass", 1.0f);
            for (int i = 0; i < 20; ++i) { q.processBlock (b, midi); midi.clear(); }
            check (pbtest::peak (b) < 1.0e-6f, "Bypass: still");
        }
    }

    //==============================================================================
    /** Maus auf dem Editor: drücken, ziehen, loslassen (Design-Pixel, Maßstab 1). */
    void dragMouse (Component& editor, Point<float> from, Point<float> to)
    {
        auto* target = editor.getComponentAt (from.roundToInt());
        if (target == nullptr)
            return;
        const auto source = Desktop::getInstance().getMainMouseSource();
        const auto now = Time::getCurrentTime();
        const auto start = target->getLocalPoint (&editor, from);
        const auto event = [&] (Point<float> p, bool moved)
        {
            return MouseEvent (source, target->getLocalPoint (&editor, p), ModifierKeys::leftButtonModifier, MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                               target, target, now, start, now, 1, moved);
        };
        target->mouseDown (event (from, false));
        for (int i = 1; i <= 8; ++i)
            target->mouseDrag (event (from + (to - from) * ((float) i / 8.0f), true));
        target->mouseUp (event (to, true));
    }

    void testEditor (const File& folder)
    {
        title ("Oberfläche");
        ens::Processor p;
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        p.loadSample (0, writeWav (folder, "Violin 1 A4.wav", 440.0));
        set (p, "mode", 1.0f);
        std::unique_ptr<AudioProcessorEditor> editor (p.createEditorAndMakeActive());
        editor->setSize (1440, 900);
        editor->setVisible (true);
        pumpMessages (200);
        auto& stage = *ens::Processor::stageOf (*editor);
        const auto section = [&] (int slot) { return roundToInt (get (p, ens::Processor::slotId (slot, "section"))); };
        check (section (0) == secViolin1, "Violine sitzt bei den ersten Violinen");

        // 3D: ganze Gruppe ziehen, die Sektion bleibt
        const Point<float> corner (280.0f, 52.0f);
        const auto musicianAt = [&] (int slot)
        {
            stage.waitForImage (5000);
            for (float y = 60.0f; y < 430.0f; y += 3.0f)
                for (float x = 10.0f; x < 1050.0f; x += 3.0f)
                    if (stage.slotAt ({ x, y }) == slot)
                        return corner + Point<float> (x + 1.0f, y + 1.0f);
            return Point<float> (-1.0f, -1.0f);
        };
        auto at = musicianAt (0);
        if (check2 (at.x > 0.0f, "Musiker sind auf der Bühne zu finden"))
        {
            dragMouse (*editor, at, at + Point<float> (120.0f, 0.0f));
            check (section (0) == secViolin1 && get (p, "s1_dx") > 0.1f && std::abs (get (p, "s1_dy")) < 0.25f, "Gruppe in 3D ziehen: " + String (get (p, "s1_dx"), 2) + " nach rechts, Sektion bleibt");
            const auto dx = get (p, "s1_dx");
            pumpMessages (100);
            dragMouse (*editor, corner + Point<float> (300.0f, 90.0f), corner + Point<float> (380.0f, 100.0f));
            check (get (p, "s1_dx") == dx, "daneben ziehen dreht nur die Kamera");
        }

        // Sitzplan: Nummer in eine andere Sektion ziehen. Rechnung wie PlanView
        ens::Processor::showForShots (*editor, 5, 0);
        pumpMessages (100);
        const float unit = 336.0f / 1.24f;
        const auto onPlan = [&] (Point<float> st) { return corner + Point<float> (580.0f + st.x * unit, 414.0f - st.y * unit); };
        const auto place = [&] { return placeOf (layoutAmerican, section (0), get (p, "s1_dx"), get (p, "s1_dy")); };
        const auto brass = zoneOf (layoutAmerican, secBrass).centre();
        dragMouse (*editor, onPlan (place()), onPlan (brass));
        check (section (0) == secBrass && place().getDistanceFrom (brass) < 0.03f, "Nummer im Plan ziehen: neue Sektion und genauer Platz");

        const auto bass = zoneOf (layoutAmerican, secBass).centre();
        dragMouse (*editor, { 90.0f, 52.0f + 40.0f + 20.0f }, onPlan (bass));
        check (section (0) == secBass && place().getDistanceFrom (bass) < 0.03f, "aus der Liste auf den Plan ziehen");
        check (pb::pro::Session::of (p).canUndo(), "Ziehen lässt sich zurücknehmen");

        // Panorama: Pan und Lautstärke auf der Bühne
        set (p, "mode", 0.0f);
        pumpMessages (200);
        stage.setAngle (v3::Angle::hall, true);
        const auto pan = get (p, "s1_pan");
        at = musicianAt (0);
        if (check2 (at.x > 0.0f, "Musiker im Panorama zu finden"))
        {
            dragMouse (*editor, at, at + Point<float> (150.0f, 0.0f));
            check (get (p, "s1_pan") > pan + 15.0f && std::abs (get (p, "s1_vol")) < 4.0f, "Musiker im Panorama ziehen: Pan " + String (get (p, "s1_pan"), 0) + ", Lautstärke " + String (get (p, "s1_vol"), 1) + " dB");
        }

        // Klaviatur: Tonumfang am Balken, Note mit der Maus
        dragMouse (*editor, { 3.0f, 795.0f }, { 1440.0f / 52.0f * 9.5f, 795.0f });
        check (get (p, "s1_low") == 36.0f, "Tonumfang am Balken ziehen: ab " + pb::noteText (roundToInt (get (p, "s1_low"))));
        set (p, "s1_low", 0.0f);
        p.playNote (69, true);
        AudioBuffer<float> b (2, 512);
        MidiBuffer midi;
        for (int i = 0; i < 20; ++i) p.processBlock (b, midi);
        const bool sounded = pbtest::peak (b) > 0.05f && p.isNoteHeld (69);
        p.playNote (69, false);
        for (int i = 0; i < 60; ++i) p.processBlock (b, midi);
        check (sounded && ! p.isNoteHeld (69) && pbtest::peak (b) < 1.0e-3f, "Klaviatur spielt und lässt los");

        // Dateien ablegen: auf Zeile 5, eine zweite geht in den nächsten freien Slot
        FileDragAndDropTarget* target = nullptr;
        for (auto* c = editor->getComponentAt (100, 300); c != nullptr && target == nullptr; c = c->getParentComponent())
            target = dynamic_cast<FileDragAndDropTarget*> (c);
        const StringArray files { writeWav (folder, "Oboe C5.wav", 523.0).getFullPathName(), writeWav (folder, "Tuba C2.wav", 65.0).getFullPathName() };
        if (check2 (target != nullptr && target->isInterestedInFileDrag (files) && ! target->isInterestedInFileDrag ({ "C:/text.txt" }), "nimmt Samples an, Textdateien nicht"))
        {
            target->filesDropped (files, 100, 52 + 40 + 4 * 41 + 20);
            check (p.slotInfo (4).name == "Oboe C5" && p.slotInfo (1).name == "Tuba C2" && section (4) == secWoodwind && section (1) == secBrass, "zwei Dateien ablegen: Zeile 5 und nächster freier Slot");
        }

        // alle Werks-Presets, Kameras und Größen einmal durch die Oberfläche
        for (int i = 0; i < (int) p.presets().getFactoryPresets().size(); ++i)
        {
            p.presets().loadFactory (i);
            p.selectSlot (i % 6);
            ens::Processor::showForShots (*editor, i % 6, i % 2);
            editor->setSize (i % 2 == 0 ? 960 : 1920, i % 2 == 0 ? 600 : 1200);
            pumpMessages (60);
        }
        check (p.slotInfo (0).kind == SlotKind::sample, "alle Presets geladen, Slots unverändert");
        p.editorBeingDeleted (editor.get());
        editor = nullptr;
    }

    //==============================================================================
    using Player = std::unique_ptr<ens::Processor>;

    Player makePlayer (int block = 512, double sr = 48000.0)
    {
        auto p = std::make_unique<ens::Processor>();
        p->setPlayConfigDetails (0, 2, sr, block);
        p->prepareToPlay (sr, block);
        set (*p, "hton", 0.0f);
        set (*p, "hvon", 0.0f);
        return p;
    }

    /** Alle Player spielen dieselbe Note, Block für Block nacheinander wie in einem Host; Summe der Ausgänge. */
    AudioBuffer<float> playTogether (const std::vector<ens::Processor*>& all, double seconds, double noteSeconds, int note = 69, std::function<void (int)> beforeBlock = {})
    {
        const int block = all[0]->getBlockSize();
        AudioBuffer<float> out (2, (int) (seconds * all[0]->getSampleRate()) / block * block), one (2, block);
        out.clear();
        const int off = (int) (noteSeconds * all[0]->getSampleRate()) / block * block;
        for (int t = 0; t < out.getNumSamples(); t += block)
        {
            if (beforeBlock)
                beforeBlock (t / block);
            for (auto* p : all)
            {
                MidiBuffer midi;
                if (t == 0)   midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 110), 0);
                if (t == off) midi.addEvent (MidiMessage::noteOff (1, note), 0);
                p->processBlock (one, midi);
                for (int ch = 0; ch < 2; ++ch)
                    out.addFrom (ch, t, one, ch, 0, block);
            }
        }
        return out;
    }

    float difference (const AudioBuffer<float>& a, const AudioBuffer<float>& b)
    {
        float d = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                d = jmax (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return d;
    }

    MemoryBlock stateOf (ens::Processor& p)     { MemoryBlock m; p.getStateInformation (m); return m; }

    constexpr int settleMs = 10000;

    /** Wartet, bis ein Zustand da ist (langsame Rechner brauchen länger), und prüft, dass er dann auch bleibt. */
    void settles (std::function<bool()> state, const String& what)
    {
        const auto t0 = Time::getMillisecondCounter();
        bool ok = waitFor (state, settleMs);
        const auto took = Time::getMillisecondCounter() - t0;
        const auto end = Time::getMillisecondCounter() + 150u;
        while (ok && Time::getMillisecondCounter() < end)
        {
            pumpMessages (10);
            ok = state();
        }
        check (ok, what + (took > 500 ? " (erst nach " + String ((int) took) + " ms)" : String()));
    }

    void testEnsemble (const File& folder)
    {
        title ("Gemeinsames Ensemble");
        const auto violin = writeWav (folder, "Violin 1 Ens A4.wav", 440.0), cello = writeWav (folder, "Cello Ens A3.wav", 220.0), horn = writeWav (folder, "Horn Ens A3.wav", 221.0);

        // beitreten, Saal folgen, Wünsche, verlassen
        {
            auto a = makePlayer(), b = makePlayer(), c = makePlayer();
            a->setPlayerName ("Streicher");
            check (! a->isInEnsemble() && a->openEnsembles().empty(), "neue Player bleiben allein");
            set (*a, "mode", 1.0f);
            set (*a, "hall", (float) hallChurch);
            set (*a, "decay", 140.0f);
            a->startEnsemble();
            waitFor ([&] { return b->openEnsembles().size() == 1; }, settleMs);
            const auto open = b->openEnsembles();
            check (open.size() == 1 && String::fromUTF8 (open[0].name) == "Streicher" && open[0].players == 1, "offenes Ensemble steht in der Liste");
            b->joinEnsemble (open.empty() ? 0 : open[0].id);
            settles ([&] { return a->leadsEnsemble() && ! b->leadsEnsemble() && a->ensemblePlayers().size() == 2 && b->ensemblePlayers().size() == 2; }, "beigetreten: beide sehen zwei Player, der erste führt");
            settles ([&] { return roundToInt (b->hallValue (fieldHall)) == hallChurch && b->hallValue (fieldDecay) == 140.0f && b->hallValue (fieldMode) > 0.5f && get (*b, "hall") == (float) hallConcert; },
                   "der zweite nutzt den geteilten Saal, seine eigenen Parameter bleiben");
            b->setHallValue (fieldHall, (float) hallClub);
            b->setHallValue (fieldDistance, 9.0f);
            settles ([&] { return get (*a, "hall") == (float) hallClub && std::abs (get (*a, "distance") - 9.0f) < 0.05f && roundToInt (b->hallValue (fieldHall)) == hallClub; }, "Saal vom zweiten Player aus ändern: der führende übernimmt");
            b->presets().loadFactory (6);
            settles ([&] { return get (*a, "hall") == (float) hallScoring && roundToInt (b->hallValue (fieldHall)) == hallScoring; }, "Preset im zweiten Player stellt den gemeinsamen Saal um");

            // fremde Gruppe verschieben
            b->loadSample (3, cello);
            pumpMessages (80);
            uint32 other = 0;
            for (auto& q : a->ensemblePlayers())
                if (! q.self)
                    other = q.id;
            pb::pro::Session::of (*b);      // entsteht sonst erst mit dem Fenster
            for (int i = 1; i <= 5; ++i)
            {
                a->requestMove (other, { 3, true, secHorns, 0.05f * (float) i, 0.02f, 77, i == 5 });
                pumpMessages (50);
            }
            settles ([&] { return roundToInt (get (*b, "s4_section")) == secHorns && std::abs (get (*b, "s4_dx") - 0.25f) < 0.01f; }, "Gruppe eines anderen Players verschieben kommt dort an");
            pb::pro::Session::of (*b).undo();
            settles ([&] { return roundToInt (get (*b, "s4_section")) == secCello && std::abs (get (*b, "s4_dx")) < 0.01f; }, "dort ist es ein einziger Undo-Schritt");

            // zwei Player bitten im selben Augenblick, und viele Saal-Änderungen auf einmal: nichts darf verloren gehen
            auto d = makePlayer();
            d->joinEnsemble (a->getLink().ensemble());
            b->loadSample (5, horn);
            settles ([&] { return d->ensemblePlayers().size() == 3 && a->ensemblePlayers().size() == 3; }, "ein dritter Player kommt dazu");
            a->requestMove (other, { 3, true, secBrass, 0.11f, 0.03f, 501, true });
            d->requestMove (other, { 5, true, secChoir, -0.12f, 0.04f, 502, true });
            settles ([&] { return roundToInt (get (*b, "s4_section")) == secBrass && std::abs (get (*b, "s4_dx") - 0.11f) < 0.01f
                                  && roundToInt (get (*b, "s6_section")) == secChoir && std::abs (get (*b, "s6_dx") + 0.12f) < 0.01f; }, "zwei Player verschieben gleichzeitig etwas im dritten: beides kommt an");
            d->setHallValue (fieldHall, (float) hallAuditorium);
            for (int i = 0; i < 60; ++i)
                d->setHallValue (fieldDistance, 3.0f + 0.1f * (float) i);
            settles ([&] { return get (*a, "hall") == (float) hallAuditorium && std::abs (get (*a, "distance") - 8.9f) < 0.05f; }, "Saal wählen und sofort lange an einem Regler ziehen: beides kommt an");
            d->setHallValue (fieldHall, (float) hallScoring);
            settles ([&] { return get (*a, "hall") == (float) hallScoring; }, "Saal wieder zurück");
            d = nullptr;
            settles ([&] { return a->ensemblePlayers().size() == 2; }, "der dritte geht");

            // zweites Ensemble stört nicht
            c->startEnsemble();
            settles ([&] { return a->openEnsembles().size() == 2 && a->ensemblePlayers().size() == 2 && c->ensemblePlayers().size() == 1; }, "zwei Ensembles nebeneinander bleiben getrennt");
            c->setHallValue (fieldHall, (float) hallOpenAir);
            settles ([&] { return roundToInt (b->hallValue (fieldHall)) == hallScoring; }, "der Saal des einen ändert den anderen nicht");

            // Führung: der erste geht
            a->leaveEnsemble();
            settles ([&] { return b->leadsEnsemble() && b->ensemblePlayers().size() == 1 && get (*b, "hall") == (float) hallScoring; }, "führender Player verlässt: der andere übernimmt den Saal");
            a->joinEnsemble (b->getLink().ensemble());
            settles ([&] { return ! a->leadsEnsemble() && a->ensemblePlayers().size() == 2; }, "wieder beitreten: ordnet sich ein");
            b = nullptr;
            settles ([&] { return a->leadsEnsemble(); }, "führender Player gelöscht: der andere übernimmt");
            a->leaveEnsemble();
            check (! a->isInEnsemble() && get (*a, "hall") == (float) hallScoring, "verlassen: der Saal bleibt als eigener");
        }

        // Klang: ein Player mit drei Slots gegen drei verbundene Player mit je einem
        for (bool orchestra : { false, true })
        {
            const File files[] { violin, cello, horn };
            auto single = makePlayer();
            std::vector<Player> parts;
            for (int i = 0; i < 3; ++i)
            {
                single->loadSample (i, files[i]);
                parts.push_back (makePlayer());
                parts.back()->loadSample (i, files[i]);
            }
            for (auto* q : { single.get(), parts[0].get() })
            {
                set (*q, "mode", orchestra ? 1.0f : 0.0f);
                set (*q, "hall", (float) hallChamber);
                set (*q, "size", 120.0f);
            }
            for (auto* q : { single.get(), parts[1].get() })
                set (*q, "s2_pan", 40.0f);
            parts[0]->startEnsemble();
            parts[1]->joinEnsemble (parts[0]->getLink().ensemble());
            parts[2]->joinEnsemble (parts[0]->getLink().ensemble());
            pumpMessages (120);
            // eingeschwungen vergleichen: der Saal wird weich übernommen
            for (auto* q : { single.get(), parts[0].get(), parts[1].get(), parts[2].get() })
            {
                AudioBuffer<float> b (2, 512);
                MidiBuffer none;
                for (int i = 0; i < 200; ++i)
                    q->processBlock (b, none);
            }
            const auto one = playTogether ({ single.get() }, 1.5, 0.8), many = playTogether ({ parts[0].get(), parts[1].get(), parts[2].get() }, 1.5, 0.8);
            const float d = difference (one, many);
            check (pbtest::peak (one) > 0.05f && d < 2.0e-4f, String (orchestra ? "Orchester" : "Panorama") + ": drei Player klingen wie einer mit drei Slots (Abweichung " + fmt (pbtest::toDb (jmax (1.0e-7f, d)), 0) + " dB)");

            // Solo gilt für alle
            set (*parts[1], "s2_solo", 1.0f);
            playTogether ({ parts[0].get(), parts[1].get(), parts[2].get() }, 5.0, 0.05);     // Hall ausklingen lassen
            const float first = pbtest::peak (playTogether ({ parts[0].get() }, 0.4, 0.3)), solo = pbtest::peak (playTogether ({ parts[1].get() }, 0.4, 0.3));
            check (first < 1.0e-3f && solo > 0.02f, "Solo in einem Player: die anderen schweigen");
            set (*parts[1], "s2_solo", 0.0f);
        }

        // automatisierter Saal, auch beim Rendern: gleicher Klang wie in einem Player
        for (bool offline : { false, true })
        {
            auto single = makePlayer(), a = makePlayer(), b = makePlayer();
            single->loadSample (0, violin);
            single->loadSample (1, cello);
            a->loadSample (0, violin);
            b->loadSample (1, cello);
            for (auto* q : { single.get(), a.get(), b.get() })
            {
                q->setNonRealtime (offline);
                q->prepareToPlay (48000.0, 512);
            }
            set (*single, "mode", 1.0f);
            set (*a, "mode", 1.0f);
            a->startEnsemble();
            b->joinEnsemble (a->getLink().ensemble());
            pumpMessages (100);
            for (auto* q : { single.get(), a.get(), b.get() })
                playTogether ({ q }, 5.0, 0.01, 0);
            const auto automate = [&] (std::vector<ens::Processor*> to) { return [to] (int block)
            {
                for (auto* q : to)
                {
                    set (*q, "amount", 0.2f + 0.6f * (float) (block % 60) / 60.0f);
                    set (*q, "distance", 3.0f + 0.1f * (float) (block % 60));
                    if (block == 70) set (*q, "hall", (float) hallChurch);
                }
            }; };
            const auto one = playTogether ({ single.get() }, 2.0, 1.2, 69, automate ({ single.get() }));
            const auto two = playTogether ({ a.get(), b.get() }, 2.0, 1.2, 69, automate ({ a.get() }));
            const float d = difference (one, two);
            check (pbtest::peak (one) > 0.05f && d < 2.0e-4f, String (offline ? "Rendern" : "Echtzeit") + ", automatisierter Saal: zwei Player klingen wie einer (Abweichung " + fmt (pbtest::toDb (jmax (1.0e-7f, d)), 0) + " dB)");
        }

        // Latenz: Enthallen nur in einem Player
        {
            auto a = makePlayer(), b = makePlayer();
            a->loadSample (0, violin);
            b->loadSample (0, violin);
            set (*b, "s1_derev", 0.5f);
            a->startEnsemble();
            b->joinEnsemble (a->getLink().ensemble());
            playTogether ({ a.get(), b.get() }, 0.2, 0.1);
            settles ([&] { return a->getLatencySamples() == 2048 && b->getLatencySamples() == 2048; }, "Enthallen in einem Player: beide melden " + String (a->getLatencySamples()) + " Samples");
            playTogether ({ a.get(), b.get() }, 0.3, 0.05);
            const auto onset = [] (const AudioBuffer<float>& out) { for (int i = 0; i < out.getNumSamples(); ++i) if (std::abs (out.getSample (0, i)) > 0.03f) return i; return -1; };
            const int first = onset (playTogether ({ a.get() }, 0.4, 0.3)), second = onset (playTogether ({ b.get() }, 0.4, 0.3));
            check (first > 2000 && std::abs (first - second) < 120, "beide setzen gleichzeitig ein (" + String (first) + " / " + String (second) + ")");
            b->leaveEnsemble();
            playTogether ({ a.get() }, 0.3, 0.05);
            pumpMessages (120);
            playTogether ({ a.get() }, 0.3, 0.05);
            settles ([&] { return a->getLatencySamples() == 0 && b->getLatencySamples() == 2048; }, "verlassen: der erste hat wieder keine Latenz");
        }

        // Humanize: je Player andere Zufallswerte
        {
            auto a = makePlayer(), b = makePlayer();
            for (auto* q : { a.get(), b.get() })
            {
                q->loadSample (0, violin);
                set (*q, "hton", 1.0f);
                set (*q, "htime", 60.0f);
            }
            a->startEnsemble();
            b->joinEnsemble (a->getLink().ensemble());
            pumpMessages (60);
            int differs = 0;        // eine einzelne Note kann zufällig fast gleich fallen
            for (int i = 0; i < 8; ++i)
                differs += difference (playTogether ({ a.get() }, 0.5, 0.3), playTogether ({ b.get() }, 0.5, 0.3)) > 0.05f ? 1 : 0;
            check (differs >= 5, "Humanize würfelt in jedem Player anders");
        }

        // Projekt speichern und laden, in beiden Reihenfolgen
        for (bool followerFirst : { false, true })
        {
            MemoryBlock leader, follower;
            uint64 id = 0;
            {
                auto a = makePlayer(), b = makePlayer();
                a->loadSample (0, violin);
                b->loadSample (0, cello);
                set (*a, "mode", 1.0f);
                set (*a, "hall", (float) hallAuditorium);
                a->startEnsemble();
                id = a->getLink().ensemble();
                b->joinEnsemble (id);
                pumpMessages (100);
                leader = stateOf (*a);
                follower = stateOf (*b);
            }
            pumpMessages (50);
            auto a = makePlayer(), b = makePlayer();
            const auto load = [] (Player& p, const MemoryBlock& m) { p->setStateInformation (m.getData(), (int) m.getSize()); };
            if (followerFirst)  { load (b, follower); pumpMessages (100); load (a, leader); }
            else                { load (a, leader); load (b, follower); }
            settles ([&] { return a->getLink().ensemble() == id && b->getLink().ensemble() == id && a->leadsEnsemble() && ! b->leadsEnsemble() && roundToInt (b->hallValue (fieldHall)) == hallAuditorium && a->ensemblePlayers().size() == 2; }, String ("Projekt geladen, ") + (followerFirst ? "der zweite zuerst" : "der führende zuerst") + ": verbunden, gleiche Führung, gleicher Saal");

            // Kopie einer Spur
            auto copy = makePlayer();
            load (copy, leader);
            settles ([&] { return a->leadsEnsemble() && ! copy->leadsEnsemble() && copy->ensemblePlayers().size() == 3; }, "kopierte Spur: spielt mit, führt aber nicht");

            // nur der zweite Player bleibt übrig: der Saal ist im Projekt gespeichert
            a = nullptr; b = nullptr; copy = nullptr;
            pumpMessages (50);
            auto alone = makePlayer();
            load (alone, follower);
            settles ([&] { return alone->leadsEnsemble() && get (*alone, "hall") == (float) hallAuditorium && get (*alone, "mode") == 1.0f; }, "führender Player fehlt im Projekt: der Saal ist trotzdem der gespeicherte");
        }

        // Version 0.1.0: ohne Ensemble und ohne Kennung, klingt wie bisher
        {
            auto a = makePlayer();
            a->loadSample (0, violin);
            a->loadSample (1, cello);
            set (*a, "hton", 1.0f);
            set (*a, "hvon", 1.0f);
            set (*a, "mode", 1.0f);
            const auto state = stateOf (*a);
            auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            xml->removeAttribute ("player");
            MemoryBlock old;
            AudioProcessor::copyXmlToBinary (*xml, old);
            auto x = makePlayer(), y = makePlayer();
            x->setStateInformation (old.getData(), (int) old.getSize());
            y->setStateInformation (old.getData(), (int) old.getSize());
            check (! x->isInEnsemble() && difference (playTogether ({ x.get() }, 1.0, 0.8), playTogether ({ y.get() }, 1.0, 0.8)) == 0.0f, "Projekt aus 0.1.0: allein, jedes Laden klingt gleich");
        }

        // mehr Musiker als Plätze: 4 Player mit je 12 Slots
        {
            std::vector<Player> all;
            for (int i = 0; i < 4; ++i)
            {
                all.push_back (makePlayer());
                for (int s = 0; s < numSlots; ++s)
                    all.back()->loadSample (s, violin);
                if (i == 0) all[0]->startEnsemble();
                else        all.back()->joinEnsemble (all[0]->getLink().ensemble());
            }
            set (*all[0], "mode", 1.0f);
            pumpMessages (150);
            std::unique_ptr<AudioProcessorEditor> editor (all[1]->createEditorAndMakeActive());
            editor->setSize (1440, 900);
            pumpMessages (300);
            auto& stage = *ens::Processor::stageOf (*editor);
            const auto labels = [&]
            {
                stage.waitForImage (8000);
                int n = 0;
                Point<float> point;
                for (int i = 0; i < 48; ++i)
                    n += stage.labelPoint (i, point) ? 1 : 0;
                return n;
            };
            // das Zeichnen läuft mit niedriger Priorität: auf einem ausgelasteten Rechner dauert das erste Bild
            const auto t0 = Time::getMillisecondCounter();
            waitFor ([&] { return labels() == 48; }, 18 * settleMs);
            const int found = labels();
            check (found == 48, "volle Bühne: alle 48 Gruppen in derselben Sektion haben einen Platz (" + String (found) + ", nach " + String ((int) (Time::getMillisecondCounter() - t0)) + " ms)");
            all[1]->editorBeingDeleted (editor.get());
        }

        // Audio in eigenen Threads, während Player kommen und gehen
        {
            auto a = makePlayer(), b = makePlayer();
            for (auto* q : { a.get(), b.get() })
                q->loadSample (0, violin);
            set (*a, "mode", 1.0f);
            std::atomic<bool> stop { false }, finite { true };
            const auto run = [&] (ens::Processor& p)
            {
                AudioBuffer<float> buffer (2, 512);
                while (! stop)
                {
                    MidiBuffer midi;
                    midi.addEvent (MidiMessage::noteOn (1, 69, (uint8) 90), 0);
                    midi.addEvent (MidiMessage::noteOff (1, 69), 400);
                    p.processBlock (buffer, midi);
                    if (! pbtest::allFinite (buffer)) finite = false;
                    Thread::sleep (1);
                }
            };
            std::thread one ([&] { run (*a); }), two ([&] { run (*b); });
            for (int i = 0; i < 25; ++i)
            {
                a->startEnsemble();
                b->joinEnsemble (a->getLink().ensemble());
                pumpMessages (20);
                b->setHallValue (fieldHall, (float) (i % numHalls));
                pumpMessages (20);
                if (i % 2 == 0) a->leaveEnsemble(); else b->leaveEnsemble();
                pumpMessages (20);
            }
            stop = true;
            one.join();
            two.join();
            check (finite, "beitreten und verlassen im laufenden Betrieb: keine Störung");
        }
    }

    /** Viele zufällige Aktionen mit stockendem Message-Thread: danach muss sich immer derselbe richtige Zustand einstellen. */
    void testSettling (const File& folder, int rounds)
    {
        title ("Zufallsprobe: der richtige Zustand stellt sich immer ein");
        const auto violin = writeWav (folder, "Violin Settle A4.wav", 440.0);
        Random rng (4711);
        std::vector<Player> all;
        for (int i = 0; i < 4; ++i)
        {
            all.push_back (makePlayer());
            for (int s = 0; s < 3; ++s)
                all.back()->loadSample (s, violin);
        }
        const auto stall = [&] { pumpMessages (rng.nextInt (8)); if (rng.nextInt (3) == 0) Thread::sleep (rng.nextInt (200)); };
        const uint64 id = EnsembleLink::newEnsembleId();
        int failed = 0, slowest = 0;
        for (int round = 0; round < rounds; ++round)
        {
            for (auto& p : all)
                if (rng.nextInt (3) == 0) { if (p->isInEnsemble()) p->leaveEnsemble(); else p->joinEnsemble (id); stall(); }
            std::vector<ens::Processor*> in;
            for (auto& p : all)
                if (p->isInEnsemble()) in.push_back (p.get());
            // erst wenn alle sich sehen, kann jemand etwas anfassen
            const auto linked = [&]
            {
                int leaders = 0;
                for (auto* p : in) { leaders += p->leadsEnsemble() ? 1 : 0; if (p->ensemblePlayers().size() != in.size()) return false; }
                return leaders == (in.empty() ? 0 : 1);
            };
            const auto t0 = Time::getMillisecondCounter();
            bool ok = waitFor (linked, settleMs);
            int hall = -1;
            struct Wish { ens::Processor* to; int slot, section; float x; };
            std::vector<Wish> wishes;
            if (ok && in.size() > 1)
            {
                hall = rng.nextInt (numHalls);
                in[(size_t) rng.nextInt ((int) in.size())]->setHallValue (fieldHall, (float) hall);
                for (int k = 0; k < 3; ++k)
                {
                    const int from = rng.nextInt ((int) in.size()), to = (from + 1 + rng.nextInt ((int) in.size() - 1)) % (int) in.size();
                    const Wish w { in[(size_t) to], k, 1 + rng.nextInt (numSections - 1), 0.01f * (float) (rng.nextInt (100) - 50) };
                    in[(size_t) from]->requestMove (w.to->getLink().id(), { w.slot, true, w.section, w.x, 0.0f, (uint32_t) (round * 8 + k + 1), true });
                    wishes.push_back (w);
                    if (rng.nextBool()) stall();
                }
                ok = waitFor ([&]
                {
                    for (auto* p : in) if (roundToInt (p->hallValue (fieldHall)) != hall) return false;
                    for (auto& w : wishes)
                        if (roundToInt (get (*w.to, ens::Processor::slotId (w.slot, "section"))) != w.section || std::abs (get (*w.to, ens::Processor::slotId (w.slot, "dx")) - w.x) > 0.005f) return false;
                    return true;
                }, settleMs);
            }
            slowest = jmax (slowest, (int) (Time::getMillisecondCounter() - t0));
            failed += ok ? 0 : 1;
        }
        check (failed == 0, String (rounds) + " Runden Beitreten, Verlassen, Saal und Verschieben bei stockendem Ablauf: " + String (failed) + " ohne richtigen Zustand, langsamste " + String (slowest) + " ms");
    }

   #ifdef _WIN32
    double cpuSeconds()
    {
        FILETIME a, b, kernel, user;
        GetProcessTimes (GetCurrentProcess(), &a, &b, &kernel, &user);
        const auto s = [] (FILETIME t) { return (double) (((uint64) t.dwHighDateTime << 32) | t.dwLowDateTime) * 1.0e-7; };
        return s (kernel) + s (user);
    }

    /** Rechenlast mit und ohne offenes Fenster, 12 Slots spielen im Orchester. */
    void testCpu (const File& folder)
    {
        title ("Rechenlast mit Fenster");
        auto p = makePlayer();
        for (int i = 0; i < numSlots; ++i)
        {
            p->loadSample (i, writeWav (folder, "Cpu" + String (i) + " A4.wav", 440.0));
            set (*p, ens::Processor::slotId (i, "loop"), 1.0f);
            set (*p, ens::Processor::slotId (i, "section"), (float) i);
        }
        set (*p, "mode", 1.0f);
        const auto measure = [&] (bool playing)
        {
            AudioBuffer<float> b (2, 512);
            MidiBuffer midi;
            midi.addEvent (playing ? MidiMessage::noteOn (1, 69, (uint8) 100) : MidiMessage::allNotesOff (1), 0);
            std::atomic<bool> stop { false };
            std::thread audio ([&]
            {
                const auto start = Time::getMillisecondCounterHiRes();
                for (int i = 0; ! stop; ++i)
                {
                    p->processBlock (b, midi);
                    midi.clear();
                    while (! stop && Time::getMillisecondCounterHiRes() - start < (double) i * 512.0 / 48.0)
                        Thread::sleep (2);
                }
            });
            pumpMessages (1000);
            const auto c = cpuSeconds();
            const auto t = Time::getMillisecondCounterHiRes();
            pumpMessages (5000);
            const double load = (cpuSeconds() - c) / (Time::getMillisecondCounterHiRes() - t) * 100000.0;
            stop = true;
            audio.join();
            return load;
        };
        const double closed = measure (true);
        std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
        editor->setSize (1200, 750);
        editor->addToDesktop (ComponentPeer::windowIsTemporary);
        editor->setTopLeftPosition (40, 40);
        editor->setVisible (true);
        const double open = measure (true);
        MidiBuffer off;
        off.addEvent (MidiMessage::noteOff (1, 69), 0);
        AudioBuffer<float> b (2, 512);
        p->processBlock (b, off);
        for (int i = 0; i < 600; ++i) { off.clear(); p->processBlock (b, off); }
        const double quiet = measure (false);
        std::printf ("  [INFO] Prozent eines Kerns: ohne Fenster %.1f, Fenster offen und alle spielen %.1f, Fenster offen und still %.1f\n", closed, open, quiet);
        p->editorBeingDeleted (editor.get());
    }
   #endif

    /** Verbindung ohne Plugin, mehrere Threads mit Vollgas: kein lebender Player darf für weg gehalten werden, kein Saal halb gelesen. */
    void testLinkThreads()
    {
        title ("Verbindung unter Volllast");
        const auto name = ens::Processor::linkNameForTests() + "Threads";
        EnsembleLink a (name.toRawUTF8()), b (name.toRawUTF8());
        const auto id = EnsembleLink::newEnsembleId();
        EnsembleLink::Hall h;
        a.join (id, true, h);
        b.join (id, false, h);
        a.publish ({});
        b.publish ({});
        std::atomic<bool> stop { false };
        std::thread audio ([&]          // Audio-Thread des führenden: Lebenszeichen und automatisierter Saal
        {
            for (int i = 1; ! stop; ++i)
            {
                a.setAudioState (true, 77);
                EnsembleLink::Hall now;
                for (auto& v : now.v) v = (float) (i % 1000);
                a.setHall (now);
                if (i % 64 == 0) std::this_thread::yield();
            }
        });
        for (int latency = 0; latency != 77;)       // erst messen, wenn der andere Thread läuft
        {
            bool solo = false;
            b.readOthers (solo, latency);
        }
        int gone = 0, stolen = 0, silent = 0, torn = 0, unread = 0, rounds = 0;
        const auto end = Time::getMillisecondCounter() + 8000u;
        while (Time::getMillisecondCounter() < end)
        {
            ++rounds;
            b.setAudioState (false, 0);     // auch der Prüfende lebt: sonst gilt er sich nach 4 s selbst als weg
            gone += b.players().size() != 2 ? 1 : 0;
            bool solo = false;
            int latency = 0;
            b.readOthers (solo, latency);
            silent += solo && latency == 77 ? 0 : 1;
            EnsembleLink::Hall got;
            if (! b.readHall (got))
                ++unread;
            else
                for (auto v : got.v) if (v != got.v[0]) { ++torn; break; }
            EnsembleLink::Hall taken;
            if (b.takeOverIfNeeded (taken) || b.leads()) { ++stolen; b.leave(); a.join (id, true, h); b.join (id, false, h); }
        }
        stop = true;
        audio.join();
        std::printf ("  [INFO] %d Durchgaenge: fuer weg gehalten %d, Solo/Latenz verpasst %d, Fuehrung faelschlich uebernommen %d, Saal nicht lesbar %d\n", rounds, gone, silent, stolen, unread);
        check (gone == 0 && silent == 0 && stolen == 0, "ein lebender Player gilt nie als weg");
        check (torn == 0, "der Saal wird nie halb gelesen");
    }

    /** Ein zweiter Prozess: tritt dem Ensemble bei und spielt, bis er beendet wird (steht für ein ausgelagertes Plugin). */
    int runMember (const String& id, const File& sample)
    {
        auto p = makePlayer();
        p->loadSample (0, sample);
        p->setPlayerName ("Zweiter Prozess");
        p->joinEnsemble ((uint64) id.getLargeIntValue());
        const auto end = Time::getMillisecondCounter() + 60000u;
        AudioBuffer<float> b (2, 512);
        MidiBuffer midi;
        while (Time::getMillisecondCounter() < end)
        {
            p->processBlock (b, midi);
            pumpMessages (10);
        }
        return 0;
    }

    void testTwoProcesses (const File& folder)
    {
        title ("Zwei Prozesse");
       #ifndef _WIN32
        // Mac und Linux: Verbindung nur im selben Prozess (EnsembleLink.h)
        ignoreUnused (folder);
        check (! makePlayer()->getLink().isShared(), "Verbindung nur im selben Prozess, die Oberfläche sagt es");
       #else
        const auto violin = writeWav (folder, "Violin Two A4.wav", 440.0);
        auto a = makePlayer();
        set (*a, "mode", 1.0f);
        a->loadSample (0, violin);
        a->startEnsemble();
        // FH_MEMBER_EXE: Testprogramm einer anderen Version als zweiter Prozess
        const auto exe = SystemStats::getEnvironmentVariable ("FH_MEMBER_EXE", File::getSpecialLocation (File::currentExecutableFile).getFullPathName());
        const auto start = [&] (ChildProcess& c) { return c.start (StringArray { exe, "--member", String (a->getLink().ensemble()), violin.getFullPathName(), ens::Processor::linkNameForTests() }); };
        const auto step = [&] (int ms)
        {
            AudioBuffer<float> b (2, 512);
            MidiBuffer midi;
            for (int t = 0; t < ms; t += 20) { a->processBlock (b, midi); pumpMessages (20); }
        };

        ChildProcess child;
        bool seen = a->getLink().isShared() && start (child);
        for (int i = 0; i < 100 && a->ensemblePlayers().size() < 2; ++i) step (100);
        seen = seen && a->ensemblePlayers().size() == 2;
        if (! check2 (seen, "Player in einem anderen Prozess ist verbunden"))
        {
            child.kill();
            return;
        }
        String name;
        uint32 other = 0;
        for (auto& q : a->ensemblePlayers())
            if (! q.self) { name = String::fromUTF8 (q.name); other = q.id; }
        a->getLink().requestMove (other, { 0, true, secHorns, 0.3f, 0.1f, 5, true });
        step (400);
        bool moved = false;
        for (auto& q : a->ensemblePlayers())
            if (! q.self) moved = q.slots[0].used && q.slots[0].section == secHorns && std::abs (q.slots[0].x - 0.3f) < 0.01f;
        check (name == "Zweiter Prozess" && moved, "Name und Platz kommen an, Verschieben wirkt im anderen Prozess");

        // Absturz: hart beendet, ohne Abmelden
        child.kill();
        const auto t0 = Time::getMillisecondCounter();
        while (a->ensemblePlayers().size() > 1 && Time::getMillisecondCounter() - t0 < 10000) step (100);
        check (a->ensemblePlayers().size() == 1 && a->leadsEnsemble(), "abgestürzter Player verschwindet nach " + fmt ((float) (Time::getMillisecondCounter() - t0) / 1000.0f, 1) + " s");

        // Absturz des führenden: zweiter Prozess führt, dieser hier übernimmt
        ChildProcess again;
        start (again);
        for (int i = 0; i < 100 && a->ensemblePlayers().size() < 2; ++i) step (100);
        const auto id = a->getLink().ensemble();
        a->leaveEnsemble();
        step (500);
        a->joinEnsemble (id);
        step (300);
        const bool following = a->ensemblePlayers().size() == 2 && ! a->leadsEnsemble() && a->hallValue (fieldMode) > 0.5f;
        again.kill();
        const auto t1 = Time::getMillisecondCounter();
        while (! a->leadsEnsemble() && Time::getMillisecondCounter() - t1 < 10000) step (100);
        check (following && a->leadsEnsemble() && a->hallValue (fieldMode) > 0.5f, "führender Prozess stürzt ab: der andere übernimmt nach " + fmt ((float) (Time::getMillisecondCounter() - t1) / 1000.0f, 1) + " s, der Saal bleibt");
       #endif
    }

    /** FH Sampler ist ohne Datei still: ihm eine geben, so wie sie in seinem Projektzustand steht. */
    void feedSampler (AudioPluginInstance& plugin, const File& folder)
    {
        const auto file = writeWav (folder, "sampler.wav", 330.0);
        XmlElement state ("FHSampler");
        state.setAttribute ("version", 1);
        state.setAttribute ("file", file.getFullPathName());
        state.setAttribute ("bpm", 120.0);
        state.setAttribute ("offset", 0.0);
        state.setAttribute ("key", 0);
        state.setAttribute ("mode", 0);
        state.setAttribute ("selected", 0);
        for (int i = 0; i < 32; ++i)
        {
            auto* pad = state.createNewChildElement ("Pad");
            pad->setAttribute ("i", i);
            pad->setAttribute ("start", 0);
            pad->setAttribute ("end", 40000);
            pad->setAttribute ("level", 0.0);
            pad->setAttribute ("attack", 1.0);
            pad->setAttribute ("release", 40.0);
        }
        MemoryBlock inner, outer;
        AudioProcessor::copyXmlToBinary (state, inner);
        XmlElement hull ("VST3PluginState");
        hull.createNewChildElement ("IComponent")->addTextElement (inner.toBase64Encoding());
        AudioProcessor::copyXmlToBinary (hull, outer);
        plugin.setStateInformation (outer.getData(), (int) outer.getSize());
        // der Sampler liest und rechnet im Hintergrund: warten, bis er klingt
        AudioBuffer<float> b (2, 512);
        const auto end = Time::getMillisecondCounter() + 40000u;
        for (float peak = 0.0f; peak < 0.01f && Time::getMillisecondCounter() < end;)
        {
            pumpMessages (200);
            MidiBuffer midi;
            midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 0);
            midi.addEvent (MidiMessage::noteOff (1, 36), 511);
            plugin.processBlock (b, midi);
            peak = b.getMagnitude (0, 512);
        }
    }

    /** Ein "!" vor dem Pfad: diese Datei muss abgelehnt werden (kein Instrument). */
    void testRealPlugins (const StringArray& paths, const File& folder)
    {
        title ("Echte VST3-Instrumente");
        ens::Processor p;
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);

        int slot = 0;
        for (auto& path : paths)
        {
            const bool refuse = path.startsWithChar ('!');
            const File f (path.trimCharactersAtStart ("!"));
            const auto name = f.getFileNameWithoutExtension();
            const auto start = Time::getMillisecondCounter();
            p.loadPluginFile (slot, f);
            const bool answered = waitFor ([&] { return ! p.slotInfo (slot).loading; }, 60000);
            if (refuse)
            {
                check (answered && p.slotInfo (slot).errorKey == "error.notInstrument", name + ": abgelehnt, weil kein Instrument");
                continue;
            }
            if (! check2 (answered && p.pluginIn (slot) != nullptr, name + ": geladen (" + String (Time::getMillisecondCounter() - start) + " ms)" + (p.slotInfo (slot).errorKey.isNotEmpty() ? " - " + pb::tr (p.slotInfo (slot).errorKey) : String())))
                continue;
            if (name.startsWith ("FH Sampler"))
                feedSampler (*p.pluginIn (slot), folder);

            for (int i = 0; i < numSlots; ++i)
                set (p, ens::Processor::slotId (i, "solo"), i == slot ? 1.0f : 0.0f);
            for (bool orchestra : { false, true })
            {
                set (p, "mode", orchestra ? 1.0f : 0.0f);
                float best = -150.0f;
                bool finite = true;
                for (int note : { 36, 48, 60, 72 })
                {
                    const auto out = playProcessor (p, 1.0, 0.7, note);
                    best = jmax (best, pbtest::peakDb (out));
                    finite = finite && pbtest::allFinite (out);
                }
                check (finite && best > -50.0f, name + (orchestra ? ", Orchester" : ", Panorama") + ": Ton kommt heraus (" + fmt (best, 1) + " dB)");
            }

            p.showPluginEditor (slot);
            pumpMessages (400);
            p.closePluginEditors();
            check (true, name + ": Fenster geöffnet und geschlossen");
            ++slot;
        }
        if (slot == 0)
            return;

        for (int i = 0; i < numSlots; ++i)
            set (p, ens::Processor::slotId (i, "solo"), 0.0f);
        MemoryBlock first;
        p.pluginIn (0)->getStateInformation (first);
        MemoryBlock state;
        p.getStateInformation (state);
        {
            ens::Processor q;
            q.setPlayConfigDetails (0, 2, 44100.0, 256);
            q.prepareToPlay (44100.0, 256);
            q.setStateInformation (state.getData(), (int) state.getSize());
            bool all = true;
            for (int i = 0; i < slot; ++i)
                all = all && q.pluginIn (i) != nullptr;
            check (all, "Projekt neu geladen: alle " + String (slot) + " Plugins sind wieder da (" + File::descriptionOfSizeInBytes ((int64) state.getSize()) + ")");
            MemoryBlock second;
            pumpMessages (3000);        // manche laden ihre Dateien im Hintergrund
            if (all)
                q.pluginIn (0)->getStateInformation (second);
            check (second.getSize() > 0 && std::abs ((int) second.getSize() - (int) first.getSize()) < 200, "Plugin-Zustand kam an (" + String (first.getSize()) + " / " + String (second.getSize()) + " Bytes)");
            check (pbtest::peakDb (playProcessor (q, 1.0, 0.7, 48, 256)) > -50.0f || pbtest::peakDb (playProcessor (q, 1.0, 0.7, 36, 256)) > -50.0f, "Projekt neu geladen: es klingt");
        }
        for (int i = 0; i < slot; ++i)
            p.clearSlot (i);
        playProcessor (p, 0.1, 0.05);
        pumpMessages (200);
        check (p.pluginIn (0) == nullptr, "Plugins im laufenden Betrieb entfernt");
    }
}

int main (int argc, char** argv)
{
    setvbuf (stdout, nullptr, _IONBF, 0);       // bei einem Hänger soll zu sehen sein, wo
    ScopedJuceInitialiser_GUI gui;
    pbtest::Report r ("FH Ensemble Player");
    report = &r;

    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("FhEnsemblePlayerTest-" + String (Time::getMillisecondCounter()));
    folder.createDirectory();
    // eigene Plugin-Liste: die Liste des Nutzers bleibt unberührt
    setVariable ("FH_PLUGIN_LIST", folder.getChildFile ("plugins.xml").getFullPathName());

    setVariable ("FH_PLUGIN_SCAN", builtScanner().getFullPathName());

    StringArray plugins;
    for (int i = 1; i < argc; ++i)
        plugins.add (String::fromUTF8 (argv[i]));

    if (plugins[0] == "--member")
    {
        ens::Processor::linkNameForTests() = plugins[3];
        return runMember (plugins[1], File (plugins[2]));
    }
    // eigener gemeinsamer Speicher: ein laufender Player des Nutzers bleibt unberührt
    ens::Processor::linkNameForTests() = "FhEnsemblePlayerTest" + String (Time::getMillisecondCounter());

    if (plugins.contains ("--load"))
        testLoad();
    else if (plugins.contains ("--ensemble"))
    {
        testEnsemble (folder);
        testTwoProcesses (folder);
    }
   #ifdef _WIN32
    else if (plugins.contains ("--cpu"))
        testCpu (folder);
   #endif
    else if (plugins.contains ("--link"))
        testLinkThreads();
    else if (plugins.contains ("--settling"))
        testSettling (folder, 150);
    else if (plugins.contains ("--editor"))
        testEditor (folder);
    else if (plugins.isEmpty())
    {
        testMidi();
        testSample();
        testPan();
        testStage();
        testLatency();
        testDereverb();
        testRobustness();
        testLoad();
        testProcessor (folder);
        testLinkThreads();
        testEnsemble (folder);
        testSettling (folder, 20);
        testTwoProcesses (folder);
        testEditor (folder);
    }
    else
        testRealPlugins (plugins, folder);

    folder.deleteRecursively();
    return r.finish();
}
