// FhPluginScan - öffnet EINE VST3-Datei und schreibt ihre Plugins als XML. Liegt im Bundle von FH Ensemble Player
// und wird von dort gestartet (PluginScanner). Stürzt die Datei ab, endet nur dieses Programm.
//
//   FhPluginScan <Datei.vst3> <Antwort.xml>
//
// Exit-Code 0 = Antwort geschrieben (auch wenn die Datei kein Plugin enthält).

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#ifdef _WIN32
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace
{
   #ifdef _WIN32
    LONG WINAPI quietCrash (EXCEPTION_POINTERS*)
    {
        TerminateProcess (GetCurrentProcess(), 3);     // kein Fehlerfenster von Windows
        return EXCEPTION_EXECUTE_HANDLER;
    }
   #endif

    bool scan (const juce::String& plugin, const juce::String& answer)
    {
        juce::XmlElement xml ("SCAN");
        juce::VST3PluginFormatHeadless format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, plugin);
        for (auto* d : found)
            xml.addChildElement (d->createXml().release());
        return xml.writeTo (juce::File (answer));
    }
}

int main (int argc, char** argv)
{
    // Am Ende ohne Aufräumen beenden: manche Plugins stürzen erst beim Entladen ab, die Antwort ist da schon geschrieben
   #ifdef _WIN32
    juce::ignoreUnused (argc, argv);
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter (quietCrash);

    // Pfade als Unicode (argv wäre in der Codepage des Systems)
    int count = 0;
    auto* wide = CommandLineToArgvW (GetCommandLineW(), &count);
    if (wide == nullptr || count < 3)
        return 2;
    const juce::String plugin (wide[1]), answer (wide[2]);
    LocalFree (wide);

    juce::ScopedJuceInitialiser_GUI juceRuntime;
    if (! scan (plugin, answer))
        return 4;
    TerminateProcess (GetCurrentProcess(), 0);
   #else
    if (argc < 3)
        return 2;
    juce::ScopedJuceInitialiser_GUI juceRuntime;
    if (! scan (juce::String::fromUTF8 (argv[1]), juce::String::fromUTF8 (argv[2])))
        return 4;
    _exit (0);
   #endif
    return 0;
}
