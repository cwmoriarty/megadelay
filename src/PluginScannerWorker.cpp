#include <juce_audio_utils/juce_audio_utils.h>
#if HAS_CLAP_JUCE_EXTENSIONS
 #include "ClapHostFormat.h"
#endif

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

#if JUCE_WINDOWS
 #include <windows.h>
#elif JUCE_MAC || JUCE_LINUX
 #include <csignal>
#endif

namespace
{
bool isDisallowedMegaDelay (const juce::String& text)
{
    return text.containsIgnoreCase ("MegaDelay")
        || text.containsIgnoreCase ("Mdly,Cwma");
}

bool isDisallowedDescription (const juce::PluginDescription& d)
{
    return isDisallowedMegaDelay (d.name)
        || isDisallowedMegaDelay (d.descriptiveName)
        || isDisallowedMegaDelay (d.fileOrIdentifier)
        || (d.manufacturerName.equalsIgnoreCase ("CWMFX") && d.name.containsIgnoreCase ("MegaDelay"));
}

bool writeResultsXml (const juce::File& outFile,
                      const juce::OwnedArray<juce::PluginDescription>& results)
{
    juce::XmlElement root ("MegaDelayScanResult");
    root.setAttribute ("status", "ok");
    root.setAttribute ("count", results.size());

    for (const auto* desc : results)
    {
        if (desc == nullptr || isDisallowedDescription (*desc))
            continue;
        if (auto descXml = desc->createXml())
            root.addChildElement (descXml.release());
    }

    const auto xmlText = root.toString();
    if (outFile == juce::File())
    {
        std::cout << "\n<<<MEGADELAY_SCAN_XML_BEGIN>>>\n"
                  << xmlText.toStdString()
                  << "\n<<<MEGADELAY_SCAN_XML_END>>>\n"
                  << std::flush;
        return true;
    }

    outFile.getParentDirectory().createDirectory();
    return outFile.replaceWithText (xmlText);
}
} // namespace

int main (int argc, char* argv[])
{
   #if JUCE_WINDOWS
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
   #elif JUCE_MAC || JUCE_LINUX
    std::signal (SIGPIPE, SIG_IGN);
   #endif

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    juce::File outFile;
    juce::String formatName;
    juce::String targetPath;
    bool testCrash = false;
    bool testHang = false;
    int testHangMs = 30000;
    bool testEchoDummy = false;
    juce::String dummyName = "DummyOutOfProcessFX";

    for (int i = 0; i < args.size(); ++i)
    {
        const auto& a = args[i];
        if (a == "--out" && i + 1 < args.size())
        {
            outFile = juce::File (args[++i]);
        }
        else if (a == "--scan" && i + 2 < args.size())
        {
            formatName = args[++i];
            targetPath = args[++i];
        }
        else if (a == "--scan-any" && i + 1 < args.size())
        {
            formatName = "*";
            targetPath = args[++i];
        }
        else if (a == "--test-crash")
        {
            testCrash = true;
        }
        else if (a == "--test-hang")
        {
            testHang = true;
            if (i + 1 < args.size() && ! args[i + 1].startsWith ("--"))
                testHangMs = juce::jlimit (100, 60000, args[++i].getIntValue());
        }
        else if (a == "--test-echo-dummy")
        {
            testEchoDummy = true;
            if (i + 1 < args.size() && ! args[i + 1].startsWith ("--"))
                dummyName = args[++i];
        }
    }

    if (testCrash)
    {
        std::_Exit (139);
    }

    if (testHang)
    {
        int remaining = testHangMs;
        while (remaining > 0)
        {
            const int slice = juce::jmin (25, remaining);
            std::this_thread::sleep_for (std::chrono::milliseconds (slice));
            remaining -= slice;
        }
        return 0;
    }

    if (testEchoDummy)
    {
        juce::OwnedArray<juce::PluginDescription> dummy;
        auto* d = new juce::PluginDescription();
        d->name = dummyName;
        d->descriptiveName = "com.sandbox.test." + dummyName;
        d->pluginFormatName = "CLAP";
        d->category = "Effect";
        d->manufacturerName = "SandboxTest";
        d->version = "1.0.0";
        d->fileOrIdentifier = targetPath.isNotEmpty() ? targetPath : "dummy-test.clap";
        d->uniqueId = 0x12345678;
        d->deprecatedUid = d->uniqueId;
        d->isInstrument = false;
        d->numInputChannels = 2;
        d->numOutputChannels = 2;
        dummy.add (d);
        return writeResultsXml (outFile, dummy) ? 0 : 2;
    }

    if (targetPath.isEmpty())
        return 1;

    if (isDisallowedMegaDelay (targetPath))
    {
        juce::OwnedArray<juce::PluginDescription> empty;
        return writeResultsXml (outFile, empty) ? 0 : 2;
    }

    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::AudioPluginFormatManager formatManager;
    juce::addDefaultFormatsToManager (formatManager);
   #if HAS_CLAP_JUCE_EXTENSIONS
    formatManager.addFormat (std::make_unique<megadelay::ClapHostPluginFormat>());
   #endif

    juce::OwnedArray<juce::PluginDescription> results;
    const bool scanAny = (formatName.isEmpty() || formatName == "*");

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* fmt = formatManager.getFormat (i);
        if (fmt == nullptr || ! fmt->canScanForPlugins())
            continue;

        if (! scanAny && ! fmt->getName().equalsIgnoreCase (formatName))
            continue;

        if (scanAny && ! fmt->fileMightContainThisPluginType (targetPath))
            continue;

        fmt->findAllTypesForFile (results, targetPath);
        if (! scanAny)
            break;
    }

    return writeResultsXml (outFile, results) ? 0 : 2;
}
