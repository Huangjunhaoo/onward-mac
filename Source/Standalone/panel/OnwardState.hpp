#pragma once
// The installed Standalone and the existing AU share the OnwardGlitch
// slot format. Keep the 46 original parameters in that format on disk.
namespace onward {
inline void translateReference(juce::XmlElement& xml,bool loading){
    juce::MemoryBlock ref;
    if(!ref.fromBase64Encoding(xml.getStringAttribute("hsReference")))return;
    constexpr size_t manualEnd=27;
    if(ref.getSize()!=(loading?46:49)*sizeof(float))return;
    float in[49]{},out[49]{};
    std::memcpy(in,ref.getData(),ref.getSize());
    std::copy_n(in,manualEnd,out);
    if(loading){
        out[manualEnd]=float(xml.getDoubleAttribute("clockClean",1));
        std::copy_n(in+manualEnd,46-manualEnd,out+manualEnd+1);
        out[47]=float(xml.getDoubleAttribute("expClean",0));
        out[48]=float(xml.getDoubleAttribute("polarityClean",0));
    }else{
        xml.setAttribute("clockClean",double(in[manualEnd]));
        xml.setAttribute("expClean",double(in[47]));
        xml.setAttribute("polarityClean",double(in[48]));
        std::copy_n(in+manualEnd+1,46-manualEnd,out+manualEnd);
    }
    xml.setAttribute("hsReference",juce::MemoryBlock(out,(loading?49:46)*sizeof(float)).toBase64Encoding());
}
inline bool internalSound(juce::XmlElement& xml){
    if(!xml.hasTagName("OnwardGlitch"))return true;
    if(xml.getIntAttribute("freeSizeMap")!=1)return false;
    auto* b=xml.getChildByAttribute("id","balance");
    if(!b)return false;
    const double encoded=b->getDoubleAttribute("value",-1);
    const double physical=xml.getDoubleAttribute("physicalBalance",50.+.5*encoded);
    if(!(encoded>=0&&encoded<=100&&physical>=0&&physical<=100))return false;
    b->setAttribute("value",std::abs(std::max(0.,2.*physical-100.)-encoded)>.11?50.+.5*encoded:physical);
    for(auto id:{"click","clickDb"})if(auto* c=xml.getChildByAttribute("id",id))xml.removeChildElement(c,true);
    for(auto id:{"clockFollow","expression","polarity"}){
        if(xml.getChildByAttribute("id",id))return false;
        auto* c=xml.createNewChildElement("PARAM");
        c->setAttribute("id",id);
        c->setAttribute("value",xml.getIntAttribute(id,id[0]=='c'?1:id[0]=='e'?-1:0));
        xml.removeAttribute(id);
    }
    translateReference(xml,true);
    xml.setTagName("OnwardStudy576");
    xml.setAttribute("studyVersion",1);
    xml.setAttribute("pedalPrograms",0);
    xml.setAttribute("pedalSlot",0);
    return true;
}
inline void diskSound(juce::XmlElement& xml){
    if(!xml.hasTagName("OnwardStudy576"))return;
    if(auto* b=xml.getChildByAttribute("id","balance")){
        const double physical=b->getDoubleAttribute("value",50.);
        xml.setAttribute("physicalBalance",physical);
        b->setAttribute("value",std::max(0.,2.*physical-100.));
    }
    for(auto id:{"clockFollow","expression","polarity"})
        if(auto* c=xml.getChildByAttribute("id",id)){
            xml.setAttribute(id,int(std::lround(c->getDoubleAttribute("value"))));
            xml.removeChildElement(c,true);
        }
    translateReference(xml,false);
    xml.setAttribute("freeSizeMap",1);
    xml.setTagName("OnwardGlitch");
}
}
