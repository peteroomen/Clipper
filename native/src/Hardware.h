#pragma once
#include <juce_graphics/juce_graphics.h>

namespace clipper::native::hardware {

inline const juce::Colour amber{0xffffad55}, ivory{0xfffff3d7};

inline void shade(juce::Graphics& g, juce::Rectangle<float> r,
                  juce::Colour top, juce::Colour bottom, float radius) {
    g.setGradientFill({top, r.getTopLeft(), bottom, r.getBottomLeft(), false});
    g.fillRoundedRectangle(r, radius);
}

// One small tile for all surfaces. The software image has no dependency on
// the lifetime of a particular editor's native graphics context.
inline void grain(juce::Graphics& g, juce::Rectangle<float> r, float radius, float alpha) {
    static const auto tile = [] {
        juce::Image im(juce::Image::RGB, 96, 96, false, juce::SoftwareImageType{});
        juce::Random rng(381);
        for (int y = 0; y < im.getHeight(); ++y)
            for (int x = 0; x < im.getWidth(); ++x)
                im.setPixelAt(x, y, juce::Colour::greyLevel(rng.nextFloat()));
        return im;
    }();
    g.setTiledImageFill(tile, 0, 0, alpha);
    g.fillRoundedRectangle(r, radius);
}

inline void chrome(juce::Graphics& g, juce::Rectangle<float> r) {
    juce::ColourGradient metal(juce::Colour(0xff777c82), r.getTopLeft(),
                               juce::Colour(0xff47474b), r.getBottomRight(), false);
    metal.addColour(0.19, juce::Colour(0xfffffdf2));
    metal.addColour(0.36, juce::Colour(0xffa8acb1));
    metal.addColour(0.55, juce::Colour(0xff525860));
    metal.addColour(0.78, juce::Colour(0xffecebe2));
    g.setGradientFill(metal);
}

inline void screw(juce::Graphics& g, float x, float y) {
    const juce::Rectangle<float> r(x - 4, y - 4, 8, 8);
    g.setColour(juce::Colour(0xb0000000));
    g.fillEllipse(r.expanded(1).translated(0, 0.7f));
    chrome(g, r);
    g.fillEllipse(r);
    g.setColour(juce::Colour(0xff34363a));
    g.drawLine(x - 2.4f, y + 1.6f, x + 2.4f, y - 1.6f, 1.6f);
}

inline void grille(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour thread) {
    static const auto weave = [] {
        juce::Image im(juce::Image::RGB, 8, 8, true, juce::SoftwareImageType{});
        juce::Graphics cloth(im);
        cloth.fillAll(juce::Colour(0xff141312));
        for (int i : {0, 4}) {
            cloth.setColour(juce::Colour(0xff474540));
            cloth.fillRect(0, i, 8, 1);
            cloth.setColour(juce::Colour(0xff363430));
            cloth.fillRect(i, 0, 2, 8);
            cloth.setColour(juce::Colour(0xff706c61));
            cloth.fillRect(i, i + 1, 1, 3);
        }
        return im;
    }();
    g.setTiledImageFill(weave, 0, 0, 1.0f);
    g.fillRoundedRectangle(r, 7);
    shade(g, r, thread.withAlpha(0.12f), juce::Colour(0x90000000), 7);
    g.setColour(juce::Colour(0xcc090908));
    g.drawRoundedRectangle(r.reduced(1), 6, 2);
}
}  // namespace clipper::native::hardware
