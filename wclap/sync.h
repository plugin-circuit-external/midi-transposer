// What the editor (ui.wasm) and the plugin (module.wasm) exchange beside parameters and states, as frames of the kit's protocol.
#pragma once

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

namespace midi_transposer_sync
{
enum Type : std::uint8_t
{
    kFile = juce::webclap::protocol::firstPluginType, // both ways: a preset of the user, see file_sync.h
    kFiles,                                           // to the editor: that were all
    kNote                                             // to the editor: i32, the key that is played, -1 for none
};
} // namespace midi_transposer_sync
