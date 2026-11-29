// See xr_text_darwin.h. No Win32 shim headers here: Carbon and the shim both
// define Point, Rect and friends.
#include "xr_text_darwin.h"
#include <Carbon/Carbon.h>
#include <CoreFoundation/CoreFoundation.h>

namespace
{
// Keyboard layout (not input method) that is currently selected.
TISInputSourceRef copy_current_layout()
{
    return TISCopyCurrentKeyboardLayoutInputSource();
}
}

bool xr_text_translate_cp1251(unsigned vk, bool shift, bool caps, bool ctrl, bool altgr, char* dest, int dest_size)
{
    if (!dest || dest_size <= 1)
        return false;
    dest[0] = 0;
    if (ctrl && !altgr)
        return false; // Windows yields control characters here; the caller filters them

    TISInputSourceRef source = copy_current_layout();
    if (!source)
        return false;
    CFDataRef data = (CFDataRef)TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
    if (!data)
    {
        CFRelease(source);
        return false;
    }

    UInt32 modifiers = 0;
    if (shift)
        modifiers |= (shiftKey >> 8) & 0xFF;
    if (caps)
        modifiers |= (alphaLock >> 8) & 0xFF;
    if (altgr)
        modifiers |= (optionKey >> 8) & 0xFF;

    UInt32 dead_keys = 0;
    UniChar chars[8] = {};
    UniCharCount length = 0;
    const OSStatus status = UCKeyTranslate((const UCKeyboardLayout*)CFDataGetBytePtr(data), (UInt16)vk, kUCKeyActionDown, modifiers,
        LMGetKbdType(), kUCKeyTranslateNoDeadKeysBit, &dead_keys,
        sizeof(chars) / sizeof(chars[0]), &length, chars);
    CFRelease(source);
    if (status != noErr || length == 0 || chars[0] < 0x20 || chars[0] == 0x7F)
        return false;
    if (chars[0] >= 0xF700 && chars[0] <= 0xF8FF)
        return false; // AppKit function-key codes

    CFStringRef text = CFStringCreateWithCharacters(nullptr, chars, (CFIndex)length);
    if (!text)
        return false;
    CFIndex used = 0;
    const CFIndex converted = CFStringGetBytes(text, CFRangeMake(0, CFStringGetLength(text)), kCFStringEncodingWindowsCyrillic, 0, false,
        (UInt8*)dest, dest_size - 1, &used);
    const bool complete = converted == CFStringGetLength(text) && used > 0;
    CFRelease(text);
    if (!complete)
    {
        dest[0] = 0;
        return false;
    }
    dest[used] = 0;
    return true;
}

unsigned xr_text_keyboard_langid()
{
    unsigned langid = 0x0409;
    TISInputSourceRef source = copy_current_layout();
    if (!source)
        return langid;
    CFArrayRef languages = (CFArrayRef)TISGetInputSourceProperty(source, kTISPropertyInputSourceLanguages);
    if (languages && CFArrayGetCount(languages) > 0)
    {
        CFStringRef first = (CFStringRef)CFArrayGetValueAtIndex(languages, 0);
        if (first && CFStringHasPrefix(first, CFSTR("ru")))
            langid = 0x0419;
    }
    CFRelease(source);
    return langid;
}

unsigned xr_text_langid_codepage(unsigned langid)
{
    return (langid & 0x3FF) == 0x19 ? 1251 : 1252;
}

bool xr_text_caps_lock_on()
{
    return (CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & kCGEventFlagMaskAlphaShift) != 0;
}

void xr_text_next_layout()
{
    CFStringRef keys[] = {kTISPropertyInputSourceCategory, kTISPropertyInputSourceIsSelectCapable};
    CFTypeRef values[] = {kTISCategoryKeyboardInputSource, kCFBooleanTrue};
    CFDictionaryRef filter = CFDictionaryCreate(nullptr, (const void**)keys, (const void**)values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef list = TISCreateInputSourceList(filter, false);
    CFRelease(filter);
    if (!list)
        return;

    TISInputSourceRef current = copy_current_layout();
    const CFIndex count = CFArrayGetCount(list);
    if (count > 1 && current)
    {
        CFStringRef current_id = (CFStringRef)TISGetInputSourceProperty(current, kTISPropertyInputSourceID);
        CFIndex at = 0;
        for (CFIndex i = 0; i < count; ++i)
        {
            TISInputSourceRef item = (TISInputSourceRef)CFArrayGetValueAtIndex(list, i);
            CFStringRef id = (CFStringRef)TISGetInputSourceProperty(item, kTISPropertyInputSourceID);
            if (current_id && id && CFStringCompare(id, current_id, 0) == kCFCompareEqualTo)
            {
                at = i;
                break;
            }
        }
        TISSelectInputSource((TISInputSourceRef)CFArrayGetValueAtIndex(list, (at + 1) % count));
    }
    if (current)
        CFRelease(current);
    CFRelease(list);
}
