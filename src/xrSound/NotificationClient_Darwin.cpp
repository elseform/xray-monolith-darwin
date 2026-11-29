#include "stdafx.h"
#include "NotificationClient.h"
#include "SoundRender_Core.h"

namespace
{
const AudioObjectPropertyAddress defaultOutput = {
    kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain};
const AudioObjectPropertyAddress devices = {
    kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain};
}

CNotificationClient::CNotificationClient(CSoundRender_Core* owner) : owner(owner)
{
    defaultListener = AudioObjectAddPropertyListener(kAudioObjectSystemObject,
        &defaultOutput, changed, this) == noErr;
    devicesListener = AudioObjectAddPropertyListener(kAudioObjectSystemObject,
        &devices, changed, this) == noErr;
    if (!defaultListener || !devicesListener)
        Msg("! SOUND: Could not register all CoreAudio device listeners");
}

CNotificationClient::~CNotificationClient()
{
    if (defaultListener)
        AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &defaultOutput, changed, this);
    if (devicesListener)
        AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &devices, changed, this);
}

OSStatus CNotificationClient::changed(AudioObjectID, UInt32 count,
    const AudioObjectPropertyAddress* addresses, void* context)
{
    auto* self = static_cast<CNotificationClient*>(context);
    for (UInt32 index = 0; index < count; ++index)
    {
        if (addresses[index].mSelector == kAudioHardwarePropertyDefaultOutputDevice)
            self->owner->bPendingDefaultDeviceSwitch = TRUE;
        else if (addresses[index].mSelector == kAudioHardwarePropertyDevices)
            self->owner->bPendingDeviceListRefresh = TRUE;
    }
    return noErr;
}
