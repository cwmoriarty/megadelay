#pragma once

#include <juce_core/juce_core.h>

#if HAS_CLAP_JUCE_EXTENSIONS
const void* JUCE_CALLTYPE clapJuceExtensionCustomFactory (const char* factory_id);
#endif
