#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#include <cstdio>
#include <vector>

int main(){
    @autoreleasepool {
        NSString *bundle=@"local.chickenchukka.onward.glitch.audition.blend49";
        NSRunningApplication *app=[NSRunningApplication runningApplicationsWithBundleIdentifier:bundle].firstObject;
        if(!app) return 2;
        pid_t pid=app.processIdentifier;
        AudioObjectID object=kAudioObjectUnknown; UInt32 size=sizeof object;
        AudioObjectPropertyAddress p={kAudioHardwarePropertyTranslatePIDToProcessObject,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
        auto err=AudioObjectGetPropertyData(kAudioObjectSystemObject,&p,sizeof pid,&pid,&size,&object);
        std::printf("pid=%d app=%s processObject=%u status=%d\n",int(pid),app.bundleURL.path.UTF8String,object,int(err));
        if(err || object==kAudioObjectUnknown) return 3;
        for(auto selector : {kAudioProcessPropertyIsRunningInput,kAudioProcessPropertyIsRunningOutput}){
            UInt32 flag=0;size=sizeof flag;p.mSelector=selector;
            err=AudioObjectGetPropertyData(object,&p,0,nullptr,&size,&flag);
            std::printf("%s=%u status=%d\n",selector==kAudioProcessPropertyIsRunningInput?"input":"output",flag,int(err));
        }
        for(auto scope:{kAudioObjectPropertyScopeInput,kAudioObjectPropertyScopeOutput}){
            p={kAudioProcessPropertyDevices,scope,kAudioObjectPropertyElementMain};size=0;
            if(AudioObjectGetPropertyDataSize(object,&p,0,nullptr,&size) || !size)continue;
            std::vector<AudioDeviceID> devices(size/sizeof(AudioDeviceID));
            if(AudioObjectGetPropertyData(object,&p,0,nullptr,&size,devices.data()))continue;
            for(auto device:devices){
                AudioObjectPropertyAddress name={kAudioObjectPropertyName,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
                CFStringRef label=nullptr;UInt32 n=sizeof label;
                if(AudioObjectGetPropertyData(device,&name,0,nullptr,&n,&label) || !label)continue;
                AudioObjectPropertyAddress rate={kAudioDevicePropertyNominalSampleRate,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
                double hz=0;n=sizeof hz;AudioObjectGetPropertyData(device,&rate,0,nullptr,&n,&hz);
                std::printf("%s-device=%s %.0f Hz\n",scope==kAudioObjectPropertyScopeInput?"input":"output",(__bridge NSString*)label ? [(__bridge NSString*)label UTF8String] : "",hz);
                CFRelease(label);
            }
        }
        return 0;
    }
}
