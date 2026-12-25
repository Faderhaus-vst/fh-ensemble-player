// Bilder der Oberfläche, mit gefüllten Slots (nicht Teil des Plugins):
//
//   PbEnsemblePlayerShots.exe <Ordner> [.vst3 für einen Slot oder -] [Breite]
//
// Sprache über PB_LANG=en|de.

#include "../Source/Processor.h"
#include "../Source/Ui/StageCanvas.h"
#include "DesignSystem.h"
#include "../Tests/Pump.h"

using namespace juce;

namespace
{
    void writeTone (const File& f, double hz)
    {
        AudioBuffer<float> b (2, 44100);
        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, i, 0.3f * (float) std::sin (MathConstants<double>::twoPi * hz * i / 44100.0));
        f.deleteFile();
        WavAudioFormat wav;
        auto stream = std::make_unique<FileOutputStream> (f);
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100.0, 2, 16, {}, 0));
        stream.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    void set (ens::Processor& p, const String& id, float plain)
    {
        auto* x = p.params.getParameter (id);
        x->setValueNotifyingHost (x->convertTo0to1 (plain));
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
        return 2;
    ScopedJuceInitialiser_GUI gui;
    const File folder (File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1])));
    folder.createDirectory();
    const auto tones = File::getSpecialLocation (File::tempDirectory).getChildFile ("FhEnsemblePlayerShots");
    tones.createDirectory();
    setVariable ("FH_PLUGIN_LIST", tones.getChildFile ("plugins.xml").getFullPathName());

    setVariable ("FH_PLUGIN_SCAN", builtScanner().getFullPathName());

    ens::Processor::linkNameForTests() = "FhEnsemblePlayerShots";
    const char* names[] = { "Violins 1 Sustain A4", "Violins 2 Sustain A4", "Viola Section D4", "Cello Legato A2", "Contrabass E1",
                            "Flute and Oboe C5", "French Horn F3", "Trumpet and Trombone Bb3", "Timpani and Drum C2", "Harp G3", "Choir Aah C4" };
    struct View { const char* name; int count, layout, hall, angle; bool orchestra; };
    const View views[] = { { "leer", 0, 0, 0, 0, true }, { "saal", 11, 0, 0, 0, true }, { "deutsch-kirche", 11, 1, 2, 0, true }, { "kammer", 11, 2, 4, 1, true },
                           { "quartett", 4, 3, 0, 0, true }, { "panorama", 11, 0, 3, 0, false }, { "plan", 11, 0, 0, 5, true }, { "plan-deutsch", 11, 1, 0, 5, true },
                           { "pult", 11, 0, 1, 2, true }, { "ensemble", 5, 0, 0, 0, true }, { "club-huellkurve", 11, 0, 5, 3, true } };
    const int width = argc > 3 ? atoi (argv[3]) : 1440;

    for (const auto& v : views)
    {
        ens::Processor p, second;
        for (auto* q : { &p, &second })
        {
            q->setPlayConfigDetails (0, 2, 48000.0, 512);
            q->prepareToPlay (48000.0, 512);
        }
        const auto fill = [&] (ens::Processor& q, int from, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto f = tones.getChildFile (String (names[from + i]) + ".wav");
                writeTone (f, 220.0);
                q.loadSample (i, f);
                set (q, ens::Processor::slotId (i, "pan"), (float) ((i * 37) % 160 - 80));
                set (q, ens::Processor::slotId (i, "vol"), -2.0f * (float) (i % 6));
            }
        };
        fill (p, 0, v.count);
        p.selectSlot (jmin (3, jmax (0, v.count - 1)));
        set (p, "mode", v.orchestra ? 1.0f : 0.0f);
        set (p, "layout", (float) v.layout);
        set (p, "hall", (float) v.hall);
        if (String (v.name) == "ensemble")
        {
            fill (second, 5, 5);
            p.setPlayerName ("Strings");
            second.setPlayerName ("Winds");
            p.startEnsemble();
            second.joinEnsemble (p.getLink().ensemble());
        }
        if (String (v.name) == "panorama")
        {
            p.loadSample (11, tones.getChildFile ("Lost Violin.wav"));      // gibt es nicht: Fehlerzeile
            if (argc > 2 && String (argv[2]) != "-")
            {
                p.loadPluginFile (3, File (String::fromUTF8 (argv[2])));
                const auto end = Time::getMillisecondCounter() + 40000u;
                while (p.slotInfo (3).loading && Time::getMillisecondCounter() < end)
                    pumpMessages (20);
            }
        }
        pumpMessages (150);

        p.params.state.setProperty ("windowWidth", width, nullptr);
        std::unique_ptr<AudioProcessorEditor> editor (p.createEditorAndMakeActive());
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0);
        AudioBuffer<float> b (2, 512);
        for (int i = 0; i < 40; ++i)
        {
            p.processBlock (b, midi);
            if (i == 0) midi.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0);
            second.processBlock (b, midi);
            midi.clear();
        }
        ens::Processor::showForShots (*editor, v.angle, String (v.name) == "club-huellkurve" ? 1 : 0);
        for (int i = 0; i < 6; ++i)
        {
            p.processBlock (b, midi);
            second.processBlock (b, midi);
            pumpMessages (60);
        }
        if (auto* stage = ens::Processor::stageOf (*editor))
            stage->waitForImage (5000);
        pumpMessages (80);

        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const auto file = folder.getChildFile (String (v.name) + ".png");
        file.deleteFile();
        {
            FileOutputStream out (file);
            PNGImageFormat().writeImageToStream (image, out);
        }
        p.editorBeingDeleted (editor.get());
        editor = nullptr;
        std::printf ("%s\n", file.getFullPathName().toRawUTF8());
    }
    return 0;
}
