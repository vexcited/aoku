#include "clipboard.h"

#import <AppKit/AppKit.h>

void clipboard_set(const char *text) {
  @autoreleasepool {
    NSPasteboard *board = [NSPasteboard generalPasteboard];
    NSString *string = [NSString stringWithUTF8String:text];

    if (!string) {
      return;
    }

    [board clearContents];
    [board setString:string forType:NSPasteboardTypeString];
  }
}
