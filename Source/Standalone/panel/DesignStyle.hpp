#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
namespace onwardUI {
struct DesignStyle:juce::LookAndFeel_V4 {
 static juce::Colour paper(){return juce::Colour(0xffebe9de);}
 static juce::Colour ink(){return juce::Colour(0xff232a27);}
 static juce::Colour moss(){return juce::Colour(0xff465d50);}
 static juce::Colour cream(){return juce::Colour(0xfff4f1e8);}
 static juce::Colour amber(){return juce::Colour(0xffccac5e);}
 static juce::Colour charcoal(){return juce::Colour(0xff373331);}
 static juce::Colour edge(){return charcoal().withAlpha(.44f);}
 static juce::Font font(float size,bool bold=false){return juce::Font(juce::FontOptions("Avenir Next",bold?"Demi Bold":"Medium",size));}
 DesignStyle(){
  setColour(juce::AlertWindow::backgroundColourId,cream());setColour(juce::AlertWindow::textColourId,charcoal());setColour(juce::AlertWindow::outlineColourId,edge());
  setColour(juce::TextEditor::highlightColourId,amber());setColour(juce::TextEditor::highlightedTextColourId,charcoal());
  setColour(juce::Slider::textBoxHighlightColourId,amber());setColour(juce::CaretComponent::caretColourId,ink());
  setColour(juce::Label::textColourId,ink());setColour(juce::Slider::textBoxTextColourId,ink());setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
  setColour(juce::TextEditor::textColourId,ink());setColour(juce::TextEditor::backgroundColourId,cream());setColour(juce::TextEditor::outlineColourId,juce::Colours::transparentBlack);setColour(juce::TextEditor::focusedOutlineColourId,ink());
  setColour(juce::ComboBox::backgroundColourId,cream());setColour(juce::ComboBox::textColourId,ink());setColour(juce::PopupMenu::backgroundColourId,paper());setColour(juce::PopupMenu::textColourId,ink());setColour(juce::PopupMenu::highlightedBackgroundColourId,amber());setColour(juce::PopupMenu::highlightedTextColourId,ink());
 }
 juce::Font getPopupMenuFont()override{return font(15.f);}
 juce::Font getLabelFont(juce::Label&l)override{return l.getFont();}
 juce::Font getComboBoxFont(juce::ComboBox&b)override{return font(b.getHeight()>=34?21.f:18.f);}
 juce::Font getTextButtonFont(juce::TextButton&,int h)override{return font(h<30?16.f:19.f);}
 void drawButtonBackground(juce::Graphics&g,juce::Button&b,const juce::Colour&,bool hover,bool down)override{
  if(bool(b.getProperties().getWithDefault("beatLed",false))&&b.getToggleState()){
   const bool lit=bool(b.getProperties().getWithDefault("beatLit",false));const auto centre=b.getLocalBounds().toFloat().getCentre();g.setColour(lit?juce::Colour(0xffc63c38):juce::Colour(0xff73332f));g.fillEllipse(centre.x-6,centre.y-6,12,12);return;
  }
  auto r=b.getLocalBounds().toFloat().reduced(1.f);const bool entry=bool(b.getProperties().getWithDefault("entry",false))||bool(b.getProperties().getWithDefault("menuEntry",false)),active=b.getToggleState()||bool(b.getProperties().getWithDefault("primary",false));
  auto colour=entry?paper():(active?amber():cream());if(hover)colour=entry?cream():colour.brighter(.035f);if(down)colour=colour.darker(.06f);g.setColour(colour.withMultipliedAlpha(b.isEnabled()?1.f:.42f));g.fillRoundedRectangle(r,3.f);
  if(!entry){g.setColour(edge().withMultipliedAlpha(b.isEnabled()?1.f:.4f));g.drawRoundedRectangle(r,3.f,1.f);}
 }
 void drawButtonText(juce::Graphics&g,juce::TextButton&b,bool,bool)override{
  if(bool(b.getProperties().getWithDefault("beatLed",false))&&b.getToggleState())return;
  if(bool(b.getProperties().getWithDefault("menuEntry",false))){g.setColour(ink());g.setFont(font(18.f));g.drawText(b.getButtonText(),7,0,b.getWidth()-30,b.getHeight(),juce::Justification::centred);const float x=float(b.getWidth()-17),y=float(b.getHeight())*.5f;juce::Path arrow;arrow.startNewSubPath(x-4,y-2);arrow.lineTo(x,y+2);arrow.lineTo(x+4,y-2);g.strokePath(arrow,juce::PathStrokeType(1.8f));return;}
  if(bool(b.getProperties().getWithDefault("entry",false))){const float h=float(b.getHeight()),w=float(b.getWidth());g.setColour(ink());for(int i=0;i<3;++i){float y=h*.32f+float(i)*h*.18f;g.drawLine(10,y,24,y,1.8f);float x=i==1?20.f:14.f;g.fillEllipse(x-2.2f,y-2.2f,4.4f,4.4f);}g.setFont(font(19.f));g.drawText("I/O",30,0,int(w)-50,int(h),juce::Justification::centred);juce::Path arrow;arrow.startNewSubPath(w-18,h*.42f);arrow.lineTo(w-13,h*.58f);arrow.lineTo(w-8,h*.42f);g.strokePath(arrow,juce::PathStrokeType(1.8f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));return;}
  g.setColour(charcoal().withMultipliedAlpha(b.isEnabled()?1.f:.52f));g.setFont(getTextButtonFont(b,b.getHeight()));g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(6,1),juce::Justification::centred,1);
 }
 void drawComboBox(juce::Graphics&g,int w,int h,bool,int,int,int,int,juce::ComboBox&b)override{
  g.setColour(b.findColour(juce::ComboBox::backgroundColourId));g.fillRoundedRectangle(1,1,float(w)-2,float(h)-2,3.f);g.setColour(edge());g.drawRoundedRectangle(1,1,float(w)-2,float(h)-2,3.f,1.f);juce::Path arrow;arrow.startNewSubPath(float(w)-23,float(h)*.43f);arrow.lineTo(float(w)-17,float(h)*.59f);arrow.lineTo(float(w)-11,float(h)*.43f);g.setColour(b.findColour(juce::ComboBox::textColourId).withAlpha(b.isEnabled()?.9f:.4f));g.strokePath(arrow,juce::PathStrokeType(1.9f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
 }
 void positionComboBoxText(juce::ComboBox&b,juce::Label&l)override{l.setBounds(13,1,b.getWidth()-44,b.getHeight()-2);l.setFont(getComboBoxFont(b));}
 void fillTextEditorBackground(juce::Graphics&g,int w,int h,juce::TextEditor&e)override{g.setColour(e.findColour(juce::TextEditor::backgroundColourId));g.fillRoundedRectangle(1,1,float(w)-2,float(h)-2,3.f);}
 void drawTextEditorOutline(juce::Graphics&g,int w,int h,juce::TextEditor&e)override{if(e.hasKeyboardFocus(true)){g.setColour(ink().withAlpha(.65f));g.drawRoundedRectangle(1,1,float(w)-2,float(h)-2,3.f,1.4f);}}
 juce::Label*createSliderTextBox(juce::Slider&slider)override{auto*l=juce::LookAndFeel_V4::createSliderTextBox(slider);l->setFont(font(20.f));l->setColour(juce::Label::textColourId,ink());l->setColour(juce::Label::backgroundColourId,juce::Colours::transparentBlack);l->setColour(juce::Label::outlineColourId,juce::Colours::transparentBlack);l->setColour(juce::TextEditor::textColourId,ink());l->setColour(juce::TextEditor::backgroundColourId,paper());return l;}
 void drawRotarySlider(juce::Graphics&g,int x,int y,int width,int height,float unit,float start,float end,juce::Slider&)override{
  const float cx=float(x)+float(width)*.5f,cy=float(y)+float(height)*.5f,radius=juce::jmax(1.f,juce::jmin(float(width),float(height))*(height>100?.31f:.34f)),ticks=radius*1.27f;
  for(int i=0;i<=6;++i){const float a=start+(end-start)*float(i)/6.f,length=i%3==0?4.6f:3.2f;juce::Path tick;tick.startNewSubPath(cx+std::sin(a)*(ticks-length),cy-std::cos(a)*(ticks-length));tick.lineTo(cx+std::sin(a)*ticks,cy-std::cos(a)*ticks);g.setColour(ink().withAlpha(.55f));g.strokePath(tick,juce::PathStrokeType(1.65f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));}
  g.setColour(moss());g.fillEllipse(cx-radius,cy-radius,2*radius,2*radius);const float a=start+(end-start)*unit;juce::Path pointer;pointer.startNewSubPath(cx+std::sin(a)*radius*.3f,cy-std::cos(a)*radius*.3f);pointer.lineTo(cx+std::sin(a)*radius*.76f,cy-std::cos(a)*radius*.76f);g.setColour(cream());g.strokePath(pointer,juce::PathStrokeType(3.2f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
 }
 void drawLinearSlider(juce::Graphics&g,int x,int y,int width,int height,float position,float minp,float maxp,juce::Slider::SliderStyle style,juce::Slider&slider)override{
  if(style!=juce::Slider::LinearHorizontal){juce::LookAndFeel_V4::drawLinearSlider(g,x,y,width,height,position,minp,maxp,style,slider);return;}
  const float cy=float(y)+float(height)*.5f,left=float(x)+3,right=float(x+width)-3;g.setColour(moss().withAlpha(.2f));g.fillRect(left,cy-2,right-left,4.f);g.setColour(amber());g.fillRect(left,cy-2,juce::jmax(0.f,position-left),4.f);for(int i=0;i<3;++i){float at=left+(right-left)*float(i)/2;g.setColour(ink().withAlpha(.45f));g.drawLine(at,cy+7,at,cy+10,1.5f);}g.setColour(moss());g.fillRoundedRectangle(position-5,cy-10,10,20,1.5f);g.setColour(paper());g.drawLine(position,cy-4,position,cy+4,1.8f);
 }
 juce::Rectangle<int>getTooltipBounds(const juce::String&text,juce::Point<int>position,juce::Rectangle<int>area)override{juce::AttributedString s;s.append(text,font(15.f),ink());juce::TextLayout layout;layout.createLayout(s,220);return juce::Rectangle<int>(position.x+10,position.y+16,int(std::ceil(layout.getWidth()))+22,int(std::ceil(layout.getHeight()))+14).constrainedWithin(area);}
 void drawTooltip(juce::Graphics&g,const juce::String&text,int w,int h)override{g.setColour(paper());g.fillRoundedRectangle(0,0,float(w),float(h),3.f);juce::AttributedString s;s.append(text,font(15.f),ink());juce::TextLayout layout;layout.createLayout(s,float(w)-22);layout.draw(g,juce::Rectangle<float>(11,7,float(w)-22,float(h)-14));}
 float getCallOutBoxCornerSize(const juce::CallOutBox&)override{return 5.f;}
 void drawCallOutBoxBackground(juce::CallOutBox&,juce::Graphics&g,const juce::Path&path,juce::Image&)override{g.setColour(paper());g.fillPath(path);g.setColour(ink().withAlpha(.25f));g.strokePath(path,juce::PathStrokeType(1.3f));}
};
}
