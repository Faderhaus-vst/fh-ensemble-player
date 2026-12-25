#include "KeepLoaded.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
#endif

namespace ens
{
    void keepLoaded (const juce::File& vst3)
    {
       #ifdef _WIN32
        // Bundle: <Name>.vst3/Contents/x86_64-win/<Name>.vst3, sonst die Datei selbst
        const auto file = vst3.isDirectory() ? vst3.getChildFile ("Contents/x86_64-win").getChildFile (vst3.getFileName()) : vst3;
        HMODULE module = nullptr;
        GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_PIN, file.getFullPathName().toWideCharPointer(), &module);
       #else
        juce::ignoreUnused (vst3);
       #endif
    }
}
