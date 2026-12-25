#pragma once

// Nachrichten abarbeiten, während ein Test wartet (JUCE erlaubt keine eigenen Nachrichtenschleifen mehr),
// und Umgebungsvariablen setzen.

#include <juce_events/juce_events.h>
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef near
 #undef far
 #undef small
#elif defined (__APPLE__)
 // nur diese zwei Namen: der ganze Header brächte einen zweiten Typ "Point" mit
 extern "C" const struct __CFString* const kCFRunLoopDefaultMode;
 extern "C" int CFRunLoopRunInMode (const struct __CFString*, double, unsigned char);
#else
 namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

inline void pumpMessages (int milliseconds)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + milliseconds;
    do
    {
       #ifdef _WIN32
        MSG m;
        while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage (&m);
            DispatchMessageW (&m);
        }
       #elif defined (__APPLE__)
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.002, false);
       #else
        while (juce::Time::getMillisecondCounterHiRes() < end && juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
       #endif
        juce::Thread::sleep (2);
    }
    while (juce::Time::getMillisecondCounterHiRes() < end);
}

inline void setVariable (const char* name, const juce::String& value)
{
   #ifdef _WIN32
    _putenv_s (name, value.toRawUTF8());
    ::SetEnvironmentVariableW (juce::String (name).toWideCharPointer(), value.toWideCharPointer());
   #else
    setenv (name, value.toRawUTF8(), 1);
   #endif
}

/** FhPluginScan neben den Testprogrammen: Windows <build>/Release/<Test>, sonst <build>/<Test>. */
inline juce::File builtScanner()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
   #ifdef _WIN32
    return folder.getParentDirectory().getChildFile ("FhPluginScan_artefacts/Release/FhPluginScan.exe");
   #else
    return folder.getChildFile ("FhPluginScan_artefacts/Release/FhPluginScan");
   #endif
}
