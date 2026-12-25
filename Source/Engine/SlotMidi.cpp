#include "SlotMidi.h"

using namespace juce;

namespace ens
{
    namespace
    {
        constexpr bool isPedal (int controller) { return controller == 64 || controller == 66 || controller == 69; }
        constexpr int64 longAgo = std::numeric_limits<int64>::min() / 4;
    }

    void SlotMidi::prepare (uint32 seed)
    {
        queue.assign ((size_t) capacity, {});
        setSeed (seed);
        reset();
    }

    void SlotMidi::setSeed (uint32 seed) noexcept
    {
        rng = seed * 2654435761u + 12345u;
        if (rng == 0)
            rng = 1;
    }

    void SlotMidi::reset()
    {
        count = 0;
        numSounding = 0;
        stopRequested = false;
        for (int ch = 0; ch < 16; ++ch)
        {
            lastOff[ch] = lastPedal[ch] = longAgo;
            pedalDown[ch] = false;
            for (int n = 0; n < 128; ++n)
            {
                notes[ch][n] = {};
                lastAt[ch][n] = longAgo;
                sounding[ch][n] = false;
            }
        }
    }

    float SlotMidi::random01() noexcept
    {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (float) (rng >> 8) / 16777216.0f;
    }

    void SlotMidi::push (int64 time, uint8 a, uint8 b, uint8 c, int size)
    {
        if (count >= capacity)
            return;     // durch die Grenzen beim Annehmen nicht erreichbar

        int i = count++;
        while (i > 0 && queue[(size_t) i - 1].time > time)
        {
            queue[(size_t) i] = queue[(size_t) i - 1];
            --i;
        }
        auto& e = queue[(size_t) i];
        e.time = time;
        e.data[0] = a;
        e.data[1] = b;
        e.data[2] = c;
        e.size = (uint8) size;
    }

    void SlotMidi::send (const uint8* d, int size, int offset, MidiBuffer& out)
    {
        const int status = d[0] & 0xf0, ch = d[0] & 0x0f;
        if (status == 0x90 || status == 0x80)
        {
            const bool on = status == 0x90 && d[2] > 0;
            auto& s = sounding[ch][d[1] & 127];
            numSounding += (on ? 1 : 0) - (s ? 1 : 0);
            s = on;
        }
        else if (status == 0xb0 && isPedal (d[1]))
        {
            if (d[1] == 64)
                pedalDown[ch] = d[2] >= 64;
        }
        out.addEvent (d, size, offset);
    }

    void SlotMidi::emitUntil (int64 end, int64 blockStart, int numSamples, MidiBuffer& out)
    {
        int n = 0;
        while (n < count && queue[(size_t) n].time < end)
        {
            const auto& e = queue[(size_t) n];
            send (e.data, e.size, (int) jlimit ((int64) 0, (int64) jmax (0, numSamples - 1), e.time - blockStart), out);
            ++n;
        }
        if (n > 0)
        {
            std::copy (queue.begin() + n, queue.begin() + count, queue.begin());
            count -= n;
        }
    }

    void SlotMidi::stopAll (int64 now, int offset, MidiBuffer& out)
    {
        count = 0;
        for (int ch = 0; ch < 16; ++ch)
        {
            if (pedalDown[ch])
            {
                const uint8 up[3] { (uint8) (0xb0 | ch), 64, 0 };
                send (up, 3, offset, out);
            }
            for (int n = 0; n < 128; ++n)
            {
                if (sounding[ch][n])
                {
                    const uint8 off[3] { (uint8) (0x80 | ch), (uint8) n, 0 };
                    send (off, 3, offset, out);
                }
                notes[ch][n].down = false;
                lastAt[ch][n] = now;
            }
            lastOff[ch] = lastPedal[ch] = now;
        }
    }

    void SlotMidi::process (const MidiBuffer& in, int64 blockStart, int numSamples, const Settings& s, MidiBuffer& out)
    {
        out.clear();

        if (stopRequested)
        {
            stopRequested = false;
            stopAll (blockStart, 0, out);
        }

        for (const auto meta : in)
        {
            if (meta.numBytes < 1 || meta.numBytes > 3)
                continue;       // SysEx geht nicht an die Slots

            const int offset = jlimit (0, jmax (0, numSamples - 1), meta.samplePosition);
            const int64 t = blockStart + offset;
            emitUntil (t, blockStart, numSamples, out);

            const auto* d = meta.data;
            const int status = d[0] & 0xf0, ch = d[0] & 0x0f;
            const int d1 = meta.numBytes > 1 ? d[1] & 127 : 0, d2 = meta.numBytes > 2 ? d[2] & 127 : 0;

            if (status == 0x90 && d2 > 0)
            {
                const int mapped = d1 + s.transpose;
                if (! s.acceptNotes || d1 < s.low || d1 > s.high || mapped < 0 || mapped > 127 || count > refuseNotesAbove)
                    continue;

                auto& note = notes[ch][d1];

                // Versatz: zwei Würfel gemittelt - meist mittig, selten ganz früh oder spät
                const float r = 0.5f * (random01() + random01());
                int64 at = jmax (t + (int64) (r * jmax (0.0f, s.maxDelaySamples)), lastAt[ch][mapped]);

                if (note.down)      // dieselbe Taste noch einmal ohne Note-Off dazwischen: die alte Note vorher beenden
                {
                    const int64 off = jmax (at, note.on + 1);
                    push (off, (uint8) (0x80 | ch), (uint8) note.mapped, 0);
                    lastAt[ch][note.mapped] = lastOff[ch] = jmax (lastOff[ch], off);
                    lastAt[ch][note.mapped] = off;
                    at = off;
                }

                int velocity = d2;
                if (s.velocityAmount > 0.0f)
                    velocity = jlimit (1, 127, roundToInt ((float) d2 * (1.0f + s.velocityAmount * (2.0f * random01() - 1.0f))));

                note.down = true;
                note.mapped = mapped;
                note.on = at;
                note.delay = at - t;
                lastAt[ch][mapped] = at;
                push (at, (uint8) (0x90 | ch), (uint8) mapped, (uint8) velocity);
            }
            else if (status == 0x80 || status == 0x90)
            {
                auto& note = notes[ch][d1];
                if (! note.down)
                    continue;       // nie angenommen (Bereich, Slot aus) oder schon gestoppt

                const int64 at = jmax (jmax (t + note.delay, note.on + 1), lastPedal[ch]);
                push (at, (uint8) (0x80 | ch), (uint8) note.mapped, status == 0x80 ? (uint8) d2 : (uint8) 0);
                lastAt[ch][note.mapped] = jmax (lastAt[ch][note.mapped], at);
                lastOff[ch] = jmax (lastOff[ch], at);
                note.down = false;
            }
            else if (status == 0xb0 && (d1 == 120 || d1 == 123))
            {
                stopAll (t, offset, out);
                out.addEvent (d, meta.numBytes, offset);
            }
            else if (status == 0xb0 && isPedal (d1))
            {
                if (count > refuseControlAbove)
                    continue;
                // Pedal hinunter erst, wenn alle vorher losgelassenen Tasten auch hier losgelassen sind
                const int64 at = jmax (d2 >= 64 ? jmax (t, lastOff[ch]) : t, lastPedal[ch]);
                lastPedal[ch] = at;
                push (at, d[0], (uint8) d1, (uint8) d2);
            }
            else if (status == 0xa0)
            {
                const auto& note = notes[ch][d1];
                if (note.down && count <= refuseControlAbove)       // Druck auf eine Taste: nie vor ihrem Note-On
                    push (jmax (t, note.on), d[0], (uint8) note.mapped, (uint8) d2);
            }
            else
            {
                out.addEvent (d, meta.numBytes, offset);            // Pitchbend, Modulation und alles andere sofort
            }
        }

        emitUntil (blockStart + numSamples, blockStart, numSamples, out);
    }
}
