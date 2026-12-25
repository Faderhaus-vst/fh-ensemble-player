#include "SamplePlayer.h"

using namespace juce;

namespace ens
{
    namespace
    {
        constexpr int64 maxSampleFrames = 60 * 1000 * 1000;      // gut 20 min bei 48 kHz, rund 460 MB

        float hermite (const float* x, float f) noexcept
        {
            const float c = 0.5f * (x[1] - x[-1]), v = x[0] - x[1], w = c + v;
            const float a = w + v + 0.5f * (x[2] - x[0]), b = w + a;
            return ((a * f - b) * f + c) * f + x[0];
        }

        float decayStep (float ms, double rate)      // -60 dB in dieser Zeit
        {
            return (float) (1.0 - std::exp (-6.9078 / (jmax (1.0, (double) ms) * 0.001 * rate)));
        }

        void finishLoop (SampleData& d, bool hasLoop)
        {
            // ohne Angabe in der Datei: ein ruhiges Stück aus der Mitte
            if (! hasLoop || d.loopEnd - d.loopStart < 64 || d.loopStart < 0 || d.loopEnd > d.length)
            {
                d.loopStart = (int) (0.30 * d.length);
                d.loopEnd = (int) (0.85 * d.length);
            }
        }
    }

    //==============================================================================
    int SampleData::noteFromName (const String& fileName)
    {
        const auto name = fileName.containsChar ('.') ? fileName.upToLastOccurrenceOf (".", false, false) : fileName;
        const auto isWordChar = [] (juce_wchar c) { return CharacterFunctions::isLetterOrDigit (c); };
        const auto isDigit = [] (juce_wchar c) { return c >= '0' && c <= '9'; };
        int found = -1;

        for (int i = 0; i < name.length(); ++i)
        {
            if (i > 0 && isWordChar (name[i - 1]))
                continue;
            static const int semitone[] = { 9, 11, 0, 2, 4, 5, 7 };      // A B C D E F G
            const auto letter = CharacterFunctions::toUpperCase (name[i]);
            if (letter < 'A' || letter > 'G')
                continue;

            int n = semitone[letter - 'A'], k = i + 1;
            if (name[k] == '#' || (name[k] == 's' && isDigit (name[k + 1])))   { ++n; ++k; }
            else if (name[k] == 'b')                                           { --n; ++k; }

            const bool negative = name[k] == '-';
            if (negative)
                ++k;
            if (! isDigit (name[k]) || isWordChar (name[k + 1]))
                continue;
            const int octave = (negative ? -1 : 1) * (int) (name[k] - '0');
            const int note = 12 * (octave + 1) + n;
            if (isPositiveAndBelow (note, 128))
                found = note;       // die letzte Angabe gilt
        }
        return found;
    }

    std::shared_ptr<const SampleData> SampleData::load (const File& file, String& errorKey)
    {
        if (! file.existsAsFile())
        {
            errorKey = "error.sampleMissing";
            return {};
        }

        AudioFormatManager formats;
        formats.registerFormat (std::make_unique<WavAudioFormat>().release(), true);
        formats.registerFormat (std::make_unique<AiffAudioFormat>().release(), false);
        formats.registerFormat (std::make_unique<FlacAudioFormat>().release(), false);
        std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples < 2 || reader->sampleRate <= 0.0)
        {
            errorKey = "error.sampleRead";
            return {};
        }
        if (reader->lengthInSamples > maxSampleFrames)
        {
            errorKey = "error.sampleTooLong";
            return {};
        }

        auto d = std::make_shared<SampleData>();
        d->length = (int) reader->lengthInSamples;
        d->sampleRate = reader->sampleRate;
        d->audio.setSize (2, d->length + 2 * guard);
        d->audio.clear();
        if (! reader->read (&d->audio, guard, d->length, 0, true, true))
        {
            errorKey = "error.sampleRead";
            return {};
        }
        for (int ch = 0; ch < 2; ++ch)      // beschädigte Float-Dateien
        {
            auto* x = d->audio.getWritePointer (ch);
            for (int i = 0; i < d->audio.getNumSamples(); ++i)
                if (! std::isfinite (x[i]))
                    x[i] = 0.0f;
        }

        const auto& meta = reader->metadataValues;
        const int named = noteFromName (file.getFileName());
        const int stored = meta.getValue ("MidiUnityNote", "-1").getIntValue();
        d->rootNote = named >= 0 ? named : (stored > 0 && stored < 128 ? stored : 60);

        const bool hasLoop = meta.getValue ("NumSampleLoops", "0").getIntValue() > 0 && ! file.hasFileExtension ("aif;aiff");
        if (hasLoop)
        {
            d->loopStart = meta.getValue ("Loop0Start", "0").getIntValue();
            d->loopEnd = meta.getValue ("Loop0End", "0").getIntValue() + 1;
        }
        finishLoop (*d, hasLoop);
        return d;
    }

    std::shared_ptr<const SampleData> SampleData::fromBuffer (const AudioBuffer<float>& b, double sampleRate, int rootNote)
    {
        auto d = std::make_shared<SampleData>();
        d->length = b.getNumSamples();
        d->sampleRate = sampleRate;
        d->rootNote = rootNote;
        d->audio.setSize (2, d->length + 2 * guard);
        d->audio.clear();
        for (int ch = 0; ch < 2; ++ch)
            d->audio.copyFrom (ch, guard, b, jmin (ch, b.getNumChannels() - 1), 0, d->length);
        finishLoop (*d, false);
        return d;
    }

    //==============================================================================
    SamplePlayer::SamplePlayer()    { voices.resize ((size_t) maxVoices); }

    void SamplePlayer::prepare (double sampleRate)
    {
        rate = sampleRate;
        reset();
    }

    void SamplePlayer::reset()
    {
        for (auto& v : voices)
            v = {};
        for (int ch = 0; ch < 16; ++ch)
        {
            bend[ch] = bendNow[ch] = mod[ch] = 0.0f;
            pedal[ch] = false;
        }
        vibratoPhase = 0.0;
    }

    int SamplePlayer::numActiveVoices() const noexcept
    {
        int n = 0;
        for (auto& v : voices)
            n += v.stage != Stage::off ? 1 : 0;
        return n;
    }

    void SamplePlayer::noteOn (int channel, int note, float velocity)
    {
        // dieselbe Taste klingt noch (Pedal): die alte Stimme geht in den Ausklang
        for (auto& v : voices)
            if (v.stage != Stage::off && v.stage != Stage::kill && v.note == note && v.channel == channel)
            {
                v.keyDown = false;
                v.stage = Stage::release;
            }

        Voice* target = nullptr;
        Voice* oldest = nullptr;
        int busy = 0;
        for (auto& v : voices)
        {
            if (v.stage == Stage::off)
            {
                if (target == nullptr)
                    target = &v;
                continue;
            }
            ++busy;
            if (v.stage != Stage::kill && (oldest == nullptr || v.order < oldest->order))
                oldest = &v;
        }
        if (busy >= maxVoices - 8 && oldest != nullptr)
            oldest->stage = Stage::kill;        // in 3 ms ausblenden, solange noch Stimmen frei sind
        if (target == nullptr)
            target = oldest != nullptr ? oldest : &voices.front();

        *target = {};
        target->stage = Stage::attack;
        target->note = note;
        target->channel = channel;
        target->keyDown = true;
        target->velocity = velocity * velocity;     // Lautstärke wie bei üblichen Samplern
        target->order = ++counter;
    }

    void SamplePlayer::noteOff (int channel, int note)
    {
        for (auto& v : voices)
            if (v.keyDown && v.note == note && v.channel == channel)
            {
                v.keyDown = false;
                if (! pedal[channel] && v.stage != Stage::off && v.stage != Stage::kill)
                    v.stage = Stage::release;
            }
    }

    void SamplePlayer::handle (const uint8* d, int size)
    {
        if (size < 2)
            return;
        const int status = d[0] & 0xf0, ch = d[0] & 0x0f;
        const int d2 = size > 2 ? d[2] : 0;

        if (status == 0x90 && d2 > 0)                   noteOn (ch, d[1], (float) d2 / 127.0f);
        else if (status == 0x80 || status == 0x90)      noteOff (ch, d[1]);
        else if (status == 0xe0)                        bend[ch] = ((float) (d[1] | (d2 << 7)) - 8192.0f) / 8192.0f;
        else if (status == 0xb0)
        {
            if (d[1] == 1)
                mod[ch] = (float) d2 / 127.0f;
            else if (d[1] == 64)
            {
                pedal[ch] = d2 >= 64;
                if (! pedal[ch])
                    for (auto& v : voices)
                        if (v.channel == ch && ! v.keyDown && (v.stage == Stage::attack || v.stage == Stage::decay))
                            v.stage = Stage::release;
            }
            else if (d[1] == 120 || d[1] == 123)
            {
                for (auto& v : voices)
                    if (v.channel == ch && v.stage != Stage::off && v.stage != Stage::kill)
                    {
                        v.keyDown = false;
                        v.stage = d[1] == 120 ? Stage::kill : Stage::release;
                    }
                pedal[ch] = false;
            }
            else if (d[1] == 121)
            {
                bend[ch] = mod[ch] = 0.0f;
                pedal[ch] = false;
            }
        }
    }

    void SamplePlayer::render (const SampleData& data, const Settings& s, const MidiBuffer& midi, float* left, float* right, int numSamples)
    {
        int pos = 0;
        for (const auto m : midi)
        {
            const int t = jlimit (pos, numSamples, m.samplePosition);
            renderPart (data, s, left + pos, right + pos, t - pos);
            pos = t;
            handle (m.data, m.numBytes);
        }
        renderPart (data, s, left + pos, right + pos, numSamples - pos);
    }

    void SamplePlayer::renderPart (const SampleData& data, const Settings& s, float* left, float* right, int num)
    {
        constexpr int step = 32;
        const float attackInc = (float) (1.0 / (jmax (0.5, (double) s.attackMs) * 0.001 * rate));
        const float decayK = decayStep (s.decayMs, rate), releaseK = decayStep (s.releaseMs, rate), killK = decayStep (3.0f, rate);

        const float* xl = data.audio.getReadPointer (0) + SampleData::guard;
        const float* xr = data.audio.getReadPointer (1) + SampleData::guard;
        const int len = data.length;

        const bool loop = s.loop && data.loopEnd - data.loopStart >= 64;
        const int loopLen = data.loopEnd - data.loopStart;
        const int fade = loop ? jmin (jmin (data.loopStart, loopLen / 2), (int) (0.05 * data.sampleRate)) : 0;
        const double endFade = jmax (1.0, jmin (0.002 * data.sampleRate, 0.25 * len));

        for (int done = 0; done < num;)
        {
            const int n = jmin (step, num - done);
            vibratoPhase += 5.5 * n / rate;
            vibratoPhase -= std::floor (vibratoPhase);
            const auto lfo = (float) std::sin (MathConstants<double>::twoPi * vibratoPhase);
            const float bendK = (float) (1.0 - std::exp (-n / (0.004 * rate)));
            for (int ch = 0; ch < 16; ++ch)
                bendNow[ch] += bendK * (bend[ch] - bendNow[ch]);

            for (auto& v : voices)
            {
                if (v.stage == Stage::off)
                    continue;

                const float semis = (float) (v.note - s.rootNote) + bendRange * bendNow[v.channel] + 0.35f * mod[v.channel] * lfo;
                const double inc = data.sampleRate / rate * std::pow (2.0, (double) semis / 12.0);

                for (int i = 0; i < n; ++i)
                {
                    switch (v.stage)
                    {
                        case Stage::attack:
                            v.env += attackInc;
                            if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::decay; }
                            break;
                        case Stage::decay:    v.env += decayK * (s.sustain - v.env); break;
                        case Stage::release:  v.env -= releaseK * v.env; break;
                        case Stage::kill:     v.env -= killK * v.env; break;
                        case Stage::off:      break;
                    }
                    if ((v.stage == Stage::release || v.stage == Stage::kill) && v.env < 3.0e-4f)
                    {
                        v.stage = Stage::off;
                        break;
                    }

                    if (loop)
                    {
                        if (v.pos >= data.loopEnd)
                            v.pos = data.loopStart + std::fmod (v.pos - data.loopStart, (double) loopLen);
                    }
                    else if (v.pos >= len - 1)
                    {
                        v.stage = Stage::off;
                        break;
                    }

                    const int idx = (int) v.pos;
                    const auto f = (float) (v.pos - idx);
                    float l = hermite (xl + idx, f), r = hermite (xr + idx, f);

                    if (loop)
                    {
                        const double into = v.pos - (data.loopEnd - fade);
                        if (fade > 0 && into > 0.0)     // Übergang: das Stück vor dem Anfang der Schleife einblenden
                        {
                            const auto w = (float) (into / fade);
                            const int j = idx - loopLen;
                            l += w * (hermite (xl + j, f) - l);
                            r += w * (hermite (xr + j, f) - r);
                        }
                    }
                    else if (len - 1 - v.pos < endFade)
                    {
                        const auto w = (float) ((len - 1 - v.pos) / endFade);
                        l *= w;
                        r *= w;
                    }

                    const float g = v.env * v.velocity;
                    left[done + i] += g * l;
                    right[done + i] += g * r;
                    v.pos += inc;
                }
            }
            done += n;
        }
    }
}
