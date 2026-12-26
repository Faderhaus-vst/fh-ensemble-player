#include "Processor.h"
#include "KeepLoaded.h"
#include "FhPro.h"

using namespace juce;

namespace ens
{
    namespace
    {
        const char* const stateTag = "FHENSEMBLEPLAYER";

        /** Parameter eines Slots: "Slot 3 Volume" beim Host. In der Oberfläche steht nur der Name (setCaptionKey). */
        template <typename Base>
        struct SlotParam : Base
        {
            template <typename... Args>
            SlotParam (int slotNumber, Args&&... args) : Base (std::forward<Args> (args)...), number (slotNumber) {}
            String getName (int maximumLength) const override
            {
                return (pb::tr ("param.slot", number) + " " + pb::tr (this->name)).substring (0, maximumLength);
            }
            String getLabel() const override    { return pb::tr (this->label); }
            int number;
        };

        String signedText (int v)               { return (v > 0 ? "+" : "") + String (v); }

        bool isOnMessageThread()
        {
            auto* m = MessageManager::getInstanceWithoutCreating();
            return m != nullptr && m->isThisTheMessageThread();
        }
    }

    //==============================================================================
    /** Eigenes Fenster für die Oberfläche eines geladenen Plugins. */
    class Processor::PluginWindow : public DocumentWindow
    {
    public:
        PluginWindow (Processor& p, int slotIndex, AudioPluginInstance& plugin)
            : DocumentWindow (String (slotIndex + 1) + "  " + plugin.getName(), Colours::black, DocumentWindow::closeButton),
              owner (p), slot (slotIndex)
        {
            setUsingNativeTitleBar (true);
            auto* editor = plugin.hasEditor() ? plugin.createEditorAndMakeActive() : nullptr;
            const bool canResize = editor != nullptr && editor->isResizable();
            if (editor == nullptr)
                editor = new GenericAudioProcessorEditor (plugin);
            setContentOwned (editor, true);
            setResizable (canResize, false);
            centreWithSize (getWidth(), getHeight());
            setAlwaysOnTop (true);      // sonst verschwindet es hinter dem Fenster der DAW
            setVisible (true);
        }

        ~PluginWindow() override                { clearContentComponent(); }

        void closeButtonPressed() override
        {
            // nicht aus dem eigenen Knopf heraus löschen
            MessageManager::callAsync ([safe = WeakReference<Processor> (&owner), s = slot]
            {
                if (auto* p = safe.get())
                    p->windows[(size_t) s] = nullptr;
            });
        }

    private:
        Processor& owner;
        int slot;
    };

    //==============================================================================
    pb::Layout Processor::createLayout()
    {
        pb::Layout layout;

        layout.add (pb::choiceParam ("mode", "param.mode", { "mode.pan", "mode.orchestra" }, 0));
        layout.add (pb::boolParam ("hton", "param.humanizeTimeOn", true));
        layout.add (pb::floatParam ("htime", "param.humanizeTime", 0.0f, EnsembleEngine::maxHumanizeMs, 12.0f, "ms", 20.0f, 1));
        layout.add (pb::boolParam ("hvon", "param.humanizeVelocityOn", true));
        layout.add (pb::percentParam ("hvel", "param.humanizeVelocity", 0.10f));

        StringArray layouts, halls;
        for (int i = 0; i < numLayouts; ++i) layouts.add (layoutKey (i));
        for (int i = 0; i < numHalls; ++i)   halls.add (hallKey (i));
        layout.add (pb::choiceParam ("layout", "param.layout", layouts, layoutAmerican));
        layout.add (pb::choiceParam ("hall", "param.hall", halls, hallConcert));
        layout.add (pb::floatParam ("size", "param.size", 50.0f, 200.0f, 100.0f, "%", 100.0f, 0));
        layout.add (pb::floatParam ("decay", "param.decay", 50.0f, 200.0f, 100.0f, "%", 100.0f, 0));
        layout.add (pb::floatParam ("distance", "param.distance", 1.0f, 25.0f, 5.0f, "m", 7.0f, 1));
        layout.add (pb::percentParam ("amount", "param.amount", 0.5f));
        layout.add (pb::choiceParam ("listener", "param.listener", { "listener.speakers", "listener.headphones", "listener.xy", "listener.ab" }, 0));
        layout.add (pb::dbParam ("output", "param.output", -24.0f, 12.0f, 0.0f));

        StringArray sections;
        for (int i = 0; i < numSections; ++i) sections.add (sectionKey (i));
        const auto noteAttributes = AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return pb::noteText (v); });
        const auto stepAttributes = AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return signedText (v); });
        const auto percent = [] (float v, int)          { return String (roundToInt (v * 100.0f)) + " %"; };
        const auto percentBack = [] (const String& s)   { return s.getFloatValue() / 100.0f; };
        const auto percentAttributes = AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent).withValueFromStringFunction (percentBack);
        const auto msAttributes = AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return String (v, v < 10.0f ? 1 : 0) + " ms"; });
        const auto msRange = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };

        for (int s = 0; s < numSlots; ++s)
        {
            const int number = s + 1;
            const auto id = [s] (const char* n) { return ParameterID { slotId (s, n), 1 }; };

            const auto addBool = [&] (const char* n, const char* key, bool def)
            {
                layout.add (std::make_unique<SlotParam<AudioParameterBool>> (number, id (n), key, def,
                    AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool v, int) { return pb::tr (v ? "kit.on" : "kit.off"); })));
            };
            const auto addInt = [&] (const char* n, const char* key, int lo, int hi, int def, const AudioParameterIntAttributes& a)
            {
                layout.add (std::make_unique<SlotParam<AudioParameterInt>> (number, id (n), key, lo, hi, def, a));
            };
            const auto addFloat = [&] (const char* n, const char* key, NormalisableRange<float> range, float def, const AudioParameterFloatAttributes& a)
            {
                layout.add (std::make_unique<SlotParam<AudioParameterFloat>> (number, id (n), key, range, def, a));
            };

            NormalisableRange<float> volume (-60.0f, 6.0f);
            volume.setSkewForCentre (-12.0f);

            addBool ("on", "param.on", true);
            addBool ("solo", "param.solo", false);
            addFloat ("vol", "param.volume", volume, 0.0f, AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return v <= -59.9f ? pb::tr ("kit.off") : String (v, 1) + " dB"; }));
            addFloat ("pan", "param.pan", { -100.0f, 100.0f, 1.0f }, 0.0f, AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int) { return pb::panText (v); }));
            addFloat ("derev", "param.dereverb", { 0.0f, 1.0f }, 0.0f, percentAttributes);
            addInt ("oct", "param.octave", -4, 4, 0, stepAttributes);
            addInt ("semi", "param.semitones", -12, 12, 0, stepAttributes);
            addInt ("low", "param.low", 0, 127, 0, noteAttributes);
            addInt ("high", "param.high", 0, 127, 127, noteAttributes);
            addFloat ("human", "param.humanizeShare", { 0.0f, 1.0f }, 1.0f, percentAttributes);
            layout.add (std::make_unique<SlotParam<AudioParameterChoice>> (number, id ("section"), "param.section", sections, 0,
                AudioParameterChoiceAttributes().withStringFromValueFunction ([sections] (int v, int) { return pb::tr (sections[v]); })));
            addFloat ("dx", "param.stageX", { -2.2f, 2.2f }, 0.0f, AudioParameterFloatAttributes());
            addFloat ("dy", "param.stageY", { -1.2f, 1.2f }, 0.0f, AudioParameterFloatAttributes());
            addInt ("root", "param.root", 0, 127, 60, noteAttributes);
            addFloat ("att", "param.attack", msRange (0.5f, 5000.0f, 100.0f), 2.0f, msAttributes);
            addFloat ("dec", "param.decayTime", msRange (5.0f, 10000.0f, 400.0f), 300.0f, msAttributes);
            addFloat ("sus", "param.sustain", { 0.0f, 1.0f }, 1.0f, percentAttributes);
            addFloat ("rel", "param.release", msRange (5.0f, 10000.0f, 400.0f), 200.0f, msAttributes);
            addBool ("loop", "param.loop", false);
        }
        return layout;
    }

    String& Processor::linkNameForTests()
    {
        static String name;
        return name;
    }

    Processor::Processor() : pb::Processor (createLayout())
    {
        const auto& testName = linkNameForTests();
        link = std::make_unique<EnsembleLink> (testName.isEmpty() ? nullptr : testName.toRawUTF8());
        projectId = EnsembleLink::newEnsembleId();
        engine.setSeed ((uint32) projectId);
        removeBus (true);           // Instrument: kein Eingang
        cacheParameters();
        formats.addFormat (std::make_unique<VST3PluginFormat>());
        engine.onPluginAboutToBeDeleted = [this] (AudioPluginInstance& p)
        {
            for (size_t i = 0; i < windows.size(); ++i)
                if (windows[i] != nullptr)
                    if (auto* e = dynamic_cast<AudioProcessorEditor*> (windows[i]->getContentComponent()))
                        if (&e->processor == &p)
                            windows[i] = nullptr;
        };
        presets().onChange = [this]
        {
            // Preset geladen, während ein anderer Player führt: dessen Saal soll sich ändern
            if (! restoring && isInEnsemble() && ! leadsEnsemble() && ! (ownHall() == hallBefore))
                for (int i = 0; i < numHallFields; ++i)
                    setHallValue ((HallField) i, ownHall().v[i]);
        };
        startTimerHz (30);
    }

    Processor::~Processor()
    {
        stopTimer();
        cancelPendingUpdate();
        presets().onChange = nullptr;
        link->leave();
        closePluginEditors();
        engine.onPluginAboutToBeDeleted = nullptr;
    }

    void Processor::cacheParameters()
    {
        const auto get = [this] (const String& id) { auto* p = params.getRawParameterValue (id); jassert (p != nullptr); return p; };
        for (int s = 0; s < numSlots; ++s)
        {
            auto& p = slotParams[(size_t) s];
            const auto slot = [&] (const char* n) { return get (slotId (s, n)); };
            p.on = slot ("on");          p.solo = slot ("solo");       p.vol = slot ("vol");       p.pan = slot ("pan");
            p.dereverb = slot ("derev");
            p.oct = slot ("oct");        p.semi = slot ("semi");       p.low = slot ("low");       p.high = slot ("high");
            p.human = slot ("human");    p.section = slot ("section"); p.dx = slot ("dx");         p.dy = slot ("dy");
            p.root = slot ("root");      p.attack = slot ("att");      p.decay = slot ("dec");     p.sustain = slot ("sus");
            p.release = slot ("rel");    p.loop = slot ("loop");
        }
        global.mode = get ("mode");      global.timeOn = get ("hton"); global.time = get ("htime"); global.velOn = get ("hvon");
        global.vel = get ("hvel");       global.layout = get ("layout"); global.hall = get ("hall"); global.size = get ("size");
        global.decay = get ("decay");    global.distance = get ("distance"); global.amount = get ("amount");
        global.listener = get ("listener"); global.output = get ("output"); global.bypass = get ("bypass");
    }

    EnsembleLink::Hall Processor::ownHall() const
    {
        EnsembleLink::Hall h;
        const std::atomic<float>* values[numHallFields] { global.mode, global.layout, global.hall, global.size, global.decay, global.distance, global.amount, global.listener };
        for (int i = 0; i < numHallFields; ++i)
            h.v[i] = values[i]->load();
        return h;
    }

    float Processor::hallValue (HallField f) const
    {
        EnsembleLink::Hall h;
        if (isInEnsemble() && ! leadsEnsemble() && link->readHall (h))
            return h.v[f];
        return ownHall().v[f];
    }

    HallSettings Processor::readHall() const
    {
        static constexpr int modes[] = { r3d::modeSpeakers, r3d::modeHeadphones, r3d::modeMicXY, r3d::modeMicAB };
        EnsembleLink::Hall v;
        if (! isInEnsemble() || leadsEnsemble() || ! link->readHall (v))
            v = ownHall();
        HallSettings h;
        h.hall = roundToInt (v.v[fieldHall]);
        h.layout = roundToInt (v.v[fieldLayout]);
        h.size = v.v[fieldSize] / 100.0f;
        h.decay = v.v[fieldDecay] / 100.0f;
        h.distance = v.v[fieldDistance];
        h.amount = v.v[fieldAmount];
        h.listener = modes[jlimit (0, 3, roundToInt (v.v[fieldListener]))];
        return h;
    }

    EngineSettings Processor::readSettings() const
    {
        EngineSettings e;
        e.orchestra = hallValue (fieldMode) > 0.5f;
        e.humanizeMs = global.timeOn->load() > 0.5f ? global.time->load() : 0.0f;
        e.humanizeVelocity = global.velOn->load() > 0.5f ? global.vel->load() : 0.0f;
        e.hall = readHall();
        e.outputGain = Decibels::decibelsToGain (global.output->load());

        for (size_t i = 0; i < (size_t) numSlots; ++i)
        {
            const auto& p = slotParams[i];
            auto& s = e.slots[i];
            s.on = p.on->load() > 0.5f;
            s.solo = p.solo->load() > 0.5f;
            s.gain = Decibels::decibelsToGain (p.vol->load(), -59.9f);
            s.pan = p.pan->load() / 100.0f;
            s.transpose = 12 * roundToInt (p.oct->load()) + roundToInt (p.semi->load());
            s.low = roundToInt (p.low->load());
            s.high = roundToInt (p.high->load());
            s.humanize = p.human->load();
            s.dereverb = p.dereverb->load() < 0.005f ? 0.0f : p.dereverb->load();
            s.section = roundToInt (p.section->load());
            s.offsetX = p.dx->load();
            s.offsetY = p.dy->load();
            s.sample.rootNote = roundToInt (p.root->load());
            s.sample.attackMs = p.attack->load();
            s.sample.decayMs = p.decay->load();
            s.sample.sustain = p.sustain->load();
            s.sample.releaseMs = p.release->load();
            s.sample.loop = p.loop->load() > 0.5f;
        }
        return e;
    }

    //==============================================================================
    bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto& out = layouts.getMainOutputChannelSet();
        return layouts.getMainInputChannelSet().isDisabled() && (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono());
    }

    void Processor::prepareToPlay (double newSampleRate, int samplesPerBlock)
    {
        engine.prepare (newSampleRate, samplesPerBlock, isNonRealtime(), readSettings());
        setDspLatency (engine.latencySamples());
        pb::Processor::prepareToPlay (newSampleRate, samplesPerBlock);
        bypassGain = global.bypass->load() > 0.5f ? 0.0f : 1.0f;
        wasPlaying = false;
    }

    void Processor::reset()
    {
        engine.reset();
    }

    void Processor::setNonRealtime (bool offline) noexcept
    {
        pb::Processor::setNonRealtime (offline);
        for (int i = 0; i < numSlots; ++i)
            if (auto* p = pluginIn (i))
                p->setNonRealtime (offline);
    }

    double Processor::getTailLengthSeconds() const
    {
        return hallValue (fieldMode) > 0.5f ? 8.0 : 2.0;
    }

    void Processor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
    {
        ScopedNoDenormals noDenormals;
        const int num = buffer.getNumSamples();
        if (num == 0)
            return;

        // Transport angehalten: nicht jeder Host schickt dann Note-Offs
        bool playing = false;
        if (auto* head = getPlayHead())
            if (const auto pos = head->getPosition())
                playing = pos->getIsPlaying();
        if (wasPlaying && ! playing)
        {
            engine.stopAllNotes();
            for (auto& bits : held)
                bits.store (0);
        }
        wasPlaying = playing;

        // Tasten der Klaviatur in der Oberfläche
        {
            const auto scope = keyFifo.read (keyFifo.getNumReady());
            scope.forEach ([&] (int i)
            {
                const int e = keyEvents[(size_t) i], note = e & 127;
                midi.addEvent (e >= 256 ? MidiMessage::noteOn (1, note, (uint8) 100) : MidiMessage::noteOff (1, note), 0);
            });
        }
        for (const auto m : midi)
        {
            const int status = m.numBytes > 2 ? m.data[0] & 0xf0 : 0;
            if (status == 0x90 || status == 0x80)
            {
                auto& bits = held[(size_t) (m.data[1] >> 6) & 1];
                const auto bit = (uint64) 1 << (m.data[1] & 63);
                if (status == 0x90 && m.data[2] > 0) bits.fetch_or (bit);
                else                                 bits.fetch_and (~bit);
            }
        }

        // Ensemble: der führende Player gibt den Saal vor (auch automatisiert), alle richten sich nach Solo und Latenz
        OtherPlayers others;
        if (isInEnsemble())
        {
            link->setHall (ownHall());
            link->readOthers (others.solo, others.latency);
        }
        engine.process (buffer, midi, readSettings(), getPlayHead(), ! playing, others);
        if (isInEnsemble())
            link->setAudioState (engine.isAnySolo(), engine.ownLatencySamples());
        midi.clear();

        const float target = global.bypass->load() > 0.5f ? 0.0f : 1.0f;
        if (bypassGain != target || target < 1.0f)
        {
            const auto step = (float) (1.0 / (0.02 * jmax (1.0, getSampleRate())));
            for (int i = 0; i < num; ++i)
            {
                bypassGain = target > bypassGain ? jmin (target, bypassGain + step) : jmax (target, bypassGain - step);
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    buffer.getWritePointer (ch)[i] *= bypassGain;
            }
        }
        reportPeaks (0.0f, buffer.getMagnitude (0, num));
    }

    //==============================================================================
    void Processor::changed()
    {
        ++changeCount;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }

    void Processor::setPlain (const String& id, float value)
    {
        if (auto* p = params.getParameter (id))
        {
            const float v = p->convertTo0to1 (value);
            if (std::abs (v - p->getValue()) < 1.0e-6f)
                return;
            p->beginChangeGesture();
            p->setValueNotifyingHost (v);
            p->endChangeGesture();
        }
    }

    int Processor::guessSection (const String& name)
    {
        const auto n = " " + name.toLowerCase().replaceCharacters ("_-.()[]", "       ").replace (String::charToString ((juce_wchar) 0xf6), "oe") + " ";
        const auto has = [&n] (std::initializer_list<const char*> words)
        {
            for (auto* w : words)
                if (n.contains (w))
                    return true;
            return false;
        };
        if (has ({ "horn", "corno" }) && ! has ({ "english horn", "englischhorn" }))    return secHorns;
        if (has ({ "bassoon", "fagott", "flute", "floete", "oboe", "clarinet", "klarinette", "piccolo", "woodwind", "english horn", "englischhorn", " winds" }))
            return secWoodwind;
        if (has ({ "trumpet", "trompete", "trombone", "posaune", "tuba", "brass" }))    return secBrass;
        if (has ({ "timpani", "percussion", "drum", "cymbal", "pauke", "snare", "glocken", "xylo", "marimba" })) return secPercussion;
        if (has ({ "harp", "harfe", "piano", "klavier", "celesta", "keys" }))           return secHarpPiano;
        if (has ({ "choir", "chor ", "vocal", "voices", " aah", " ooh" }))              return secChoir;
        if (has ({ "cello", "celli" }))                                                 return secCello;
        if (has ({ "contrabass", "kontrabass", "double bass", "doublebass", "basses" })) return secBass;
        if (has ({ "viola", "bratsche" }))                                              return secViola;
        if (has ({ "violins 2", "violin 2", "violins ii ", "violin ii ", "violinen 2", "vl2", "vln2", "2nd violin" })) return secViolin2;
        if (has ({ "violin", "geige", " vln", " vl1", " vl ", "strings", "streicher" })) return secViolin1;
        return secNone;
    }

    int Processor::firstEmptySlot() const
    {
        for (int i = 0; i < numSlots; ++i)
            if (infos[(size_t) i].kind == SlotKind::empty && ! infos[(size_t) i].loading)
                return i;
        return -1;
    }

    void Processor::selectSlot (int slot)
    {
        selected = jlimit (0, numSlots - 1, slot);
        ++changeCount;
    }

    AudioPluginInstance* Processor::pluginIn (int slot) const
    {
        auto* c = engine.content (slot);
        return c != nullptr ? c->plugin.get() : nullptr;
    }

    void Processor::setError (int slot, SlotKind kind, const String& name, const String& path, const String& errorKey)
    {
        auto& i = infos[(size_t) slot];
        i = {};
        i.kind = kind;
        i.name = name;
        i.path = path;
        i.errorKey = errorKey;
        changed();
    }

    /** Neuer Klang in einem Slot ohne Platz: passende Sektion, sonst nebeneinander in die Mitte. */
    static void placeNewSound (Processor& p, int slot, const String& name, const std::function<void (const String&, float)>& set)
    {
        const auto value = [&] (const char* n) { return p.params.getRawParameterValue (Processor::slotId (slot, n))->load(); };
        if (value ("section") > 0.5f || std::abs (value ("dx")) > 1.0e-3f || std::abs (value ("dy")) > 1.0e-3f)
            return;
        const int section = Processor::guessSection (name);
        if (section != secNone)
            set (Processor::slotId (slot, "section"), (float) section);
        else
            set (Processor::slotId (slot, "dx"), ((float) (slot % 4) - 1.5f) * 0.2f);
    }

    void Processor::loadSample (int slot, const File& file)
    {
        ++loadTicket[(size_t) slot];
        windows[(size_t) slot] = nullptr;
        String error;
        auto data = SampleData::load (file, error);
        if (data == nullptr)
        {
            engine.setContent (slot, nullptr);
            stored[(size_t) slot] = nullptr;
            setError (slot, SlotKind::sample, file.getFileNameWithoutExtension(), file.getFullPathName(), error);
            return;
        }

        setPlain (slotId (slot, "root"), (float) data->rootNote);
        auto content = std::make_unique<SlotContent>();
        content->sample = std::move (data);
        engine.setContent (slot, std::move (content));

        auto& i = infos[(size_t) slot];
        i = {};
        i.kind = SlotKind::sample;
        i.name = file.getFileNameWithoutExtension();
        i.path = file.getFullPathName();
        stored[(size_t) slot] = nullptr;
        placeNewSound (*this, slot, i.name, [this] (const String& id, float v) { setPlain (id, v); });
        changed();
    }

    void Processor::loadPluginFile (int slot, const File& file)
    {
        const auto name = file.getFileNameWithoutExtension();
        if (PluginScanner::isSelf (file))
        {
            engine.setContent (slot, nullptr);
            stored[(size_t) slot] = nullptr;
            setError (slot, SlotKind::plugin, name, file.getFullPathName(), "error.self");
            return;
        }

        const auto choose = [] (const Array<PluginDescription>& types) -> const PluginDescription*
        {
            for (auto& d : types)
                if (d.isInstrument)
                    return &d;
            return nullptr;
        };

        const auto known = pluginScanner.typesIn (file);
        if (auto* d = choose (known))
        {
            loadPlugin (slot, *d);
            return;
        }

        const int ticket = ++loadTicket[(size_t) slot];
        engine.setContent (slot, nullptr);
        stored[(size_t) slot] = nullptr;
        auto& i = infos[(size_t) slot];
        i = {};
        i.kind = SlotKind::plugin;
        i.name = name;
        i.path = file.getFullPathName();
        i.loading = true;
        changed();

        pluginScanner.scanFile (file, [safe = WeakReference<Processor> (this), slot, ticket, name, choose] (const PluginScanner::Result& r)
        {
            auto* p = safe.get();
            if (p == nullptr || p->loadTicket[(size_t) slot] != ticket)
                return;     // inzwischen steckt etwas anderes im Slot
            if (r.errorKey.isNotEmpty())
                p->setError (slot, SlotKind::plugin, name, r.file.getFullPathName(), r.errorKey);
            else if (auto* d = choose (r.types))
                p->loadPlugin (slot, *d);
            else
                p->setError (slot, SlotKind::plugin, name, r.file.getFullPathName(), "error.notInstrument");
        });
    }

    void Processor::loadPlugin (int slot, const PluginDescription& d)
    {
        ++loadTicket[(size_t) slot];
        if (createPlugin (slot, d, {}))
            placeNewSound (*this, slot, d.name, [this] (const String& id, float v) { setPlain (id, v); });
    }

    bool Processor::createPlugin (int slot, PluginDescription d, const MemoryBlock& state)
    {
        const auto s = (size_t) slot;
        windows[s] = nullptr;

        if (PluginScanner::isSelf (d))
        {
            engine.setContent (slot, nullptr);
            stored[s] = nullptr;
            setError (slot, SlotKind::plugin, d.name, d.fileOrIdentifier, "error.self");
            return false;
        }

        const bool exists = File::isAbsolutePath (d.fileOrIdentifier) && File (d.fileOrIdentifier).exists();
        if (! exists && ! pluginScanner.findMoved (d))
        {
            engine.setContent (slot, nullptr);
            setError (slot, SlotKind::plugin, d.name, d.fileOrIdentifier, "error.pluginMissing");
            return false;
        }

        String message;
        auto instance = formats.createPluginInstance (d, engine.getSampleRate(), engine.getBlockSize(), message);
        if (instance == nullptr)
        {
            engine.setContent (slot, nullptr);
            setError (slot, SlotKind::plugin, d.name, d.fileOrIdentifier, "error.pluginLoad");
            return false;
        }

        keepLoaded (File (d.fileOrIdentifier));

        // Stereo-Hauptausgang; zusätzliche Ausgänge und Eingänge aus, wenn das Plugin es zulässt
        auto layout = instance->getBusesLayout();
        for (auto& b : layout.inputBuses)
            b = AudioChannelSet::disabled();
        for (int i = 0; i < layout.outputBuses.size(); ++i)
            layout.outputBuses.getReference (i) = i == 0 ? AudioChannelSet::stereo() : AudioChannelSet::disabled();
        if (! instance->setBusesLayout (layout))
        {
            auto simple = instance->getBusesLayout();
            if (! simple.outputBuses.isEmpty())
            {
                simple.outputBuses.getReference (0) = AudioChannelSet::stereo();
                instance->setBusesLayout (simple);
            }
        }

        if (state.getSize() > 0)
            instance->setStateInformation (state.getData(), (int) state.getSize());

        auto& i = infos[s];
        i = {};
        i.kind = SlotKind::plugin;
        i.name = d.name;
        i.path = d.fileOrIdentifier;
        i.hasEditor = true;
        descriptions[s] = d;
        stored[s] = nullptr;

        auto content = std::make_unique<SlotContent>();
        content->plugin = std::move (instance);
        engine.setContent (slot, std::move (content));
        changed();
        return true;
    }

    bool Processor::canLoad (const File& f)
    {
        return SampleData::isSampleFile (f) || f.hasFileExtension ("vst3");
    }

    bool Processor::loadAnyFile (int slot, const File& f)
    {
        if (SampleData::isSampleFile (f))       loadSample (slot, f);
        else if (f.hasFileExtension ("vst3"))   loadPluginFile (slot, f);
        else                                    return false;
        return true;
    }

    void Processor::clearSlot (int slot)
    {
        const auto s = (size_t) slot;
        ++loadTicket[s];
        windows[s] = nullptr;
        engine.setContent (slot, nullptr);
        infos[s] = {};
        stored[s] = nullptr;

        // Der nächste Klang fängt mit Standardwerten an
        const auto prefix = slotId (slot, "");
        for (auto* p : getParameters())
            if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
                if (r->getParameterID().startsWith (prefix) && r->getValue() != r->getDefaultValue())
                {
                    r->beginChangeGesture();
                    r->setValueNotifyingHost (r->getDefaultValue());
                    r->endChangeGesture();
                }
        changed();
    }

    void Processor::retry (int slot)
    {
        const auto s = (size_t) slot;
        if (stored[s] != nullptr)
        {
            const XmlElement copy (*stored[s]);
            restoreSlot (slot, copy);
        }
        else if (infos[s].path.isNotEmpty())
            loadAnyFile (slot, File (infos[s].path));
    }

    void Processor::showPluginEditor (int slot)
    {
        auto* p = pluginIn (slot);
        if (p == nullptr)
            return;
        auto& w = windows[(size_t) slot];
        if (w == nullptr)
            w = std::make_unique<PluginWindow> (*this, slot, *p);
        w->toFront (true);
    }

    void Processor::closePluginEditors()
    {
        for (auto& w : windows)
            w = nullptr;
    }

    //==============================================================================
    std::unique_ptr<XmlElement> Processor::slotXml (int slot)
    {
        const auto s = (size_t) slot;
        if (stored[s] != nullptr)
            return std::make_unique<XmlElement> (*stored[s]);

        const auto& i = infos[s];
        if (i.kind == SlotKind::empty)
            return {};

        auto xml = std::make_unique<XmlElement> ("SLOT");
        xml->setAttribute ("index", slot);
        xml->setAttribute ("name", i.name);
        xml->setAttribute ("path", i.path);
        xml->setAttribute ("kind", i.kind == SlotKind::sample ? "sample" : "plugin");
        if (auto* p = pluginIn (slot))
        {
            xml->addChildElement (descriptions[s].createXml().release());
            MemoryBlock state;
            p->getStateInformation (state);
            xml->createNewChildElement ("STATE")->addTextElement (state.toBase64Encoding());
        }
        return xml;
    }

    void Processor::getStateInformation (MemoryBlock& dest)
    {
        XmlElement root (stateTag);
        root.setAttribute ("version", 1);
        root.setAttribute ("selected", selected);
        root.setAttribute ("player", String (projectId));
        if (isInEnsemble())
        {
            auto* e = root.createNewChildElement ("ENSEMBLE");
            e->setAttribute ("id", String (link->ensemble()));
            e->setAttribute ("leads", leadsEnsemble());
            for (int i = 0; i < numHallFields; ++i)
                e->setAttribute (hallFieldIds[i], hallValue ((HallField) i));
        }

        MemoryBlock parameters;
        pb::Processor::getStateInformation (parameters);
        if (auto xml = getXmlFromBinary (parameters.getData(), (int) parameters.getSize()))
            root.addChildElement (xml.release());

        const ScopedLock sl (pendingLock);
        if (pendingState != nullptr)        // noch nicht eingelesen: unverändert weitergeben
        {
            for (auto* e : pendingState->getChildWithTagNameIterator ("SLOT"))
                root.addChildElement (new XmlElement (*e));
        }
        else
            for (int i = 0; i < numSlots; ++i)
                if (auto xml = slotXml (i))
                    root.addChildElement (xml.release());
        copyXmlToBinary (root, dest);
    }

    void Processor::setStateInformation (const void* data, int size)
    {
        auto root = getXmlFromBinary (data, size);
        if (root == nullptr || ! root->hasTagName (stateTag))
            return;

        if (auto* parameters = root->getChildByName (params.state.getType()))
        {
            MemoryBlock block;
            copyXmlToBinary (*parameters, block);
            const ScopedValueSetter<bool> guard (restoring, true);
            pb::Processor::setStateInformation (block.getData(), (int) block.getSize());
        }

        // Ensemble aus dem Projekt. Läuft dieselbe Instanz schon (Kopie einer Spur), bekommt diese eine eigene Kennung.
        const auto* saved = root->getChildByName ("ENSEMBLE");
        const auto ensemble = saved != nullptr ? (uint64) saved->getStringAttribute ("id").getLargeIntValue() : 0;
        link->leave();
        projectId = (uint64) root->getStringAttribute ("player", "0").getLargeIntValue();
        haveShared = false;
        if (ensemble != 0)
        {
            bool strong = saved->getBoolAttribute ("leads");
            restoredAsLeader = strong;
            restoredAt = Time::getMillisecondCounter();
            auto hall = ownHall();
            for (int i = 0; i < numHallFields; ++i)
                hall.v[i] = (float) saved->getDoubleAttribute (hallFieldIds[i], hall.v[i]);
            lastShared = hall;
            haveShared = true;

            link->join (ensemble, false, hall);
            for (const auto& other : link->players())
                if (! other.self && other.project == projectId && projectId != 0)
                {
                    projectId = EnsembleLink::newEnsembleId();
                    strong = false;
                }
            if (strong)
                link->join (ensemble, true, hall);
            if (leadsEnsemble())
                adoptHall (hall);
        }
        engine.setSeed ((uint32) projectId);

        // Plugins lassen sich nur auf dem Message-Thread laden
        if (isOnMessageThread())
        {
            {
                const ScopedLock sl (pendingLock);
                pendingState = nullptr;
            }
            restoreSlots (*root);
        }
        else
        {
            const ScopedLock sl (pendingLock);
            pendingState = std::move (root);
            triggerAsyncUpdate();
        }
    }

    void Processor::handleAsyncUpdate()
    {
        std::unique_ptr<XmlElement> root;
        {
            const ScopedLock sl (pendingLock);
            root = std::move (pendingState);
        }
        if (root != nullptr)
            restoreSlots (*root);
    }

    void Processor::restoreSlots (const XmlElement& root)
    {
        selected = jlimit (0, numSlots - 1, root.getIntAttribute ("selected", 0));
        std::array<const XmlElement*, numSlots> entries {};
        for (auto* e : root.getChildWithTagNameIterator ("SLOT"))
        {
            const int i = e->getIntAttribute ("index", -1);
            if (isPositiveAndBelow (i, numSlots))
                entries[(size_t) i] = e;
        }

        for (int i = 0; i < numSlots; ++i)
        {
            const auto s = (size_t) i;
            ++loadTicket[s];
            if (entries[s] != nullptr)
            {
                restoreSlot (i, *entries[s]);
                continue;
            }
            windows[s] = nullptr;
            stored[s] = nullptr;
            infos[s] = {};
            engine.setContent (i, nullptr);
        }
        bool solo = false;
        int others = 0;
        link->readOthers (solo, others);
        engine.announceLatency (readSettings(), others);
        setDspLatency (engine.latencySamples());
        ++changeCount;
    }

    /** Ein Slot aus dem Projekt. Die Parameter (Grundton, Platz ...) kommen aus dem Zustand, hier nur der Klang. */
    void Processor::restoreSlot (int slot, const XmlElement& e)
    {
        const auto s = (size_t) slot;
        const auto name = e.getStringAttribute ("name"), path = e.getStringAttribute ("path");
        stored[s] = std::make_unique<XmlElement> (e);       // bleibt, falls etwas fehlt

        if (e.getStringAttribute ("kind") == "sample")
        {
            windows[s] = nullptr;
            String error;
            auto sample = File::isAbsolutePath (path) ? SampleData::load (File (path), error) : nullptr;
            if (sample == nullptr)
            {
                engine.setContent (slot, nullptr);
                setError (slot, SlotKind::sample, name, path, error.isNotEmpty() ? error : String ("error.sampleMissing"));
                return;
            }
            auto content = std::make_unique<SlotContent>();
            content->sample = std::move (sample);
            engine.setContent (slot, std::move (content));
            auto& i = infos[s];
            i = {};
            i.kind = SlotKind::sample;
            i.name = name;
            i.path = path;
            stored[s] = nullptr;
            changed();
            return;
        }

        PluginDescription d;
        auto* description = e.getChildByName ("PLUGIN");
        if (description == nullptr || ! d.loadFromXml (*description))
        {
            // Beim Speichern war das Plugin noch nicht geladen: nur der Pfad ist bekannt
            if (File::isAbsolutePath (path) && File (path).exists())
                loadPluginFile (slot, File (path));
            else
            {
                engine.setContent (slot, nullptr);
                setError (slot, SlotKind::plugin, name, path, "error.pluginMissing");
            }
            return;
        }

        MemoryBlock state;
        if (auto* x = e.getChildByName ("STATE"))
            state.fromBase64Encoding (x->getAllSubText().trim());
        createPlugin (slot, d, state);
    }

    //==============================================================================
    void Processor::timerCallback()
    {
        engine.collectGarbage();
        for (int i = 0; i < numSlots; ++i)
        {
            const float now = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (engine.takePeak (i), -100.0f) + 48.0f) / 48.0f);
            auto& shown = shownLevels[(size_t) i];
            shown = jmax (now, shown - 0.05f);
        }
        updateEnsemble();
        setDspLatency (engine.latencySamples());        // meldet nur Änderungen
    }

    //==============================================================================
    // Ensemble

    void Processor::adoptHall (const EnsembleLink::Hall& h)
    {
        for (int i = 0; i < numHallFields; ++i)
            if (auto* p = params.getParameter (hallFieldIds[i]))
            {
                const float v = p->convertTo0to1 (h.v[i]);
                if (std::abs (v - p->getValue()) > 1.0e-6f)
                    p->setValueNotifyingHost (v);       // ohne Geste: kein Undo-Schritt
            }
    }

    void Processor::setHallValue (HallField f, float plain)
    {
        if (isInEnsemble() && ! leadsEnsemble())
        {
            const auto now = Time::getMillisecondCounter();
            const auto leader = link->leader();
            openHall[(size_t) f] = { true, plain, now, now + giveUpMs, link->requestHall (f, plain), leader };
        }
        else
            setPlain (hallFieldIds[f], plain);
    }

    void Processor::requestMove (uint32_t player, const EnsembleLink::Move& m)
    {
        openMoves.erase (std::remove_if (openMoves.begin(), openMoves.end(), [&] (const OpenMove& o) { return o.player == player && o.move.slot == m.slot; }), openMoves.end());
        if (! isPositiveAndBelow (m.slot, numSlots))
            return;
        const auto number = link->requestMove (player, m);
        const auto now = Time::getMillisecondCounter();
        if (m.last)
            openMoves.push_back ({ player, m, now, now + giveUpMs, number });
    }

    void Processor::checkRequests()
    {
        const auto now = Time::getMillisecondCounter();
        const auto passed = [now] (uint32 t) { return (int32) (now - t) >= 0; };
        const auto near = [] (float a, float b, float tolerance) { return std::abs (a - b) <= tolerance; };

        for (auto it = openMoves.begin(); it != openMoves.end();)
        {
            const EnsembleLink::Player* target = nullptr;
            for (auto& p : players)
                if (p.id == it->player && ! p.self)
                    target = &p;
            const auto& m = it->move;
            bool done = target == nullptr || passed (it->until);
            if (! done)
            {
                const auto& s = target->slots[m.slot];
                auto* volume = params.getParameter (slotId (m.slot, "vol"));
                done = m.stage ? s.section == m.section && near (s.x, m.a, 0.002f) && near (s.y, m.b, 0.002f)
                               : near (s.pan, m.a, 0.011f) && near (volume->convertTo0to1 (s.volumeDb), m.b, 0.01f);
            }
            const auto state = done ? EnsembleLink::Asked::replaced : link->moveRequestState (it->player, it->number, m.slot);
            if (state == EnsembleLink::Asked::replaced)
            {
                it = openMoves.erase (it);
                continue;
            }
            if (state == EnsembleLink::Asked::lost && passed (it->sent + askAgainMs))
            {
                it->number = link->requestMove (it->player, m);
                it->sent = now;
            }
            ++it;
        }

        for (int i = 0; i < numHallFields; ++i)
        {
            auto& o = openHall[(size_t) i];
            if (! o.open)
                continue;
            auto* p = params.getParameter (hallFieldIds[i]);
            const float wanted = p->convertTo0to1 (o.value);
            if (passed (o.until) || near (p->convertTo0to1 (hallValue ((HallField) i)), wanted, 0.002f))
                o.open = false;
            else if (leadsEnsemble())           // inzwischen selbst dran: gleich ausführen
            {
                p->setValueNotifyingHost (wanted);
                o.open = false;
            }
            else if (const auto state = link->hallRequestState (o.number, o.leader, i); state == EnsembleLink::Asked::replaced)
                o.open = false;
            else if (state == EnsembleLink::Asked::lost && passed (o.sent + askAgainMs))
            {
                o.leader = link->leader();
                o.number = link->requestHall (i, o.value);
                o.sent = now;
            }
        }
    }

    void Processor::startEnsemble()
    {
        if (projectId == 0)
            projectId = EnsembleLink::newEnsembleId();
        engine.setSeed ((uint32) projectId);
        restoredAsLeader = false;
        link->join (EnsembleLink::newEnsembleId(), true, ownHall());
        publishPlayer();
        updateEnsemble();
        changed();
    }

    void Processor::joinEnsemble (uint64 id)
    {
        if (projectId == 0)
            projectId = EnsembleLink::newEnsembleId();
        engine.setSeed ((uint32) projectId);
        restoredAsLeader = false;
        haveShared = false;
        link->join (id, false, ownHall());
        publishPlayer();
        updateEnsemble();
        changed();
    }

    void Processor::leaveEnsemble()
    {
        // der Klang bleibt: der geteilte Saal wird der eigene
        EnsembleLink::Hall h;
        const bool follow = ! leadsEnsemble() && link->readHall (h);
        link->leave();
        if (follow)
            adoptHall (h);
        haveShared = restoredAsLeader = false;
        openMoves.clear();
        openHall = {};
        updateEnsemble();
        changed();
    }

    String Processor::playerName() const
    {
        const auto own = params.state.getProperty ("playerName").toString();
        if (own.isNotEmpty())
            return own;
        const SpinLock::ScopedLockType l (trackLock);
        return trackName.isNotEmpty() ? trackName : pb::tr ("ensemble.player");
    }

    void Processor::setPlayerName (const String& n)
    {
        params.state.setProperty ("playerName", n.trim(), nullptr);
        changed();
    }

    void Processor::updateTrackProperties (const TrackProperties& p)
    {
        const SpinLock::ScopedLockType l (trackLock);
        if (p.name.has_value())
            trackName = *p.name;
    }

    void Processor::playNote (int note, bool on)
    {
        const auto scope = keyFifo.write (1);
        scope.forEach ([&] (int i) { keyEvents[(size_t) i] = jlimit (0, 127, note) + (on ? 256 : 0); });
    }

    void Processor::publishPlayer()
    {
        EnsembleLink::Player p;
        p.project = projectId;
        playerName().copyToUTF8 (p.name, sizeof (p.name));
        for (int i = 0; i < numSlots; ++i)
        {
            const auto s = (size_t) i;
            const auto& from = slotParams[s];
            auto& to = p.slots[i];
            to.used = infos[s].kind != SlotKind::empty && infos[s].errorKey.isEmpty() ? 1 : 0;
            to.on = from.on->load() > 0.5f ? 1 : 0;
            to.solo = from.solo->load() > 0.5f ? 1 : 0;
            to.section = (uint8) roundToInt (from.section->load());
            to.x = from.dx->load();
            to.y = from.dy->load();
            to.pan = from.pan->load() / 100.0f;
            to.volumeDb = from.vol->load();
            to.level = shownLevels[s];
            infos[s].name.copyToUTF8 (to.name, sizeof (to.name));
        }
        p.self = true;
        p.id = link->id();
        link->publish (p);
        if (! isInEnsemble())
            players.assign (1, p);
    }

    void Processor::updateEnsemble()
    {
        hallBefore = ownHall();
        publishPlayer();
        if (! isInEnsemble())
            return;

        // Führung: verschwindet der führende Player, übernimmt der dienstälteste
        EnsembleLink::Hall h;
        if (link->takeOverIfNeeded (h))
        {
            // Projekt neu geladen, während die alte Instanz noch lebte: es gilt der Saal aus dem Projekt
            const bool fromProject = restoredAsLeader && Time::getMillisecondCounter() - restoredAt < 10000;
            adoptHall (fromProject ? lastShared : h);
            changed();
        }

        if (leadsEnsemble())
        {
            int field = 0;
            float value = 0.0f;
            while (link->takeHallRequest (field, value))
                if (isPositiveAndBelow (field, (int) numHallFields) && std::isfinite (value))
                    if (auto* p = params.getParameter (hallFieldIds[field]))
                        p->setValueNotifyingHost (p->convertTo0to1 (value));
            link->setHall (ownHall());
        }
        if (link->readHall (h))
        {
            lastShared = h;
            haveShared = true;
        }

        EnsembleLink::Move m;
        if (link->takeMove (m))
            applyMove (m);
        else if (movingDrag != 0 && Time::getMillisecondCounter() - movedAt > 1500)
            endMove();
        players = link->players();
        checkRequests();
    }

    /** Ein anderer Player verschiebt eine Gruppe von hier: ein Zug = ein Undo-Schritt. */
    void Processor::applyMove (const EnsembleLink::Move& m)
    {
        if (! isPositiveAndBelow (m.slot, numSlots) || ! std::isfinite (m.a) || ! std::isfinite (m.b))
            return;
        if (movingDrag != m.drag)
        {
            endMove();
            movingDrag = m.drag;
            moving = m;
            const auto begin = [&] (const char* n)
            {
                if (auto* p = params.getParameter (slotId (m.slot, n)))
                    p->beginChangeGesture();
            };
            if (m.stage) { begin ("section"); begin ("dx"); begin ("dy"); }
            else         { begin ("pan"); begin ("vol"); }
        }
        movedAt = Time::getMillisecondCounter();
        const auto set = [&] (const char* n, float plain)
        {
            if (auto* p = params.getParameter (slotId (m.slot, n)))
                p->setValueNotifyingHost (p->convertTo0to1 (plain));
        };
        if (m.stage)
        {
            set ("section", (float) jlimit (0, numSections - 1, m.section));
            set ("dx", m.a);
            set ("dy", m.b);
        }
        else
        {
            set ("pan", m.a * 100.0f);
            if (auto* p = params.getParameter (slotId (m.slot, "vol")))
                p->setValueNotifyingHost (jlimit (0.0f, 1.0f, m.b));
        }
        if (m.last)
            endMove();
    }

    void Processor::endMove()
    {
        if (movingDrag == 0)
            return;
        movingDrag = 0;
        const auto end = [&] (const char* n)
        {
            if (auto* p = params.getParameter (slotId (moving.slot, n)))
                p->endChangeGesture();
        };
        if (moving.stage) { end ("section"); end ("dx"); end ("dy"); }
        else              { end ("pan"); end ("vol"); }
    }

    //==============================================================================
    bool Processor::isPresetParameter (const String& id) const
    {
        return ! (id.startsWithChar ('s') && CharacterFunctions::isDigit (id[1]));
    }

    bool Processor::isControlActive (const String& id) const
    {
        const bool orchestra = hallValue (fieldMode) > 0.5f;
        if (id == "htime")  return global.timeOn->load() > 0.5f;
        if (id == "hvel")   return global.velOn->load() > 0.5f;
        if (id == "layout" || id == "hall" || id == "size" || id == "decay" || id == "distance" || id == "amount" || id == "listener")
            return orchestra;
        if (id.endsWith ("_pan"))
            return ! orchestra;
        return true;
    }

    std::vector<pb::Preset> Processor::getFactoryPresets() const
    {
        // mode, layout, hall: Reihenfolge der Auswahl; Größe, Nachhall und Hallanteil in Prozent
        return {
            { "preset.cat.stereo", "preset.tight",      { { "htime", 5 },  { "hvel", 6 } } },
            { "preset.cat.stereo", "preset.natural",    { { "htime", 14 }, { "hvel", 14 } } },
            { "preset.cat.stereo", "preset.loose",      { { "htime", 30 }, { "hvel", 25 } } },
            { "preset.cat.stereo", "preset.machine",    { { "hton", 0 },   { "hvon", 0 } } },

            { "preset.cat.orchestra", "preset.symphony",   { { "mode", 1 }, { "htime", 16 }, { "hvel", 14 } } },
            { "preset.cat.orchestra", "preset.vienna",     { { "mode", 1 }, { "layout", 1 }, { "htime", 16 }, { "hvel", 14 }, { "distance", 7 } } },
            { "preset.cat.orchestra", "preset.scoring",    { { "mode", 1 }, { "hall", 3 }, { "htime", 12 }, { "hvel", 12 }, { "distance", 3 }, { "amount", 40 } } },
            { "preset.cat.orchestra", "preset.cathedral",  { { "mode", 1 }, { "hall", 2 }, { "size", 130 }, { "htime", 20 }, { "hvel", 14 }, { "distance", 9 }, { "amount", 60 } } },

            { "preset.cat.small", "preset.chamber",     { { "mode", 1 }, { "layout", 2 }, { "hall", 4 }, { "htime", 11 }, { "hvel", 12 }, { "distance", 4 }, { "amount", 45 } } },
            { "preset.cat.small", "preset.quartet",     { { "mode", 1 }, { "layout", 3 }, { "hall", 4 }, { "size", 80 }, { "htime", 9 }, { "hvel", 12 }, { "distance", 3 }, { "amount", 40 } } },
            { "preset.cat.small", "preset.openAir",     { { "mode", 1 }, { "layout", 2 }, { "hall", 6 }, { "htime", 15 }, { "hvel", 15 }, { "distance", 6 } } },
        };
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()      { return new ens::Processor(); }
