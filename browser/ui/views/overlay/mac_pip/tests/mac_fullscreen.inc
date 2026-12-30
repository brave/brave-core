// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Included by the AppKit harness. The companion .app has its own process
// and Space. No screen capture, global hooks or simulated input.
namespace {
NSString* DisplayID(NSWindow* window) {
  return [window.screen.deviceDescription[@"NSScreenNumber"] stringValue];
}

int RunFullscreenHost(NSString* folder) {
  NSString* ready = [folder stringByAppendingPathComponent:@"fullscreen.ready"];
  NSString* stop = [folder stringByAppendingPathComponent:@"observer.done"];
  NSWindow* host = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, 640, 400)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered defer:NO];
  host.releasedWhenClosed = NO;
  host.title = @"PiP fullscreen test";
  host.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
  host.backgroundColor = [NSColor colorWithWhite:0.15 alpha:1];
  NSTextField* info = [NSTextField wrappingLabelWithString:
      @"Testing Picture in Picture over a separate fullscreen app. "
       "Leave this window in front. It will close automatically."];
  info.textColor = NSColor.whiteColor;
  info.frame = NSInsetRect(host.contentView.bounds, 60, 100);
  info.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  [host.contentView addSubview:info];
  [host center];
  [host makeKeyAndOrderFront:nil];
  __block BOOL entered = NO;
  id observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSWindowDidEnterFullScreenNotification object:host
      queue:nil usingBlock:^(NSNotification* note) {
        entered = YES;
      }];
  Pump(0.45);
  [host toggleFullScreen:nil];
  const double until = NSProcessInfo.processInfo.systemUptime + 24;
  bool sent = false;
  while (host.isVisible && NSProcessInfo.processInfo.systemUptime < until) {
    @autoreleasepool {
      Pump(0.10);
      if ([NSFileManager.defaultManager fileExistsAtPath:stop])
        break;
      if (entered && !sent && NSApp.active && DisplayID(host)) {
        NSString* payload = [NSString stringWithFormat:@"%d %@",
            NSProcessInfo.processInfo.processIdentifier, DisplayID(host)];
        sent = [payload writeToFile:ready atomically:YES
                           encoding:NSUTF8StringEncoding error:nullptr];
      }
    }
  }
  [NSNotificationCenter.defaultCenter removeObserver:observer];
  [host close];
  return sent ? 0 : 2;
}

void CheckFrontmost(NSWindow* w, int pid, NSString* display) {
  NSRunningApplication* app = NSWorkspace.sharedWorkspace.frontmostApplication;
  Check(app && app.processIdentifier == pid,
        "fullscreen host lost activation or did not start");
  Check([DisplayID(w) isEqualToString:display],
        "test and host are on different displays. Use one display and retry");
  Check(w.isVisible && w.isOnActiveSpace,
        "test PiP not on the active fullscreen Space");
  Check(w.occlusionState & NSWindowOcclusionStateVisible,
        "AppKit reports test PiP fully occluded");
  CheckPolicy(w);
}

int RunFullscreenObserver(NSString* folder) {
  NSWindow* w = MakeWindow(NSScreen.mainScreen);
  Pump(0.3);
  NSString* ready = [folder stringByAppendingPathComponent:@"fullscreen.ready"];
  NSString* start = [folder stringByAppendingPathComponent:@"observer.ready"];
  Check([@"1" writeToFile:start atomically:YES encoding:NSUTF8StringEncoding
                    error:nullptr], "could not signal the test runner");
  const double until = NSProcessInfo.processInfo.systemUptime + 16;
  while (![NSFileManager.defaultManager fileExistsAtPath:ready] &&
         NSProcessInfo.processInfo.systemUptime < until)
    Pump(0.1);
  NSString* text = [NSString stringWithContentsOfFile:ready
      encoding:NSUTF8StringEncoding error:nullptr];
  NSArray<NSString*>* ids = [text componentsSeparatedByString:@" "];
  Check(ids.count == 2, "companion never confirmed a foreground fullscreen Space");
  const int pid = ids.firstObject.intValue;
  NSString* display = ids.lastObject;
  Pump(0.6);
  CheckFrontmost(w, pid, display);
  std::puts("PASS AppKit reports a visible PiP window above the fullscreen host");
  const PipScreen s = Geometry(w);
  const PipRect saved = ToRect(w.frame);
  bool left = mac_pip::TuckedFrame(saved, s, Edge::kLeft).has_value();
  Check(left || mac_pip::TuckedFrame(saved, s, Edge::kRight),
        "need an exposed left or right display edge");
  const double x = left ? s.bounds.x : s.bounds.x + s.bounds.width;
  const mac_pip::Point mouse{x + (left ? 2 : -2), saved.y + saved.height / 2};
  [w setFrameOrigin:NSMakePoint(x - saved.width / 2, saved.y)];
  [Controller(w) dropFrom:saved at:mouse screen:s command:NO];
  Pump(0.6);
  Check(Grip(w) != nil, "missing handle in fullscreen Space");
  CheckFrontmost(w, pid, display);
  [Grip(w) performClick:nil];
  Pump(0.6);
  Check(!Grip(w) && mac_pip::NearlySame(ToRect(w.frame), saved),
        "failed to restore on fullscreen Space");
  CheckFrontmost(w, pid, display);
  std::puts("PASS AppKit reports tucked and restored PiP on the same active "
            "Space, with the companion still frontmost");
  DetachNativeMacPipWindow(w);
  [w close];
  return 0;
}
}  // namespace
