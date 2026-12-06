#pragma once
#include "Engine/Params.h"
#include <juce_osc/juce_osc.h>
#include <unordered_map>

namespace lr
{
/** OSC remote control (TouchOSC, Lemur, Open Stage Control ...).

    Addresses:  /looperat/<param id with dots as slashes>   e.g. /looperat/ch1/fltX
    Short form: /<param id with dots as slashes>            e.g. /ch1/fltX
    Legacy Dschihad Lemur names are accepted too (e.g. /ch1_Filter.x, /Friction.x, /PANIK.x).
    Values: 0..1 (normalised). Feedback with the same addresses is sent to the configured target. */
class OscControl : private juce::OSCReceiver::Listener<juce::OSCReceiver::RealtimeCallback>,
                   private juce::Timer
{
public:
    explicit OscControl (ParamRegistry& r);
    ~OscControl() override;

    bool start (int port);
    void stop();
    bool isRunning() const { return running; }
    int getPort() const { return port; }

    bool setFeedbackTarget (const juce::String& host, int port, bool enabled);
    juce::String getFeedbackHost() const { return fbHost; }
    int getFeedbackPort() const { return fbPort; }
    bool isFeedbackEnabled() const { return fbEnabled; }

    static juce::String addressFor (const Param& p);

    std::atomic<int> messagesReceived { 0 };

private:
    void oscMessageReceived (const juce::OSCMessage& m) override;
    void oscBundleReceived (const juce::OSCBundle& b) override;
    void timerCallback() override;
    void buildAddressMap();

    ParamRegistry& reg;
    juce::OSCReceiver receiver;
    juce::OSCSender sender;
    bool running = false, fbEnabled = false, senderConnected = false;
    int port = 8000, fbPort = 9000;
    juce::String fbHost = "127.0.0.1";
    std::unordered_map<std::string, Param*> addrMap;
    std::vector<float> lastSent;
};

} // namespace lr
