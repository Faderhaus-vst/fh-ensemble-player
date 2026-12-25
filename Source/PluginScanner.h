#pragma once

// FH Ensemble Player - fremde VST3 kennenlernen.
//
// Jede Plugin-Datei wird in einem eigenen kleinen Programm geöffnet (FhPluginScan.exe, liegt im Bundle neben dem
// Plugin). Stürzt eine Datei dabei ab oder hängt, trifft es nur dieses Programm, nicht die DAW; die Datei wird
// übersprungen und gemerkt. Die Liste gilt für alle Instanzen: %APPDATA%\Faderhaus\EnsemblePlayer\plugins.xml.

#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>
#include <functional>

namespace ens
{
    class PluginScanner : private juce::Thread,
                          private juce::AsyncUpdater
    {
    public:
        PluginScanner();
        ~PluginScanner() override;

        struct Result
        {
            juce::File file;
            juce::Array<juce::PluginDescription> types;     // alle Plugins der Datei
            juce::String errorKey;                          // Wörterbuch, leer = gut
        };
        using Callback = std::function<void (const Result&)>;

        /** Alle Plugins der üblichen VST3-Ordner suchen (nur Neues und Geändertes). Message-Thread. */
        void scanAll();
        /** Eine Datei prüfen; die Antwort kommt auf dem Message-Thread. */
        void scanFile (const juce::File&, Callback);
        void cancel();

        bool isBusy() const                         { return total.load() > 0; }
        /** "3 / 40", Name der Datei. */
        juce::String progressText() const;

        /** Bekannte Instrumente, nach Hersteller und Name sortiert. Message-Thread. */
        juce::Array<juce::PluginDescription> instruments() const;
        /** Bekannte Plugins einer Datei. */
        juce::Array<juce::PluginDescription> typesIn (const juce::File&) const;
        /** Dasselbe Plugin an einem anderen Ort (verschoben, andere Version). */
        bool findMoved (juce::PluginDescription&) const;
        int numFailed() const                       { return failed.size(); }

        std::function<void()> onChange;             // Liste oder Fortschritt geändert, Message-Thread

        /** Eine Datei im Hilfsprogramm öffnen (blockiert bis zu timeoutMs). Beliebiger Thread. */
        static Result inspect (const juce::File& helper, const juce::File& plugin, int timeoutMs, std::function<bool()> shouldStop = {});
        static juce::File findHelper();
        /** Ist das dieses Plugin selbst (oder eine andere Fassung davon)? */
        static bool isSelf (const juce::PluginDescription&);
        static bool isSelf (const juce::File&);

        static constexpr int defaultTimeoutMs = 45000;

    private:
        struct Job
        {
            juce::File file;
            Callback callback;
        };

        void run() override;
        void handleAsyncUpdate() override;
        void load();
        void save() const;
        static juce::File listFile();

        juce::KnownPluginList known;                // Message-Thread
        juce::StringArray failed;                   // Dateien, die nicht zu öffnen waren (mit Änderungszeit)

        mutable juce::CriticalSection lock;
        std::deque<Job> jobs;
        std::vector<std::pair<Job, Result>> done;
        juce::String currentName;
        std::atomic<int> total { 0 }, finished { 0 };
        std::atomic<bool> abortCurrent { false };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanner)
    };
}
