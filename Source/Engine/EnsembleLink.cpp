#include "EnsembleLink.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <string>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
#endif

namespace ens
{
    namespace
    {
        constexpr uint64_t staleAfterMs = 4000;     // so lange ohne Lebenszeichen gilt ein Player als weg

        uint64_t nowMs()
        {
           #ifdef _WIN32
            return GetTickCount64();
           #else
            return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
           #endif
        }

        /** Kurze Sperre im gemeinsamen Speicher; hängt der Halter (abgestürzt), wird sie übergangen. Nie im Audio-Thread. */
        struct Guard
        {
            std::atomic<uint32_t>& lock;
            explicit Guard (std::atomic<uint32_t>& l) : lock (l)
            {
                for (int i = 0; i < 20000 && lock.exchange (1) != 0; ++i)
                {
                   #ifdef _WIN32
                    YieldProcessor();
                   #endif
                }
            }
            ~Guard()        { lock.store (0); }
        };

        /** Daten eines Schreibers für viele Leser: ungerade Nummer = wird gerade geschrieben. */
        template <typename T>
        bool readStable (const std::atomic<uint32_t>& seq, const T& source, T& out) noexcept
        {
            for (int i = 0; i < 32; ++i)
            {
                const uint32_t before = seq.load (std::memory_order_acquire);
                if ((before & 1u) == 0)
                {
                    std::memcpy ((void*) &out, (const void*) &source, sizeof (T));
                    std::atomic_thread_fence (std::memory_order_acquire);
                    if (seq.load (std::memory_order_relaxed) == before)
                        return true;
                }
            }
            return false;
        }

        template <typename T>
        void writeStable (std::atomic<uint32_t>& seq, T& target, const T& value) noexcept
        {
            seq.fetch_add (1, std::memory_order_acq_rel);
            std::atomic_thread_fence (std::memory_order_release);
            std::memcpy ((void*) &target, (const void*) &value, sizeof (T));
            seq.fetch_add (1, std::memory_order_release);
        }

        struct Shown                        // liegt im gemeinsamen Speicher
        {
            uint64_t project;
            char name[48];
            EnsembleLink::SlotData slots[EnsembleLink::slotsPerPlayer];
        };
    }

    // Layout des gemeinsamen Speichers. Lauter Nullen (frisch angelegt) ist der gültige Anfang.
    struct EnsembleLink::Seat
    {
        std::atomic<uint32_t> owner;        // 0 = frei
        std::atomic<uint32_t> seq;
        std::atomic<uint64_t> beat, ensemble, joined;
        std::atomic<uint32_t> solo;
        std::atomic<int32_t> latency;
        Shown shown;

        std::atomic<uint32_t> moveLock, moveSeq;
        Move move;
    };

    struct EnsembleLink::Room
    {
        std::atomic<uint64_t> id;
        std::atomic<uint32_t> leader, strong, seq, valid, writing;
        Hall hall;

        std::atomic<uint32_t> askLock, askSeq;
        struct Ask { int32_t field; float value; } asks[32];
    };

    struct EnsembleLink::Block
    {
        std::atomic<uint32_t> tableLock;
        Seat seats[maxPlayers];
        Room rooms[maxEnsembles];
    };

    static_assert (std::atomic<uint32_t>::is_always_lock_free && std::atomic<uint64_t>::is_always_lock_free,
                   "atomics must be lock-free (they live in shared memory)");

    //==============================================================================
    EnsembleLink::EnsembleLink (const char* name)
    {
        const std::string key = name != nullptr ? name : "Faderhaus.FHEnsemblePlayer.v1";

       #ifdef _WIN32
        const std::string full = "Local\\" + key;
        const std::wstring wide (full.begin(), full.end());
        if (HANDLE handle = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) sizeof (Block), wide.c_str()))
        {
            if (void* view = MapViewOfFile (handle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (Block)))
            {
                block = static_cast<Block*> (view);
                mapping = handle;
                shared = true;
            }
            else
                CloseHandle (handle);
        }
       #endif

        if (block == nullptr)       // Notlösung: Player im selben Prozess finden sich trotzdem
        {
            static std::mutex mutex;
            static std::map<std::string, std::unique_ptr<uint64_t[]>> blocks;
            const std::lock_guard<std::mutex> l (mutex);
            auto& memory = blocks[key];
            if (memory == nullptr)
            {
                const size_t words = sizeof (Block) / 8 + 1;
                memory.reset (new uint64_t[words]);
                std::memset (memory.get(), 0, words * 8);
            }
            block = reinterpret_cast<Block*> (memory.get());
        }

        playerId = (uint32_t) (newEnsembleId() >> 16);
        if (playerId == 0)
            playerId = 1;
        claimSeat();
    }

    EnsembleLink::~EnsembleLink()
    {
        leave();
        if (auto* s = mySeat())
        {
            s->beat.store (0);
            s->owner.store (0);
        }
       #ifdef _WIN32
        if (shared)
        {
            UnmapViewOfFile (block);
            CloseHandle (static_cast<HANDLE> (mapping));
        }
       #endif
    }

    uint64_t EnsembleLink::newEnsembleId()
    {
        static std::atomic<uint64_t> counter { 1 };
        std::random_device device;
        uint64_t v = ((uint64_t) device() << 32) ^ device() ^ (nowMs() << 20) ^ (counter.fetch_add (1) * 0x9e3779b97f4a7c15ull);
        v ^= v >> 31;
        v *= 0xbf58476d1ce4e5b9ull;
        v ^= v >> 29;
        v &= 0x7fffffffffffffffull;         // passt als positive Zahl in den Projektzustand
        return v == 0 ? 1 : v;
    }

    EnsembleLink::Seat* EnsembleLink::mySeat() const noexcept
    {
        const int i = seatIndex.load();
        return i >= 0 && block->seats[i].owner.load() == playerId ? &block->seats[i] : nullptr;
    }

    EnsembleLink::Room* EnsembleLink::myRoom() const noexcept
    {
        const int i = roomIndex.load();
        const uint64_t e = current.load();
        return e != 0 && i >= 0 && block->rooms[i].id.load() == e ? &block->rooms[i] : nullptr;
    }

    bool EnsembleLink::isAlive (const Seat& s) const noexcept
    {
        // addieren statt abziehen: ein anderer Thread kann das Zeichen gerade eben erneuert haben, dann liegt es nach "jetzt"
        // und die Differenz wäre riesig - ein lebender Player gälte als weg
        return s.owner.load() != 0 && nowMs() <= s.beat.load() + staleAfterMs;
    }

    bool EnsembleLink::isAliveIn (uint32_t player, uint64_t e) const noexcept
    {
        for (const auto& s : block->seats)
            if (s.owner.load() == player)
                return isAlive (s) && s.ensemble.load() == e;
        return false;
    }

    void EnsembleLink::claimSeat()
    {
        const Guard g (block->tableLock);
        seatIndex = -1;
        for (int i = 0; i < maxPlayers; ++i)
        {
            auto& s = block->seats[i];
            if (isAlive (s))
                continue;
            s.beat.store (nowMs());
            s.ensemble.store (current.load());
            s.joined.store (joinedAt);
            s.solo.store (0);
            s.latency.store (0);
            writeStable (s.seq, s.shown, Shown());
            if ((s.seq.load() & 1u) != 0)       // der Vorgänger ist mitten im Schreiben gestorben
                s.seq.fetch_add (1);
            handledMove = s.moveSeq.load();
            s.owner.store (playerId);
            seatIndex = i;
            return;
        }
    }

    EnsembleLink::Room* EnsembleLink::roomFor (uint64_t id, bool create)
    {
        for (int i = 0; i < maxEnsembles; ++i)
            if (block->rooms[i].id.load() == id)
            {
                roomIndex = i;
                return &block->rooms[i];
            }
        if (! create)
            return nullptr;
        for (int i = 0; i < maxEnsembles; ++i)
        {
            auto& r = block->rooms[i];
            const uint64_t old = r.id.load();
            bool used = false;
            for (const auto& s : block->seats)
                used = used || (old != 0 && isAlive (s) && s.ensemble.load() == old);
            if (used)
                continue;
            r.leader.store (0);
            r.strong.store (0);
            r.valid.store (0);
            r.writing.store (0);
            if ((r.seq.load() & 1u) != 0)
                r.seq.fetch_add (1);
            r.id.store (id);
            roomIndex = i;
            return &r;
        }
        return nullptr;     // mehr als 32 Ensembles gleichzeitig
    }

    //==============================================================================
    void EnsembleLink::join (uint64_t id, bool strong, const Hall& own)
    {
        leave();
        if (id == 0)
            return;

        joinedAt = nowMs() * 64 + (playerId & 63);
        if (mySeat() == nullptr)
            claimSeat();

        bool first = false;
        {
            const Guard g (block->tableLock);
            auto* room = roomFor (id, true);
            if (room == nullptr)
                return;
            const uint32_t leader = room->leader.load();
            first = leader == 0 || ! isAliveIn (leader, id) || (strong && room->strong.load() == 0);
            if (auto* s = mySeat())
            {
                s->joined.store (joinedAt);
                s->beat.store (nowMs());
                s->ensemble.store (id);
            }
            if (first)
            {
                room->leader.store (playerId);
                room->strong.store (strong ? 1u : 0u);
            }
            handledHall = room->askSeq.load();
        }
        current.store (id);
        if (first)
            setHall (own);
    }

    void EnsembleLink::leave()
    {
        const uint64_t id = current.exchange (0);
        haveLastHall.store (false);
        if (auto* s = mySeat())
        {
            s->ensemble.store (0);
            s->solo.store (0);
            s->latency.store (0);
        }
        const int i = roomIndex.exchange (-1);
        if (id != 0 && i >= 0 && block->rooms[i].id.load() == id)
        {
            uint32_t me = playerId;
            block->rooms[i].leader.compare_exchange_strong (me, 0);
        }
    }

    bool EnsembleLink::leads() const noexcept
    {
        const auto* r = myRoom();
        return r != nullptr && r->leader.load() == playerId;
    }

    bool EnsembleLink::takeOverIfNeeded (Hall& hall)
    {
        const uint64_t id = current.load();
        if (id == 0)
            return false;

        const Guard g (block->tableLock);
        auto* room = myRoom();
        if (room == nullptr)            // Tabelle neu vergeben (lange ohne Lebenszeichen): wieder anlegen
        {
            room = roomFor (id, true);
            if (room == nullptr)
                return false;
            handledHall = room->askSeq.load();
        }
        const uint32_t leader = room->leader.load();
        if (leader == playerId || (leader != 0 && isAliveIn (leader, id)))
            return false;

        // der dienstälteste lebende Player übernimmt
        uint64_t oldest = ~0ull;
        uint32_t heir = 0;
        for (const auto& s : block->seats)
            if (isAlive (s) && s.ensemble.load() == id && s.joined.load() < oldest)
            {
                oldest = s.joined.load();
                heir = s.owner.load();
            }
        if (heir != playerId)
            return false;

        const bool known = room->valid.load() != 0 && readStable (room->seq, room->hall, hall);
        if ((room->seq.load() & 1u) != 0)       // der Vorgänger ist mitten im Schreiben gestorben
            room->seq.fetch_add (1);
        room->writing.store (0);
        room->leader.store (playerId);
        room->strong.store (0);
        handledHall = room->askSeq.load();
        return known;
    }

    //==============================================================================
    std::vector<EnsembleLink::Listed> EnsembleLink::openEnsembles() const
    {
        std::vector<Listed> out;
        for (const auto& r : block->rooms)
        {
            const uint64_t id = r.id.load();
            if (id == 0)
                continue;
            Listed l;
            l.id = id;
            uint64_t oldest = ~0ull;
            for (const auto& s : block->seats)
            {
                if (! isAlive (s) || s.ensemble.load() != id)
                    continue;
                ++l.players;
                const bool leader = s.owner.load() == r.leader.load();
                if (leader || (s.joined.load() < oldest && l.name[0] == 0))
                {
                    Shown shownData;
                    if (readStable (s.seq, s.shown, shownData))
                        std::memcpy (l.name, shownData.name, sizeof (l.name));
                    oldest = s.joined.load();
                }
            }
            if (l.players > 0)
                out.push_back (l);
        }
        return out;
    }

    std::vector<EnsembleLink::Player> EnsembleLink::players() const
    {
        std::vector<std::pair<uint64_t, Player>> found;
        const uint64_t id = current.load();
        const auto* room = myRoom();
        if (id != 0)
            for (const auto& s : block->seats)
            {
                if (! isAlive (s) || s.ensemble.load() != id)
                    continue;
                Player p;
                Shown data;
                p.id = s.owner.load();
                if (! readStable (s.seq, s.shown, data))
                    continue;
                p.self = p.id == playerId;
                p.leads = room != nullptr && room->leader.load() == p.id;
                p.project = data.project;
                std::memcpy (p.name, data.name, sizeof (p.name));
                p.name[sizeof (p.name) - 1] = 0;
                for (int i = 0; i < slotsPerPlayer; ++i)
                {
                    p.slots[i] = data.slots[i];
                    p.slots[i].name[sizeof (p.slots[i].name) - 1] = 0;
                }
                found.push_back ({ s.joined.load(), p });
            }
        std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.id < b.second.id; });
        std::vector<Player> out;
        for (auto& f : found)
            out.push_back (f.second);
        return out;
    }

    void EnsembleLink::publish (const Player& p)
    {
        auto* s = mySeat();
        if (s == nullptr)
        {
            claimSeat();                    // Platz verloren (lange ohne Lebenszeichen)
            s = mySeat();
            if (s == nullptr)
                return;
        }
        s->ensemble.store (current.load());
        Shown data;
        data.project = p.project;
        std::memcpy (data.name, p.name, sizeof (data.name));
        for (int i = 0; i < slotsPerPlayer; ++i)
            data.slots[i] = p.slots[i];
        writeStable (s->seq, s->shown, data);
        s->beat.store (nowMs());
    }

    //==============================================================================
    void EnsembleLink::setHall (const Hall& h) noexcept
    {
        auto* r = myRoom();
        if (r == nullptr || r->leader.load() != playerId)
            return;
        if (r->valid.load() != 0 && r->hall == h)
            return;
        if (r->writing.exchange (1) != 0)       // Message- und Audio-Thread zugleich: der andere schreibt gerade dasselbe
            return;
        writeStable (r->seq, r->hall, h);
        r->valid.store (1);
        r->writing.store (0);
    }

    bool EnsembleLink::readHall (Hall& h) const noexcept
    {
        const auto* r = myRoom();
        if (r == nullptr || r->valid.load() == 0)
            return false;
        if (readStable (r->seq, r->hall, h))
        {
            for (int i = 0; i < hallValues; ++i)
                lastHall[i].store (h.v[i], std::memory_order_relaxed);
            haveLastHall.store (true, std::memory_order_release);
            return true;
        }
        // Der führende schreibt gerade: lieber den Saal von eben als für einen Block den eigenen
        if (! haveLastHall.load (std::memory_order_acquire))
            return false;
        for (int i = 0; i < hallValues; ++i)
            h.v[i] = lastHall[i].load (std::memory_order_relaxed);
        return true;
    }

    void EnsembleLink::setAudioState (bool anySolo, int latency) noexcept
    {
        if (auto* s = mySeat())
        {
            s->solo.store (anySolo ? 1u : 0u, std::memory_order_relaxed);
            s->latency.store (latency, std::memory_order_relaxed);
            s->beat.store (nowMs(), std::memory_order_relaxed);     // läuft weiter, wenn die Oberfläche einmal hängt
        }
    }

    void EnsembleLink::readOthers (bool& anySolo, int& latency) const noexcept
    {
        anySolo = false;
        latency = 0;
        const uint64_t id = current.load();
        if (id == 0)
            return;
        const uint64_t now = nowMs();
        for (const auto& s : block->seats)
        {
            const uint32_t owner = s.owner.load (std::memory_order_relaxed);
            if (owner == 0 || owner == playerId || s.ensemble.load (std::memory_order_relaxed) != id || now > s.beat.load (std::memory_order_relaxed) + staleAfterMs)
                continue;
            anySolo = anySolo || s.solo.load (std::memory_order_relaxed) != 0;
            latency = std::max (latency, (int) s.latency.load (std::memory_order_relaxed));
        }
    }

    //==============================================================================
    uint32_t EnsembleLink::requestHall (int field, float value)
    {
        auto* r = myRoom();
        if (r == nullptr)
            return 0;
        const Guard g (r->askLock);
        const uint32_t next = r->askSeq.load();
        r->asks[next % 32] = { field, value };
        r->askSeq.store (next + 1);
        return next;
    }

    uint32_t EnsembleLink::leader() const noexcept
    {
        const auto* r = myRoom();
        return r != nullptr ? r->leader.load() : 0;
    }

    EnsembleLink::Asked EnsembleLink::hallRequestState (uint32_t number, uint32_t leaderThen, int field) const
    {
        auto* r = myRoom();
        if (r == nullptr)
            return Asked::waiting;
        const Guard g (r->askLock);
        const uint32_t next = r->askSeq.load(), later = next - number - 1;
        for (uint32_t i = 0; i < std::min (later, 32u); ++i)
            if (r->asks[(next - 1 - i) % 32].field == field)
                return Asked::replaced;
        return later >= 32 || r->leader.load() != leaderThen ? Asked::lost : Asked::waiting;
    }

    bool EnsembleLink::takeHallRequest (int& field, float& value)
    {
        auto* r = myRoom();
        if (r == nullptr || r->leader.load() != playerId)
            return false;
        const Guard g (r->askLock);
        const uint32_t next = r->askSeq.load();
        if (handledHall == next)
            return false;
        if (next - handledHall > 32)
            handledHall = next - 32;            // zu alt, schon überschrieben
        const auto& a = r->asks[handledHall % 32];
        field = a.field;
        value = a.value;
        ++handledHall;
        return true;
    }

    uint32_t EnsembleLink::requestMove (uint32_t player, const Move& m)
    {
        for (auto& s : block->seats)
            if (s.owner.load() == player)
            {
                const Guard g (s.moveLock);
                s.move = m;
                return s.moveSeq.fetch_add (1) + 1;
            }
        return 0;
    }

    EnsembleLink::Asked EnsembleLink::moveRequestState (uint32_t player, uint32_t number, int slot) const
    {
        for (auto& s : block->seats)
            if (s.owner.load() == player)
            {
                const Guard g (s.moveLock);
                if (s.moveSeq.load() == number)
                    return Asked::waiting;
                return s.move.slot == slot ? Asked::replaced : Asked::lost;
            }
        return Asked::lost;
    }

    bool EnsembleLink::takeMove (Move& m)
    {
        auto* s = mySeat();
        if (s == nullptr || s->moveSeq.load() == handledMove)
            return false;
        const Guard g (s->moveLock);
        handledMove = s->moveSeq.load();
        m = s->move;
        return true;
    }
}
