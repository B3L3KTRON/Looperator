#include "CompressorPanel.h"

namespace lr
{
using namespace MaxColours;

static Param& cp (BindingHub& h, const char* id) { return h.engine.params[id]; }

CompressorPanel::CompressorPanel (BindingHub& h)
    : hub (h),
      power (h, cp (h, "comp.on"), "COMP ON", true),
      thr (h, cp (h, "comp.thr"), false), knee (h, cp (h, "comp.knee"), false),
      makeup (h, cp (h, "comp.makeup"), false), mix (h, cp (h, "comp.mix"), false),
      thrBox (h, cp (h, "comp.thr")), kneeBox (h, cp (h, "comp.knee")),
      makeupBox (h, cp (h, "comp.makeup")), mixBox (h, cp (h, "comp.mix")),
      ratio (h, cp (h, "comp.ratio"), 4), attack (h, cp (h, "comp.att"), 6),
      release (h, cp (h, "comp.rel"), 5), hpf (h, cp (h, "comp.hpf"), 4)
{
    thrBox.format = [] (float v) { return juce::String (v, 1) + " dB"; };
    kneeBox.format = [] (float v) { return juce::String (v, 1) + " dB"; };
    makeupBox.format = [] (float v) { return "+" + juce::String (v, 1) + " dB"; };
    mixBox.format = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };

    power.setTooltip (U8 ("Kompressor auf der Summe an/aus (klickfrei)"));
    thr.setTooltip (U8 ("THRESHOLD: ab diesem Pegel wird komprimiert"));
    knee.setTooltip (U8 ("KNEE: weicher Übergang um den Threshold (0 = hart)"));
    makeup.setTooltip (U8 ("MAKEUP: Pegel nach der Kompression wieder anheben"));
    mix.setTooltip (U8 ("MIX: Parallel-Kompression – Anteil des komprimierten Signals"));
    ratio.setTooltip ("RATIO");
    attack.setTooltip (U8 ("ATTACK: 10–30 ms lassen die Transienten durch (Punch), 0,1 ms fängt Spitzen"));
    release.setTooltip (U8 ("RELEASE: AUTO passt sich dem Material an – kurz bei Transienten, lang bei Dauerpegel"));
    hpf.setTooltip (U8 ("SIDECHAIN-HPF: Bass/Kick lösen den Kompressor weniger aus – kein Pumpen der ganzen Summe"));

    glue.onClick     = [this] { preset (-12.0f, 1, 5, 4, 6.0f, 2.0f, 1.0f, 2); };
    punch.onClick    = [this] { preset (-14.0f, 2, 4, 0, 3.0f, 3.0f, 1.0f, 2); };
    live.onClick     = [this] { preset (-6.0f, 2, 2, 4, 6.0f, 0.0f, 1.0f, 2); };
    parallel.onClick = [this] { preset (-26.0f, 3, 3, 1, 0.0f, 8.0f, 0.4f, 1); };
    glue.setTooltip (U8 ("GLUE: 2:1, 30 ms, AUTO – hält die Summe zusammen"));
    punch.setTooltip (U8 ("PUNCH: 4:1, 10 ms, schnelles Release – mehr Druck"));
    live.setTooltip (U8 ("LIVE SAFE: 4:1, 1 ms, AUTO – fängt Lautstärkesprünge ab"));
    parallel.setTooltip (U8 ("PARALLEL (New York): 10:1 hart, 40 % beigemischt – dicht, aber lebendig"));

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &power, &thr, &knee, &makeup, &mix, &thrBox, &kneeBox, &makeupBox, &mixBox,
             &ratio, &attack, &release, &hpf, &glue, &punch, &live, &parallel })
        addAndMakeVisible (c);

    setSize (640, 420);
    startTimerHz (30);
}

CompressorPanel::~CompressorPanel() { stopTimer(); }

void CompressorPanel::open (BindingHub& h)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new CompressorPanel (h));
    o.dialogTitle = "Looperat – Master Compressor";
    o.dialogBackgroundColour = module;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void CompressorPanel::preset (float t, int r, int a, int rel, float k, float m, float mx, int hp)
{
    auto& p = hub.engine.params;
    p.set ("comp.thr", t);
    p.set ("comp.ratio", (float) r);
    p.set ("comp.att", (float) a);
    p.set ("comp.rel", (float) rel);
    p.set ("comp.knee", k);
    p.set ("comp.makeup", m);
    p.set ("comp.mix", mx);
    p.set ("comp.hpf", (float) hp);
    p.set ("comp.on", 1.0f);
    repaint();
}

BusCompressor::Settings CompressorPanel::currentSettings() const
{
    auto& p = hub.engine.params;
    BusCompressor::Settings s;
    s.enabled = p["comp.on"].on();
    s.thresholdDb = p["comp.thr"].get();
    s.ratio = BusCompressor::ratios[juce::jlimit (0, 3, p["comp.ratio"].getIndex())];
    s.kneeDb = p["comp.knee"].get();
    s.makeupDb = p["comp.makeup"].get();
    return s;
}

void CompressorPanel::timerCallback()
{
    auto& c = hub.engine.compressor;
    const float gr = c.getGainReductionDb();
    const float in = c.getInputDb();
    if (gr < grPeak) { grPeak = gr; grPeakHold = 45; }
    else if (--grPeakHold < 0) grPeak = juce::jmin (0.0f, grPeak + 0.3f);
    shownGr = gr;
    shownIn = in;
    repaint (curveArea);
    repaint (grArea.expanded (2, 20));
    repaint (historyArea);
}

void CompressorPanel::resized()
{
    curveArea = { 12, 36, 240, 240 };
    grArea = { 586, 52, 34, 224 };
    historyArea = { 12, 330, 616, 80 };

    power.setBounds (528, 8, 100, 20);
    const int x = 268, w = 300;
    ratio.setBounds (x, 52, w, 20);
    attack.setBounds (x, 96, w, 20);
    release.setBounds (x, 140, w, 20);
    hpf.setBounds (x, 184, w, 20);

    auto row = [x] (int y, juce::Component& s, juce::Component& b)
    {
        s.setBounds (x + 56, y, 168, 18);
        b.setBounds (x + 228, y, 72, 18);
    };
    row (216, thr, thrBox);
    row (240, knee, kneeBox);
    row (264, makeup, makeupBox);
    row (288, mix, mixBox);

    const int bw = 57;
    glue.setBounds (12, 290, bw, 20);
    punch.setBounds (12 + (bw + 4), 290, bw, 20);
    live.setBounds (12 + (bw + 4) * 2, 290, bw, 20);
    parallel.setBounds (12 + (bw + 4) * 3, 290, bw, 20);
}

void CompressorPanel::paint (juce::Graphics& g)
{
    g.fillAll (module);
    g.setColour (edge);
    g.drawRect (getLocalBounds(), 1);

    g.setColour (text);
    g.setFont (maxFont (15.0f, true));
    g.drawText ("MASTER COMP", 12, 8, 300, 20, juce::Justification::centredLeft);
    g.setFont (maxFont (10.0f));
    g.drawText (U8 ("Bus-Kompressor für die Summe · live · ohne Latenz"), 140, 9, 300, 20, juce::Justification::centredLeft);

    maxLabel (g, { 268, 38, 120, 14 }, "RATIO");
    maxLabel (g, { 268, 82, 120, 14 }, "ATTACK");
    maxLabel (g, { 268, 126, 120, 14 }, "RELEASE");
    maxLabel (g, { 268, 170, 160, 14 }, "SIDECHAIN HPF");
    maxLabel (g, { 268, 216, 54, 18 }, "THRESH");
    maxLabel (g, { 268, 240, 54, 18 }, "KNEE");
    maxLabel (g, { 268, 264, 54, 18 }, "MAKEUP");
    maxLabel (g, { 268, 288, 54, 18 }, "MIX");
    maxLabel (g, { 12, 276, 200, 14 }, "PRESETS");
    maxLabel (g, { 12, 316, 300, 14 }, "GAIN REDUCTION (Verlauf)");
    maxLabel (g, grArea.withY (36).withHeight (14), "GR", juce::Justification::centred);

    paintCurve (g, curveArea.toFloat());
    paintGrMeter (g, grArea.toFloat());
    paintHistory (g, historyArea.toFloat());
}

void CompressorPanel::paintCurve (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (box);
    g.fillRect (r);
    const float lo = -60.0f;
    auto toX = [&] (float db) { return r.getX() + (db - lo) / -lo * r.getWidth(); };
    auto toY = [&] (float db) { return r.getBottom() - (juce::jlimit (lo, 6.0f, db) - lo) / -lo * r.getHeight(); };

    g.setColour (beigeLine.withAlpha (0.6f));
    for (float db = -48.0f; db < 0.0f; db += 12.0f)
    {
        g.drawVerticalLine ((int) toX (db), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) toY (db), r.getX(), r.getRight());
    }
    g.setColour (edge.withAlpha (0.35f));
    g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f); // 1:1

    const auto s = currentSettings();
    g.setColour (edge.withAlpha (0.5f));
    const float tx = toX (s.thresholdDb);
    for (float y = r.getY(); y < r.getBottom(); y += 6.0f)
        g.drawVerticalLine ((int) tx, y, y + 3.0f);

    juce::Path p;
    for (int px = 0; px <= (int) r.getWidth(); ++px)
    {
        const float in = lo + px / r.getWidth() * -lo;
        const float out = BusCompressor::curve (in, s);
        const float y = toY (out);
        if (px == 0) p.startNewSubPath (r.getX() + px, y);
        else         p.lineTo (r.getX() + px, y);
    }
    g.setColour (s.enabled ? hot : edge.withAlpha (0.6f));
    g.strokePath (p, juce::PathStrokeType (2.2f));

    if (s.enabled && shownIn > lo)
    {
        const float x = toX (shownIn), y = toY (BusCompressor::curve (shownIn, s));
        g.setColour (moduleSel);
        g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
        g.setColour (boxEdge);
        g.drawEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f, 1.0f);
    }

    g.setColour (text);
    g.setFont (maxFont (9.0f));
    g.drawText ("IN dB", r.reduced (3).removeFromBottom (12), juce::Justification::centredRight);
    g.drawText ("OUT", r.reduced (3).removeFromTop (12), juce::Justification::centredLeft);
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

void CompressorPanel::paintGrMeter (juce::Graphics& g, juce::Rectangle<float> r)
{
    const float range = 20.0f;
    g.setColour (juce::Colours::black);
    g.fillRect (r);
    auto inner = r.reduced (3.0f);
    const int segs = 20;
    const float segH = inner.getHeight() / segs;
    const float amount = juce::jlimit (0.0f, range, -shownGr);
    for (int i = 0; i < segs; ++i)
    {
        auto seg = juce::Rectangle<float> (inner.getX(), inner.getY() + i * segH + 1.0f, inner.getWidth(), segH - 2.0f);
        const bool lit = (i + 0.5f) * (range / segs) <= amount;
        const auto c = i < 6 ? ledYellow : (i < 12 ? moduleSel : ledRed);
        g.setColour (lit ? c : c.withAlpha (0.12f));
        g.fillRect (seg);
    }
    if (grPeak < -0.1f)
    {
        g.setColour (juce::Colours::white);
        const float y = inner.getY() + juce::jlimit (0.0f, 1.0f, -grPeak / range) * inner.getHeight();
        g.drawHorizontalLine ((int) y, inner.getX(), inner.getRight());
    }
    g.setColour (text);
    g.setFont (maxFont (10.0f, true));
    g.drawText (juce::String (shownGr, 1), r.withY (r.getBottom() + 2.0f).withHeight (14.0f).expanded (8.0f, 0.0f),
                juce::Justification::centred);
    g.setFont (maxFont (8.5f));
    for (int db : { 0, 5, 10, 15, 20 })
        g.drawText (juce::String (db), (int) r.getX() - 20, (int) (inner.getY() + db / range * inner.getHeight()) - 6, 17, 12,
                    juce::Justification::centredRight);
}

void CompressorPanel::paintHistory (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (cold);
    g.fillRect (r);
    auto& c = hub.engine.compressor;
    const int pos = c.historyPos.load (std::memory_order_acquire);
    const int n = BusCompressor::historySize;
    const float range = 20.0f;
    const float colW = r.getWidth() / n;
    for (int k = 0; k < n; ++k)
    {
        const int idx = (pos + 1 + k) % n;
        const float gr = juce::jlimit (0.0f, range, -c.history[(size_t) idx].load (std::memory_order_relaxed));
        if (gr <= 0.05f)
            continue;
        const float h = gr / range * r.getHeight();
        g.setColour (gr > 10.0f ? hot : hotWave);
        g.fillRect (r.getX() + k * colW, r.getY(), juce::jmax (1.0f, colW), h);
    }
    g.setColour (coldWave.withAlpha (0.25f));
    for (int db : { 5, 10, 15 })
        g.drawHorizontalLine ((int) (r.getY() + db / range * r.getHeight()), r.getX(), r.getRight());
    g.setColour (boxEdge);
    g.drawRect (r, 1.0f);
}

} // namespace lr
