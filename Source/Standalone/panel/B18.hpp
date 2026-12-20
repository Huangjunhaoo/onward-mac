#pragma once

namespace ui {
struct Art {
    using S=Style;
    Graphics& g;
    const Colour green{0xff4a4641}, charcoal=S::charcoal(), card{0xfff6f4e9}, line{0xffb2b3a6};
    void txt(String s,float x,float y,float w,float h,float size,Colour colour,bool bold=false,int just=Justification::centred,float spacing=0){
        g.setColour(colour);g.setFont(S::font(size,bold).withExtraKerningFactor(spacing));
        g.drawText(s,Rectangle<float>(x,y,w,h),Justification(just),false);
    }
    void rect(float x,float y,float w,float h,float rad,Colour c,bool border=false){
        g.setColour(c);g.fillRoundedRectangle(x,y,w,h,rad);
        if(border){g.setColour(line);g.drawRoundedRectangle(x+.4f,y+.4f,w-.8f,h-.8f,rad,.8f);}
    }
    void stroke(float x,float y,float x2,float y2,Colour c,float a=1){
        g.setColour(c);g.drawLine(x,y,x2,y2,a);
    }
    void arrow(float x,float y){
        Path p;p.startNewSubPath(x-4,y-2);p.lineTo(x,y+2);p.lineTo(x+4,y-2);
        g.setColour(green);g.strokePath(p,PathStrokeType(1.6f,PathStrokeType::curved,PathStrokeType::rounded));
    }
    void weave(const Path& mesh){
        g.saveState();
        Colour warm{0xff514b45}, ochre{0xffa58852};
        float w=157.f;
        ColourGradient shade(warm.withAlpha(0.f),18,25,warm.withAlpha(0.f),18+w,25,false);
        shade.addColour(.12,warm.withAlpha(.72f));
        shade.addColour(.37,warm.withAlpha(.87f));
        shade.addColour(.67,ochre.withAlpha(.95f));
        shade.addColour(.88,warm.withAlpha(.72f));
        g.setGradientFill(shade);
        Path clip;
        clip.startNewSubPath(0,110);clip.lineTo(252,110);clip.lineTo(252,171);
        clip.cubicTo(194,138,120,236,0,207);clip.closeSubPath();
        auto tr=AffineTransform::scale(w/252.f,.275f).translated(18,11.5-115*.275f);
        Path edge;edge.startNewSubPath(252,171);edge.cubicTo(194,138,120,236,0,207);
        Path outline;PathStrokeType(1.7f).createStrokedPath(outline,edge);
        g.fillPath(outline,tr);
        g.reduceClipRegion(clip,tr);
        g.fillPath(mesh,tr);
        g.restoreState();
    }
    void knob(bool small,float unit,float cx,float cy){
        float rad=small?14.f:25.f;
        const float scale=small?.48f:.75f;
        const float start=1.25f*MathConstants<float>::pi,span=1.5f*MathConstants<float>::pi;
        for(int i=0;i<=10;i++){
            float a=start+span*i/10,dx=std::sin(a),dy=-std::cos(a);
            float from=rad+5*scale, to=rad+(i%5==0?11:8)*scale;
            stroke(cx+dx*from,cy+dy*from,cx+dx*to,cy+dy*to,green.withAlpha(i%5==0?.85f:.5f),i%5==0?1.35f:.95f);
        }
        g.setColour(Colour(0x18473b30));g.fillEllipse(cx-rad-0.5f,cy-rad+1.2f,rad*2+1,rad*2+1);
        g.setColour(Colour(0xff3e3935));g.fillEllipse(cx-rad,cy-rad,2*rad,2*rad);
        g.setGradientFill(ColourGradient(Colour(0xff58534e),cx,cy-rad,Colour(0xff44403b),cx,cy+rad,false));
        g.fillEllipse(cx-rad+1,cy-rad+.6f,2*rad-2,2*rad-2);
        g.setColour(Colour(0x32fffaf0));g.drawEllipse(cx-rad+1.4f,cy-rad+1.1f,2*rad-2.8f,2*rad-2.8f,.6f);
        const float a=start+span*unit,dx=std::sin(a)*rad,dy=-std::cos(a)*rad;
        Path pointer;pointer.startNewSubPath(cx+.35f*dx,cy+.35f*dy);pointer.lineTo(cx+.85f*dx,cy+.85f*dy);
        g.setColour(card);g.strokePath(pointer,PathStrokeType(small?1.65f:2.25f,PathStrokeType::curved,PathStrokeType::rounded));
    }
};

// Keep JUCE's editable value fields and the original parameter attachments.
// The dial and its readout share one component, including in note mode.
struct CompactStyle final:Style {
    void drawCallOutBoxBackground(CallOutBox& box,Graphics& g,const Path& path,Image& cached)override{
        if(!cached.isValid()){
            cached=Image(Image::ARGB,box.getWidth(),box.getHeight(),true);
            Graphics shadow(cached);
            DropShadow(Colour(0x4129231c),10,{0,2}).drawForPath(shadow,path);
        }
        g.drawImageAt(cached,0,0);
        g.setColour(Colour(0xfff9f7ee));g.fillPath(path);
        g.setColour(Colour(0x38736c63));g.strokePath(path,PathStrokeType(.8f));
    }
    static bool tiny(Slider& s){
        auto id=s.getComponentID();
        return id=="threshold"||id=="errorBlend"||id=="balance"||id=="fadeUser"||id=="duckDepth"||id=="filter";
    }
    Slider::SliderLayout getSliderLayout(Slider& s)override{
        auto r=s.getLocalBounds();
        if(s.getComponentID()=="bpm")return {r,r};
        if(!s.isRotary())return Style::getSliderLayout(s);
        auto box=r.removeFromBottom(tiny(s)?14:16);
        Slider::SliderLayout layout;
        layout.sliderBounds=r;layout.textBoxBounds=box;
        return layout;
    }
    Label* createSliderTextBox(Slider& s)override{
        auto* l=Style::createSliderTextBox(s);
        const bool tempo=s.getComponentID()=="bpm";
        l->setFont(font(tempo?13.6f:tiny(s)?12.6f:14.f,tempo).withExtraKerningFactor(.016f));
        l->setBorderSize(BorderSize<int>(0));
        l->setJustificationType(Justification::centred);
        l->setColour(Label::textColourId,tempo?charcoal():Colour(0xff736c63));
        return l;
    }
    void drawRotarySlider(Graphics& g,int,int,int w,int,float value,float,float,Slider& s)override{
        Art{g}.knob(tiny(s),value,w*.5f,tiny(s)?20.f:34.f);
    }
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float lo,float hi,Slider::SliderStyle type,Slider& s)override{
        if(s.getComponentID()=="bpm")return;
        if(s.getComponentID()!="freezeDb"){Style::drawLinearSlider(g,x,y,w,h,pos,lo,hi,type,s);return;}
        Art a{g};
        float mid=y+h*.5f;
        a.rect(x,mid-2,w,4,2,Colour(0xffd5cfc0));
        a.rect(pos-5,mid-10,10,20,3,charcoal());a.stroke(pos,mid-4,pos,mid+4,a.card);
    }
    void drawButtonBackground(Graphics& g,Button& b,const Colour& c,bool hover,bool down)override{
        if(bool(b.getProperties()["topMenu"])){
            if(hover||down||b.getToggleState())Art{g}.rect(0,0,b.getWidth(),b.getHeight(),4,Colour(0xfff6f4e9));
            return;
        }
        const bool cell=b.getProperties()["chipCell"];
        if(!cell && !bool(b.getProperties()["compact"])){Style::drawButtonBackground(g,b,c,hover,down);return;}
        bool selected=b.getToggleState()||bool(b.getProperties()["primary"]);
        auto fill=selected?amber():cell?Colour(0xffeae7db):cream();
        if(down)fill=fill.darker(.10f);else if(hover)fill=fill.brighter(.06f);
        Art a{g};
        a.rect(0,0,b.getWidth(),b.getHeight(),4,fill.withMultipliedAlpha(b.isEnabled()?1.f:.6f));
        if(!cell){
            g.setColour(selected?Colour(0xffad914f):a.line);
            g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(.4f),4,.8f);
        }
    }
    void drawButtonText(Graphics& g,TextButton& b,bool hover,bool down)override{
        Art a{g};int w=b.getWidth(),h=b.getHeight();
        if(bool(b.getProperties()["topMenu"])){
            bool io=b.getComponentID()=="io";
            int start=io?24:0;
            if(io)for(int i=0;i<3;++i){
                float y=8+i*6;
                a.stroke(4,y,18,y,a.green,1.5f);g.fillEllipse(float(i==1?12:6),y-2,4,4);
            }
            a.txt(b.getButtonText(),start,0,io?34:55,h,14,a.green,true);
            float x=w-13;
            if(b.getToggleState()){a.stroke(x-4,16,x,12,a.green,1.6);a.stroke(x,12,x+4,16,a.green,1.6);}
            else a.arrow(x,14);
            return;
        }
        const bool cell=b.getProperties()["chipCell"];
        if(!cell&&!bool(b.getProperties()["compact"])){Style::drawButtonText(g,b,hover,down);return;}
        const auto id=b.getComponentID();
        String title=(id=="glitchOn"||id=="freezeOn")?(b.getToggleState()?"ON":"OFF"):b.getButtonText();
        a.txt(title,0,0,w,h,cell?13.5f:h<=23?12.3f:h<=25?12.8f:13.8f,
              charcoal().withMultipliedAlpha(b.isEnabled()?1.f:.52f),!cell||b.getToggleState(),Justification::centred,.022f);
    }
    Font getTextButtonFont(TextButton&,int h)override{return font(h<=29?14.3f:15.f,true);}
    Font getComboBoxFont(ComboBox& b)override{return font(b.getComponentID()=="presetPC"?12.8f:14.f).withExtraKerningFactor(.02f);}
    void positionComboBoxText(ComboBox& b,Label& l)override{
        l.setBorderSize(BorderSize<int>(0));l.setBounds(7,0,b.getWidth()-28,b.getHeight());l.setFont(getComboBoxFont(b));
    }
    void drawComboBox(Graphics& g,int w,int h,bool,int,int,int,int,ComboBox& b)override{
        Art a{g};a.rect(0,0,w,h,4,b.findColour(ComboBox::backgroundColourId),true);a.arrow(w-12,h*.5f);
    }
    void fillTextEditorBackground(Graphics& g,int w,int h,TextEditor& e)override{
        if(e.getComponentID()=="presetName")Art{g}.rect(0,0,w,h,4,Colour(0xfff6f4e9));
        else Style::fillTextEditorBackground(g,w,h,e);
    }
};

class Segments final:public Component {
    struct Cell final:TextButton {
        void paintButton(Graphics& g,bool over,bool down)override{
            if(over||down||hasKeyboardFocus(false)){
                g.setColour(Colours::black.withAlpha(down?.10f:.05f));
                g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1),3);
            }
        }
    };
    Cell cells[3];
    ParameterAttachment attachment;
    int selected=0;
    bool routing,type;
public:
    Segments(OnwardProcessor& p,const char* id,StringArray names,bool route)
        :attachment(*p.state.getParameter(id),[this](float v){
            selected=jlimit(0,2,roundToInt(v));
            for(int i=0;i<3;++i)cells[i].setToggleState(selected==i,dontSendNotification);
            repaint();
        },nullptr),routing(route),type(String(id)=="errorType"){
        setComponentID(id);
        for(int i=0;i<3;++i){
            auto& c=cells[i];addAndMakeVisible(c);
            c.setComponentID(String(id)+"."+String(i));c.setButtonText(names[i]);
            c.setTooltip(onwardPanelHelp(id));
            c.onClick=[this,i]{attachment.setValueAsCompleteGesture(float(i));};
        }
        attachment.sendInitialUpdate();
    }
    void resized()override{
        int w=getWidth();
        int edges[]={0,type?roundToInt(.277f*w):w/3,type?roundToInt(.65f*w):2*w/3,w};
        for(int i=0;i<3;++i)cells[i].setBounds(edges[i],0,edges[i+1]-edges[i],getHeight());
    }
    void paint(Graphics& g)override{
        Art a{g};
        Path outline;outline.addRoundedRectangle(getLocalBounds().toFloat().reduced(.4f),4);
        g.saveState();g.reduceClipRegion(outline);g.fillAll(Style::cream());
        for(int i=0;i<3;++i){
            auto r=cells[i].getBounds();
            if(i==selected){g.setColour(Style::amber());g.fillRect(r);}
            if(i)a.stroke(r.getX(),0,r.getX(),r.getHeight(),i==selected||i-1==selected?Colour(0xffac955f):a.line,.8f);
            a.txt(cells[i].getButtonText(),r.getX(),0,r.getWidth(),getHeight(),routing?11.7f:type?10.6f:11.4f,a.charcoal,i==selected,Justification::centred,.02f);
        }
        g.restoreState();g.setColour(a.charcoal.withAlpha(.36f));g.strokePath(outline,PathStrokeType(.85f));
    }
};

struct Board final:Form {
    static constexpr int w=758,h=462;
    static constexpr int axes[]={101,247,386};
    static constexpr int hiddenAxes[]={525,611,697};
    static constexpr int rows[]={166,284};
    static constexpr int hiddenRows[]={151,229};
    static constexpr int modeX[]={26,186,318};
    static constexpr int modeWidth[]={150,122,136};
    const Path mesh=Drawable::parseSVGPath(
#include "OnwardMesh.inc"
    );
    Slider *ms=nullptr,*note=nullptr,*fade=nullptr,*bpm=nullptr;
    Label *external=nullptr;
    TextButton* sync=nullptr;
    explicit Board(OnwardProcessor& proc):Form(proc){setSize(w,h);}
    void setup(){
        const char* mainIds[]={"timeMs","wet","octave","error","sustain","texture"};
        const char* hiddenIds[]={"threshold","errorBlend","balance","fadeUser","duckDepth","filter"};
        for(int i=0;i<6;++i){
            const int col=i%3,r=i/3;
            auto& big=slider(mainIds[i],axes[col]-47,rows[r]-34,94,81,false,94);
            auto& small=slider(hiddenIds[i],hiddenAxes[col]-36,hiddenRows[r]-20,72,52,false,72);
            if(!i)ms=&big;
            if(i==3)fade=&small;
        }
        note=&slider("timeNote",axes[0]-47,rows[0]-34,94,81,false,94);
        const char* switches[]={"errorType","fadeType","animate"};
        const char* routes[]={"errorRouting","shapeRouting","effectsRouting"};
        StringArray options[]={{"TIMING","CONDITION","PLAYBACK"},{"SLOW","USER","FAST"},{"VIBRATO","NONE","CHORUS"}};
        for(int i=0;i<3;++i){
            auto* mode=new Segments(p,switches[i],options[i],false);controls.add(mode);
            put(*mode,switches[i],modeX[i],367,modeWidth[i],25);
            auto* route=new Segments(p,routes[i],{"GLITCH","BOTH","FREEZE"},true);controls.add(route);
            put(*route,routes[i],576,297+35*i,156,25);
        }
        sync=&chip("tempo","SYNC",515,425,50,24);
        bpm=&slider("bpm",575,427,42,20,true,42);
        external=&label("",575,427,42,20,13.6f,true);external->setJustificationType(Justification::centred);
        auto& tap=action("tapTempo","TAP",661,425,46,24);
        tap.onClick=[this]{p.tapTempo();};
        for(auto* b:{&tap,sync})b->getProperties().set("compact",true);
    }
    void refresh(){
        const float ext=p.panelClockBpm(),host=p.hostClockBpm.load();
        const bool synced=p.state.getRawParameterValue("tempo")->load()>.5f||ext>0;
        ms->setVisible(!synced);note->setVisible(synced);
        const bool remote=ext>0||host>0;
        bpm->setVisible(!remote);external->setVisible(remote);
        if(remote){
            external->setText(String(ext>0?ext:host,1),dontSendNotification);
            external->setTooltip(ext>0?"MIDI clock":"Host tempo");
        }
        fade->setEnabled(p.state.getRawParameterValue("fadeType")->load()==1.f);
    }
    void paint(Graphics& g)override{
        Art a{g};
        const Colour muted{0xff736c63};
        g.fillAll(Style::paper());
        g.saveState();
        g.addTransform(AffineTransform::scale(.94f).translated(-3,-2));
        a.weave(mesh);a.stroke(185,13,185,37,a.charcoal,1.1f);
        a.txt("Onward",199,10,87,30,19.5,a.charcoal,true,Justification::centredLeft);
        a.txt("v" JucePlugin_VersionString,266,13,80,28,12.7,muted,false,Justification::centredLeft);
        g.restoreState();
        a.stroke(14,43,744,43,a.line,.85f);
        a.rect(14,88,452,316,7,Colour(0xfff5f3e9));
        a.rect(478,88,266,316,7,Colour(0xfff2efe4));
        a.txt("MAIN",26,93,110,19,12.8,muted,true,Justification::centredLeft,.10f);
        a.txt("HIDDEN",490,93,110,19,12.8,muted,true,Justification::centredLeft,.10f);
        const char* mainNames[]={"SIZE","MIX","OCTAVE","ERROR","SUSTAIN","TEXTURE"};
        const char* hiddenNames[]={"SENSITIVITY","ERROR BLEND","BALANCE","FADE USER","DUCK DEPTH","EQ"};
        for(int i=0;i<6;++i){
            int col=i%3,r=i/3;
            a.txt(mainNames[i],axes[col]-60,rows[r]-55,120,20,13.8f,a.green,true,Justification::centred,.07f);
            a.txt(hiddenNames[i],hiddenAxes[col]-38,hiddenRows[r]-40,76,20,12.2f,a.green,true,Justification::centred,.035f);
        }
        a.stroke(490,267,732,267,Colour(0xffcdcdbf),.85f);
        a.txt("ROUTING",490,272,150,19,12.8,muted,true,Justification::centredLeft,.10f);
        const char* modes[]={"TYPE","FADE","ANIMATE"};
        const char* names[]={"ERROR","SUSTAIN / FADE","EFFECTS"};
        for(int i=0;i<3;++i){
            a.txt(modes[i],modeX[i],343,modeWidth[i],19,13.0,a.green,true,Justification::centred,.07f);
            a.txt(names[i],490,297+i*35,83,25,12.1,a.green,true,Justification::centredLeft,.025f);
        }
        a.stroke(14,413,744,413,a.line,.85f);
        for(int i=0;i<2;++i)a.txt(i?"FREEZE":"GLITCH",30+i*224,423,61,28,14.3,Style::ink(),true,Justification::centredLeft,.03f);
        a.stroke(472,424,472,450,a.line,1);
        a.rect(573,425,80,24,4,a.card,true);
        a.txt("BPM",617,425,32,24,12,muted,true);
    }
};
}
