// Geschwindigkeit und Probebilder der 3D-Bühne (nicht Teil des Plugins):
//
//   PbEnsemblePlayerStageBench.exe <Ordner> [Breite Höhe]
//   PbEnsemblePlayerStageBench.exe --look <Ordner> [Saal]     Säle aus vielen Blickwinkeln

#include "../Source/View3d/StageRenderer.h"
#include <cstdio>

using namespace juce;
using namespace ens;
using namespace ens::v3;

static void write (const Image& image, const File& f)
{
    f.deleteFile();
    FileOutputStream out (f);
    PNGImageFormat().writeImageToStream (image, out);
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File folder (File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "shots/3d"));
    if (argc < 2 || String (argv[1]) != "--look")
        folder.createDirectory();
    const int w = argc > 3 ? atoi (argv[2]) : 773, h = argc > 3 ? atoi (argv[3]) : 357;

    StageState full;
    full.slots.resize (12);
    full.levels.assign (12, 0.0f);
    for (int i = 0; i < 11; ++i)
    {
        full.slots[(size_t) i].shown = true;
        full.slots[(size_t) i].section = i + 1;
    }
    full.selected = 3;

    const char* halls[] = { "concert", "auditorium", "church", "scoring", "chamber", "club", "openair" };
    const char* views[] = { "hall", "side", "podium", "stage", "top" };
    StageRenderer r;
    Image image;

    // --look <Ordner>: jeder Saal aus vielen Blickwinkeln, als Bogen mit 12 Bildern
    if (argc > 2 && String (argv[1]) == "--look")
    {
        const File out (File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        out.createDirectory();
        constexpr int cw = 640, ch = 296;
        for (int i = 0; i < numHalls; ++i)
        {
            if (argc > 3 && String (argv[3]) != halls[i])
                continue;
            Image sheet (Image::RGB, cw * 3, ch * 4, true, SoftwareImageType());
            const View looks[] = { viewOf (Angle::hall, 0, false), viewOf (Angle::side, 0, false), viewOf (Angle::podium, 0, false),
                                   viewOf (Angle::stage, 0, false), viewOf (Angle::top, 0, false), { { 11.6f, 7.6f, 12 }, { -.4f, 1.6f, -3 }, 40 },
                                   { { 0, 3, 26 }, { 0, 8, -8 }, 60 }, { { -9, 4, 8 }, { -13, 6, -8 }, 60 }, { { 9, 3, 4 }, { 13, 7, -10 }, 65 },
                                   { { 0, 6, -11 }, { 0, 8, 30 }, 65 }, { { 0, 9, 16 }, { -14, 13, 4 }, 65 }, { { 6, 20, 14 }, { 0, 4, -6 }, 60 } };
            for (int k = 0; k < 12; ++k)
            {
                auto s = full;
                s.hall = i;
                s.selected = -1;
                s.layout = k % numLayouts;
                s.panorama = k == 11;
                s.view = looks[k];
                r.render (s, cw, ch, k % 2 + 1, image);     // mit und ohne Kantenglättung
                Graphics g (sheet);
                g.drawImageAt (image, k % 3 * cw, k / 3 * ch);
            }
            write (sheet, out.getChildFile (String (halls[i]) + ".png"));
        }
        return 0;
    }

    for (int i = 0; i < numHalls; ++i)
    {
        auto s = full;
        s.hall = i;
        s.selected = -1;
        s.view = viewOf (Angle::hall, s.layout, false);
        const double t = Time::getMillisecondCounterHiRes();
        r.render (s, w, h, 2, image);
        std::printf ("Saal %-11s alles neu %6.1f ms (Schatten %.1f, Saal %.1f, Figuren %.1f), %d Musiker, %d Flächen\n", halls[i], Time::getMillisecondCounterHiRes() - t,
                     r.timing().shadow, r.timing().hall, r.timing().still, r.timing().musicians, r.timing().polys);
        write (image, folder.getChildFile (String ("saal-") + halls[i] + ".png"));
        {
            // kleine Bilder für die Saal-Auswahl: 2-mal so groß wie gezeigt, damit sie scharf bleiben
            Image small;
            s.view = { { 0, 7.0f, 17.0f }, { 0, 3.0f, -3.4f }, 42 };
            r.render (s, 624, 296, 2, small);
            const auto f = folder.getChildFile (String ("thumb-") + halls[i] + ".jpg");
            f.deleteFile();
            FileOutputStream out (f);
            JPEGImageFormat jpeg;
            jpeg.setQuality (0.86f);
            jpeg.writeImageToStream (small.rescaled (312, 148, Graphics::highResamplingQuality), out);
        }
    }
    for (int i = 0; i < (int) Angle::count; ++i)
    {
        auto s = full;
        s.view = viewOf ((Angle) i, s.layout, false);
        s.showConductor = (Angle) i != Angle::podium;
        r.render (s, w, h, 2, image);
        write (image, folder.getChildFile (String ("blick-") + views[i] + ".png"));
    }
    for (int l = 1; l < numLayouts; ++l)
    {
        auto s = full;
        s.layout = l;
        if (l == layoutQuartet)
            for (int i = 4; i < 11; ++i)
                s.slots[(size_t) i].shown = false;
        s.view = viewOf (Angle::hall, l, false);
        r.render (s, w, h, 2, image);
        write (image, folder.getChildFile ("aufstellung-" + String (l) + ".png"));
    }

    const auto measure = [&] (const char* name, int samples, const std::function<void (StageState&, int)>& change)
    {
        auto s = full;
        s.view = viewOf (Angle::hall, s.layout, false);
        r.render (s, w, h, samples, image);
        std::vector<double> ms;
        for (int i = 0; i < 120; ++i)
        {
            s.time = (float) i / 30.0f;
            change (s, i);
            const double t = Time::getMillisecondCounterHiRes();
            r.render (s, w, h, samples, image);
            ms.push_back (Time::getMillisecondCounterHiRes() - t);
        }
        std::sort (ms.begin(), ms.end());
        std::printf ("%-34s %dx%d x%d: Mitte %5.1f ms, langsamste 5 %% ab %5.1f ms  (%.0f Bilder/s)\n", name, w, h, samples, ms[60], ms[114], 1000.0 / ms[60]);
    };
    for (int samples : { 2, 1 })
    {
        measure ("eine Gruppe spielt", samples, [] (StageState& s, int) { s.levels[3] = 0.8f; });
        measure ("alle spielen", samples, [] (StageState& s, int) { std::fill (s.levels.begin(), s.levels.end(), 0.8f); });
        measure ("Kamera dreht, alle spielen", samples, [] (StageState& s, int i) { std::fill (s.levels.begin(), s.levels.end(), 0.8f); s.view.pos.x = 8.0f * std::sin ((float) i * 0.05f); });
        measure ("Gruppe wird verschoben", samples, [] (StageState& s, int i) { s.slots[3].offset = { 0.2f * std::sin ((float) i * 0.1f), 0.0f }; });
    }
    return 0;
}
