#include "FileClipboard.h"

#import <AppKit/AppKit.h>

bool copyFileToClipboard (const juce::File& file)
{
    @autoreleasepool
    {
        NSString* path = [NSString stringWithUTF8String: file.getFullPathName().toRawUTF8()];

        if (path == nil)
            return false;

        NSURL* url = [NSURL fileURLWithPath: path];
        NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
        [pasteboard clearContents];
        return [pasteboard writeObjects: @[url]];
    }
}
