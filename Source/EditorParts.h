#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Format.h"
#include "ListeningLedger.h"
#include "LoopCounter.h"
#include "SettingsSpec.h"
#include "SnapshotTypes.h"
#include "Zanders/ZandersDraw.h"
#include "Zanders/ZandersLookAndFeel.h"

#include <functional>
#include <map>
#include <vector>

namespace CookedEars::Ui
{
    inline juce::Font legendFont (float s)      { return Zanders::Fonts::legend (11.0f * s, true, 0.16f); }
    inline juce::Font readoutFont (float s)     { return Zanders::Fonts::readout (10.0f * s); }
    inline juce::Font smallReadoutFont (float s){ return Zanders::Fonts::readout (9.0f * s); }
    inline juce::Font windowFont (float s)      { return Zanders::Fonts::legend (11.0f * s, true, 0.12f); }

    inline juce::Colour zoneColour (const Zanders::Theme& t, double fraction, bool lit)
    {
        if (fraction < 0.6)
            return lit ? t.meter.low : t.meter.lowOff;
        if (fraction < 0.85)
            return lit ? t.meter.mid : t.meter.midOff;
        return lit ? t.meter.high : t.meter.highOff;
    }

    inline void legendRow (juce::Graphics& g, juce::Rectangle<float> row, const juce::String& legend,
                           const juce::String& readout, float s)
    {
        const auto& t = Zanders::theme();
        g.setFont (legendFont (s));
        Zanders::Draw::engravedText (g, legend, row, juce::Justification::centredLeft, t.ink.regular, t, s);
        g.setFont (readoutFont (s));
        Zanders::Draw::engravedText (g, readout, row, juce::Justification::centredRight, t.ink.muted, t, s);
    }

    class ScoreDisplay final : public juce::Component, public juce::TooltipClient
    {
    public:
        ScoreDisplay() { setInterceptsMouseClicks (true, false); }

        void setScore (double newScore)
        {
            const int rounded = juce::jlimit (0, 100, juce::roundToInt (newScore));
            if (rounded != shown)
            {
                shown = rounded;
                repaint();
            }
        }

        int getShownScore() const noexcept { return shown; }

        juce::String getTooltip() override
        {
            return "Cooked score (estimate), 0 to 100: listening time, loudness exposure, repetition and time since "
                   "your last break, weighted in SETUP. It is not a medical or hearing-safety measurement.";
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = Zanders::theme();
            const float s = (float) getWidth() / 180.0f;
            auto area = getLocalBounds().toFloat();

            legendRow (g, area.removeFromTop (14.0f * s), "COOKED", "ESTIMATE", s);
            area.removeFromTop (6.0f * s);

            const auto window = area.removeFromTop (84.0f * s);
            Zanders::Draw::recess (g, window, 4.0f * s, t.cut.meterWindow, t, s, Zanders::Draw::CutStyle::meter);
            g.setColour (t.key.legend);
            g.setFont (Zanders::Fonts::readout (58.0f * s));
            g.drawText (juce::String (shown), window.withTrimmedBottom (4.0f * s), juce::Justification::centred, false);
            g.setColour (t.cut.idle);
            g.setFont (smallReadoutFont (s));
            g.drawText ("/100", window.reduced (8.0f * s, 6.0f * s), juce::Justification::bottomRight, false);
            g.drawText ("EST.", window.reduced (8.0f * s, 6.0f * s), juce::Justification::bottomLeft, false);

            area.removeFromTop (8.0f * s);
            const auto meter = area.removeFromTop (14.0f * s);
            Zanders::Draw::recess (g, meter, 3.0f * s, t.cut.meterWindow, t, s, Zanders::Draw::CutStyle::meter);
            constexpr int segments = 20;
            const auto inner = meter.reduced (4.0f * s, 4.0f * s);
            const float gap = 2.0f * s;
            const float w = (inner.getWidth() - gap * (float) (segments - 1)) / (float) segments;
            for (int i = 0; i < segments; ++i)
            {
                const double fraction = (i + 0.5) / segments;
                const bool lit = shown > 0 && fraction * 100.0 <= shown + 2.5;
                g.setColour (zoneColour (t, fraction, lit));
                g.fillRoundedRectangle ({ inner.getX() + (float) i * (w + gap), inner.getY(), w, inner.getHeight() }, 1.0f * s);
            }
        }

    private:
        int shown = -1;
    };

    struct TimelineData
    {
        std::vector<MinuteBucket> minutes;
        std::int64_t sessionStartMs = 0;
        std::int64_t nowMs = 0;
        std::vector<std::int64_t> takeStarts;
        std::int64_t markerMs = 0;

        bool operator== (const TimelineData& o) const
        {
            if (minutes.size() != o.minutes.size() || sessionStartMs != o.sessionStartMs
                || takeStarts != o.takeStarts || markerMs != o.markerMs || (nowMs - sessionStartMs) / 60000 != (o.nowMs - o.sessionStartMs) / 60000)
                return false;
            for (size_t i = 0; i < minutes.size(); ++i)
                if (minutes[i].hops != o.minutes[i].hops)
                    return false;
            return true;
        }
    };

    class SessionTimeline final : public juce::Component, public juce::TooltipClient
    {
    public:
        void setData (TimelineData next)
        {
            if (next == data)
                return;
            data = std::move (next);
            repaint();
        }

        juce::String getTooltip() override
        {
            return "This session, minute by minute: how loud it was while you listened (silence and breaks stay dark). "
                   "Blue marks: snapshots recorded. Amber line: the snapshot you're comparing with.";
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = Zanders::theme();
            const float s = (float) getWidth() / 348.0f;
            const auto window = getLocalBounds().toFloat();
            Zanders::Draw::recess (g, window, 4.0f * s, t.cut.meterWindow, t, s, Zanders::Draw::CutStyle::meter);

            const auto inner = window.reduced (6.0f * s, 6.0f * s);
            const auto bars = inner.withTrimmedTop (6.0f * s);
            const float pitch = 4.0f * s;
            const int columns = juce::jmax (1, (int) std::floor (bars.getWidth() / pitch));
            const auto spanMinutes = juce::jmax<std::int64_t> (1, (data.nowMs - data.sessionStartMs) / 60000 + 1);
            const int perColumn = (int) juce::jmax<std::int64_t> (1, (spanMinutes + columns - 1) / columns);

            const float segH = 3.0f * s;
            const float segGap = 1.0f * s;
            const int segments = juce::jmax (1, (int) std::floor ((bars.getHeight() + segGap) / (segH + segGap)));

            for (int c = 0; c < columns; ++c)
            {
                const auto first = (size_t) c * (size_t) perColumn;
                if ((std::int64_t) first >= spanMinutes)
                    break;
                double energy = 0.0;
                int hops = 0;
                for (size_t m = first; m < first + (size_t) perColumn && m < data.minutes.size(); ++m)
                {
                    energy += data.minutes[m].energy;
                    hops += data.minutes[m].hops;
                }
                const double level = hops > 0 ? lufsFromMeanSquare (energy / hops) : silentLufs;
                const double height = hops > 0 ? juce::jlimit (0.05, 1.0, (level + 60.0) / 60.0) : 0.0;
                const float x = bars.getX() + (float) c * pitch;
                for (int seg = 0; seg < segments; ++seg)
                {
                    const double fraction = (seg + 0.5) / segments;
                    const bool lit = fraction <= height;
                    const float y = bars.getBottom() - (float) (seg + 1) * (segH + segGap) + segGap;
                    g.setColour (zoneColour (t, fraction, lit));
                    g.fillRect (x, y, pitch - 1.0f * s, segH);
                }
            }

            const auto xFor = [&] (std::int64_t ms)
            {
                const double minute = (double) (ms - data.sessionStartMs) / 60000.0;
                return bars.getX() + (float) (minute / perColumn) * pitch;
            };

            g.setColour (t.led.blue);
            for (const auto start : data.takeStarts)
                if (start >= data.sessionStartMs && start <= data.nowMs)
                    g.fillRect (xFor (start), inner.getY(), juce::jmax (1.0f, 2.0f * s), 3.0f * s);

            if (data.markerMs >= data.sessionStartMs && data.markerMs <= data.nowMs)
            {
                g.setColour (t.led.amber);
                g.fillRect (xFor (data.markerMs), inner.getY(), juce::jmax (1.0f, 1.0f * s), inner.getHeight());
            }
        }

    private:
        TimelineData data;
    };

    struct HeatData
    {
        std::map<int, int> counts;
        int playheadBar = 0;
        BarRange range;

        bool operator== (const HeatData& o) const
        {
            return counts == o.counts && playheadBar == o.playheadBar && range == o.range;
        }
    };

    class BarHeatMap final : public juce::Component, public juce::TooltipClient
    {
    public:
        static constexpr int columns = 32;
        static constexpr int rows = 8;
        static constexpr int perPage = columns * rows;

        void setData (HeatData next)
        {
            if (next == data)
                return;
            data = std::move (next);
            repaint();
        }

        int firstBarShown() const
        {
            int anchor = data.playheadBar;
            if (anchor < 1)
                anchor = data.counts.empty() ? 1 : data.counts.rbegin()->first;
            return ((anchor - 1) / perPage) * perPage + 1;
        }

        int barAt (juce::Point<float> p) const
        {
            const auto grid = gridArea();
            if (! grid.contains (p))
                return 0;
            const int col = juce::jlimit (0, columns - 1, (int) ((p.x - grid.getX()) / (grid.getWidth() / columns)));
            const int row = juce::jlimit (0, rows - 1, (int) ((p.y - grid.getY()) / (grid.getHeight() / rows)));
            return firstBarShown() + row * columns + col;
        }

        juce::String getTooltip() override
        {
            const int bar = barAt (getMouseXYRelative().toFloat());
            if (bar < 1)
                return "Every bar of the song by how often it has played this session: brighter and redder is more.";
            const auto it = data.counts.find (bar);
            const int plays = it == data.counts.end() ? 0 : it->second;
            return Format::sentence ({ bar, bar }, plays);
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = Zanders::theme();
            const float s = (float) getWidth() / 348.0f;
            Zanders::Draw::recess (g, getLocalBounds().toFloat(), 4.0f * s, t.cut.meterWindow, t, s, Zanders::Draw::CutStyle::meter);

            int most = 0;
            for (const auto& [bar, count] : data.counts)
                most = juce::jmax (most, count);

            const auto grid = gridArea();
            const float cw = grid.getWidth() / columns;
            const float ch = grid.getHeight() / rows;
            const float gap = 1.5f * s;
            const int first = firstBarShown();

            for (int i = 0; i < perPage; ++i)
            {
                const int bar = first + i;
                const auto it = data.counts.find (bar);
                const int plays = it == data.counts.end() ? 0 : it->second;
                const juce::Rectangle<float> cell (grid.getX() + (float) (i % columns) * cw, grid.getY() + (float) (i / columns) * ch,
                                                   cw - gap, ch - gap);
                if (plays <= 0 || most <= 0)
                {
                    g.setColour (t.meter.lowOff);
                }
                else
                {
                    const double ratio = (double) plays / most;
                    g.setColour (zoneColour (t, ratio * 0.999, true).withMultipliedAlpha ((float) (0.45 + 0.55 * ratio)));
                }
                g.fillRoundedRectangle (cell, 1.0f * s);

                if (data.range.isValid() && data.range.contains (bar))
                {
                    g.setColour (t.key.legend.withAlpha (0.8f));
                    g.drawRoundedRectangle (cell.expanded (0.5f * s), 1.0f * s, juce::jmax (1.0f, 0.8f * s));
                }
                if (bar == data.playheadBar)
                {
                    g.setColour (t.led.amber);
                    g.drawRoundedRectangle (cell.expanded (0.5f * s), 1.0f * s, juce::jmax (1.0f, 1.2f * s));
                }
            }

            g.setColour (t.cut.idle);
            g.setFont (smallReadoutFont (s));
            const auto labels = getLocalBounds().toFloat().reduced (6.0f * s, 2.0f * s);
            g.drawText (juce::String (first), labels.withHeight (10.0f * s).translated (0.0f, -1.0f * s), juce::Justification::topLeft, false);
        }

    private:
        juce::Rectangle<float> gridArea() const
        {
            const float s = (float) getWidth() / 348.0f;
            return getLocalBounds().toFloat().reduced (6.0f * s, 6.0f * s).withTrimmedTop (6.0f * s);
        }

        HeatData data;
    };

    class SourceWindow final : public juce::Component, public juce::TooltipClient
    {
    public:
        std::function<void (int)> onStep;
        std::function<void()> onMenu;

        SourceWindow()
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTitle ("Snapshot");
        }

        void setText (const juce::String& next)
        {
            if (next != text)
            {
                text = next;
                repaint();
            }
        }

        const juce::String& getText() const noexcept { return text; }

        juce::String getTooltip() override
        {
            return "Which snapshot COMPARE plays: from about an hour ago, the start of this session, yesterday, "
                   "or one you pick. The arrows step through them; click the name for the list of takes here.";
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = Zanders::theme();
            const float s = (float) getHeight() / 20.0f;
            const auto r = getLocalBounds().toFloat();
            Zanders::Draw::recess (g, r, 2.0f * s, t.cut.window, t, s);

            g.setColour (t.cut.idle);
            g.fillPath (chevron (leftArrow(), true));
            g.fillPath (chevron (rightArrow(), false));

            g.setColour (t.key.legend);
            g.setFont (windowFont (s));
            const auto middle = r.reduced (arrowWidth() + 2.0f * s, 0.0f);
            g.drawText (Zanders::Fonts::fitted (windowFont (s), text, middle.getWidth()), middle, juce::Justification::centred, false);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked())
                return;
            const auto p = e.position;
            if (leftArrow().contains (p))
            {
                if (onStep) onStep (-1);
            }
            else if (rightArrow().contains (p))
            {
                if (onStep) onStep (1);
            }
            else if (onMenu)
            {
                onMenu();
            }
        }

    private:
        float arrowWidth() const { return 18.0f * (float) getHeight() / 20.0f; }
        juce::Rectangle<float> leftArrow() const  { return getLocalBounds().toFloat().withWidth (arrowWidth()); }
        juce::Rectangle<float> rightArrow() const { return getLocalBounds().toFloat().withTrimmedLeft ((float) getWidth() - arrowWidth()); }

        static juce::Path chevron (juce::Rectangle<float> box, bool left)
        {
            const auto c = box.getCentre();
            const float h = box.getHeight() * 0.18f;
            const float w = h * 0.6f;
            juce::Path p;
            if (left)
                p.addTriangle (c.x - w, c.y, c.x + w, c.y - h, c.x + w, c.y + h);
            else
                p.addTriangle (c.x + w, c.y, c.x - w, c.y - h, c.x - w, c.y + h);
            return p;
        }

        juce::String text;
    };

    inline juce::String formatSetting (SettingId id, double v)
    {
        switch (id)
        {
            case SettingId::silenceLufs:       return juce::String (juce::roundToInt (v)) + " LUFS";
            case SettingId::breakMinutes:      return juce::String (juce::roundToInt (v)) + " MIN";
            case SettingId::sessionGapMinutes: return v >= 60.0 && std::fmod (v, 60.0) < 0.5 ? juce::String (juce::roundToInt (v / 60.0)) + " H"
                                                                                             : juce::String (juce::roundToInt (v)) + " MIN";
            case SettingId::storeCapGb:        return juce::String (v, 2) + " GB";
            case SettingId::refLufs:           return juce::String (v, 1) + " LUFS";
            case SettingId::refSpl:            return juce::String (v, 1) + " dB";
            case SettingId::remindOn:
            case SettingId::calibrated:        return v >= 0.5 ? "ON" : "OFF";
            case SettingId::weightTime:
            case SettingId::weightLoudness:
            case SettingId::weightLoops:
            case SettingId::weightBreaks:
            case SettingId::remindAt:
            case SettingId::count:             break;
        }
        return juce::String (juce::roundToInt (v));
    }

    class SetupPanel final : public juce::Component
    {
    public:
        static constexpr std::array<SettingId, 11> knobIds {
            SettingId::silenceLufs, SettingId::breakMinutes, SettingId::sessionGapMinutes, SettingId::storeCapGb,
            SettingId::weightTime, SettingId::weightLoudness, SettingId::weightLoops, SettingId::weightBreaks,
            SettingId::remindAt, SettingId::refLufs, SettingId::refSpl };

        std::function<void (SettingId, double)> onChange;
        std::function<void()> onNewSession;

        SetupPanel()
        {
            for (size_t i = 0; i < knobIds.size(); ++i)
            {
                auto& k = knobs[i];
                const auto& spec = specOf (knobIds[i]);
                k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
                k.setRange (spec.min, spec.max, spec.step);
                k.setDoubleClickReturnValue (true, spec.defaultValue);
                k.setTooltip (spec.tooltip);
                k.setTitle (spec.name);
                k.setName (spec.name);
                k.onValueChange = [this, i]
                {
                    if (! updating && onChange)
                        onChange (knobIds[i], knobs[i].getValue());
                    repaint();
                };
                addAndMakeVisible (k);
            }

            for (auto* key : { &remindKey, &calKey })
            {
                key->setClickingTogglesState (true);
                Zanders::LookAndFeel::setLamp (*key, Zanders::LookAndFeel::Lamp::toggle);
                addAndMakeVisible (*key);
            }
            remindKey.setButtonText ("NUDGES");
            remindKey.setTooltip (specOf (SettingId::remindOn).tooltip);
            remindKey.onClick = [this] { if (! updating && onChange) onChange (SettingId::remindOn, remindKey.getToggleState() ? 1.0 : 0.0); };
            calKey.setButtonText ("CALIBRATE");
            calKey.setTooltip (specOf (SettingId::calibrated).tooltip);
            calKey.onClick = [this] { if (! updating && onChange) onChange (SettingId::calibrated, calKey.getToggleState() ? 1.0 : 0.0); };

            Zanders::LookAndFeel::setLamp (newSessionKey, Zanders::LookAndFeel::Lamp::none);
            newSessionKey.setButtonText ("NEW SESSION");
            newSessionKey.setTooltip ("Start a new listening session now: session time, exposure, breaks and bar counts start from zero.");
            newSessionKey.onClick = [this] { if (onNewSession) onNewSession(); };
            addAndMakeVisible (newSessionKey);
        }

        void setValues (const UserSettings& values)
        {
            const juce::ScopedValueSetter<bool> guard (updating, true);
            for (size_t i = 0; i < knobIds.size(); ++i)
                knobs[i].setValue (values.get (knobIds[i]), juce::dontSendNotification);
            remindKey.setToggleState (values.flag (SettingId::remindOn), juce::dontSendNotification);
            calKey.setToggleState (values.flag (SettingId::calibrated), juce::dontSendNotification);
            if (values != shown)
            {
                shown = values;
                repaint();
            }
        }

        juce::Slider& knob (SettingId id)
        {
            for (size_t i = 0; i < knobIds.size(); ++i)
                if (knobIds[i] == id)
                    return knobs[i];
            return knobs[0];
        }

        juce::TextButton& getNewSessionKey() noexcept { return newSessionKey; }
        juce::TextButton& getCalibrateKey() noexcept  { return calKey; }
        juce::TextButton& getRemindKey() noexcept     { return remindKey; }

        void resized() override
        {
            const float s = scale();
            const float cellW = (float) getWidth() / 4.0f;
            const float rowH = 72.0f * s;
            const float knobSize = 38.0f * s;
            for (size_t i = 0; i < knobIds.size(); ++i)
            {
                const int col = (int) i % 4;
                const int row = (int) i / 4;
                const auto cell = juce::Rectangle<float> ((float) col * cellW, (float) row * rowH, cellW, rowH);
                knobs[i].setBounds (juce::Rectangle<float> (knobSize, knobSize).withCentre ({ cell.getCentreX(), cell.getY() + 4.0f * s + knobSize * 0.5f }).toNearestInt());
            }

            const float keyH = 18.0f * s;
            const float keyY = (float) getHeight() - keyH;
            const float gap = 8.0f * s;
            const float keyW = ((float) getWidth() - 2.0f * gap) / 3.0f;
            remindKey.setBounds (juce::Rectangle<float> (0.0f, keyY, keyW, keyH).toNearestInt());
            calKey.setBounds (juce::Rectangle<float> (keyW + gap, keyY, keyW, keyH).toNearestInt());
            newSessionKey.setBounds (juce::Rectangle<float> (2.0f * (keyW + gap), keyY, keyW, keyH).toNearestInt());
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = Zanders::theme();
            const float s = scale();
            const float cellW = (float) getWidth() / 4.0f;
            const float rowH = 72.0f * s;
            for (size_t i = 0; i < knobIds.size(); ++i)
            {
                const int col = (int) i % 4;
                const int row = (int) i / 4;
                const auto cell = juce::Rectangle<float> ((float) col * cellW, (float) row * rowH, cellW, rowH);
                const auto& spec = specOf (knobIds[i]);
                g.setFont (Zanders::Fonts::legend (10.0f * s, true, 0.14f));
                Zanders::Draw::engravedText (g, spec.name, { cell.getX(), cell.getY() + 46.0f * s, cellW, 12.0f * s },
                                             juce::Justification::centred, t.ink.regular, t, s);
                g.setFont (smallReadoutFont (s));
                Zanders::Draw::engravedText (g, formatSetting (knobIds[i], knobs[i].getValue()),
                                             { cell.getX(), cell.getY() + 58.0f * s, cellW, 12.0f * s },
                                             juce::Justification::centred, t.ink.muted, t, s);
            }

            const auto cell = juce::Rectangle<float> (3.0f * cellW, 2.0f * rowH, cellW, rowH);
            g.setFont (Zanders::Fonts::legend (10.0f * s, true, 0.14f));
            Zanders::Draw::engravedText (g, "OFFSET", { cell.getX(), cell.getY() + 14.0f * s, cellW, 12.0f * s },
                                         juce::Justification::centred, t.ink.regular, t, s);
            g.setFont (smallReadoutFont (s));
            const auto offset = shown.flag (SettingId::calibrated) ? Format::decibels (shown.calibrationOffsetDb()) : juce::String ("CAL OFF");
            Zanders::Draw::engravedText (g, offset, { cell.getX(), cell.getY() + 28.0f * s, cellW, 12.0f * s },
                                         juce::Justification::centred, t.ink.muted, t, s);
        }

    private:
        float scale() const { return (float) getWidth() / 348.0f; }

        std::array<juce::Slider, knobIds.size()> knobs;
        juce::TextButton remindKey, calKey, newSessionKey;
        UserSettings shown;
        bool updating = false;
    };
}
