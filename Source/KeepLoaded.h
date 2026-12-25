#pragma once

#include <juce_core/juce_core.h>

namespace ens
{
    /** Hält die Programmdatei eines geladenen VST3 bis zum Ende der DAW im Speicher (Windows).
        Manche Plugins räumen beim Entladen noch Grafik auf; Windows bleibt dabei für immer stehen und mit ihm die DAW.
        Die Instanzen selbst werden normal gelöscht. */
    void keepLoaded (const juce::File& vst3);
}
