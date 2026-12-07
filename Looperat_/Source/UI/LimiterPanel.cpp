#include "LimiterPanel.h"

namespace lr
{
using namespace MaxColours;

static Param& lp (BindingHub& h, const char* id) { return h.engine.params[id]; }

LimiterPanel::LimiterPanel (BindingHub& h)
    : hub (h),
      power (h, lp (h, "limiter"), "LIMIT ON", true),
      gain (h, lp (h, "lim.gain"), false), ceiling (h, lp (h, "lim.ceil"), false), link (h, lp (h, "lim.link"), false),
      gainBox (h, lp (h, "lim.gain")), ceilBox (h, lp (h, "lim.ceil")), linkBox (h, lp (h, "lim.link")),
      release (h, lp (h, "lim.rel"), 6), look (h, lp (h, "lim.look"), 3)
{
    gainBox.format = [] (float v) { return "+" + juce::String (v, 1) + " dB"; };
    ceilBox.format = [] (float v) { return juce::String (v, 1) + " dBTP"; };
    linkBox.format = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };

    power.setTooltip (U8 ("Limiter an/aus – die Latenz bleibt gleich, Umschalten springt nicht"));
    gain.setTooltip (U8 ("GAIN: Pegel in den Limiter – macht lauter, der Limiter hält die Spitzen"));
    ceiling.setTooltip (U8 ("CEILING: höchster Ausgangspegel (True Peak). Live: -1 dBTP schützt PA und Wandler"));
    link.setTooltip (U8 ("STEREO-LINK: 100 % = beide Seiten gleich (stabiles Stereobild)"));
    release.setTooltip (U8 ("RELEASE: AUTO = schnell bei Transienten, langsam bei dichtem Material"));
    look.setTooltip (U8 ("LOOKAHEAD: länger = sauberer, 5 ms ≈ 0,2 ms mehr Latenz als 1,5 ms … für Live ist 1,5 ms ideal"));

    safe.onClick  = [this] { preset (0.0f, -1.0f, 5, 1, 1.0f); };
    loud.onClick  = [this] { preset (6.0f, -0.5f, 5, 2, 1.0f); };
    clean.onClick = [this] { preset (0.0f, -0.3f, 3, 2, 1.0f); };
    resetPeak.onClick = [this] { hub.engine.limiter.resetPeakHold(); };
    safe.setTooltip (U8 ("LIVE SAFE: nur Schutz – Ceiling -1 dBTP, AUTO-Release"));
    loud.setTooltip (U8 ("LOUD: +6 dB Gain, 5 ms Lookahead – deutlich lauter"));
    clean.setTooltip (U8 ("TRANSPARENT: 300 ms Release, 5 ms Lookahead – kaum hörbar"));

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &power, &gain, &ceiling, &link, &gainBox, &ceilBox, &linkBox, &release, &look, &safe, &loud, &clean, &resetPeak })
        addAndMakeVisible (c);
    setSize (640, 432);
    startTimerHz (30);
}

LimiterPanel::~LimiterPanel() { stopTimer(); }

void LimiterPanel::open (BindingHub& h)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new LimiterPanel (h));
    o.dialogTitle = "Looperat – Master Limiter";
    o.dialogBackgroundColour = module;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void LimiterPanel::preset (float g, float c, int rel, int lk, float ln)
{
    auto& p = hub.engine.params;
    p.set ("lim.gain", g);
    p.set ("lim.ceil", c);
    p.set ("lim.rel", (float) rel);
    p.set ("lim.look", (float) lk);
    p.set ("lim.link", ln);
    p.set ("limiter", 1.0f);
}

void LimiterPanel::mouseDown (const juce::MouseEvent& e)
{
    if (tpArea.expanded (4, 20).contains (e.getPosition()) || loudArea.contains (e.getPosition()))
        hub.engine.limiter.resetPeakHold();
}

void LimiterPanel::timerCallback()
{
    auto& l = hub.engine.limiter;
    shownGr = l.getGainReductionDb();
    shownTp = l.getTruePeakDb();
    shownM = l.getMomentaryLufs();
    shownS = l.getShortTermLufs();
    shownMax = l.getMaxTruePeakDb();
    repaint (historyArea);
    repaint (grArea.expanded (24, 20));
    repaint (tpArea.expanded (24, 20));
    repaint (loudArea);
}

void LimiterPanel::resized()
{
    historyArea = { 12, 36, 488, 178 };
    grArea = { 530, 52, 30, 162 };
    tpArea = { 590, 52, 30, 162 };
    loudArea = { 12, 344, 616, 76 };

    power.setBounds (528, 8, 100, 20);
    safe.setBounds (12, 222, 88, 20);
    loud.setBounds (104, 222, 60, 20);
    clean.setBounds (168, 222, 100, 20);
    resetPeak.setBounds (272, 222, 80, 20);

    auto row = [] (int y, juce::Component& s, juce::Component& b)
    {
        s.setBounds (72, y, 150, 18);
        b.setBounds (226, y, 78, 18);
    };
    row (256, gain, gainBox);
    row (280, ceiling, ceilBox);
    row (304, link, linkBox);
    release.setBounds (330, 262, 298, 20);
    look.setBounds (330, 304, 180, 20);
}

void LimiterPanel::paint (juce::Graphics& g)
{
    g.fillAll (module);
    g.setColour (edge);
    g.drawRect (getLocalBounds(), 1);
    g.setColour (text);
    g.setFont (maxFont (15.0f, true));
    g.drawText ("MASTER LIMITER", 12, 8, 300, 20, juce::Justification::centredLeft);
    g.setFont (maxFont (10.0f));
    g.drawText (U8 ("True Peak · Look-ahead · Lautheit (EBU R128)"), 160, 9, 300, 20, juce::Justification::centredLeft);

    maxLabel (g, { 12, 256, 56, 18 }, "GAIN");
    maxLabel (g, { 12, 280, 56, 18 }, "CEILING");
    maxLabel (g, { 12, 304, 56, 18 }, "LINK");
    maxLabel (g, { 330, 248, 120, 14 }, "RELEASE");
    maxLabel (g, { 330, 290, 120, 14 }, "LOOKAHEAD");
    maxLabel (g, { 12, 330, 200, 14 }, "LAUTHEIT");

    paintHistory (g, historyArea.toFloat());
    paintMeter (g, grArea.toFloat(), -shownGr, 12.0f, true, "GR");
    paintMeter (g, tpArea.toFloat(), shownTp, 30.0f, false, "OUT");
    paintLoudness (g, loudArea.toFloat());
}

void LimiterPanel::paintHistory (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (cold);
    g.fillRect (r);
    auto& l = hub.engine.limiter;
    const int pos = l.historyPos.load (std::memory_order_acquire);
    const int n = MasterLimiter::historySize;
    const float colW = r.getWidth() / n;
    const float range = 30.0f; // level: -30 .. 0 dB
    const float ceilDb = hub.engine.params["lim.ceil"].get();
    auto yOf = [&] (float db) { return r.getBottom() - juce::jlimit (0.0f, 1.0f, (db + range) / range) * r.getHeight(); };

    for (int k = 0; k < n; ++k)
    {
        const int idx = (pos + 1 + k) % n;
        const float x = r.getX() + k * colW;
        const float out = l.historyOut[(size_t) idx].load (std::memory_order_relaxed);
        const float gr = l.historyGr[(size_t) idx].load (std::memory_order_relaxed);
        if (out > -range)
        {
            g.setColour (coldWave.withAlpha (0.8f));
            g.fillRect (x, yOf (out), juce::jmax (1.0f, colW), r.getBottom() - yOf (out));
        }
        if (gr < -0.05f)
        {
            // gain reduction hangs from the top, in red (like on a modern limiter display)
            const float h = juce::jlimit (0.0f, 1.0f, -gr / 12.0f) * r.getHeight() * 0.5f;
            g.setColour (hot);
            g.fillRect (x, r.getY(), juce::jmax (1.0f, colW), h);
        }
    }
    g.setColour (hotWave);
    const float cy = yOf (ceilDb);
    g.drawHorizontalLine ((int) cy, r.getX(), r.getRight());
    g.setFont (maxFont (9.0f, true));
    g.drawText ("CEILING " + juce::String (ceilDb, 1) + " dBTP", (int) r.getRight() - 130, (int) r.getBottom() - 15, 126, 12,
                juce::Justification::centredRight);
    g.setColour (coldWave.withAlpha (0.3f));
    g.setFont (maxFont (8.5f));
    for (int db : { -6, -12, -18, -24 })
    {
        g.drawHorizontalLine ((int) yOf ((float) db), r.getX(), r.getX() + 6.0f);
        g.drawText (juce::String (db), (int) r.getX() + 8, (int) yOf ((float) db) - 6, 24, 12, juce::Justification::centredLeft);
    }
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

void LimiterPanel::paintMeter (juce::Graphics& g, juce::Rectangle<float> r, float value, float range, bool fromTop, const juce::String& label)
{
    maxLabel (g, r.withY (r.getY() - 16.0f).withHeight (14.0f).toNearestInt(), label, juce::Justification::centred);
    g.setColour (juce::Colours::black);
    g.fillRect (r);
    auto inner = r.reduced (3.0f);
    const int segs = 24;
    const float segH = inner.getHeight() / segs;
    for (int i = 0; i < segs; ++i)
    {
        auto seg = juce::Rectangle<float> (inner.getX(), inner.getY() + i * segH + 1.0f, inner.getWidth(), segH - 2.0f);
        bool lit;
        juce::Colour c;
        if (fromTop)
        {
            lit = (i + 0.5f) * (range / segs) <= value;
            c = i < 8 ? ledYellow : (i < 16 ? moduleSel : ledRed);
        }
        else
        {
            const float db = -(i + 0.5f) * (range / segs); // top = 0 dB
            lit = value >= db;
            c = i < 2 ? ledRed : (i < 6 ? ledYellow : ledGreen);
        }
        g.setColour (lit ? c : c.withAlpha (0.12f));
        g.fillRect (seg);
    }
    g.setColour (text);
    g.setFont (maxFont (10.0f, true));
    const juce::String v = fromTop ? juce::String (-value, 1) : (value <= -100.0f ? juce::String ("-inf") : juce::String (value, 1));
    g.drawText (v, r.withY (r.getBottom() + 2.0f).withHeight (14.0f).expanded (10.0f, 0.0f), juce::Justification::centred);
}

void LimiterPanel::paintLoudness (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (juce::Colours::black);
    g.fillRect (r);
    auto cell = [&] (int i, const juce::String& name, const juce::String& value, juce::Colour c)
    {
        auto a = juce::Rectangle<float> (r.getX() + i * r.getWidth() / 3.0f, r.getY(), r.getWidth() / 3.0f, r.getHeight()).reduced (8.0f, 6.0f);
        g.setColour (coldWave.withAlpha (0.7f));
        g.setFont (maxFont (10.0f, true));
        g.drawText (name, a.removeFromTop (14.0f), juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (maxFont (30.0f, true));
        g.drawText (value, a, juce::Justification::centredLeft);
    };
    auto fmt = [] (float lufs) { return lufs <= -69.0f ? juce::String ("--") : juce::String (lufs, 1); };
    cell (0, "MOMENTARY LUFS", fmt (shownM), hotWave);
    cell (1, "SHORT-TERM LUFS (3 s)", fmt (shownS), hotWave);
    const bool over = shownMax > hub.engine.params["lim.ceil"].get() + 0.05f;
    cell (2, U8 ("TRUE PEAK MAX · Klick = Reset"), shownMax <= -100.0f ? juce::String ("--") : juce::String (shownMax, 1) + " dB",
          over ? ledRed : ledGreen);
}

} // namespace lr
