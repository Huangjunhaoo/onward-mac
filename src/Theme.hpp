#pragma once
namespace onwardPalette {
inline const auto charcoal=juce::Colour(0xff373331),warm=juce::Colour(0xffcec9bb),cream=juce::Colour(0xfff4f1e8),amber=juce::Colour(0xffccac5e);
}
class OnwardTheme final:public juce::LookAndFeel_V4{
public:
    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                              bool hover, bool down) override {
        if (!bool(button.getProperties()["chip"])) {
            LookAndFeel_V4::drawButtonBackground(g,button,background,hover,down);
            return;
        }
        const bool selected=button.getToggleState();
        auto fill=juce::Colour(selected ? 0xff425c4d : 0xfff7f6ee);
        if(hover || down) fill=selected ? fill.brighter(.10f) : fill.darker(.05f);
        auto bounds=button.getLocalBounds().toFloat().reduced(.7f);
        const float radius=bounds.getHeight()/2.f;
        g.setColour(fill);g.fillRoundedRectangle(bounds,radius);
        g.setColour(juce::Colour(button.hasKeyboardFocus(true) ? 0xff996a25 : selected ? 0xff425c4d : 0xffbcbdb0));
        g.drawRoundedRectangle(bounds,radius,button.hasKeyboardFocus(true) ? 2.f : 1.f);
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& button,bool hover,bool down) override {
        if (!bool(button.getProperties()["chip"])) {
            LookAndFeel_V4::drawButtonText(g,button,hover,down);
            return;
        }
        g.setColour(juce::Colour(button.getToggleState() ? 0xfffffff8 : 0xff394139));
        g.setFont(juce::FontOptions(13.25f,juce::Font::bold));
        g.drawFittedText(button.getButtonText(),button.getLocalBounds().reduced(5,1),
                         juce::Justification::centred,1,.95f);
    }
 OnwardTheme(){
  auto ink=onwardPalette::charcoal,cream=onwardPalette::cream,lime=onwardPalette::amber,sage=onwardPalette::warm,edge=onwardPalette::charcoal.withAlpha(.6f);
  setColour(juce::Label::textColourId,ink);
  setColour(juce::TextButton::buttonColourId,cream);setColour(juce::TextButton::buttonOnColourId,lime);
  setColour(juce::TextButton::textColourOffId,ink);setColour(juce::TextButton::textColourOnId,ink);
  setColour(juce::ComboBox::backgroundColourId,cream);setColour(juce::ComboBox::textColourId,ink);setColour(juce::ComboBox::arrowColourId,ink);setColour(juce::ComboBox::outlineColourId,edge);
  setColour(juce::Slider::thumbColourId,lime);setColour(juce::Slider::trackColourId,ink);setColour(juce::Slider::backgroundColourId,onwardPalette::warm);
  setColour(juce::Slider::textBoxBackgroundColourId,cream);setColour(juce::Slider::textBoxTextColourId,ink);setColour(juce::Slider::textBoxOutlineColourId,edge);setColour(juce::Slider::textBoxHighlightColourId,sage);
  setColour(juce::PopupMenu::backgroundColourId,cream);setColour(juce::PopupMenu::textColourId,ink);setColour(juce::PopupMenu::highlightedBackgroundColourId,sage);setColour(juce::PopupMenu::highlightedTextColourId,ink);
  setColour(juce::TextEditor::backgroundColourId,cream);setColour(juce::TextEditor::textColourId,ink);setColour(juce::TextEditor::outlineColourId,edge);setColour(juce::TextEditor::highlightColourId,sage);
  setColour(juce::TextEditor::focusedOutlineColourId,ink);setColour(juce::TextEditor::highlightedTextColourId,ink);
  setColour(juce::AlertWindow::backgroundColourId,cream);setColour(juce::AlertWindow::textColourId,ink);
  setColour(juce::AlertWindow::outlineColourId,edge);

 }
};
