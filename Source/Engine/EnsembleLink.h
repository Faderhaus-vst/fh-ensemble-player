#pragma once

// FH Ensemble Player - verbindet mehrere Player zu einem Ensemble.
//
// Nach dem Muster der Instanz-Verbindung von FH Reverb 4D: ein benannter gemeinsamer Speicher, auch zwischen Prozessen
// (ausgelagerte Plugins). Geteilt werden nur Daten, nie Klang:
//   - je Player: Name, seine Slots (Name, Sektion, Platz, Pegel), Solo, Latenz, Lebenszeichen
//   - je Ensemble: der Saal. Ein Player führt und schreibt ihn, die anderen lesen. Verschwindet der führende, übernimmt
//     der dienstälteste andere.
// Wünsche an andere (Saal ändern, fremde Gruppe verschieben) gehen über Briefkästen; ausgeführt werden sie vom Besitzer.
//
// Der Audio-Thread liest und schreibt hier ohne zu warten. Reines C++ ohne JUCE.

#include <atomic>
#include <cstdint>
#include <vector>

namespace ens
{
    class EnsembleLink
    {
    public:
        static constexpr int maxPlayers = 64, maxEnsembles = 32, slotsPerPlayer = 12, hallValues = 16;

        struct SlotData
        {
            uint8_t used = 0, on = 0, solo = 0, section = 0;
            float x = 0.0f, y = 0.0f;               // Verschiebung auf der Bühne
            float pan = 0.0f, volumeDb = 0.0f;
            float level = 0.0f;                     // 0 .. 1, für die Anzeige
            char name[40] = {};
        };

        struct Player
        {
            uint32_t id = 0;
            uint64_t project = 0;                   // bleibt im Projekt gleich, erkennt Kopien
            bool self = false, leads = false;
            char name[48] = {};
            SlotData slots[slotsPerPlayer];
        };

        struct Hall
        {
            float v[hallValues] = {};
            bool operator== (const Hall& o) const
            {
                for (int i = 0; i < hallValues; ++i)
                    if (v[i] != o.v[i])
                        return false;
                return true;
            }
        };

        struct Listed { uint64_t id = 0; int players = 0; char name[48] = {}; };

        struct Move
        {
            int slot = 0;
            bool stage = true;                      // true: Sektion und Platz, false: Panorama und Lautstärke
            int section = 0;
            float a = 0.0f, b = 0.0f;               // x, y oder Pan, Lautstärke (0 .. 1)
            uint32_t drag = 0;                      // gehört zusammen
            bool last = false;
        };

        /** name = Name des Speicherbereichs (nullptr: der gemeinsame aller Player). */
        explicit EnsembleLink (const char* name = nullptr);
        ~EnsembleLink();

        bool isShared() const noexcept              { return shared; }
        uint32_t id() const noexcept                { return playerId; }

        static uint64_t newEnsembleId();

        //--- Mitgliedschaft (Message-Thread) --------------------------------------------
        /** 0 = allein. strong: dieser Player führte im gespeicherten Projekt und soll es wieder tun.
            own = der Saal dieses Players; gilt, wenn er führt. */
        void join (uint64_t ensemble, bool strong, const Hall& own);
        void leave();
        uint64_t ensemble() const noexcept          { return current.load(); }
        bool leads() const noexcept;
        /** Prüft, ob noch jemand führt, und übernimmt sonst. true = gerade übernommen (hall = zuletzt geteilter Saal). */
        bool takeOverIfNeeded (Hall& hall);

        /** Alle offenen Ensembles. */
        std::vector<Listed> openEnsembles() const;
        /** Die Player des eigenen Ensembles, nach Beitritt geordnet, der eigene eingeschlossen. */
        std::vector<Player> players() const;

        /** Eigene Daten für die anderen (Message-Thread, 30-mal je Sekunde). */
        void publish (const Player&);

        //--- jeder Thread, ohne Warten ----------------------------------------------------
        void setHall (const Hall&) noexcept;        // nur der führende schreibt
        bool readHall (Hall&) const noexcept;       // false = allein oder noch nichts da
        void setAudioState (bool anySolo, int latency) noexcept;
        /** Solo irgendwo bei den anderen, größte Latenz der anderen. */
        void readOthers (bool& anySolo, int& latency) const noexcept;

        //--- Wünsche -------------------------------------------------------------------------
        /** Was aus einer Bitte geworden ist: noch nicht überholt, von einer neueren zum selben Ziel ersetzt, oder verdrängt und
            womöglich nie gelesen (Briefkasten überschrieben, führender Player gewechselt). */
        enum class Asked { waiting, replaced, lost };

        /** Liefert eine Nummer für hallRequestState. */
        uint32_t requestHall (int field, float value);
        Asked hallRequestState (uint32_t number, uint32_t leaderThen, int field) const;
        uint32_t leader() const noexcept;
        bool takeHallRequest (int& field, float& value);        // nur der führende
        uint32_t requestMove (uint32_t player, const Move&);
        Asked moveRequestState (uint32_t player, uint32_t number, int slot) const;
        bool takeMove (Move&);

    private:
        struct Block;
        struct Seat;
        struct Room;

        Seat* mySeat() const noexcept;
        Room* myRoom() const noexcept;
        void claimSeat();
        Room* roomFor (uint64_t id, bool create);
        bool isAlive (const Seat&) const noexcept;
        bool isAliveIn (uint32_t player, uint64_t ensemble) const noexcept;

        Block* block = nullptr;
        void* mapping = nullptr;
        bool shared = false;
        uint32_t playerId = 0;
        std::atomic<int> seatIndex { -1 }, roomIndex { -1 };
        std::atomic<uint64_t> current { 0 };
        uint64_t joinedAt = 0;
        mutable std::atomic<float> lastHall[hallValues] {};         // zuletzt vollständig gelesener Saal
        mutable std::atomic<bool> haveLastHall { false };
        uint32_t handledMove = 0, handledHall = 0;
        Player mine;

        EnsembleLink (const EnsembleLink&) = delete;
        EnsembleLink& operator= (const EnsembleLink&) = delete;
    };
}
