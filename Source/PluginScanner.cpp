#include "PluginScanner.h"

using namespace juce;

namespace ens
{
    namespace
    {
        const char* const selfName = "FH Ensemble Player";

        String failureId (const File& f)
        {
            return f.getFullPathName() + "|" + String (f.getLastModificationTime().toMilliseconds());
        }
    }

    PluginScanner::PluginScanner() : Thread ("FH plugin scan")
    {
        load();
    }

    PluginScanner::~PluginScanner()
    {
        onChange = nullptr;
        cancel();
        stopThread (10000);
        cancelPendingUpdate();
    }

    bool PluginScanner::isSelf (const PluginDescription& d)
    {
        return d.name.startsWithIgnoreCase (selfName) || d.descriptiveName.startsWithIgnoreCase (selfName);
    }

    bool PluginScanner::isSelf (const File& f)
    {
        return f.getFileName().startsWithIgnoreCase (selfName);
    }

    File PluginScanner::findHelper()
    {
        const auto fromEnvironment = SystemStats::getEnvironmentVariable ("FH_PLUGIN_SCAN", {});
        if (fromEnvironment.isNotEmpty())
            return File (fromEnvironment);

       #if JUCE_WINDOWS
        const String name ("FhPluginScan.exe");
       #else
        const String name ("FhPluginScan");
       #endif
        // <Bundle>/Contents/x86_64-win/<Plugin>.vst3 -> <Bundle>/Contents/Resources/FhPluginScan.exe (Mac: Contents/MacOS, Linux: Contents/x86_64-linux)
        const auto self = File::getSpecialLocation (File::currentExecutableFile);
        for (auto& candidate : { self.getParentDirectory().getParentDirectory().getChildFile ("Resources").getChildFile (name),
                                 self.getSiblingFile (name) })
            if (candidate.existsAsFile())
            {
               #if ! JUCE_WINDOWS
                candidate.setExecutePermission (true);      // geht beim Auspacken von Zip-Dateien verloren
               #endif
                return candidate;
            }
        return {};
    }

    //==============================================================================
    PluginScanner::Result PluginScanner::inspect (const File& helper, const File& plugin, int timeoutMs, std::function<bool()> shouldStop)
    {
        Result r;
        r.file = plugin;

        if (! plugin.exists())
        {
            r.errorKey = "error.pluginMissing";
            return r;
        }
        if (! helper.existsAsFile())
        {
            r.errorKey = "error.scannerMissing";
            return r;
        }

        const TemporaryFile answer (".xml");
        ChildProcess process;
        // ohne umgeleitete Ausgabe: ein gesprächiges Plugin kann die Leitung nicht verstopfen
        if (! process.start (StringArray { helper.getFullPathName(), plugin.getFullPathName(), answer.getFile().getFullPathName() }, 0))
        {
            r.errorKey = "error.scannerMissing";
            return r;
        }

        const auto deadline = Time::getMillisecondCounterHiRes() + timeoutMs;
        while (process.isRunning())
        {
            if (Time::getMillisecondCounterHiRes() > deadline || (shouldStop && shouldStop()))
            {
                process.kill();
                r.errorKey = "error.pluginHangs";
                return r;
            }
            Thread::sleep (15);
        }

        const auto xml = parseXML (answer.getFile());
        if (xml == nullptr || ! xml->hasTagName ("SCAN"))
        {
            r.errorKey = "error.pluginCrashes";
            return r;
        }
        for (auto* e : xml->getChildIterator())
        {
            PluginDescription d;
            if (d.loadFromXml (*e))
                r.types.add (d);
        }
        if (r.types.isEmpty())
            r.errorKey = "error.pluginUnknown";
        return r;
    }

    //==============================================================================
    void PluginScanner::scanAll()
    {
        VST3PluginFormat format;
        const auto files = format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false);
        int added = 0;
        {
            const ScopedLock sl (lock);
            for (auto& path : files)
            {
                const File f (path);
                if (isSelf (f) || failed.contains (failureId (f)) || known.isListingUpToDate (path, format))
                    continue;
                jobs.push_back ({ f, {} });
                ++added;
            }
        }

        // verschwundene Dateien vergessen
        for (auto& d : known.getTypes())
            if (! File (d.fileOrIdentifier).exists())
                known.removeType (d);
        save();

        if (added > 0)
        {
            total += added;
            startThread (Thread::Priority::low);
            notify();
        }
        if (onChange)
            onChange();
    }

    void PluginScanner::scanFile (const File& f, Callback callback)
    {
        {
            const ScopedLock sl (lock);
            jobs.push_front ({ f, std::move (callback) });      // geht vor
        }
        ++total;
        startThread (Thread::Priority::normal);
        notify();
        if (onChange)
            onChange();
    }

    void PluginScanner::cancel()
    {
        const ScopedLock sl (lock);
        jobs.clear();
        abortCurrent = true;
        total = finished = 0;
    }

    String PluginScanner::progressText() const
    {
        const ScopedLock sl (lock);
        return String (jmin (total.load(), finished.load() + 1)) + " / " + String (total.load()) + "  " + currentName;
    }

    void PluginScanner::run()
    {
        const auto helper = findHelper();
        while (! threadShouldExit())
        {
            Job job;
            {
                const ScopedLock sl (lock);
                if (! jobs.empty())
                {
                    job = std::move (jobs.front());
                    jobs.pop_front();
                    abortCurrent = false;
                    currentName = job.file.getFileNameWithoutExtension();
                }
            }
            if (job.file == File())
            {
                wait (500);
                continue;
            }

            triggerAsyncUpdate();
            auto result = inspect (helper, job.file, defaultTimeoutMs, [this] { return threadShouldExit() || abortCurrent.load(); });
            if (threadShouldExit())
                return;
            if (abortCurrent.load())
                continue;
            {
                const ScopedLock sl (lock);
                done.push_back ({ std::move (job), std::move (result) });
            }
            ++finished;
            triggerAsyncUpdate();
        }
    }

    void PluginScanner::handleAsyncUpdate()
    {
        std::vector<std::pair<Job, Result>> ready;
        {
            const ScopedLock sl (lock);
            ready.swap (done);
        }

        bool changed = false;
        for (auto& [job, r] : ready)
        {
            const auto id = failureId (job.file);
            if (r.errorKey.isEmpty())
            {
                for (auto& d : r.types)
                    known.addType (d);
                failed.removeString (id);
            }
            else if (r.errorKey != "error.scannerMissing" && r.errorKey != "error.pluginMissing")
                failed.addIfNotAlreadyThere (id);
            changed = true;
        }
        if (changed)
            save();
        if (finished.load() >= total.load())
            total = finished = 0;

        // erst nach dem Aufräumen: ein Callback kann ein Plugin laden und dabei Nachrichten abarbeiten
        for (auto& [job, r] : ready)
            if (job.callback)
                job.callback (r);
        if (onChange)
            onChange();
    }

    //==============================================================================
    Array<PluginDescription> PluginScanner::instruments() const
    {
        Array<PluginDescription> list;
        for (auto& d : known.getTypes())
            if (d.isInstrument && ! isSelf (d))
                list.add (d);
        std::sort (list.begin(), list.end(), [] (const PluginDescription& a, const PluginDescription& b)
        {
            const int m = a.manufacturerName.compareNatural (b.manufacturerName);
            return m != 0 ? m < 0 : a.name.compareNatural (b.name) < 0;
        });
        return list;
    }

    Array<PluginDescription> PluginScanner::typesIn (const File& f) const
    {
        Array<PluginDescription> list;
        for (auto& d : known.getTypes())
            if (File (d.fileOrIdentifier) == f && d.lastFileModTime == f.getLastModificationTime())
                list.add (d);
        return list;
    }

    bool PluginScanner::findMoved (PluginDescription& wanted) const
    {
        for (auto& d : known.getTypes())
            if (d.name == wanted.name && d.manufacturerName == wanted.manufacturerName && d.pluginFormatName == wanted.pluginFormatName
                && File (d.fileOrIdentifier).exists())
            {
                wanted = d;
                return true;
            }
        return false;
    }

    File PluginScanner::listFile()
    {
        const auto fromEnvironment = SystemStats::getEnvironmentVariable ("FH_PLUGIN_LIST", {});     // Tests
        if (fromEnvironment.isNotEmpty())
            return File (fromEnvironment);
        return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Faderhaus/EnsemblePlayer/plugins.xml");
    }

    void PluginScanner::load()
    {
        if (const auto xml = parseXML (listFile()))
        {
            if (auto* list = xml->getChildByName ("KNOWNPLUGINS"))
                known.recreateFromXml (*list);
            for (auto* e : xml->getChildWithTagNameIterator ("FAILED"))
                failed.add (e->getStringAttribute ("file"));
        }
    }

    void PluginScanner::save() const
    {
        XmlElement xml ("PLUGINS");
        if (auto list = known.createXml())
            xml.addChildElement (list.release());
        for (auto& f : failed)
            xml.createNewChildElement ("FAILED")->setAttribute ("file", f);
        const auto file = listFile();
        if (file.getParentDirectory().createDirectory())
            xml.writeTo (file);
    }
}
