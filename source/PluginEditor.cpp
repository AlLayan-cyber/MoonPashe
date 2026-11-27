#include "PluginEditor.h"
#include "Parameters.h"
#include "Config.h"

using namespace moonphase;
using i18n::Str;

namespace
{
    namespace colours
    {
        const juce::Colour background   { 0xff05060c };
        const juce::Colour panel        { 0xff0c0f1e };
        const juce::Colour panelDeep    { 0xff080a15 };
        const juce::Colour trackAlign   { 0xff2f8cff };
        const juce::Colour cyan         { 0xff22d3ee };
        const juce::Colour stereo       { 0xffa45cff };
        const juce::Colour text         { 0xffe6e9f5 };
        const juce::Colour dim          { 0xff7a819c };
        const juce::Colour ok           { 0xff31e1a0 };
        const juce::Colour waiting      { 0xff9fb3d9 };
        const juce::Colour warning      { 0xffffb547 };
        const juce::Colour problem      { 0xffff6b6b };
    }

    // Global (not per-project) settings: interface language, default window size.
    struct GlobalSettings
    {
        GlobalSettings()
        {
            juce::PropertiesFile::Options o;
            o.applicationName     = "MOON PHASE";
            o.filenameSuffix      = ".settings";
            o.folderName          = "MOON PHASE";
            o.osxLibrarySubFolder = "Application Support";
            properties.setStorageParameters (o);
        }

        juce::ApplicationProperties properties;
    };

    juce::Font font (float size, bool bold = false)
    {
        auto options = juce::FontOptions (size);
        return juce::Font (bold ? options.withStyle ("Bold") : options);
    }

    const juce::String degree = juce::String::fromUTF8 ("\xc2\xb0");
    const juce::String dash = juce::String::fromUTF8 ("\xe2\x80\x94");
    const juce::String arrow = juce::String::fromUTF8 ("\xe2\x86\x92");
    const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");

    juce::String hzText (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 0) + "k" : juce::String (f, 0); }

    juce::String bandRange (int b)
    {
        return hzText (stereoBandEdgesHz[(size_t) b]) + juce::String::fromUTF8 ("\xe2\x80\x93") + hzText (stereoBandEdgesHz[(size_t) b + 1]) + " Hz";
    }

    juce::String signedText (double v, int decimals) { return (v > 0.0 ? "+" : "") + juce::String (v, decimals); }

    // Crescent moon with a soft glow.
    void drawMoon (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour glow, float glowAmount)
    {
        if (glowAmount > 0.0f)
        {
            juce::ColourGradient halo (glow.withAlpha (0.35f * glowAmount), c.x, c.y, glow.withAlpha (0.0f), c.x + radius * 2.2f, c.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (c.x - radius * 2.2f, c.y - radius * 2.2f, radius * 4.4f, radius * 4.4f);
        }

        juce::Path disc;
        disc.addEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (disc);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f0ff), c.x - radius, c.y - radius,
                                                 juce::Colour (0xffb9a8ff), c.x + radius, c.y + radius, false));
        g.fillPath (disc);
        g.setColour (colours::panelDeep);
        g.fillEllipse (c.x - radius * 0.62f, c.y - radius * 1.12f, radius * 2.1f, radius * 2.1f);
    }
}

//==============================================================================
class MoonPhaseAudioProcessorEditor::MoonLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MoonLookAndFeel()
    {
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xf0151a30));
        setColour (juce::TooltipWindow::textColourId, colours::text);
        setColour (juce::TooltipWindow::outlineColourId, colours::trackAlign.withAlpha (0.6f));
        setColour (juce::TextButton::buttonColourId, colours::panel);
        setColour (juce::TextButton::textColourOffId, colours::text);
        setColour (juce::ComboBox::outlineColourId, colours::dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff121630));
        setColour (juce::PopupMenu::textColourId, colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::stereo.withAlpha (0.4f));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) override
    {
        const auto accent = juce::Colour ((juce::uint32) (juce::int64) b.getProperties().getWithDefault ("accent", (juce::int64) colours::trackAlign.getARGB()));
        auto r = b.getLocalBounds().toFloat().reduced (2.0f);
        const float radius = r.getHeight() * 0.5f;
        const bool on = b.getToggleState();

        if (on)
        {
            g.setColour (accent.withAlpha (0.18f));
            g.fillRoundedRectangle (r.expanded (1.5f), radius + 1.5f);
            g.setColour (accent.withAlpha (down ? 0.55f : 0.35f));
            g.fillRoundedRectangle (r, radius);
        }
        else
        {
            g.setColour (colours::panel.brighter (highlighted ? 0.15f : 0.05f));
            g.fillRoundedRectangle (r, radius);
        }

        g.setColour (on ? accent : colours::dim.withAlpha (highlighted ? 0.9f : 0.6f));
        g.drawRoundedRectangle (r, radius, 1.5f);

        g.setColour (on ? colours::text : colours::dim);
        g.setFont (font (r.getHeight() * 0.42f, true));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, 1);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const float radius = juce::jmin (10.0f, r.getHeight() * 0.3f);
        auto base = bg;
        if (! b.isEnabled()) base = base.withMultipliedAlpha (0.4f);
        g.setColour (base.brighter (down ? 0.3f : highlighted ? 0.15f : 0.0f));
        g.fillRoundedRectangle (r, radius);
        g.setColour (base.brighter (0.6f).withAlpha (b.isEnabled() ? 0.7f : 0.25f));
        g.drawRoundedRectangle (r, radius, 1.0f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           const juce::Slider::SliderStyle, juce::Slider& s) override
    {
        const auto accent = s.findColour (juce::Slider::thumbColourId);
        const float alpha = s.isEnabled() ? 1.0f : 0.35f;
        const float cy = (float) y + (float) h * 0.5f;
        const float th = juce::jmax (3.0f, (float) h * 0.16f);
        juce::Rectangle<float> track ((float) x, cy - th * 0.5f, (float) w, th);

        g.setColour (colours::panel.brighter (0.35f).withAlpha (alpha));
        g.fillRoundedRectangle (track, th * 0.5f);

        // filled part from the default value (centre for bipolar ranges)
        const double zeroValue = s.getDoubleClickReturnValue();
        const float zx = (float) s.getPositionOfValue (juce::jlimit (s.getMinimum(), s.getMaximum(), zeroValue));
        auto fill = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zx, pos), track.getY(), juce::jmax (zx, pos), track.getBottom());
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.35f * alpha), fill.getX(), cy, accent.withAlpha (0.95f * alpha), fill.getRight(), cy, false));
        g.fillRoundedRectangle (fill, th * 0.5f);

        const float r = juce::jmax (6.0f, (float) h * 0.32f);
        g.setColour (accent.withAlpha (0.25f * alpha));
        g.fillEllipse (pos - r * 1.5f, cy - r * 1.5f, r * 3.0f, r * 3.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (alpha), pos - r, cy - r,
                                                 accent.brighter (0.4f).withAlpha (alpha), pos + r, cy + r, false));
        g.fillEllipse (pos - r, cy - r, r * 2.0f, r * 2.0f);
    }
};

//==============================================================================
// Plots the measured LF cross-correlation over the shift range (real data only).
class MoonPhaseAudioProcessorEditor::CorrelationGraph : public juce::Component,
                                                        public juce::SettableTooltipClient
{
public:
    void setData (std::vector<float> newCurve, double minMs, double maxMs, double markerMs, bool showMarker)
    {
        curve = std::move (newCurve);
        minDelay = minMs;
        maxDelay = maxMs;
        marker = markerMs;
        hasMarker = showMarker;
        repaint();
    }

    void clear()
    {
        if (curve.empty()) return;
        curve.clear();
        repaint();
    }

    void setTexts (const juce::String& newTitle, const juce::String& newEmpty)
    {
        title = newTitle;
        emptyText = newEmpty;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const float s = juce::jmax (0.6f, (float) getHeight() / 100.0f);
        auto r = getLocalBounds().toFloat();

        g.setColour (colours::panelDeep);
        g.fillRoundedRectangle (r, 8.0f * s);

        g.setColour (colours::dim);
        g.setFont (font (11.0f * s));
        g.drawText (title, r.reduced (10.0f * s, 4.0f * s).removeFromTop (14.0f * s), juce::Justification::centredLeft);

        auto plot = r.reduced (12.0f * s, 6.0f * s).withTrimmedTop (16.0f * s).withTrimmedBottom (14.0f * s);

        if (curve.size() < 2 || maxDelay <= minDelay)
        {
            g.setColour (colours::dim);
            g.setFont (font (12.0f * s));
            g.drawFittedText (emptyText, plot.toNearestInt(), juce::Justification::centred, 2);
            return;
        }

        auto xFor = [&] (double ms) { return plot.getX() + (float) ((ms - minDelay) / (maxDelay - minDelay)) * plot.getWidth(); };
        const float midY = plot.getCentreY();

        g.setColour (colours::dim.withAlpha (0.35f));
        g.drawHorizontalLine ((int) midY, plot.getX(), plot.getRight());
        const float zeroX = xFor (0.0);
        g.drawVerticalLine ((int) zeroX, plot.getY(), plot.getBottom());

        juce::Path path, area;
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const float x = plot.getX() + (float) i / (float) (curve.size() - 1) * plot.getWidth();
            const float y = midY - juce::jlimit (-1.0f, 1.0f, curve[i]) * plot.getHeight() * 0.48f;
            if (i == 0) { path.startNewSubPath (x, y); area.startNewSubPath (x, midY); }
            path.lineTo (x, y);
            area.lineTo (x, y);
        }
        area.lineTo (plot.getRight(), midY);
        area.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colours::trackAlign.withAlpha (0.35f), plot.getX(), plot.getY(),
                                                 colours::stereo.withAlpha (0.2f), plot.getRight(), plot.getBottom(), false));
        g.fillPath (area);
        g.setGradientFill (juce::ColourGradient (colours::cyan, plot.getX(), midY, colours::stereo, plot.getRight(), midY, false));
        g.strokePath (path, juce::PathStrokeType (1.6f * s));

        g.setColour (colours::dim);
        g.setFont (font (10.0f * s));
        const float labelY = plot.getBottom() + 1.0f * s;
        g.drawText (juce::String (minDelay, 0) + " ms", juce::Rectangle<float> (plot.getX(), labelY, 60.0f * s, 12.0f * s), juce::Justification::centredLeft);
        g.drawText ("0", juce::Rectangle<float> (zeroX - 20.0f * s, labelY, 40.0f * s, 12.0f * s), juce::Justification::centred);
        g.drawText ("+" + juce::String (maxDelay, 0) + " ms", juce::Rectangle<float> (plot.getRight() - 60.0f * s, labelY, 60.0f * s, 12.0f * s), juce::Justification::centredRight);

        if (hasMarker)
        {
            const float mx = xFor (marker);
            g.setColour (colours::ok);
            g.drawLine (mx, plot.getY(), mx, plot.getBottom(), 1.5f * s);
            g.fillEllipse (mx - 3.0f * s, plot.getY() - 1.0f * s, 6.0f * s, 6.0f * s);
        }
    }

private:
    std::vector<float> curve;
    double minDelay = 0.0, maxDelay = 0.0, marker = 0.0;
    bool hasMarker = false;
    juce::String title, emptyText;
};

//==============================================================================
// Goniometer of the corrected output (vertical = mono, horizontal = opposite phase).
class MoonPhaseAudioProcessorEditor::Goniometer : public juce::Component,
                                                  public juce::SettableTooltipClient,
                                                  private juce::Timer
{
public:
    explicit Goniometer (std::function<int (float*, float*, int)> readerIn) : reader (std::move (readerIn))
    {
        l.resize (maxPoints);
        r.resize (maxPoints);
        startTimerHz (30);
    }

    void setActive (bool a) { active = a; }
    void setTitle (const juce::String& t) { title = t; }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float size = juce::jmin (b.getWidth(), b.getHeight());
        auto c = b.getCentre();
        const float rad = size * 0.5f - 2.0f;

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff141836), c.x, c.y, colours::panelDeep, c.x + rad, c.y, true));
        g.fillEllipse (c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f);
        g.setColour (colours::stereo.withAlpha (0.45f));
        g.drawEllipse (c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f, 1.2f);
        g.setColour (colours::dim.withAlpha (0.25f));
        g.drawLine (c.x, c.y - rad, c.x, c.y + rad, 1.0f);
        g.drawLine (c.x - rad, c.y, c.x + rad, c.y, 1.0f);
        const float d = rad * 0.7071f;
        g.setColour (colours::dim.withAlpha (0.12f));
        g.drawLine (c.x - d, c.y - d, c.x + d, c.y + d, 1.0f);
        g.drawLine (c.x - d, c.y + d, c.x + d, c.y - d, 1.0f);

        g.setColour (colours::dim);
        g.setFont (font (juce::jmax (9.0f, size * 0.07f)));
        g.drawText ("L", juce::Rectangle<float> (c.x - d - 14.0f, c.y - d - 14.0f, 14.0f, 14.0f), juce::Justification::centred);
        g.drawText ("R", juce::Rectangle<float> (c.x + d, c.y - d - 14.0f, 14.0f, 14.0f), juce::Justification::centred);
        g.drawText ("M", juce::Rectangle<float> (c.x - 7.0f, c.y - rad + 2.0f, 14.0f, 14.0f), juce::Justification::centred);

        if (! active || count == 0)
            return;

        const float scale = rad * 0.92f / juce::jmax (1.0e-4f, peak);
        for (int i = 0; i < count; ++i)
        {
            const float side = (r[(size_t) i] - l[(size_t) i]) * 0.7071f;
            const float mid = (l[(size_t) i] + r[(size_t) i]) * 0.7071f;
            const float x = c.x + juce::jlimit (-rad, rad, side * scale);
            const float y = c.y - juce::jlimit (-rad, rad, mid * scale);
            const float t = (float) i / (float) count;
            g.setColour (colours::stereo.interpolatedWith (colours::cyan, t).withAlpha (0.25f + 0.6f * t));
            g.fillRect (x - 0.8f, y - 0.8f, 1.6f, 1.6f);
        }
    }

private:
    void timerCallback() override
    {
        const int n = reader (l.data(), r.data(), maxPoints);
        if (n > 0)
        {
            count = n;
            float m = 0.0f;
            for (int i = 0; i < n; ++i)
                m = juce::jmax (m, std::abs (l[(size_t) i] + r[(size_t) i]) * 0.7071f, std::abs (r[(size_t) i] - l[(size_t) i]) * 0.7071f);
            peak = m > peak ? m : peak + 0.08f * (m - peak);
        }
        else if (count > 0)
            count = juce::jmax (0, count - maxPoints / 4);
        repaint();
    }

    static constexpr int maxPoints = 1536;
    std::function<int (float*, float*, int)> reader;
    std::vector<float> l, r;
    int count = 0;
    float peak = 0.1f;
    bool active = true;
    juce::String title;
};

//==============================================================================
class MoonPhaseAudioProcessorEditor::LevelMeters : public juce::Component,
                                                   public juce::SettableTooltipClient
{
public:
    void setLevels (float lDb, float mDb, float rDb, bool valid)
    {
        const float target[3] = { lDb, mDb, rDb };
        for (int i = 0; i < 3; ++i)
            level[i] = valid ? target[i] : -90.0f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float labelH = juce::jmax (12.0f, b.getHeight() * 0.1f);
        auto labels = b.removeFromTop (labelH);
        const float w = b.getWidth() / 3.0f;
        const char* names[3] = { "L", "M", "R" };
        const juce::Colour cols[3] = { colours::cyan, colours::trackAlign, colours::stereo };

        for (int i = 0; i < 3; ++i)
        {
            auto bar = juce::Rectangle<float> (b.getX() + w * (float) i, b.getY(), w, b.getHeight()).reduced (w * 0.22f, 2.0f);
            g.setColour (colours::dim);
            g.setFont (font (labelH * 0.85f));
            g.drawText (names[i], juce::Rectangle<float> (b.getX() + w * (float) i, labels.getY(), w, labelH), juce::Justification::centred);

            g.setColour (colours::panelDeep);
            g.fillRoundedRectangle (bar, 2.0f);
            const float norm = juce::jlimit (0.0f, 1.0f, (level[i] + 60.0f) / 60.0f);
            auto fill = bar.withTop (bar.getBottom() - bar.getHeight() * norm);
            g.setGradientFill (juce::ColourGradient (cols[i].withAlpha (0.95f), fill.getX(), bar.getY(),
                                                     cols[i].withAlpha (0.35f), fill.getX(), bar.getBottom(), false));
            g.fillRoundedRectangle (fill, 2.0f);
            g.setColour (colours::dim.withAlpha (0.25f));
            for (int db = -12; db >= -48; db -= 12)
            {
                const float y = bar.getBottom() - bar.getHeight() * (float) (db + 60) / 60.0f;
                g.drawHorizontalLine ((int) y, bar.getX(), bar.getRight());
            }
        }
    }

private:
    float level[3] { -90.0f, -90.0f, -90.0f };
};

//==============================================================================
// Six bands + the L/R delay as clickable columns: mono share before/after as a curve,
// what was done in plain words, AUTO / MANUAL.
class MoonPhaseAudioProcessorEditor::BandView : public juce::Component,
                                                public juce::TooltipClient
{
public:
    struct Column
    {
        juce::String range, action, mono, tag, tooltip;
        juce::Colour actionColour { colours::dim };
        bool manual = false, hasMono = false, hasAfter = false;
        float before = 0.0f, after = 0.0f;
    };

    std::array<Column, numStereoBands + 1> columns;
    int selected = -1;
    bool hasData = false;
    juce::String emptyText, generalTooltip;
    std::function<void (int)> onSelect;

    void update() { repaint(); }

    juce::String getTooltip() override
    {
        const int c = columnAt (getMouseXYRelative().toFloat());
        return c >= 0 && columns[(size_t) c].tooltip.isNotEmpty() ? columns[(size_t) c].tooltip : generalTooltip;
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int c = columnAt (e.position);
        if (c >= 0 && onSelect)
            onSelect (c);
    }

    void paint (juce::Graphics& g) override
    {
        const float s = juce::jmax (0.6f, (float) getHeight() / 140.0f);
        auto b = getLocalBounds().toFloat();
        g.setColour (colours::panelDeep);
        g.fillRoundedRectangle (b, 10.0f * s);

        const auto plot = plotArea();
        const float textTop = plot.getBottom() + 4.0f * s;

        // columns
        for (int c = 0; c <= numStereoBands; ++c)
        {
            auto col = columnBounds (c);
            if (c == selected)
            {
                g.setColour (colours::stereo.withAlpha (0.16f));
                g.fillRoundedRectangle (col.reduced (1.0f), 6.0f * s);
                g.setColour (colours::stereo.withAlpha (0.7f));
                g.drawRoundedRectangle (col.reduced (1.0f), 6.0f * s, 1.2f * s);
            }
            if (c > 0)
            {
                g.setColour (colours::dim.withAlpha (c == numStereoBands ? 0.35f : 0.15f));
                g.drawVerticalLine ((int) col.getX(), plot.getY(), b.getBottom() - 4.0f * s);
            }

            const auto& cd = columns[(size_t) c];
            auto text = col.withTop (textTop).reduced (3.0f * s, 0.0f);
            g.setColour (colours::text);
            g.setFont (font (11.5f * s, true));
            g.drawFittedText (cd.range, text.removeFromTop (15.0f * s).toNearestInt(), juce::Justification::centred, 1, 0.7f);
            g.setColour (cd.actionColour);
            g.setFont (font (11.0f * s));
            g.drawFittedText (cd.action, text.removeFromTop (28.0f * s).toNearestInt(), juce::Justification::centredTop, 2, 0.7f);
            g.setColour (colours::dim);
            g.setFont (font (10.5f * s));
            g.drawFittedText (cd.mono, text.removeFromTop (14.0f * s).toNearestInt(), juce::Justification::centred, 1, 0.7f);
            if (cd.tag.isNotEmpty())
            {
                auto pill = text.removeFromTop (16.0f * s).withSizeKeepingCentre (juce::jmin (text.getWidth(), 58.0f * s), 14.0f * s);
                const auto pc = cd.manual ? colours::warning : colours::ok;
                g.setColour (pc.withAlpha (0.15f));
                g.fillRoundedRectangle (pill, 7.0f * s);
                g.setColour (pc);
                g.drawRoundedRectangle (pill, 7.0f * s, 1.0f);
                g.setFont (font (9.5f * s, true));
                g.drawText (cd.tag, pill, juce::Justification::centred);
            }
        }

        if (! hasData)
        {
            g.setColour (colours::dim);
            g.setFont (font (12.0f * s));
            g.drawFittedText (emptyText, plot.withRight (columnBounds (numStereoBands).getX()).reduced (20.0f * s, 0.0f).toNearestInt(),
                              juce::Justification::centred, 2);
            return;
        }

        // guide lines: 100 % and 50 % mono share
        g.setColour (colours::dim.withAlpha (0.2f));
        for (float v : { 1.0f, 0.5f })
            g.drawHorizontalLine ((int) yFor (v, plot), plot.getX(), columnBounds (numStereoBands).getX());
        g.setFont (font (9.0f * s));
        g.drawText ("100 %", juce::Rectangle<float> (plot.getX() + 2.0f, yFor (1.0f, plot) - 12.0f * s, 40.0f * s, 11.0f * s), juce::Justification::centredLeft);
        g.drawText ("50 %", juce::Rectangle<float> (plot.getX() + 2.0f, yFor (0.5f, plot) - 12.0f * s, 40.0f * s, 11.0f * s), juce::Justification::centredLeft);

        auto curve = [&] (bool after)
        {
            juce::Path p;
            bool started = false;
            juce::Point<float> prev;
            for (int c = 0; c < numStereoBands; ++c)
            {
                const auto& cd = columns[(size_t) c];
                if (! cd.hasMono) { started = false; continue; }
                const float v = after && cd.hasAfter ? cd.after : cd.before;
                const juce::Point<float> pt (columnBounds (c).getCentreX(), yFor (v, plot));
                if (! started) { p.startNewSubPath (pt); started = true; }
                else
                {
                    const float mx = (prev.x + pt.x) * 0.5f;
                    p.cubicTo (mx, prev.y, mx, pt.y, pt.x, pt.y);
                }
                prev = pt;
            }
            return p;
        };

        bool anyAfter = false;
        for (int c = 0; c < numStereoBands; ++c) anyAfter = anyAfter || columns[(size_t) c].hasAfter;

        if (anyAfter)
        {
            g.setColour (colours::dim.withAlpha (0.6f));
            const float dashes[] = { 4.0f * s, 3.0f * s };
            juce::Path dashed;
            juce::PathStrokeType (1.2f * s).createDashedStroke (dashed, curve (false), dashes, 2);
            g.fillPath (dashed);
        }

        const auto main = curve (true);
        juce::Path fill (main);
        const float x0 = columnBounds (0).getCentreX(), x1 = columnBounds (numStereoBands - 1).getCentreX();
        fill.lineTo (x1, plot.getBottom());
        fill.lineTo (x0, plot.getBottom());
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colours::cyan.withAlpha (0.28f), x0, plot.getY(), colours::stereo.withAlpha (0.05f), x0, plot.getBottom(), false));
        g.fillPath (fill);
        g.setGradientFill (juce::ColourGradient (colours::cyan, x0, plot.getY(), colours::stereo, x1, plot.getY(), false));
        g.strokePath (main, juce::PathStrokeType (2.0f * s));

        for (int c = 0; c < numStereoBands; ++c)
        {
            const auto& cd = columns[(size_t) c];
            if (! cd.hasMono) continue;
            const float v = cd.hasAfter ? cd.after : cd.before;
            const juce::Point<float> pt (columnBounds (c).getCentreX(), yFor (v, plot));
            const auto col = colours::cyan.interpolatedWith (colours::stereo, (float) c / (float) (numStereoBands - 1));
            g.setColour (col.withAlpha (0.3f));
            g.fillEllipse (pt.x - 7.0f * s, pt.y - 7.0f * s, 14.0f * s, 14.0f * s);
            g.setColour (col.brighter (0.4f));
            g.fillEllipse (pt.x - 4.0f * s, pt.y - 4.0f * s, 8.0f * s, 8.0f * s);
        }
    }

private:
    juce::Rectangle<float> plotArea() const
    {
        auto b = getLocalBounds().toFloat().reduced (4.0f, 4.0f);
        return b.withHeight (b.getHeight() * 0.42f);
    }

    juce::Rectangle<float> columnBounds (int c) const
    {
        auto b = getLocalBounds().toFloat().reduced (4.0f, 4.0f);
        const float unit = b.getWidth() / ((float) numStereoBands + 0.85f);
        if (c < numStereoBands)
            return { b.getX() + unit * (float) c, b.getY(), unit, b.getHeight() };
        return { b.getX() + unit * (float) numStereoBands, b.getY(), b.getRight() - (b.getX() + unit * (float) numStereoBands), b.getHeight() };
    }

    static float yFor (float v, juce::Rectangle<float> plot)
    {
        return plot.getBottom() - juce::jlimit (0.0f, 1.0f, v) * (plot.getHeight() - 10.0f) - 4.0f;
    }

    int columnAt (juce::Point<float> p) const
    {
        for (int c = 0; c <= numStereoBands; ++c)
            if (columnBounds (c).contains (p))
                return c;
        return -1;
    }
};

//==============================================================================
MoonPhaseAudioProcessorEditor::MoonPhaseAudioProcessorEditor (MoonPhaseAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    lookAndFeel = std::make_unique<MoonLookAndFeel>();
    setLookAndFeel (lookAndFeel.get());

    auto& state = processor.getState();

    trackAlignToggle.getProperties().set ("accent", (juce::int64) colours::trackAlign.getARGB());
    stereoToggle.getProperties().set ("accent", (juce::int64) colours::stereo.getARGB());
    bypassButton.getProperties().set ("accent", (juce::int64) colours::warning.getARGB());
    originalButton.getProperties().set ("accent", (juce::int64) colours::ok.getARGB());
    invertButton.getProperties().set ("accent", (juce::int64) colours::warning.getARGB());

    taAttachment       = std::make_unique<ButtonAttachment> (state, param::trackAlignOn, trackAlignToggle);
    scAttachment       = std::make_unique<ButtonAttachment> (state, param::stereoOn, stereoToggle);
    bypassAttachment   = std::make_unique<ButtonAttachment> (state, param::bypass, bypassButton);
    originalAttachment = std::make_unique<ButtonAttachment> (state, param::listenOriginal, originalButton);
    invertAttachment   = std::make_unique<ButtonAttachment> (state, param::trackAlignInvert, invertButton);
    monoAttachment     = std::make_unique<ButtonAttachment> (state, param::monoCheck, monoButton);
    followAttachment   = std::make_unique<ButtonAttachment> (state, param::trackAlignFollow, followButton);
    followButton.getProperties().set ("accent", (juce::int64) colours::cyan.getARGB());
    addAndMakeVisible (followButton);
    deltaAttachment    = std::make_unique<ButtonAttachment> (state, param::listenDelta, deltaButton);
    monoButton.getProperties().set ("accent", (juce::int64) colours::cyan.getARGB());
    deltaButton.getProperties().set ("accent", (juce::int64) colours::stereo.getARGB());
    addAndMakeVisible (monoButton);
    addAndMakeVisible (deltaButton);
    proofLabel.setColour (juce::Label::textColourId, colours::text);
    proofLabel.setMinimumHorizontalScale (0.6f);
    proofLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (proofLabel);

    for (auto* b : { &trackAlignToggle, &stereoToggle, &bypassButton, &originalButton, &invertButton })
        addAndMakeVisible (b);

    auto styleSlider = [this] (juce::Slider& slider, juce::Colour accent)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 90, 24);
        slider.setColour (juce::Slider::thumbColourId, accent);
        slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
        slider.setColour (juce::Slider::textBoxOutlineColourId, colours::dim.withAlpha (0.45f));
        slider.setColour (juce::Slider::textBoxBackgroundColourId, colours::panelDeep);
        addAndMakeVisible (slider);
    };
    styleSlider (delaySlider, colours::trackAlign);
    styleSlider (rotationSlider, colours::trackAlign);
    styleSlider (amountSlider, colours::stereo);
    styleSlider (widthSlider, colours::stereo);
    styleSlider (balanceSlider, colours::stereo);
    styleSlider (phaseSlider, colours::stereo);

    delayAttachment    = std::make_unique<SliderAttachment> (state, param::trackAlignDelay, delaySlider);
    rotationAttachment = std::make_unique<SliderAttachment> (state, param::trackAlignRotation, rotationSlider);
    amountAttachment   = std::make_unique<SliderAttachment> (state, param::stereoAmount, amountSlider);
    delaySlider.setDoubleClickReturnValue (true, 0.0);
    rotationSlider.setDoubleClickReturnValue (true, 0.0);
    amountSlider.setDoubleClickReturnValue (true, 100.0);

    // a user gesture on a band slider makes that unit MANUAL
    for (auto* slider : { &widthSlider, &balanceSlider, &phaseSlider })
    {
        slider->onDragStart = [this] { if (selectedUnit >= 0) processor.setStereoManual (selectedUnit, true); };
        slider->onValueChange = [this, slider]
        {
            if (selectedUnit >= 0 && (slider->isMouseButtonDown (true) || slider->hasKeyboardFocus (true)))
                processor.setStereoManual (selectedUnit, true);
        };
    }

    for (auto* label : { &delayLabel, &rotationLabel, &amountLabel, &widthLabel, &balanceLabel, &phaseLabel, &unitLabel, &unitHint })
    {
        label->setColour (juce::Label::textColourId, colours::text);
        label->setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (label);
    }
    unitHint.setColour (juce::Label::textColourId, colours::dim);
    unitHint.setJustificationType (juce::Justification::centred);

    languageButton.onClick = [this] { setLanguage (lang == i18n::Lang::Ru ? i18n::Lang::En : i18n::Lang::Ru, true); };
    sizeButton.onClick     = [this] { showSizeMenu(); };
    analyzeButton.onClick  = [this] { processor.requestTrackAlignAnalysis(); refreshStatuses(); };
    abButton.onClick       = [this] { processor.toggleAB(); refreshStatuses(); };
    stereoAnalyzeButton.onClick = [this] { processor.requestStereoAnalysis(); unitChosenByUser = false; refreshStatuses(); };
    applyButton.onClick    = [this] { processor.applyTrackAlignResult(); refreshStatuses(); };
    backToAutoButton.onClick = [this] { if (selectedUnit >= 0) processor.resetStereoUnitToAuto (selectedUnit); refreshStatuses(); };
    resetAllButton.onClick = [this] { processor.resetAllStereoToAuto(); refreshStatuses(); };

    applyButton.setColour (juce::TextButton::buttonColourId, colours::ok.withAlpha (0.3f));
    analyzeButton.setColour (juce::TextButton::buttonColourId, colours::trackAlign.withAlpha (0.35f));
    stereoAnalyzeButton.setColour (juce::TextButton::buttonColourId, colours::stereo.withAlpha (0.4f));
    backToAutoButton.setColour (juce::TextButton::buttonColourId, colours::ok.withAlpha (0.2f));
    resetAllButton.setColour (juce::TextButton::buttonColourId, colours::panel.brighter (0.1f));
    for (auto* b : { &languageButton, &sizeButton, &analyzeButton, &abButton, &applyButton, &stereoAnalyzeButton, &backToAutoButton, &resetAllButton })
        addAndMakeVisible (b);

    for (auto* row : { &taMainRow, &taSidechainRow, &taLatencyRow, &stereoRow,
                       &analysisRow, &shiftRow, &polarityRow, &gainRow, &stabilityRow, &typeRow, &currentRow, &stereoAnalysisRow })
    {
        row->name.setColour (juce::Label::textColourId, colours::dim);
        row->value.setJustificationType (juce::Justification::centredRight);
        row->value.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (row->name);
        addAndMakeVisible (row->value);
    }

    for (auto& tile : tiles)
    {
        tile.name.setColour (juce::Label::textColourId, colours::dim);
        tile.value.setColour (juce::Label::textColourId, colours::text);
        tile.name.setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (tile.name);
        addAndMakeVisible (tile.value);
    }
    cpuLabel.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (cpuLabel);

    graph = std::make_unique<CorrelationGraph>();
    addAndMakeVisible (*graph);

    goniometer = std::make_unique<Goniometer> ([this] (float* l, float* r, int n) { return processor.getStereoEngineForUi().readScope (l, r, n); });
    addAndMakeVisible (*goniometer);
    meters = std::make_unique<LevelMeters>();
    addAndMakeVisible (*meters);
    bandView = std::make_unique<BandView>();
    bandView->onSelect = [this] (int unit) { unitChosenByUser = true; selectStereoUnit (unit); };
    addAndMakeVisible (*bandView);

    // Language: saved global choice, otherwise the system language.
    juce::SharedResourcePointer<GlobalSettings> settings;
    auto* user = settings->properties.getUserSettings();
    const auto saved = user->getValue ("language");
    setLanguage (saved == "ru" ? i18n::Lang::Ru : saved == "en" ? i18n::Lang::En : i18n::systemDefault(), false);

    // Size: the project's size, otherwise the global default (A10.2).
    auto size = processor.getSavedEditorSize();
    if (! processor.hasSavedEditorSize() && user->containsKey ("uiWidth"))
        size = { user->getIntValue ("uiWidth", 1200), user->getIntValue ("uiHeight", 800) };

    setResizable (true, true);
    setResizeLimits (960, 640, 1800, 1200);
    getConstrainer()->setFixedAspectRatio (1.5);
    setSize (juce::jlimit (960, 1800, size.x), juce::jlimit (640, 1200, size.y));
    sizeRestored = true;

    selectedUnit = -2;            // force the first selection to initialise the sliders
    selectStereoUnit (-1);
    refreshStatuses();
    startTimerHz (15);
}

MoonPhaseAudioProcessorEditor::~MoonPhaseAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void MoonPhaseAudioProcessorEditor::setLanguage (i18n::Lang newLang, bool persist)
{
    lang = newLang;

    if (persist)
    {
        juce::SharedResourcePointer<GlobalSettings> settings;
        auto* user = settings->properties.getUserSettings();
        user->setValue ("language", lang == i18n::Lang::Ru ? "ru" : "en");
        user->saveIfNeeded();
    }

    refreshTexts();
    refreshStatuses();
    repaint();
}

void MoonPhaseAudioProcessorEditor::showSizeMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (i18n::get (Str::WindowSize, lang));
    const int current = juce::roundToInt (100.0 * getWidth() / 1200.0);
    for (int pct : { 75, 100, 125, 150 })
        menu.addItem (pct, juce::String (pct) + " %", true, std::abs (current - pct) < 3);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sizeButton),
                        [safe = juce::Component::SafePointer<MoonPhaseAudioProcessorEditor> (this)] (int result)
                        {
                            if (safe == nullptr || result <= 0) return;
                            const int w = juce::jlimit (960, 1800, 1200 * result / 100);
                            safe->setSize (w, w * 2 / 3);
                        });
}

void MoonPhaseAudioProcessorEditor::refreshTexts()
{
    auto t = [this] (Str id) { return i18n::get (id, lang); };

    languageButton.setButtonText (lang == i18n::Lang::Ru ? "RU | en" : "ru | EN");
    languageButton.setTooltip (t (Str::HintLanguage));
    sizeButton.setTooltip (t (Str::HintWindowSize));

    trackAlignToggle.setTooltip (t (Str::HintTrackAlignOn));
    stereoToggle.setTooltip (t (Str::HintStereoOn));
    bypassButton.setButtonText (t (Str::Bypass));
    bypassButton.setTooltip (t (Str::HintBypass));
    originalButton.setTooltip (t (Str::HintOriginal));
    analyzeButton.setButtonText (t (Str::Analyze));
    analyzeButton.setTooltip (t (Str::HintAnalyze));
    abButton.setTooltip (t (Str::HintAB));
    applyButton.setButtonText (t (Str::Apply));
    applyButton.setTooltip (t (Str::HintApply));
    invertButton.setButtonText (t (Str::PhaseInvert));
    invertButton.setTooltip (t (Str::HintInvert));
    delayLabel.setText (t (Str::Delay), juce::dontSendNotification);
    delayLabel.setTooltip (t (Str::HintDelay));
    delaySlider.setTooltip (t (Str::HintDelay));
    rotationLabel.setTooltip (t (Str::HintRotation));
    rotationSlider.setTooltip (t (Str::HintRotation));

    amountLabel.setText (t (Str::Amount), juce::dontSendNotification);
    amountLabel.setTooltip (t (Str::HintAmount));
    amountSlider.setTooltip (t (Str::HintAmount));
    balanceLabel.setText (t (Str::MsBalance), juce::dontSendNotification);
    balanceLabel.setTooltip (t (Str::HintMsBalance));
    balanceSlider.setTooltip (t (Str::HintMsBalance));
    phaseLabel.setText (t (Str::PhaseRotation), juce::dontSendNotification);
    phaseLabel.setTooltip (t (Str::HintPhaseRotation));
    phaseSlider.setTooltip (t (Str::HintPhaseRotation));
    backToAutoButton.setButtonText (t (Str::BackToAuto));
    backToAutoButton.setTooltip (t (Str::HintBackToAuto));
    resetAllButton.setButtonText (t (Str::ResetAll));
    resetAllButton.setTooltip (t (Str::HintResetAll));

    auto setName = [] (StatusRow& row, const juce::String& text, const juce::String& hint)
    {
        row.name.setText (text, juce::dontSendNotification);
        row.name.setTooltip (hint);
        row.value.setTooltip (hint);
    };

    setName (taMainRow, t (Str::MainInput) + " (Bass)", t (Str::HintMainStatus));
    setName (taSidechainRow, t (Str::SidechainInput) + " (Kick)", t (Str::HintSidechainStatus));
    setName (taLatencyRow, t (Str::Latency), t (Str::HintLatency));
    setName (stereoRow, t (Str::StereoInput), t (Str::HintStereoStatus));
    setName (analysisRow, t (Str::Analysis), t (Str::HintAnalyze));
    setName (shiftRow, t (Str::ResultShift), t (Str::HintShift));
    setName (polarityRow, t (Str::ResultPolarity), t (Str::HintPolarity));
    setName (gainRow, t (Str::ResultSumGain), t (Str::HintSumGain));
    setName (stabilityRow, t (Str::ResultStability), t (Str::HintStability));
    setName (typeRow, t (Str::ResultType), t (Str::HintType));
    setName (currentRow, t (Str::CurrentSetting), t (Str::HintCurrentSetting));
    setName (stereoAnalysisRow, {}, t (Str::HintStereoAnalyze));
    stereoAnalyzeButton.setButtonText (t (Str::Analyze));
    stereoAnalyzeButton.setTooltip (t (Str::HintStereoAnalyze));

    const Str tileNames[] = { Str::MeterCorrelation, Str::MeterMono, Str::MeterWidth, Str::MeterMS };
    const Str tileHints[] = { Str::HintCorrelation, Str::HintMono, Str::HintWidth, Str::HintMS };
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        tiles[i].name.setText (t (tileNames[i]), juce::dontSendNotification);
        tiles[i].name.setTooltip (t (tileHints[i]));
        tiles[i].value.setTooltip (t (tileHints[i]));
    }
    cpuLabel.setTooltip (t (Str::HintCpu));
    followButton.setButtonText (t (Str::FollowButton));
    followButton.setTooltip (t (Str::HintFollow));
    monoButton.setButtonText (t (Str::MonoButton));
    monoButton.setTooltip (t (Str::HintMonoButton));
    deltaButton.setButtonText (t (Str::DeltaButton));
    deltaButton.setTooltip (t (Str::HintDeltaButton));
    proofLabel.setTooltip (t (Str::HintProof));

    graph->setTexts (t (Str::GraphTitle), t (Str::GraphEmpty));
    graph->setTooltip (t (Str::HintGraph));
    goniometer->setTooltip (t (Str::HintGoniometer));
    meters->setTooltip (t (Str::HintMeters));
    bandView->emptyText = t (Str::PressAnalyzeStereo);
    bandView->generalTooltip = t (Str::HintBandView);
}

void MoonPhaseAudioProcessorEditor::setStatus (StatusRow& row, SignalStatus status)
{
    juce::Colour c = colours::dim;

    switch (status)
    {
        case SignalStatus::SignalOk:              c = colours::ok; break;
        case SignalStatus::WaitingForAudio:       c = colours::waiting; break;
        case SignalStatus::SignalTooLow:
        case SignalStatus::SidechainSilent:       c = colours::warning; break;
        case SignalStatus::SidechainNotConnected:
        case SignalStatus::NeedsStereo:           c = colours::problem; break;
        case SignalStatus::BlockOff:              c = colours::dim; break;
    }

    row.value.setText (i18n::statusText (status, lang), juce::dontSendNotification);
    row.value.setColour (juce::Label::textColourId, c);
    row.value.setTooltip (i18n::statusHint (status, lang));
}

void MoonPhaseAudioProcessorEditor::refreshStatuses()
{
    // If the host stopped calling the audio callback, the last measured state
    // is stale: show "waiting for audio" instead.
    const bool flowing = processor.isAudioFlowing();
    auto adjust = [flowing] (SignalStatus s)
    {
        if (! flowing && (s == SignalStatus::SignalOk || s == SignalStatus::SignalTooLow || s == SignalStatus::SidechainSilent))
            return SignalStatus::WaitingForAudio;
        return s;
    };

    setStatus (taMainRow, adjust (processor.getTrackAlignMainStatus()));
    setStatus (taSidechainRow, adjust (processor.getTrackAlignSidechainStatus()));
    setStatus (stereoRow, adjust (processor.getStereoStatus()));

    const bool taOn = trackAlignToggle.getToggleState();
    const double sr = processor.getCurrentSampleRate();
    const int lookahead = processor.getTrackAlignLatencySamples();

    if (taOn && sr > 0.0)
    {
        taLatencyRow.value.setText ("PDC " + juce::String (1000.0 * lookahead / sr, 2) + " ms", juce::dontSendNotification);
        taLatencyRow.value.setColour (juce::Label::textColourId, colours::dim);
    }
    else
    {
        setStatus (taLatencyRow, taOn ? SignalStatus::WaitingForAudio : SignalStatus::BlockOff);
    }

    trackAlignToggle.setButtonText (i18n::get (taOn ? Str::On : Str::Off, lang));
    stereoToggle.setButtonText (i18n::get (stereoToggle.getToggleState() ? Str::On : Str::Off, lang));
    originalButton.setButtonText (i18n::get (originalButton.getToggleState() ? Str::ListenOriginal : Str::ListenCorrected, lang));
    abButton.setButtonText (processor.isSlotB() ? "a | B" : "A | b");
    sizeButton.setButtonText (juce::String (juce::roundToInt (100.0 * getWidth() / 1200.0)) + " %");
    rotationLabel.setText (i18n::get (Str::Rotation, lang) + " @ " + juce::String (processor.getTrackAlignRotationHz(), 0) + " Hz",
                           juce::dontSendNotification);
    {
        const auto& ta = processor.getTrackAlignEngine();
        juce::String tip = i18n::get (Str::HintFollow, lang);
        if (followButton.getToggleState() && ta.getFollowHits() > 0)
            tip << "\n\n" << i18n::get (Str::FollowStatus, lang) << ": " << juce::String (ta.getFollowLastDeg(), 0) << degree
                << " (" << signedText (ta.getFollowLastGainDb(), 1) << " dB)";
        followButton.setTooltip (tip);
        followButton.setButtonText (followButton.getToggleState() && ta.getFollowHits() > 0
                                        ? "FOLLOW " + juce::String (ta.getFollowLastDeg(), 0) + degree
                                        : i18n::get (Str::FollowButton, lang));
    }

    if (flowing)
        cpuLabel.setText (i18n::get (Str::Cpu, lang) + "  " + juce::String (processor.getCpuLoad() * 100.0f, 1) + " %", juce::dontSendNotification);
    else
        cpuLabel.setText (i18n::get (Str::Cpu, lang) + "  " + dash, juce::dontSendNotification);

    refreshAnalysis();
    refreshStereo();
}

int MoonPhaseAudioProcessorEditor::unitWithLargestCorrection() const
{
    auto& st = processor.getState();
    int best = -1;
    double bestAmount = 0.0;
    for (int b = 0; b < numStereoBands; ++b)
    {
        const double amount = std::abs (st.getRawParameterValue (param::stereoBandRotation (b))->load()) / 18.0
                            + std::abs (st.getRawParameterValue (param::stereoBandWidth (b))->load() - 100.0) / 10.0
                            + std::abs (st.getRawParameterValue (param::stereoBandBalance (b))->load());
        if (amount > bestAmount + 1.0e-6) { bestAmount = amount; best = b; }
    }
    const double delay = std::abs (st.getRawParameterValue (param::stereoDelay)->load());
    if (best < 0 && delay > 0.0005)
        best = MoonPhaseAudioProcessor::stereoDelayUnit;
    return best;
}

void MoonPhaseAudioProcessorEditor::selectStereoUnit (int unit)
{
    if (unit == selectedUnit && (unit < 0 || widthAttachment != nullptr))
    {
        refreshBandControls();
        return;
    }

    selectedUnit = unit;
    widthAttachment.reset();
    balanceAttachment.reset();
    phaseAttachment.reset();

    auto& state = processor.getState();
    if (unit == MoonPhaseAudioProcessor::stereoDelayUnit)
    {
        widthAttachment = std::make_unique<SliderAttachment> (state, param::stereoDelay, widthSlider);
        widthSlider.setDoubleClickReturnValue (true, 0.0);
    }
    else if (unit >= 0)
    {
        widthAttachment   = std::make_unique<SliderAttachment> (state, param::stereoBandWidth (unit), widthSlider);
        balanceAttachment = std::make_unique<SliderAttachment> (state, param::stereoBandBalance (unit), balanceSlider);
        phaseAttachment   = std::make_unique<SliderAttachment> (state, param::stereoBandRotation (unit), phaseSlider);
        widthSlider.setDoubleClickReturnValue (true, 100.0);
        balanceSlider.setDoubleClickReturnValue (true, 0.0);
        phaseSlider.setDoubleClickReturnValue (true, 0.0);
    }
    else
    {
        // nothing selected: show neutral values (disabled)
        widthSlider.setRange (0.0, 200.0, 0.1);
        widthSlider.textFromValueFunction = [] (double v) { return juce::String (v, 0) + " %"; };
        widthSlider.setValue (100.0, juce::dontSendNotification);
        balanceSlider.setRange (-6.0, 6.0, 0.05);
        balanceSlider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        balanceSlider.setValue (0.0, juce::dontSendNotification);
        phaseSlider.setRange (-180.0, 180.0, 0.1);
        phaseSlider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + degree; };
        phaseSlider.setValue (0.0, juce::dontSendNotification);
        for (auto* sl : { &widthSlider, &balanceSlider, &phaseSlider })
            sl->updateText();
        widthSlider.setDoubleClickReturnValue (true, 100.0);
    }
    bandView->selected = unit;
    refreshBandControls();
    resized();
    repaint();
}

void MoonPhaseAudioProcessorEditor::refreshBandControls()
{
    auto t = [this] (Str id) { return i18n::get (id, lang); };
    const bool scOn = stereoToggle.getToggleState();
    const int unit = selectedUnit;
    const bool isDelay = unit == MoonPhaseAudioProcessor::stereoDelayUnit;

    widthLabel.setText (t (isDelay ? Str::LRDelay : Str::StereoWidth), juce::dontSendNotification);
    widthLabel.setTooltip (t (isDelay ? Str::HintLRDelay : Str::HintStereoWidth));
    widthSlider.setTooltip (t (isDelay ? Str::HintLRDelay : Str::HintStereoWidth));
    for (auto* c : std::initializer_list<juce::Component*> { &balanceSlider, &phaseSlider, &balanceLabel, &phaseLabel })
        c->setVisible (! isDelay);

    const bool enabled = scOn && unit >= 0;
    for (auto* s : { &widthSlider, &balanceSlider, &phaseSlider })
        s->setEnabled (enabled);
    amountSlider.setEnabled (scOn);
    resetAllButton.setEnabled (scOn);

    if (unit < 0)
    {
        unitLabel.setText ({}, juce::dontSendNotification);
        unitHint.setText (t (Str::NothingChanged), juce::dontSendNotification);
        unitHint.setVisible (true);
        backToAutoButton.setVisible (false);
        return;
    }

    unitHint.setVisible (false);
    const bool manual = processor.isStereoManual (unit);
    const auto name = isDelay ? t (Str::LRUnit) : t (Str::BandWord) + " " + bandRange (unit);
    unitLabel.setText (name + dot + t (manual ? Str::ManualMark : Str::AutoMark), juce::dontSendNotification);
    unitLabel.setColour (juce::Label::textColourId, manual ? colours::warning : colours::text);
    backToAutoButton.setVisible (manual);
    backToAutoButton.setEnabled (scOn);
}

void MoonPhaseAudioProcessorEditor::refreshStereo()
{
    using SS = StereoAnalysisStatus;
    const auto v = processor.getStereoAnalysis();
    auto t = [this] (Str id) { return i18n::get (id, lang); };
    auto& st = processor.getState();

    // ---- result tiles: live, real measurements only
    auto setTile = [] (Tile& tile, const juce::String& text, juce::Colour colour)
    {
        tile.value.setText (text, juce::dontSendNotification);
        tile.value.setColour (juce::Label::textColourId, colour);
    };
    if (v.metersValid)
    {
        setTile (tiles[0], signedText (v.correlation, 2), v.correlation < -0.2f ? colours::warning : colours::text);
        setTile (tiles[1], juce::String (v.monoShare * 100.0f, 1) + " %", v.monoShare < 0.4f ? colours::warning : colours::text);
        setTile (tiles[2], juce::String (juce::roundToInt (v.widthPercent)) + " %", colours::text);
        setTile (tiles[3], signedText (v.msBalanceDb, 1) + " dB", colours::text);
    }
    else
        for (auto& tile : tiles)
            setTile (tile, dash, colours::dim);

    meters->setLevels (processor.getStereoLevelDb (0), processor.getStereoLevelDb (1), processor.getStereoLevelDb (2), v.metersValid);
    goniometer->setActive (v.metersValid);

    // ---- analysis status
    juce::String status = i18n::stereoStatusText (v.status, lang);
    if ((v.status == SS::Capturing || v.status == SS::WaitingForAudio) && v.capturedSeconds > 0.0)
        status << "  " << juce::String (v.capturedSeconds, 1) << " / " << juce::String (v.totalSeconds, 1) << " s";

    juce::Colour c = colours::dim;
    switch (v.status)
    {
        case SS::NoProblems: case SS::Corrected: c = colours::ok; break;
        case SS::ProblemsFound: case SS::NoSafeImprovement: c = colours::warning; break;
        case SS::Capturing: case SS::Calculating: c = colours::stereo.brighter (0.4f); break;
        case SS::WaitingForAudio:               c = colours::waiting; break;
        case SS::NeedsStereo: case SS::SignalTooLow: c = colours::problem; break;
        case SS::Idle: case SS::BlockOff:       c = colours::dim; break;
    }
    stereoAnalysisRow.value.setText (status, juce::dontSendNotification);
    stereoAnalysisRow.value.setColour (juce::Label::textColourId, c);
    stereoAnalysisRow.value.setTooltip (i18n::stereoStatusHint (v.status, lang));
    stereoAnalyzeButton.setEnabled (stereoToggle.getToggleState() && v.status != SS::Capturing
                                    && v.status != SS::Calculating && v.status != SS::NeedsStereo);

    // ---- proof: what the optimizer measured on the analysed audio
    {
        juce::String proof;
        if (v.hasSolution && v.solution.status == StereoSolutionStatus::Applied && v.status == SS::Corrected)
            proof << t (Str::ProofTitle) << ":\n" << t (Str::MonoWord) << " "
                  << juce::roundToInt (v.solution.monoOverallBefore * 100.0) << " " << arrow << " "
                  << juce::roundToInt (v.solution.monoOverallAfter * 100.0) << " %" << dot
                  << t (Str::TimbreWord) << " " << juce::String::fromUTF8 ("\xc2\xb1") << juce::String (v.solution.spectralDeviationDb, 1) << " dB"
                  << "\n(" << t (Str::AtAmount) << ")";
        proofLabel.setText (proof, juce::dontSendNotification);
    }

    // ---- band view
    const bool haveAnalysis = v.hasResult && v.result.valid
                           && v.status != SS::Capturing && v.status != SS::Calculating && v.status != SS::BlockOff
                           && v.status != SS::NeedsStereo;
    const bool haveSolution = haveAnalysis && v.hasSolution && v.solution.status != StereoSolutionStatus::NotValid;
    bandView->hasData = haveAnalysis;

    for (int b = 0; b < numStereoBands; ++b)
    {
        auto& col = bandView->columns[(size_t) b];
        col.range = bandRange (b);
        col.manual = processor.isStereoManual (b);

        const double rot = st.getRawParameterValue (param::stereoBandRotation (b))->load();
        const double width = st.getRawParameterValue (param::stereoBandWidth (b))->load();
        const double bal = st.getRawParameterValue (param::stereoBandBalance (b))->load();

        juce::StringArray parts;
        if (std::abs (rot) >= 0.05)        parts.add (t (Str::ActPhase) + " " + signedText (rot, 0) + degree);
        if (std::abs (width - 100.0) >= 0.05) parts.add (t (Str::ActWidth) + " " + juce::String (juce::roundToInt (width)) + " %");
        if (std::abs (bal) >= 0.025)       parts.add ("M/S " + signedText (bal, 1) + " dB");
        const bool changed = ! parts.isEmpty();

        if (changed)
        {
            col.action = parts.joinIntoString (", ");
            col.actionColour = colours::cyan;
        }
        else if (haveSolution)
        {
            Str a = Str::ActUntouched;
            juce::Colour ac = colours::dim;
            switch (v.solution.action[(size_t) b])
            {
                case BandAction::NoSignal:          a = Str::ActNoSignal; break;
                case BandAction::Fine:              a = Str::ActUntouched; ac = colours::ok; break;
                case BandAction::KeptWide:          a = Str::ActWide; ac = colours::stereo.brighter (0.5f); break;
                case BandAction::PartsOnly:         a = Str::ActParts; ac = colours::warning; break;
                case BandAction::DelayFixed:        a = Str::ActDelayFixed; ac = colours::cyan; break;
                case BandAction::NoSafeImprovement: a = Str::ActNoSafe; ac = colours::warning; break;
                case BandAction::SmoothAligned:     a = Str::ActSmooth; ac = colours::cyan; break;
                case BandAction::AiKeptWide:        a = Str::ActAiWide; ac = colours::stereo.brighter (0.5f); break;
                case BandAction::Rotated:
                case BandAction::Manual:            a = Str::ActUntouched; break;
            }
            col.action = t (a);
            if (v.solution.action[(size_t) b] == BandAction::AiKeptWide)
                col.action << " " << juce::roundToInt (v.solution.aiWide[(size_t) b] * 100.0f) << " %";
            col.actionColour = ac;
        }
        else if (haveAnalysis)
        {
            col.action = i18n::bandClassText ((int) v.result.bands[(size_t) b].cls, lang);
            col.actionColour = colours::dim;
        }
        else
        {
            col.action = dash;
            col.actionColour = colours::dim;
        }

        col.tag = haveAnalysis && (changed || col.manual) ? t (col.manual ? Str::ManualMark : Str::AutoMark) : juce::String();

        const auto& band = v.result.bands[(size_t) b];
        col.hasMono = haveAnalysis && band.cls != BandClass::NoSignal;
        col.before = (float) (haveSolution ? v.solution.monoBefore[(size_t) b] : band.monoShare);
        // the predicted "after" is only valid while the band follows the optimizer
        col.hasAfter = haveSolution && v.solution.status == StereoSolutionStatus::Applied && ! col.manual
                    && v.solution.action[(size_t) b] != BandAction::Manual;
        col.after = (float) v.solution.monoAfter[(size_t) b];
        if (col.hasMono)
            col.mono = t (Str::MonoWord) + " " + juce::String (juce::roundToInt (col.before * 100.0f))
                     + (col.hasAfter && std::abs (col.after - col.before) >= 0.005f ? " " + arrow + " " + juce::String (juce::roundToInt (col.after * 100.0f)) : juce::String())
                     + " %";
        else
            col.mono = {};

        juce::String details = i18n::bandClassHint ((int) band.cls, lang);
        if (haveAnalysis && band.cls != BandClass::NoSignal)
        {
            details << "\n\n" << t (Str::CorrWord) << " " << juce::String (band.correlation, 2)
                    << "  ICC " << juce::String (band.coherence, 2)
                    << "  ICPD " << juce::String (band.phaseDiffDeg, 0) << degree
                    << "  ICLD " << juce::String (band.levelDiffDb, 1) << " dB"
                    << "  " << juce::String (band.energyDb, 0) << " dBFS";
            for (const auto& seg : band.problemSegments)
                details << "\n" << juce::String (seg.startSec, 1) << juce::String::fromUTF8 ("\xe2\x80\x93") << juce::String (seg.endSec, 1) << " s";
            if (col.hasAfter)
                details << "\n" << signedText (v.solution.monoGainDb[(size_t) b], 1) << " dB mono";
            if (haveSolution && v.solution.aiAvailable)
                details << "\n" << t (Str::AiAdvice) << ": wide " << juce::roundToInt (v.solution.aiWide[(size_t) b] * 100.0f)
                        << " % / problem " << juce::roundToInt (v.solution.aiProblem[(size_t) b] * 100.0f) << " %";
        }
        col.tooltip = haveAnalysis ? details : juce::String();
    }

    // L/R delay unit
    {
        auto& col = bandView->columns[numStereoBands];
        col.range = t (Str::LRUnit);
        col.manual = processor.isStereoManual (MoonPhaseAudioProcessor::stereoDelayUnit);
        col.hasMono = col.hasAfter = false;
        const double d = st.getRawParameterValue (param::stereoDelay)->load();
        if (std::abs (d) >= 0.0005)
        {
            col.action = signedText (d, 2) + " ms";
            col.actionColour = colours::cyan;
        }
        else if (haveAnalysis && v.result.interChannelDelay)
        {
            col.action = t (Str::LRFoundNotUsed) + " " + signedText (v.result.interChannelDelayMs, 2) + " ms";
            col.actionColour = colours::warning;
        }
        else
        {
            col.action = haveAnalysis ? "0.00 ms" : dash;
            col.actionColour = colours::dim;
        }
        col.mono = {};
        col.tag = haveAnalysis && (std::abs (d) >= 0.0005 || col.manual) ? t (col.manual ? Str::ManualMark : Str::AutoMark) : juce::String();
        col.tooltip = t (Str::HintInterChannel)
                    + (haveAnalysis ? "\n\n" + t (Str::InterChannel) + ": " + signedText (v.result.interChannelDelayMs, 3) + " ms ("
                                          + t (v.result.interChannelDelayMs > 0 ? Str::RightLater : Str::LeftLater) + ")"
                                    : juce::String());
    }

    // A10.1: on a new result, select the unit with the largest correction
    if (! unitChosenByUser)
    {
        const int best = unitWithLargestCorrection();
        if (best != selectedUnit)
            selectStereoUnit (best);
    }

    bandView->selected = selectedUnit;
    bandView->update();
    refreshBandControls();
}

void MoonPhaseAudioProcessorEditor::refreshAnalysis()
{
    using AS = AnalysisStatus;
    const auto v = processor.getTrackAlignAnalysis();

    juce::String statusText = i18n::analysisText (v.status, lang);
    if ((v.status == AS::Capturing || v.status == AS::WaitingForAudio) && v.capturedSeconds > 0.0)
        statusText << "  " << juce::String (v.capturedSeconds, 1) << " / " << juce::String (v.totalSeconds, 1) << " s";

    juce::Colour c = colours::dim;
    switch (v.status)
    {
        case AS::Result:
        case AS::AlreadyAligned:        c = colours::ok; break;
        case AS::Capturing:
        case AS::Calculating:           c = colours::trackAlign.brighter (0.4f); break;
        case AS::WaitingForAudio:       c = colours::waiting; break;
        case AS::NoStableSolution:
        case AS::NoSafeImprovement:     c = colours::warning; break;
        case AS::NoKickTransients:
        case AS::SidechainNotConnected:
        case AS::SidechainSilent:
        case AS::MainTooLow:            c = colours::problem; break;
        case AS::Idle:
        case AS::BlockOff:              c = colours::dim; break;
    }

    analysisRow.value.setText (statusText, juce::dontSendNotification);
    analysisRow.value.setColour (juce::Label::textColourId, c);
    analysisRow.value.setTooltip (i18n::analysisHint (v.status, lang));

    analyzeButton.setEnabled (trackAlignToggle.getToggleState() && v.status != AS::Capturing && v.status != AS::Calculating);
    applyButton.setEnabled (v.status == AS::Result);

    // Numbers only for statuses that come from a finished, valid measurement.
    const bool showNumbers = v.hasResult
                          && (v.status == AS::Result || v.status == AS::AlreadyAligned
                              || v.status == AS::NoStableSolution || v.status == AS::NoSafeImprovement);

    auto setValue = [] (StatusRow& row, const juce::String& text, juce::Colour colour)
    {
        row.value.setText (text, juce::dontSendNotification);
        row.value.setColour (juce::Label::textColourId, colour);
    };

    if (! showNumbers)
    {
        for (auto* row : { &shiftRow, &polarityRow, &gainRow, &stabilityRow, &typeRow, &currentRow })
            setValue (*row, dash, colours::dim);
        graph->clear();
        return;
    }

    const auto& r = v.result;
    const bool recommended = v.status == AS::Result;
    const auto valueColour = recommended ? colours::text : colours::dim;
    auto t = [this] (Str id) { return i18n::get (id, lang); };

    if (v.status == AS::AlreadyAligned)
        setValue (shiftRow, "0.00 ms", valueColour);
    else
        setValue (shiftRow, (r.delayMs > 0 ? "+" : "") + juce::String (r.delayMs, 2) + " ms ("
                                + t (r.delayMs < 0 ? Str::Earlier : Str::Later) + ")", valueColour);

    juce::String polarityText = t (r.invert ? Str::PolarityInvert : Str::PolarityNormal);
    if (r.rotationDeg > 0.0)
        polarityText << dot << t (Str::RotationWord) << " " << juce::String (r.rotationDeg, 0) << degree << " @ "
                     << juce::String (r.rotationHz, 0) << " Hz";
    setValue (polarityRow, polarityText, (r.invert || r.rotationDeg > 0.0) && recommended ? colours::warning : valueColour);
    setValue (gainRow, (r.sumGainDb >= 0 ? "+" : "") + juce::String (r.sumGainDb, 1) + " dB", valueColour);
    setValue (stabilityRow, juce::String (juce::roundToInt (r.consistency * 100.0)) + " %" + dot
                                + juce::String (r.numOnsets) + " " + t (Str::Hits) + dot
                                + t (Str::Spread) + " " + juce::String (r.spreadMs, 2) + " ms",
              r.consistency >= 0.6 ? valueColour : colours::warning);
    setValue (typeRow, r.sameSource ? t (Str::TypeSameSource) + " (GCC-PHAT " + juce::String (r.phatDelayMs, 2) + " ms)"
                                    : t (Str::TypeDifferent),
              valueColour);

    // The curve is shown for the polarity currently set, so "up" always means
    // "Kick and Bass reinforce each other" with this setting.
    auto curve = trackAlignCurve (r, std::abs (processor.getTrackAlignRotationHz() - r.rotationHz) < 0.5
                                         ? processor.getTrackAlignRotationDeg() : 0.0);
    if (processor.getTrackAlignInvert())
        for (auto& value : curve) value = -value;
    graph->setData (std::move (curve), r.minDelayMs, r.maxDelayMs,
                    v.status == AS::AlreadyAligned ? 0.0 : r.delayMs, true);

    // Evaluation of the current manual setting against the measured material.
    double predicted = 0.0;
    if (predictTrackAlignGain (r, processor.getTrackAlignDelayMs(), processor.getTrackAlignInvert(),
                               processor.getTrackAlignRotationDeg(), processor.getTrackAlignRotationHz(), predicted))
        setValue (currentRow, (predicted >= 0 ? "+" : "") + juce::String (predicted, 1) + " dB",
                  predicted < -0.05 ? colours::problem : predicted >= config::minGainDb ? colours::ok : colours::text);
    else
        setValue (currentRow, dash, colours::dim);
}

void MoonPhaseAudioProcessorEditor::timerCallback()
{
    refreshStatuses();
}

//==============================================================================
void MoonPhaseAudioProcessorEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / 1200.0f;
    const auto bounds = getLocalBounds().toFloat();

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d1024), bounds.getCentreX(), 0.0f,
                                             colours::background, bounds.getCentreX(), bounds.getBottom(), false));
    g.fillAll();

    // ---- header: logo, name, motto line
    auto header = headerArea.toFloat();
    g.setColour (colours::panel.withAlpha (0.6f));
    g.fillRoundedRectangle (header, 22.0f * s);
    g.setColour (colours::stereo.withAlpha (0.25f));
    g.drawRoundedRectangle (header, 22.0f * s, 1.0f * s);

    const float logoR = header.getHeight() * 0.3f;
    drawMoon (g, { header.getX() + 26.0f * s + logoR, header.getCentreY() }, logoR, colours::stereo, 1.0f);

    auto titleArea = header.withTrimmedLeft (40.0f * s + logoR * 2.0f);
    g.setColour (colours::text);
    g.setFont (font (36.0f * s, true));
    g.drawText ("MOON PHASE", titleArea.withHeight (header.getHeight() * 0.62f), juce::Justification::bottomLeft);
    g.setColour (colours::dim);
    g.setFont (font (13.0f * s));
    g.drawText (i18n::get (Str::Subtitle, lang).toUpperCase(), titleArea.withTrimmedLeft (2.0f * s).withTrimmedTop (header.getHeight() * 0.64f),
                juce::Justification::topLeft);
    g.setFont (font (13.0f * s));
    g.drawText (i18n::get (Str::Version, lang), sizeButton.getBounds().toFloat().translated (-70.0f * s, 0.0f).withWidth (60.0f * s),
                juce::Justification::centredRight);

    auto drawPanel = [&] (juce::Rectangle<int> area, juce::Colour accent, Str title, Str subtitle)
    {
        auto r = area.toFloat();
        const float radius = 18.0f * s;

        g.setGradientFill (juce::ColourGradient (colours::panel.brighter (0.05f), r.getX(), r.getY(), colours::panelDeep, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        g.setColour (accent.withAlpha (0.12f));
        g.drawRoundedRectangle (r.expanded (2.0f * s), radius + 2.0f * s, 4.0f * s);
        g.setColour (accent.withAlpha (0.7f));
        g.drawRoundedRectangle (r, radius, 1.4f * s);

        // "01. TRACK ALIGN": the number in the accent colour
        auto inner = r.reduced (24.0f * s, 20.0f * s);
        auto titleLine = inner.removeFromTop (36.0f * s);
        const auto full = i18n::get (title, lang);
        const auto number = full.upToFirstOccurrenceOf (" ", false, false);
        const auto name = full.fromFirstOccurrenceOf (" ", false, false);
        g.setFont (font (26.0f * s, true));
        const float numberW = 50.0f * s;
        g.setColour (accent.brighter (0.3f));
        g.drawText (number, titleLine.removeFromLeft (numberW), juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.drawText (name, titleLine, juce::Justification::centredLeft);
        g.setColour (colours::dim);
        g.setFont (font (15.0f * s));
        g.drawText (i18n::get (subtitle, lang), inner.removeFromTop (24.0f * s).withTrimmedLeft (numberW), juce::Justification::centredLeft);
    };

    drawPanel (trackAlignArea, colours::trackAlign, Str::TrackAlignTitle, Str::TrackAlignSub);
    drawPanel (stereoArea, colours::stereo, Str::StereoTitle, Str::StereoSub);

    // separators
    {
        const float y = (float) analyzeButton.getY() - 8.0f * s;
        g.setColour (colours::trackAlign.withAlpha (0.25f));
        g.drawHorizontalLine ((int) y, (float) taMainRow.name.getX(), (float) taMainRow.value.getRight());
    }

    // ---- footer
    auto footer = footerArea.toFloat();
    g.setGradientFill (juce::ColourGradient (colours::panel, footer.getX(), footer.getY(), colours::panelDeep, footer.getX(), footer.getBottom(), false));
    g.fillRoundedRectangle (footer, 18.0f * s);
    g.setGradientFill (juce::ColourGradient (colours::trackAlign.withAlpha (0.6f), footer.getX(), footer.getY(),
                                             colours::stereo.withAlpha (0.6f), footer.getRight(), footer.getY(), false));
    g.drawRoundedRectangle (footer, 18.0f * s, 1.2f * s);

    // results title and tile frames
    g.setColour (colours::cyan.withAlpha (0.85f));
    g.setFont (font (14.0f * s, true));
    g.drawText (i18n::get (Str::ResultsTitle, lang), resultsArea.toFloat().removeFromTop (22.0f * s), juce::Justification::centredLeft);
    for (auto& tile : tiles)
    {
        auto r = tile.name.getBounds().getUnion (tile.value.getBounds()).toFloat().expanded (4.0f * s, 2.0f * s);
        g.setColour (colours::panelDeep.withAlpha (0.8f));
        g.fillRoundedRectangle (r, 8.0f * s);
        g.setColour (colours::dim.withAlpha (0.2f));
        g.drawRoundedRectangle (r, 8.0f * s, 1.0f);
    }

    // big moon in the middle
    {
        auto m = moonArea.toFloat();
        const auto c = m.getCentre();
        const float rad = juce::jmin (m.getWidth(), m.getHeight()) * 0.5f;
        juce::ColourGradient ring (colours::cyan.withAlpha (0.9f), c.x - rad, c.y, colours::stereo.withAlpha (0.9f), c.x + rad, c.y, false);
        g.setColour (colours::stereo.withAlpha (0.15f));
        g.fillEllipse (m.expanded (8.0f * s));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff15193a), c.x, c.y, colours::panelDeep, c.x + rad, c.y, true));
        g.fillEllipse (m);
        g.setGradientFill (ring);
        g.drawEllipse (m.reduced (2.0f * s), 3.0f * s);
        drawMoon (g, { c.x, c.y - rad * 0.28f }, rad * 0.26f, colours::stereo, 0.0f);
        g.setColour (colours::text);
        g.setFont (font (16.0f * s, true));
        g.drawText ("MOON", m.withTrimmedTop (rad * 1.02f).withHeight (20.0f * s), juce::Justification::centred);
        g.drawText ("PHASE", m.withTrimmedTop (rad * 1.02f + 20.0f * s).withHeight (20.0f * s), juce::Justification::centred);
    }

    // motto (A10: the motto stays as a label; no "process mode" switch)
    {
        auto mottoArea = juce::Rectangle<float> ((float) moonArea.getRight() + 24.0f * s, footer.getY() + 14.0f * s,
                                                 (float) bypassButton.getX() - (float) moonArea.getRight() - 40.0f * s, 50.0f * s);
        g.setColour (colours::cyan);
        g.setFont (font (15.0f * s, true));
        g.drawFittedText (i18n::get (Str::Motto, lang), mottoArea.toNearestInt(), juce::Justification::centredLeft, 3);
    }
}

void MoonPhaseAudioProcessorEditor::layoutRow (StatusRow& row, juce::Rectangle<int> area, float s)
{
    row.name.setFont (font (15.0f * s));
    row.value.setFont (font (15.0f * s, true));
    row.name.setBounds (area.removeFromLeft (area.getWidth() * 2 / 5));
    row.value.setBounds (area);
}

void MoonPhaseAudioProcessorEditor::resized()
{
    if (sizeRestored)
    {
        processor.setSavedEditorSize (getWidth(), getHeight());
        juce::SharedResourcePointer<GlobalSettings> settings;
        auto* user = settings->properties.getUserSettings();
        user->setValue ("uiWidth", getWidth());
        user->setValue ("uiHeight", getHeight());
    }

    const float s = (float) getWidth() / 1200.0f;
    auto px = [s] (float v) { return juce::roundToInt (v * s); };
    auto area = getLocalBounds().reduced (px (18.0f));

    headerArea = area.removeFromTop (px (84.0f));
    {
        auto h = headerArea.reduced (px (18.0f), 0);
        languageButton.setBounds (h.removeFromRight (px (100.0f)).withSizeKeepingCentre (px (100.0f), px (34.0f)));
        h.removeFromRight (px (10.0f));
        sizeButton.setBounds (h.removeFromRight (px (72.0f)).withSizeKeepingCentre (px (72.0f), px (34.0f)));
    }
    area.removeFromTop (px (14.0f));

    footerArea = area.removeFromBottom (px (176.0f));
    area.removeFromBottom (px (14.0f));

    const int gap = px (16.0f);
    trackAlignArea = area.removeFromLeft ((area.getWidth() - gap) * 47 / 100);
    area.removeFromLeft (gap);
    stereoArea = area;

    const int toggleW = px (104.0f), toggleH = px (42.0f);
    const int rowH = px (24.0f);

    auto placePanel = [&] (juce::Rectangle<int> panel, juce::ToggleButton& toggle)
    {
        auto inner = panel.reduced (px (24.0f), px (20.0f));
        toggle.setBounds (inner.getRight() - toggleW, inner.getY(), toggleW, toggleH);
        inner.removeFromTop (px (82.0f));
        return inner;
    };

    // ================================================================ TRACK ALIGN
    auto ta = placePanel (trackAlignArea, trackAlignToggle);

    taLatencyRow.name.setBounds ({});
    taLatencyRow.value.setFont (font (12.0f * s));
    taLatencyRow.value.setBounds (trackAlignToggle.getX() - px (40.0f), trackAlignToggle.getBottom() + px (2.0f),
                                  trackAlignToggle.getWidth() + px (40.0f), px (18.0f));

    layoutRow (taMainRow, ta.removeFromTop (rowH), s);
    layoutRow (taSidechainRow, ta.removeFromTop (rowH), s);
    ta.removeFromTop (px (14.0f));

    auto analyzeLine = ta.removeFromTop (px (34.0f));
    analyzeButton.setBounds (analyzeLine.removeFromLeft (px (120.0f)));
    analyzeLine.removeFromLeft (px (12.0f));
    analysisRow.name.setBounds ({});
    analysisRow.value.setFont (font (14.0f * s, true));
    analysisRow.value.setJustificationType (juce::Justification::centredLeft);
    analysisRow.value.setBounds (analyzeLine);
    ta.removeFromTop (px (6.0f));

    for (auto* row : { &shiftRow, &polarityRow, &gainRow, &stabilityRow, &typeRow })
    {
        layoutRow (*row, ta.removeFromTop (rowH), s);
        row->name.setFont (font (14.0f * s));
        row->value.setFont (font (14.0f * s, true));
    }

    ta.removeFromTop (px (8.0f));
    auto delayLine = ta.removeFromTop (px (32.0f));
    delayLabel.setFont (font (14.0f * s, true));
    delayLabel.setBounds (delayLine.removeFromLeft (px (78.0f)));
    delaySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, px (92.0f), px (24.0f));
    delaySlider.setBounds (delayLine);
    ta.removeFromTop (px (4.0f));

    auto rotationLine = ta.removeFromTop (px (32.0f));
    rotationLabel.setFont (font (12.0f * s, true));
    rotationLabel.setBounds (rotationLine.removeFromLeft (px (78.0f)));
    rotationSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, px (92.0f), px (24.0f));
    rotationSlider.setBounds (rotationLine);
    ta.removeFromTop (px (6.0f));

    auto controls = ta.removeFromTop (px (32.0f));
    invertButton.setBounds (controls.removeFromLeft (px (124.0f)));
    controls.removeFromLeft (px (6.0f));
    followButton.setBounds (controls.removeFromLeft (px (104.0f)));
    controls.removeFromLeft (px (6.0f));
    applyButton.setBounds (controls.removeFromLeft (px (80.0f)));
    controls.removeFromLeft (px (10.0f));
    layoutRow (currentRow, controls, s);
    currentRow.name.setFont (font (12.0f * s));
    currentRow.value.setFont (font (14.0f * s, true));

    // ================================================================ STEREO CORRECT
    auto sc = placePanel (stereoArea, stereoToggle);

    stereoRow.name.setBounds ({});
    stereoRow.value.setFont (font (12.0f * s));
    stereoRow.value.setBounds (stereoToggle.getX() - px (60.0f), stereoToggle.getBottom() + px (2.0f),
                               stereoToggle.getWidth() + px (60.0f), px (18.0f));

    auto line = sc.removeFromTop (px (32.0f));
    stereoAnalyzeButton.setBounds (line.removeFromLeft (px (120.0f)));
    resetAllButton.setBounds (line.removeFromRight (px (150.0f)));
    line.removeFromLeft (px (12.0f));
    stereoAnalysisRow.name.setBounds ({});
    stereoAnalysisRow.value.setFont (font (14.0f * s, true));
    stereoAnalysisRow.value.setJustificationType (juce::Justification::centredLeft);
    stereoAnalysisRow.value.setBounds (line.withTrimmedRight (px (8.0f)));
    resetAllButton.changeWidthToFitText();
    resetAllButton.setBounds (resetAllButton.getBounds().withRightX (line.getRight() + px (150.0f)).withHeight (px (32.0f)));
    sc.removeFromTop (px (10.0f));

    auto middle = sc.removeFromTop (px (152.0f));
    goniometer->setBounds (middle.removeFromLeft (middle.getHeight()));
    middle.removeFromLeft (px (8.0f));
    meters->setBounds (middle.removeFromLeft (px (64.0f)));
    middle.removeFromLeft (px (14.0f));

    auto sliderRow = [&] (juce::Label& label, juce::Slider& slider, float height, float labelW)
    {
        auto r = middle.removeFromTop (px (height));
        label.setFont (font (12.5f * s, true));
        label.setBounds (r.removeFromLeft (px (labelW)));
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, px (74.0f), px (22.0f));
        slider.setBounds (r);
    };
    sliderRow (amountLabel, amountSlider, 32.0f, 128.0f);
    amountLabel.setFont (font (15.0f * s, true));
    middle.removeFromTop (px (4.0f));

    auto unitLine = middle.removeFromTop (px (24.0f));
    backToAutoButton.setBounds (unitLine.removeFromRight (px (82.0f)).reduced (0, px (1.0f)));
    unitLabel.setFont (font (13.0f * s, true));
    unitLabel.setBounds (unitLine);
    unitHint.setFont (font (12.5f * s));
    unitHint.setBounds (unitLine.withRight (backToAutoButton.getRight()));
    middle.removeFromTop (px (2.0f));

    sliderRow (widthLabel, widthSlider, 29.0f, 128.0f);
    sliderRow (balanceLabel, balanceSlider, 29.0f, 128.0f);
    sliderRow (phaseLabel, phaseSlider, 29.0f, 128.0f);

    sc.removeFromTop (px (10.0f));
    bandView->setBounds (sc);

    // ================================================================ footer
    auto footer = footerArea.reduced (px (22.0f), px (14.0f));
    auto right = footer.removeFromRight (px (190.0f));
    const int buttonH = right.getHeight() / 3;
    bypassButton.setBounds (right.removeFromTop (buttonH).reduced (0, px (4.0f)));
    originalButton.setBounds (right.removeFromTop (buttonH).reduced (0, px (4.0f)));
    {
        auto row = right.reduced (0, px (4.0f));
        monoButton.setBounds (row.removeFromLeft (px (62.0f)));
        row.removeFromLeft (px (6.0f));
        deltaButton.setBounds (row.removeFromLeft (px (44.0f)));
        row.removeFromLeft (px (6.0f));
        abButton.setBounds (row);
    }

    resultsArea = footer.removeFromLeft (px (470.0f));
    {
        auto r = resultsArea;
        r.removeFromTop (px (22.0f));
        auto tileRow = r.removeFromTop (px (46.0f));
        const int tw = tileRow.getWidth() / 4;
        for (auto& tile : tiles)
        {
            auto t = tileRow.removeFromLeft (tw).reduced (px (5.0f), 0);
            tile.name.setFont (font (10.0f * s, true));
            tile.value.setFont (font (19.0f * s, true));
            tile.name.setBounds (t.removeFromTop (px (16.0f)));
            tile.value.setBounds (t);
        }
        r.removeFromTop (px (8.0f));
        graph->setBounds (r);
    }

    footer.removeFromLeft (px (16.0f));
    const int moonSize = juce::jmin (footer.getHeight() + px (4.0f), px (150.0f));
    moonArea = footer.removeFromLeft (moonSize).withSizeKeepingCentre (moonSize, moonSize);
    footer.removeFromLeft (px (20.0f));
    cpuLabel.setFont (font (13.0f * s));
    cpuLabel.setBounds (footer.removeFromBottom (px (24.0f)).withTrimmedRight (px (16.0f)));
    proofLabel.setFont (font (12.5f * s));
    proofLabel.setBounds (footer.withTrimmedTop (px (62.0f)).withTrimmedRight (px (12.0f)));
}
