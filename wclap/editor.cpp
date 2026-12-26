/*
    Midi Transposer's editor as ui.wasm.

    The original editor runs on the original's processor, which never plays here. The kit's bridge carries the parameters. The
    name of the preset, the note that is edited and the editor's size are only in the plugin's state, and the plugin tells nobody
    when they change: sendStateIfChanged() notices it. The editor reads them when it is made, so it is made anew when the host
    loads a state that has others. sync.h lists the rest.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "BinaryData.h"
#include "WebFonts.h"
#include "gui/PluginEditor.h"
#include "sync.h"

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send)
        host.send (HEAPU8.slice (data, data + size));
});

namespace
{
using namespace midi_transposer_sync;

void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

/** What the state has beside parameters. */
struct Settings
{
    explicit Settings (MidiTransposerAudioProcessor& p)
        : width (p.getUISettings().width), height (p.getUISettings().height), note (p.getUISettings().lastNoteIndex), preset (p.getPresetManager().getCurrentPreset())
    {
    }

    bool operator== (const Settings&) const = default;

    int width, height, note;
    juce::String preset;
};

struct App final
{
    explicit App (double ratio) : pixelRatio (ratio) {}

    void start()
    {
        const juce::File folder (CONFIG_FOLDER);
        folder.createDirectory();
        folder.getChildFile ("colors.json").replaceWithData (BinaryData::colors_json, (size_t) BinaryData::colors_jsonSize);
        folder.getChildFile ("positions.json").replaceWithData (BinaryData::positions_json, (size_t) BinaryData::positions_jsonSize);

        processor = std::make_unique<MidiTransposerAudioProcessor>();
        files = std::make_unique<wclap_juce::FileSync> (processor->getPresetManager().getPresetPath());
        known = std::make_unique<Settings> (*processor);

        bridge = std::make_unique<juce::webclap::ProcessorBridge> (*processor, sendToHost);
        bridge->onRemoteState = [this] { stateLoaded = true; };
        bridge->onPluginFrame = [this] (auto type, const auto* payload, auto size)
        { receive (type, payload, size); };
        bridge->sendHello();
    }

    int frame (double timeMs)
    {
        if (startTime < 0)
            startTime = timeMs;

        const auto otherSettings = std::exchange (stateLoaded, false) && ! (*known == Settings (*processor));
        if (otherSettings)
            known = std::make_unique<Settings> (*processor);

        // Without an answer from the module after a second, it shows the defaults
        if (editor == nullptr ? (bridge->getSnapshotsReceived() > 0 && filesReceived) || timeMs - startTime > 1000.0
                              : otherSettings || std::exchange (listChanged, false))
            createEditor();

        const auto changed = juce::webclap::tick (timeMs);

        if (editor != nullptr)
        {
            followSize();
            sendStateIfChanged();
        }
        files->sendChanges ([this] (const auto& f)
                            { bridge->sendPluginFrame (kFile, f.data(), f.size()); },
                            4 << 20);
        bridge->flush();
        return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
    }

    std::unique_ptr<MidiTransposerAudioProcessor> processor;
    std::unique_ptr<juce::webclap::ProcessorBridge> bridge;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    double pixelRatio;

private:
    void createEditor()
    {
        if (editor != nullptr)
        {
            processor->editorBeingDeleted (editor.get()); // as a plugin wrapper does
            editor.reset();
        }

        listChanged = false;
        editor.reset (processor->createEditorIfNeeded());
        editor->setTopLeftPosition (0, 0);
        lastWidth = editor->getWidth();
        lastHeight = editor->getHeight();
        known = std::make_unique<Settings> (*processor); // it has stored its size
        juce::webclap::setDesktop (lastWidth, lastHeight, pixelRatio);

        editor->addToDesktop (0);
        editor->setVisible (true);
        bridge->sendResize (lastWidth, lastHeight);
    }

    void followSize()
    {
        if (editor->getWidth() == lastWidth && editor->getHeight() == lastHeight)
            return;

        lastWidth = editor->getWidth();
        lastHeight = editor->getHeight();
        bridge->sendResize (lastWidth, lastHeight);
    }

    void sendStateIfChanged()
    {
        const Settings now (*processor);
        if (*known == now || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
            return;

        *known = now;
        processor->updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
    }

    void receive (juce::uint8 type, const juce::uint8* payload, size_t size)
    {
        if (type == kFile)
        {
            files->receive (payload, size);
            listChanged = filesReceived;
        }
        else if (type == kFiles)
        {
            filesReceived = listChanged = true; // the list is read when the editor is made
        }
        else if (std::int32_t note = -1; type == kNote && size == sizeof (note))
        {
            std::memcpy (&note, payload, sizeof (note));
            processor->getMidiProcessor().setLastNoteOn (note);
        }
    }

    std::unique_ptr<wclap_juce::FileSync> files;
    std::unique_ptr<Settings> known;
    bool stateLoaded = false, filesReceived = false, listChanged = false;
    int lastWidth = 0, lastHeight = 0;
    double startTime = -1.0;
};

std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInitialiser;
App* app = nullptr;
} // namespace

extern "C"
{
    EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
    {
        juce::webclap::setScreenSize (width, height);
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
    {
        if (app != nullptr)
            return 1;

        juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
        juce::webclap::registerFont (WebFonts::DejaVuSansBold_ttf, (size_t) WebFonts::DejaVuSansBold_ttfSize);
        juce::webclap::setDesktop (16, 16, pixelRatio);

        juceInitialiser = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
        app = new App (pixelRatio);
        app->start();
        return 1;
    }

    /** Returns the number of dirty rectangles to copy to the canvas. */
    EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs) { return app != nullptr ? app->frame (timeMs) : 0; }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
    {
        if (app != nullptr)
            app->pixelRatio = pixelRatio;

        juce::webclap::setDesktop (width, height, pixelRatio);
    }

    EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
    EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width() { return juce::webclap::getFramebufferWidth(); }
    EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height() { return juce::webclap::getFramebufferHeight(); }

    /** x, y, width, height per rectangle, physical pixels. */
    EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
    {
        return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
    }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
    {
        juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
    {
        return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
    {
        return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
    }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
    {
        juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
    }

    /** A protocol frame from the DSP side (relayed by the host). */
    EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
    {
        if (app != nullptr)
            app->bridge->receive (data, (size_t) size);
    }

    /** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
    EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
    {
        static std::string json;

        if (app == nullptr)
            return "[]";

        juce::Array<juce::var> list;

        for (auto* parameter : app->processor->juce::AudioProcessor::getParameters())
        {
            auto* object = new juce::DynamicObject();
            object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
            object->setProperty ("name", parameter->getName (64));
            object->setProperty ("value", parameter->getValue());
            object->setProperty ("text", parameter->getCurrentValueAsText());
            list.add (juce::var (object));
        }

        json = juce::JSON::toString (juce::var (list), true).toStdString();
        return json.c_str();
    }

    /** Display text for a normalised value, for the same test hosts. */
    EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
    {
        static std::string text;

        if (app == nullptr)
            return "";

        if (auto* parameter = app->bridge->findParameter (clapId))
            text = parameter->getText ((float) value, 32).toStdString();
        else
            text.clear();

        return text.c_str();
    }
}
