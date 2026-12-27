#import <Cocoa/Cocoa.h>
#include <string>

namespace cttr {
std::string choose_iso() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.message = @"Select your Crash Tag Team Racing (USA) ISO";
        panel.allowedFileTypes = @[@"iso"];
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        if ([panel runModal] != NSModalResponseOK) return {};
        return panel.URL.fileSystemRepresentation;
    }
}
}
