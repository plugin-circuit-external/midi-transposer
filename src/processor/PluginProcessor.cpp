#include "PluginProcessor.h"
#if !MIDITRANSPOSER_HEADLESS
#include "gui/PluginEditor.h"
#endif

//==============================================================================
MidiTransposerAudioProcessor::MidiTransposerAudioProcessor()
#if MIDITRANSPOSER_HEADLESS
    : juce::AudioProcessor (juce::AudioProcessor::BusesProperties()), // some hosts want an audio input, but nothing reads it
#else
    : juce::AudioProcessor (juce::AudioProcessor::BusesProperties().withInput("Input", juce::AudioChannelSet::mono(), true)),
#endif
      presetManager(*this)
{ 
    // Add the parameters and listeners from the midi processor.
    midiProcessor.addParameters(*this);
}

MidiTransposerAudioProcessor::~MidiTransposerAudioProcessor() = default;

//==============================================================================
const juce::String MidiTransposerAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool MidiTransposerAudioProcessor::acceptsMidi() const { return true; }
bool MidiTransposerAudioProcessor::producesMidi() const { return true; }
bool MidiTransposerAudioProcessor::isMidiEffect() const { return true; }
double MidiTransposerAudioProcessor::getTailLengthSeconds() const { return 0.0; }
int MidiTransposerAudioProcessor::getNumPrograms() { return 1; }
int MidiTransposerAudioProcessor::getCurrentProgram() { return 0; }
void MidiTransposerAudioProcessor::setCurrentProgram (int) { }
const juce::String MidiTransposerAudioProcessor::getProgramName (int) { return {}; }
void MidiTransposerAudioProcessor::changeProgramName (int, const juce::String&) { }

//==============================================================================
void MidiTransposerAudioProcessor::releaseResources() {}
void MidiTransposerAudioProcessor::reset() { midiProcessor.reset(); }
bool MidiTransposerAudioProcessor::isBusesLayoutSupported (const juce::AudioProcessor::BusesLayout&) const { return true; }

void MidiTransposerAudioProcessor::prepareToPlay (double sampleRate, int)
{
    midiProcessor.prepareToPlay(sampleRate);
}

void MidiTransposerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    buffer.clear();
    // The real processing is made in the MidiProcessor class.
    midiProcessor.process(midiMessages, buffer.getNumSamples(), getPlayHead());
}

//==============================================================================
bool MidiTransposerAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* MidiTransposerAudioProcessor::createEditor()
{
#if MIDITRANSPOSER_HEADLESS
    return nullptr;
#else
    return new MidiTransposerAudioProcessorEditor(*this);
#endif
}

//==============================================================================
void MidiTransposerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement xml("PluginState");

    auto* xml_params = new juce::XmlElement("params");
    for (const auto& param : getParameters()) {
        xml_params->setAttribute(Params::ParamHelper::getParamID(param), param->getValue());
    }
    // Store the name of the current preset.
    uiSettings.presetName = presetManager.getCurrentPreset();

    xml.addChildElement(xml_params);
    xml.addChildElement(uiSettings.getXml());

    copyXmlToBinary(xml, destData);
}

void MidiTransposerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);

    if (xml != nullptr) {
        auto params = xml->getChildByName("params");
        if (params != nullptr) {
            for (auto& param: getParameters()) {
                const auto value = static_cast<float>(params->getDoubleAttribute(Params::ParamHelper::getParamID(param),
                                                                                 param->getValue()));
                if (std::isfinite(value)) {
                    param->setValueNotifyingHost(value);
                }
            }
        }

        uiSettings = Gui::UISettings(xml->getChildByName("UISettings"));
        presetManager.setCurrentPreset(uiSettings.presetName);
    }
}

void MidiTransposerAudioProcessor::saveEditorSize(int w, int h)
{
    uiSettings.width = w;
    uiSettings.height = h;
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MidiTransposerAudioProcessor();
}
