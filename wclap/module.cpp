/*
    Midi Transposer as module.wasm: the original's processor, wrapped by the kit's plugin.cpp. MIDITRANSPOSER_HEADLESS leaves out
    the editor, which is ui.wasm (editor.cpp). sync.h lists what the two exchange beside parameters and states.
*/

#include "sync.h"

#include "processor/PluginProcessor.h"

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

namespace
{
using namespace midi_transposer_sync;

/** Runs on the main thread, while the audio thread may be processing. */
struct Page final : wclap_juce::PageExtension
{
    void receive (juce::AudioProcessor& processor, std::uint8_t type, const void* payload, std::size_t size) override
    {
        if (type == kFile)
            getFiles (processor).receive (payload, size);
    }

    void opened() override
    {
        if (files != nullptr)
            files->forget();
        justOpened = sendingFiles = true;
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        if (sendingFiles && getFiles (processor).sendChanges ([&] (const auto& frame)
                                                              { send (kFile, frame.data(), frame.size()); },
                                                              1 << 20))
        {
            sendingFiles = false;
            send (kFiles, nullptr, 0);
        }

        const std::int32_t note = static_cast<MidiTransposerAudioProcessor&> (processor).getMidiProcessor().getLastNoteOn();
        if (std::exchange (justOpened, false) || note != sentNote)
        {
            sentNote = note;
            send (kNote, &note, sizeof (note));
        }
    }

private:
    wclap_juce::FileSync& getFiles (juce::AudioProcessor& processor)
    {
        if (files == nullptr)
            files = std::make_unique<wclap_juce::FileSync> (static_cast<MidiTransposerAudioProcessor&> (processor).getPresetManager().getPresetPath());
        return *files;
    }

    std::unique_ptr<wclap_juce::FileSync> files;
    std::int32_t sentNote = -1;
    bool justOpened = false, sendingFiles = false;
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<Page>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_NOTE_EFFECT, nullptr };

    static const PluginInfo info {
        "com.stfufane.miditransposer", // the original has no CLAP id
        "Midi Transposer",
        "Stfufane",
        "https://github.com/stfufane/Midi-Transposer",
        JucePlugin_VersionString,
        "Maps a chord to each note of the octave, with an arpeggiator",
        features,
        "/ui/index.html",
        741,
        442
    };

    return info;
}
