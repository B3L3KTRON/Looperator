#include "OscControl.h"

namespace lr
{
OscControl::OscControl (ParamRegistry& r) : reg (r) {}

OscControl::~OscControl()
{
    stop();
}

juce::String OscControl::addressFor (const Param& p)
{
    return "/looperat/" + p.id.replace (".", "/");
}

void OscControl::buildAddressMap()
{
    addrMap.clear();
    for (auto& p : reg.all())
    {
        addrMap[addressFor (*p).toStdString()] = p.get();
        addrMap[("/" + p->id.replace (".", "/")).toStdString()] = p.get();
        for (auto& alias : p->oscAliases)
            addrMap[alias.toStdString()] = p.get();
    }
    lastSent.assign (reg.all().size(), -1.0f);
}

bool OscControl::start (int newPort)
{
    stop();
    buildAddressMap();
    port = newPort;
    running = receiver.connect (port);
    if (running)
        receiver.addListener (this);
    startTimerHz (25);
    return running;
}

void OscControl::stop()
{
    stopTimer();
    if (running)
    {
        receiver.removeListener (this);
        receiver.disconnect();
    }
    running = false;
}

bool OscControl::setFeedbackTarget (const juce::String& host, int newPort, bool enabled)
{
    fbHost = host;
    fbPort = newPort;
    fbEnabled = enabled;
    sender.disconnect();
    senderConnected = enabled && sender.connect (host, newPort);
    std::fill (lastSent.begin(), lastSent.end(), -1.0f);
    return senderConnected || ! enabled;
}

void OscControl::oscMessageReceived (const juce::OSCMessage& m)
{
    messagesReceived.fetch_add (1);
    auto it = addrMap.find (m.getAddressPattern().toString().toStdString());
    if (it == addrMap.end() || m.isEmpty())
        return;

    auto& arg = m[0];
    float v = 0.0f;
    if (arg.isFloat32())      v = arg.getFloat32();
    else if (arg.isInt32())   v = (float) arg.getInt32();
    else return;

    auto* p = it->second;
    // Integers > 1 on a choice param are treated as an index, everything else as 0..1
    if (p->kind == ParamKind::Choice && arg.isInt32() && v > 1.0f)
        reg.set (*p, v);
    else
        reg.setNorm (*p, v);
}

void OscControl::oscBundleReceived (const juce::OSCBundle& b)
{
    for (auto& e : b)
    {
        if (e.isMessage())
            oscMessageReceived (e.getMessage());
        else if (e.isBundle())
            oscBundleReceived (e.getBundle());
    }
}

void OscControl::timerCallback()
{
    if (! fbEnabled || ! senderConnected)
        return;

    auto& all = reg.all();
    if (lastSent.size() != all.size())
        lastSent.assign (all.size(), -1.0f);

    int sent = 0;
    for (size_t i = 0; i < all.size() && sent < 64; ++i)
    {
        auto& p = *all[i];
        if (p.kind == ParamKind::Action)
            continue;
        auto n = p.getNorm();
        if (std::abs (n - lastSent[i]) > 0.002f)
        {
            lastSent[i] = n;
            sender.send ("/" + p.id.replace (".", "/"), n);
            ++sent;
        }
    }
}

} // namespace lr
