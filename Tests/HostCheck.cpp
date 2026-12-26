// FH Ensemble Player - Host-Prüfung: lädt die gebaute .vst3 wie eine DAW, spielt Noten in mehreren Blockgrößen und
// Raten, speichert und lädt den Zustand, öffnet das Fenster. Mit einem zweiten Pfad lädt es dieses VST3-Instrument
// in Slot 1 - das prüft auch das Hilfsprogramm im Bundle.
//
//   PbEnsemblePlayerHostCheck.exe "<Pfad>\FH Ensemble Player.vst3" ["<Instrument>.vst3"]
//   PbEnsemblePlayerHostCheck.exe "<neu>.vst3" --old "<alt>.vst3"     altes Projekt im neuen Plugin: gleicher Klang?
//   PbEnsemblePlayerHostCheck.exe "<neu>.vst3" --with "<alt>.vst3"    beide Versionen im selben Ensemble

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PbTest.h"
#include "Pump.h"

using namespace juce;

namespace
{
    /** Zustand, wie ihn das Plugin selbst schreibt, in die Hülle des VST3-Hosts von JUCE packen. */
    MemoryBlock wrapState (const XmlElement& pluginState)
    {
        MemoryBlock inner, outer;
        AudioProcessor::copyXmlToBinary (pluginState, inner);
        XmlElement hull ("VST3PluginState");
        hull.createNewChildElement ("IComponent")->addTextElement (inner.toBase64Encoding());
        AudioProcessor::copyXmlToBinary (hull, outer);
        return outer;
    }

    float play (AudioPluginInstance& p, int note, int blocks, int size)
    {
        AudioBuffer<float> b (2, size);
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 110), 0);
        float peak = 0.0f;
        for (int i = 0; i < blocks; ++i)
        {
            p.processBlock (b, midi);
            midi.clear();
            peak = jmax (peak, b.getMagnitude (0, size));
        }
        midi.addEvent (MidiMessage::noteOff (1, note), 0);
        p.processBlock (b, midi);
        return peak;
    }
}

/** Mehrere Noten durch ein Plugin, ganzer Ausgang. */
static AudioBuffer<float> phrase (AudioPluginInstance& p)
{
    AudioBuffer<float> out (2, 512 * 300);
    for (int i = 0; i < 300; ++i)
    {
        MidiBuffer midi;
        const int note = 57 + (i / 20) % 5 * 3;
        if (i < 220 && i % 20 == 0)  midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 100), 30);
        if (i < 220 && i % 20 == 15) midi.addEvent (MidiMessage::noteOff (1, note), 100);
        AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, i * 512, 512);
        p.processBlock (view, midi);
    }
    return out;
}

static int compareWithOld (pbtest::Report& r, const String& now, const String& old)
{
    AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<VST3PluginFormat>());
    const auto open = [&] (const String& path)
    {
        OwnedArray<PluginDescription> found;
        VST3PluginFormat vst3;
        vst3.findAllTypesForFile (found, path);
        String error;
        auto p = found.isEmpty() ? nullptr : formats.createPluginInstance (*found[0], 48000.0, 512, error);
        if (p != nullptr)
            p->prepareToPlay (48000.0, 512);
        return p;
    };
    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("FhEnsemblePlayerOld");
    folder.createDirectory();
    XmlElement own ("FHENSEMBLEPLAYER");
    own.setAttribute ("version", 1);
    const char* names[] = { "Violin 1 A3", "Cello A3", "Horn A3" };
    for (int i = 0; i < 3; ++i)
    {
        const auto f = folder.getChildFile (String (names[i]) + ".wav");
        f.deleteFile();
        const auto b = pbtest::noise (1.0, 44100.0, 0.3f, 2, i + 1);
        WavAudioFormat wav;
        auto stream = std::make_unique<FileOutputStream> (f);
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100.0, 2, 24, {}, 0));
        stream.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        w = nullptr;
        auto* slot = own.createNewChildElement ("SLOT");
        slot->setAttribute ("index", i);
        slot->setAttribute ("kind", "sample");
        slot->setAttribute ("name", names[i]);
        slot->setAttribute ("path", f.getFullPathName());
    }
    for (bool orchestra : { false, true })
    {
        MemoryBlock saved;
        AudioBuffer<float> before;
        {
            auto a = open (old);
            if (! r.check (a != nullptr, "alte Version geladen: " + (a != nullptr ? a->getPluginDescription().version : String())))
                return r.finish();
            const auto wrapped = wrapState (own);
            a->setStateInformation (wrapped.getData(), (int) wrapped.getSize());
            pumpMessages (300);
            // Werte wie von Hand: Modus und einige Regler, über die Nummer des Parameters
            const auto& ps = a->getParameters();
            for (int i = 0; i < ps.size(); ++i)
            {
                const auto n = ps[i]->getName (80);
                if (n.containsIgnoreCase ("mode") && ! n.containsIgnoreCase ("slot")) ps[i]->setValueNotifyingHost (orchestra ? 1.0f : 0.0f);
                if (n.startsWith ("Slot 2 ") && n.endsWith ("Pan"))        ps[i]->setValueNotifyingHost (0.8f);
                if (n.startsWith ("Slot 3 ") && n.endsWith ("Volume"))     ps[i]->setValueNotifyingHost (0.7f);
            }
            AudioBuffer<float> settle (2, 512);
            MidiBuffer none;
            a->processBlock (settle, none);
            pumpMessages (200);
            a->getStateInformation (saved);
        }
        const auto run = [&] (const String& path)
        {
            auto p = open (path);
            p->setStateInformation (saved.getData(), (int) saved.getSize());
            pumpMessages (400);
            p->releaseResources();
            p->prepareToPlay (48000.0, 512);
            return phrase (*p);
        };
        const auto a = run (old), a2 = run (old), b = run (now);
        const auto diff = [] (const AudioBuffer<float>& x, const AudioBuffer<float>& y)
        {
            float d = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < x.getNumSamples(); ++i)
                    d = jmax (d, std::abs (x.getSample (ch, i) - y.getSample (ch, i)));
            return d;
        };
        std::printf ("  [INFO] Pegel %.3f, alt gegen alt %.6f\n", a.getMagnitude (0, a.getNumSamples()), diff (a, a2));
        r.check (a.getMagnitude (0, a.getNumSamples()) > 0.03f && diff (a, b) <= jmax (1.0e-5f, diff (a, a2)), String (orchestra ? "Orchester" : "Panorama") + ": Projekt aus der alten Version klingt gleich (größte Abweichung " + String (diff (a, b), 6) + ")");
    }
    folder.deleteRecursively();
    return r.finish();
}

/** Zwei Versionen in einem Ensemble: Latenz und Solo müssen in beide Richtungen ankommen, der Saal vom führenden. */
static int compareTogether (pbtest::Report& r, const String& now, const String& old)
{
    AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<VST3PluginFormat>());
    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("FhEnsemblePlayerWith");
    folder.createDirectory();
    const auto wavFile = folder.getChildFile ("Violin A3.wav");
    wavFile.deleteFile();
    {
        const auto b = pbtest::noise (1.0, 44100.0, 0.3f, 2, 1);
        WavAudioFormat wav;
        auto stream = std::make_unique<FileOutputStream> (wavFile);
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100.0, 2, 24, {}, 0));
        stream.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    const auto open = [&] (const String& path, const String& ensemble, const String& player, bool leads)
    {
        OwnedArray<PluginDescription> found;
        VST3PluginFormat vst3;
        vst3.findAllTypesForFile (found, path);
        String error;
        auto p = found.isEmpty() ? nullptr : formats.createPluginInstance (*found[0], 48000.0, 512, error);
        if (p == nullptr)
            return p;
        p->prepareToPlay (48000.0, 512);
        XmlElement own ("FHENSEMBLEPLAYER");
        own.setAttribute ("version", 1);
        own.setAttribute ("player", player);
        auto* slot = own.createNewChildElement ("SLOT");
        slot->setAttribute ("index", 0);
        slot->setAttribute ("kind", "sample");
        slot->setAttribute ("name", "Violin A3");
        slot->setAttribute ("path", wavFile.getFullPathName());
        auto* e = own.createNewChildElement ("ENSEMBLE");
        e->setAttribute ("id", ensemble);
        e->setAttribute ("leads", leads);
        e->setAttribute ("mode", 1);
        const auto wrapped = wrapState (own);
        p->setStateInformation (wrapped.getData(), (int) wrapped.getSize());
        pumpMessages (300);
        return p;
    };
    const auto set = [] (AudioPluginInstance& p, const String& name, float v)
    {
        for (auto* x : p.getParameters())
            if (x->getName (80) == name)
                x->setValueNotifyingHost (v);
    };
    for (bool newLeads : { true, false })
    {
        const String title (newLeads ? "neue Version führt" : "alte Version führt"), id (String (Random::getSystemRandom().nextInt64() & 0x7fffffffffffLL));
        auto first = open (newLeads ? now : old, id, "111" + id, true), second = open (newLeads ? old : now, id, "222" + id, false);
        if (! r.check (first != nullptr && second != nullptr, title + ": geladen, " + (first != nullptr && second != nullptr ? first->getPluginDescription().version + " und " + second->getPluginDescription().version : String())))
            continue;
        const auto step = [&] (int blocks)
        {
            AudioBuffer<float> b (2, 512);
            for (int i = 0; i < blocks; ++i)
            {
                MidiBuffer none;
                first->processBlock (b, none);
                second->processBlock (b, none);
                if (i % 20 == 0) pumpMessages (10);
            }
            pumpMessages (200);
        };
        const auto peak = [&] (AudioPluginInstance& p) { return play (p, 57, 40, 512); };
        step (40);
        const float before = peak (*second);
        for (auto* p : { first.get(), second.get() })
        {
            auto* other = p == first.get() ? second.get() : first.get();
            const String which (p == first.get() ? "des führenden" : "des anderen");
            step (400);
            set (*p, "Slot 1 Solo", 1.0f);
            step (400);
            const float quiet = peak (*other), loud = peak (*p);
            set (*p, "Slot 1 Solo", 0.0f);
            step (400);
            r.check (before > 0.01f && quiet < 1.0e-3f && loud > 0.01f && peak (*other) > 0.01f, title + ": Solo " + which + " lässt den anderen schweigen, danach klingt er wieder");
            set (*p, "Slot 1 De-Reverb", 0.5f);
            step (40);
            r.check (p->getLatencySamples() == 2048 && other->getLatencySamples() == 2048, title + ": Latenz " + which + " gilt für beide");
            set (*p, "Slot 1 De-Reverb", 0.0f);
            step (400);
        }
    }
    folder.deleteRecursively();
    return r.finish();
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    pbtest::Report r ("FH Ensemble Player - Host-Prüfung (VST3)");
    if (argc < 2)
        return 2;

    // eigene Plugin-Liste: die Liste des Nutzers bleibt unberührt
    const TemporaryFile list (".xml");
    setVariable ("FH_PLUGIN_LIST", list.getFile().getFullPathName());

    if (argc > 3 && String (argv[2]) == "--old")
        return compareWithOld (r, String::fromUTF8 (argv[1]), String::fromUTF8 (argv[3]));

    if (argc > 3 && String (argv[2]) == "--with")
        return compareTogether (r, String::fromUTF8 (argv[1]), String::fromUTF8 (argv[3]));

    AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<VST3PluginFormat>());
    OwnedArray<PluginDescription> found;
    VST3PluginFormat vst3;
    vst3.findAllTypesForFile (found, String::fromUTF8 (argv[1]));
    if (! r.check (found.size() == 1, "VST3 gefunden: " + String (found.size()) + " Plugin(s)"))
        return r.finish();
    const auto& d = *found[0];
    r.check (d.name.startsWith ("FH Ensemble Player") && d.manufacturerName == "Faderhaus", "Name/Hersteller: " + d.name + " / " + d.manufacturerName);
    r.check (d.isInstrument, "als Instrument gemeldet (" + d.category + ")");

    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int size : { 32, 512, 2048 })
        {
            String error;
            auto p = formats.createPluginInstance (d, rate, size, error);
            if (! r.check (p != nullptr && p->acceptsMidi() && p->getTotalNumOutputChannels() == 2 && p->getTotalNumInputChannels() == 0,
                           String (rate, 0) + " Hz / " + String (size) + ": MIDI rein, Stereo raus " + error))
                continue;
            p->prepareToPlay (rate, size);
            r.check (play (*p, 60, 50, size) == 0.0f, "leere Slots: still");
            p->releaseResources();
        }

    String error;
    auto p = formats.createPluginInstance (d, 48000.0, 512, error);
    p->prepareToPlay (48000.0, 512);
    r.check (p->getParameters().size() > 200, "Parameter: " + String (p->getParameters().size()) + ", z.B. \"" + p->getParameters()[20]->getName (60) + "\"");
    MemoryBlock state;
    p->getStateInformation (state);
    p->setStateInformation (state.getData(), (int) state.getSize());
    r.check (state.getSize() > 0, "Zustand speichern/laden (" + String ((int) state.getSize()) + " Bytes)");

    if (argc > 2)
    {
        XmlElement own ("FHENSEMBLEPLAYER");
        own.setAttribute ("version", 1);
        auto* slot = own.createNewChildElement ("SLOT");
        slot->setAttribute ("index", 0);
        slot->setAttribute ("kind", "plugin");
        slot->setAttribute ("name", "Test");
        slot->setAttribute ("path", String::fromUTF8 (argv[2]));
        const auto wrapped = wrapState (own);
        p->setStateInformation (wrapped.getData(), (int) wrapped.getSize());

        float peak = 0.0f;
        const auto end = Time::getMillisecondCounter() + 60000u;
        while (peak < 1.0e-3f && Time::getMillisecondCounter() < end)
        {
            pumpMessages (100);
            for (int note : { 36, 48, 60 })
                peak = jmax (peak, play (*p, note, 40, 512));
        }
        r.check (peak > 1.0e-3f, "Instrument im Slot, geprüft vom Hilfsprogramm im Bundle: Ton kommt heraus (" + pbtest::fmt (pbtest::toDb (peak), 1) + " dB)");
    }

    for (int i = 0; i < 3; ++i)
    {
        std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
        r.check (editor != nullptr && editor->getWidth() > 600, "Fenster öffnen/schließen #" + String (i + 1));
        pumpMessages (100);
        if (editor != nullptr)
            r.check (editor->createComponentSnapshot (editor->getLocalBounds()).isValid(), "gezeichnet");
        if (editor != nullptr)
            p->editorBeingDeleted (editor.get());
    }
    p->releaseResources();
    p = nullptr;
    pumpMessages (500);         // hier wird die Datei entladen: darf nicht hängen
    r.check (true, "Plugin entladen");
    return r.finish();
}
