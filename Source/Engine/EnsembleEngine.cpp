#include "EnsembleEngine.h"

using namespace juce;

namespace ens
{
    namespace
    {
        /** Marke für "nichts Neues" (nullptr heißt: Slot leeren). */
        SlotContent* const nothingNew = reinterpret_cast<SlotContent*> ((pointer_sized_int) 1);

        /** Verzögerung zum Ausgleich der Latenzen; wechselt den Wert mit einer kurzen Überblendung. */
        class Compensation
        {
        public:
            void prepare (double sampleRate)
            {
                data.setSize (2, size);
                fadeStep = (float) (1.0 / (0.01 * sampleRate));
                reset();
            }

            void reset()
            {
                data.clear();
                write = 0;
                fade = 1.0f;
                used = false;
            }

            void process (float* l, float* r, int num, int wanted)
            {
                wanted = jlimit (0, size - 1, wanted);
                if (! used)
                {
                    now = previous = wanted;
                    used = true;
                }
                if (wanted != now && fade >= 1.0f)
                {
                    previous = now;
                    now = wanted;
                    fade = 0.0f;
                }

                float* d[2] { data.getWritePointer (0), data.getWritePointer (1) };
                float* x[2] { l, r };
                for (int i = 0; i < num; ++i)
                {
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        d[ch][write] = x[ch][i];
                        float y = d[ch][(write - now) & (size - 1)];
                        if (fade < 1.0f)
                            y = fade * y + (1.0f - fade) * d[ch][(write - previous) & (size - 1)];
                        x[ch][i] = y;
                    }
                    write = (write + 1) & (size - 1);
                    if (fade < 1.0f)
                        fade = jmin (1.0f, fade + fadeStep);
                }
            }

        private:
            static constexpr int size = EnsembleEngine::maxLatency;
            AudioBuffer<float> data;
            int write = 0, now = 0, previous = 0;
            float fade = 1.0f, fadeStep = 0.01f;
            bool used = false;
        };

        /** Höhen über ca. 4 kHz absenken: x + (g - 1) * Hochpass. */
        struct Treble
        {
            float lp[2] {}, gain = 1.0f;
            void process (float* l, float* r, int num, float target, double rate)
            {
                const auto k = (float) (1.0 - std::exp (-MathConstants<double>::twoPi * jmin (4000.0, 0.3 * rate) / rate));
                const float inc = (target - gain) / (float) jmax (1, num);
                for (int i = 0; i < num; ++i)
                {
                    gain += inc;
                    lp[0] += k * (l[i] - lp[0]);
                    lp[1] += k * (r[i] - lp[1]);
                    l[i] = lp[0] + gain * (l[i] - lp[0]);
                    r[i] = lp[1] + gain * (r[i] - lp[1]);
                }
            }
        };
    }

    //==============================================================================
    SlotContent::~SlotContent()
    {
        if (plugin != nullptr)
            plugin->releaseResources();
    }

    void SlotContent::prepare (double newSampleRate, int maxBlockSize, bool nonRealtime)
    {
        sampleRate = newSampleRate;
        blockSize = maxBlockSize;
        player.prepare (newSampleRate);

        if (plugin != nullptr)
        {
            plugin->releaseResources();
            plugin->setNonRealtime (nonRealtime);
            plugin->setRateAndBufferSizeDetails (newSampleRate, maxBlockSize);
            plugin->prepareToPlay (newSampleRate, maxBlockSize);
            work.setSize (jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), maxBlockSize);
            work.clear();
        }
    }

    int SlotContent::latencySamples() const noexcept
    {
        return plugin != nullptr ? jmax (0, plugin->getLatencySamples()) : 0;
    }

    //==============================================================================
    struct EnsembleEngine::Slot
    {
        std::atomic<SlotContent*> incoming { nothingNew };
        SlotContent* active = nullptr;                  // gehört dem Audio-Thread

        SlotMidi midi;
        fh::DereverbInsert dereverb;
        Compensation compensation;
        Treble treble;
        Reverb3DDsp room;

        MidiBuffer events;
        AudioBuffer<float> audio, stage;                // Slot trocken; Weg zur Bühne
        float gain = 0.0f, panL[2] { 1.0f, 0.0f }, panR[2] { 0.0f, 1.0f };
        bool wasOn = true, fresh = true;
        int64 stageTail = 0;                            // so lange klingt die Bühne noch nach
    };

    EnsembleEngine::EnsembleEngine()
    {
        for (int i = 0; i < numSlots; ++i)
            slots.push_back (std::make_unique<Slot>());
    }

    EnsembleEngine::~EnsembleEngine()
    {
        for (auto& s : slots)
        {
            auto* pending = s->incoming.exchange (nothingNew);
            if (pending != nothingNew)
                dispose (pending);
            dispose (s->active);
            s->active = nullptr;
        }
        collectGarbage();
    }

    void EnsembleEngine::dispose (SlotContent* c)
    {
        if (c == nullptr)
            return;
        if (c->plugin != nullptr && onPluginAboutToBeDeleted)
            onPluginAboutToBeDeleted (*c->plugin);
        delete c;
    }

    void EnsembleEngine::prepare (double sampleRate, int maxBlockSize, bool nonRealtime, const EngineSettings& settings)
    {
        rate = sampleRate;
        blockSize = jmax (16, maxBlockSize);
        offline = nonRealtime;
        seed = wantedSeed.load();
        clock = 0;
        hallValid = false;
        mix.setSize (2, blockSize);
        chunkMidi.ensureSize (1 << 16);

        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = *slots[(size_t) i];
            s.midi.prepare ((uint32) (i + 1) * 7919u + seed);
            s.compensation.prepare (rate);
            s.room.prepare (rate, blockSize, 2);
            s.treble = {};
            s.events.ensureSize (1 << 17);
            s.audio.setSize (2, blockSize);
            s.stage.setSize (2, blockSize);
            s.stageTail = 0;
            s.fresh = true;
            s.dereverb.prepare (rate, 2, settings.slots[(size_t) i].dereverb > 0.0f);
            if (auto* c = owned[(size_t) i])
                c->prepare (rate, blockSize, offline);
        }
        announceLatency (settings);
    }

    void EnsembleEngine::announceLatency (const EngineSettings& settings, int othersLatency)
    {
        int longest = 0;
        for (size_t i = 0; i < (size_t) numSlots; ++i)
            if (auto* c = owned[i])
                longest = jmax (longest, c->latencySamples() + (settings.slots[i].dereverb > 0.0f ? fh::Dereverb::latencySamplesFor (rate) : 0));
        ownLatency.store (jmin (maxLatency - 1, longest));
        latency.store (jmin (maxLatency - 1, jmax (longest, othersLatency)));
    }

    int EnsembleEngine::latencyOf (const Slot& s)
    {
        return s.active == nullptr ? 0 : jmin (maxLatency - 1, s.active->latencySamples() + s.dereverb.latencySamples());
    }

    void EnsembleEngine::reset()
    {
        for (auto& s : slots)
        {
            s->midi.reset();
            s->compensation.reset();
            s->room.reset();
            s->treble = {};
            s->stageTail = 0;
            s->fresh = true;
            s->dereverb.reset();
            if (s->active != nullptr)
            {
                s->active->player.reset();
                if (s->active->plugin != nullptr)
                    s->active->plugin->reset();
            }
        }
    }

    void EnsembleEngine::setContent (int index, std::unique_ptr<SlotContent> c)
    {
        auto& s = *slots[(size_t) index];
        if (c != nullptr && (c->sampleRate != rate || c->blockSize != blockSize))
            c->prepare (rate, blockSize, offline);
        owned[(size_t) index] = c.get();
        auto* skipped = s.incoming.exchange (c.release());
        if (skipped != nothingNew)
            dispose (skipped);          // hat der Audio-Thread nie gesehen
    }

    void EnsembleEngine::takeNewContent (Slot& s)
    {
        if (s.incoming.load (std::memory_order_relaxed) == nothingNew || garbageFifo.getFreeSpace() < 2)
            return;
        auto* next = s.incoming.exchange (nothingNew);
        if (next == nothingNew)
            return;
        if (s.active != nullptr)
        {
            const auto scope = garbageFifo.write (1);
            garbage[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = s.active;
        }
        s.active = next;
        s.midi.reset();         // der neue Inhalt kennt keine der alten Noten
        s.dereverb.reset();     // und hat einen anderen Hall
    }

    void EnsembleEngine::collectGarbage()
    {
        const auto scope = garbageFifo.read (garbageFifo.getNumReady());
        scope.forEach ([this] (int i)
        {
            dispose (garbage[(size_t) i]);
            garbage[(size_t) i] = nullptr;
        });
    }

    void EnsembleEngine::stopAllNotes()
    {
        for (auto& s : slots)
            s->midi.requestStop();
    }

    //==============================================================================
    void EnsembleEngine::process (AudioBuffer<float>& output, const MidiBuffer& midi, const EngineSettings& settings, AudioPlayHead* playHead, bool hostStopped,
                                  const OtherPlayers& otherPlayers)
    {
        mayStop = hostStopped;
        others = otherPlayers;
        if (const uint32 wanted = wantedSeed.load(); wanted != seed)
        {
            seed = wanted;
            for (int i = 0; i < numSlots; ++i)
                slots[(size_t) i]->midi.setSeed ((uint32) (i + 1) * 7919u + seed);
        }
        const int total = output.getNumSamples();
        output.clear();

        // hält der Host sich nicht an die angekündigte Blockgröße, wird in Teilen gerechnet
        for (int start = 0; start < total;)
        {
            const int num = jmin (blockSize, total - start);
            const MidiBuffer* events = &midi;
            if (total > blockSize)
            {
                chunkMidi.clear();
                chunkMidi.addEvents (midi, start, num, -start);
                events = &chunkMidi;
            }

            mix.clear (0, num);
            processChunk (mix.getWritePointer (0), mix.getWritePointer (1), num, *events, settings, playHead);

            if (output.getNumChannels() >= 2)
            {
                output.copyFrom (0, start, mix, 0, 0, num);
                output.copyFrom (1, start, mix, 1, 0, num);
            }
            else if (output.getNumChannels() == 1)
            {
                output.copyFrom (0, start, mix.getReadPointer (0), num, 0.5f);
                output.addFrom (0, start, mix.getReadPointer (1), num, 0.5f);
            }
            start += num;
        }
    }

    void EnsembleEngine::processChunk (float* left, float* right, int num, const MidiBuffer& midi, const EngineSettings& s, AudioPlayHead* playHead)
    {
        int longest = 0;
        for (auto& slot : slots)
        {
            takeNewContent (*slot);
            longest = jmax (longest, latencyOf (*slot));
        }
        ownLatency.store (longest);
        longest = jmin (maxLatency - 1, jmax (longest, others.latency));
        latency.store (longest);

        if (s.orchestra && (! hallValid || s.hall != hallKey))
        {
            hall = Hall::make (s.hall);
            hallKey = s.hall;
            hallValid = true;
        }

        // Wechsel Panorama <-> Bühne: weich, 30 ms
        const float mixStart = orchestraMix, wanted = s.orchestra ? 1.0f : 0.0f;
        const auto step = (float) (num / (0.03 * rate));
        orchestraMix = clock == 0 ? wanted : jlimit (jmin (orchestraMix, wanted), jmax (orchestraMix, wanted),
                                                     orchestraMix + (wanted > orchestraMix ? step : -step));
        const float mixFrom = clock == 0 ? wanted : mixStart;

        bool anySolo = false;
        for (int i = 0; i < numSlots; ++i)
            anySolo = anySolo || (s.slots[(size_t) i].solo && slots[(size_t) i]->active != nullptr);
        anySoloHere.store (anySolo);
        anySolo = anySolo || others.solo;

        for (int i = 0; i < numSlots; ++i)
        {
            auto& slot = *slots[(size_t) i];
            const auto& set = s.slots[(size_t) i];
            const int own = latencyOf (slot);       // vor dem Rechnen: derselbe Stand wie in longest
            renderSlot (i, num, midi, s, playHead);

            float* l = slot.audio.getWritePointer (0);
            float* r = slot.audio.getWritePointer (1);
            if (slot.active != nullptr)
                slot.compensation.process (l, r, num, longest - own);

            // Lautstärke, Ein/Aus, Solo
            const float target = set.on && (! anySolo || set.solo) && slot.active != nullptr ? set.gain : 0.0f;
            const float smooth = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));
            if (slot.fresh)
                slot.gain = target;
            float peak = 0.0f;
            for (int n = 0; n < num; ++n)
            {
                slot.gain += smooth * (target - slot.gain);
                l[n] *= slot.gain;
                r[n] *= slot.gain;
                peak = jmax (peak, std::abs (l[n]), std::abs (r[n]));
            }
            if (peak > peaks[(size_t) i].load())
                peaks[(size_t) i].store (peak);

            // Panorama: ganz links/rechts bleiben beide Kanäle hörbar, in der Mitte unverändert
            const float a = (set.pan <= 0.0f ? set.pan + 1.0f : set.pan) * MathConstants<float>::halfPi;
            const float wantL[2] { set.pan <= 0.0f ? 1.0f : std::cos (a), set.pan <= 0.0f ? std::cos (a) : 0.0f };
            const float wantR[2] { set.pan <= 0.0f ? 0.0f : std::sin (a), set.pan <= 0.0f ? std::sin (a) : 1.0f };
            const bool stageOn = mixFrom > 0.0f || orchestraMix > 0.0f;

            if (stageOn)
            {
                auto* sl = slot.stage.getWritePointer (0);
                auto* sr = slot.stage.getWritePointer (1);
                for (int n = 0; n < num; ++n)
                {
                    const float m = mixFrom + (orchestraMix - mixFrom) * (float) (n + 1) / (float) num;
                    sl[n] = m * l[n];
                    sr[n] = m * r[n];
                }
            }
            else
                slot.stage.clear (0, num);

            if (mixFrom < 1.0f || orchestraMix < 1.0f)
            {
                if (slot.fresh)
                {
                    slot.panL[0] = wantL[0];  slot.panL[1] = wantL[1];
                    slot.panR[0] = wantR[0];  slot.panR[1] = wantR[1];
                }
                const float inv = 1.0f / (float) num;
                const float il0 = (wantL[0] - slot.panL[0]) * inv, il1 = (wantL[1] - slot.panL[1]) * inv;
                const float ir0 = (wantR[0] - slot.panR[0]) * inv, ir1 = (wantR[1] - slot.panR[1]) * inv;
                for (int n = 0; n < num; ++n)
                {
                    const float dry = 1.0f - (mixFrom + (orchestraMix - mixFrom) * (float) (n + 1) * inv);
                    slot.panL[0] += il0;  slot.panL[1] += il1;
                    slot.panR[0] += ir0;  slot.panR[1] += ir1;
                    left[n]  += dry * (slot.panL[0] * l[n] + slot.panL[1] * r[n]);
                    right[n] += dry * (slot.panR[0] * l[n] + slot.panR[1] * r[n]);
                }
            }
            slot.panL[0] = wantL[0];  slot.panL[1] = wantL[1];
            slot.panR[0] = wantR[0];  slot.panR[1] = wantR[1];

            // Bühne: jeder Slot hat seine eigene Quelle im Saal; nach dem Umschalten klingt der Hall aus
            if (stageOn && slot.active != nullptr)
                slot.stageTail = (int64) (30.0 * rate);
            if (slot.stageTail > 0 && hallValid)
            {
                slot.stageTail -= num;
                const auto place = placeOf (hallKey.layout, set.section, set.offsetX, set.offsetY);
                slot.treble.process (slot.stage.getWritePointer (0), slot.stage.getWritePointer (1), num,
                                     Decibels::decibelsToGain (hall.trebleLossDb (place)), rate);
                AudioBuffer<float> view (slot.stage.getArrayOfWritePointers(), 2, num);
                slot.room.process (view, hall.source (place));
                FloatVectorOperations::add (left, view.getReadPointer (0), num);
                FloatVectorOperations::add (right, view.getReadPointer (1), num);
            }
            slot.fresh = false;
        }

        if (clock == 0)
            outGain = s.outputGain;
        const float inc = (s.outputGain - outGain) / (float) num;
        for (int n = 0; n < num; ++n)
        {
            outGain += inc;
            left[n] *= outGain;
            right[n] *= outGain;
        }
        outGain = s.outputGain;
        clock += num;
    }

    void EnsembleEngine::renderSlot (int index, int num, const MidiBuffer& midi, const EngineSettings& s, AudioPlayHead* playHead)
    {
        auto& slot = *slots[(size_t) index];
        const auto& set = s.slots[(size_t) index];
        slot.audio.clear (0, num);

        if (slot.wasOn && ! set.on)
            slot.midi.requestStop();
        slot.wasOn = set.on;

        if (slot.active == nullptr)
            return;
        auto& c = *slot.active;

        SlotMidi::Settings m;
        const float share = jlimit (0.0f, 1.0f, set.humanize);
        m.maxDelaySamples = (float) (share * jlimit (0.0f, maxHumanizeMs, s.humanizeMs) * 0.001 * rate);
        m.velocityAmount = share * jlimit (0.0f, 1.0f, s.humanizeVelocity);
        m.transpose = set.transpose;
        m.low = set.low;
        m.high = set.high;
        m.acceptNotes = set.on;
        slot.midi.process (midi, clock, num, m, slot.events);

        if (c.sample != nullptr)
        {
            c.player.render (*c.sample, set.sample, slot.events, slot.audio.getWritePointer (0), slot.audio.getWritePointer (1), num);
        }
        else if (c.plugin != nullptr && num <= c.work.getNumSamples())
        {
            c.work.clear (0, num);
            AudioBuffer<float> view (c.work.getArrayOfWritePointers(), c.work.getNumChannels(), num);
            c.plugin->setPlayHead (playHead);
            c.plugin->processBlock (view, slot.events);
            const int outs = c.plugin->getMainBusNumOutputChannels();
            if (outs > 0)
            {
                slot.audio.copyFrom (0, 0, view, 0, 0, num);
                slot.audio.copyFrom (1, 0, view, outs > 1 ? 1 : 0, 0, num);
            }

            // Liefert ein Plugin Unsinn (NaN, unendlich), wird dieser Block verworfen, bevor er etwas dahinter verdirbt
            bool broken = false;
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto* x = slot.audio.getReadPointer (ch);
                for (int n = 0; n < num; ++n)
                    broken = broken || ! (std::abs (x[n]) < 1.0e6f);
            }
            if (broken)
                slot.audio.clear (0, num);
        }

        // Enthallen: hinter dem Instrument, vor Ausgleich, Lautstärke, Panorama und Hall
        slot.dereverb.process (slot.audio.getArrayOfWritePointers(), 2, num, set.dereverb, mayStop);
    }
}
