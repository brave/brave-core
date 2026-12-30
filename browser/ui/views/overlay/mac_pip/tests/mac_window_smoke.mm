// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Real AppKit test of the production adapter, excluding Chromium glue.
// Run from a logged-in macOS desktop. No accessibility privileges required.
#define MAC_PIP_STANDALONE_TEST 1
// Compile a standalone variant of the native adapter without browser bindings.
#include "../mac_pip_behavior.mm"  // nogncheck

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL %s\n", message);
    std::exit(1);
  }
}

void Pump(double seconds = 0.42) {
  // Run timers and dispatch window-server events, including Space changes.
  NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while (deadline.timeIntervalSinceNow > 0) {
    @autoreleasepool {
      NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
          untilDate:deadline inMode:NSDefaultRunLoopMode dequeue:YES];
      if (event)
        [NSApp sendEvent:event];
      [NSApp updateWindows];
    }
  }
}

NativeMacPipGrip* Grip(NSWindow* w) {
  NativeMacPipGrip* found = nil;
  for (NSView* child in w.contentView.subviews) {
    if ([child isKindOfClass:NativeMacPipGrip.class]) {
      Check(!found, "duplicate restore handle");
      found = (NativeMacPipGrip*)child;
    }
  }
  return found;
}

NSWindow* MakeWindow(NSScreen* display) {
  NSRect area = display.visibleFrame;
  NSWindow* w = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(NSMidX(area) - 184, NSMidY(area) - 104,
                                     368, 208)
                styleMask:NSWindowStyleMaskTitled |
                          NSWindowStyleMaskClosable |
                          NSWindowStyleMaskResizable |
                          NSWindowStyleMaskFullSizeContentView
                  backing:NSBackingStoreBuffered defer:NO];
  w.title = @"Picture in Picture test";
  w.titleVisibility = NSWindowTitleHidden;
  w.titlebarAppearsTransparent = YES;
  w.level = NSFloatingWindowLevel;
  w.movableByWindowBackground = YES;
  w.contentAspectRatio = NSMakeSize(16, 9);
  w.minSize = NSMakeSize(240, 135);
  w.releasedWhenClosed = NO;
  [w makeKeyAndOrderFront:nil];
  ConfigureNativeMacPipWindow(w, false);
  return w;
}

void CheckPolicy(NSWindow* w) {
  NSWindowCollectionBehavior b = w.collectionBehavior;
  Check(b & NSWindowCollectionBehaviorCanJoinAllSpaces, "all Spaces");
  Check(b & NSWindowCollectionBehaviorFullScreenAuxiliary, "fullscreen role");
  Check(b & NSWindowCollectionBehaviorIgnoresCycle, "window cycling");
  Check(!(b & (NSWindowCollectionBehaviorFullScreenPrimary |
               NSWindowCollectionBehaviorFullScreenNone |
               NSWindowCollectionBehaviorMoveToActiveSpace |
               NSWindowCollectionBehaviorParticipatesInCycle)),
        "mutually exclusive flags");
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 130000
  if (@available(macOS 13.0, *)) {
    Check(b & NSWindowCollectionBehaviorCanJoinAllApplications, "other apps");
    Check(!(b & (NSWindowCollectionBehaviorPrimary |
                 NSWindowCollectionBehaviorAuxiliary)), "Stage Manager role");
  }
#endif
  Check(w.level == NSFloatingWindowLevel, "level unchanged");
}

// Use live NSWindow frames, timers, layout and AppKit notifications. Only the
// final drop coordinates are supplied instead of using synthetic OS input.
void TestEdge(Edge side) {
  const bool left = side == Edge::kLeft;
  NSScreen* display = NSScreen.screens.firstObject;
  for (NSScreen* other in NSScreen.screens) {
    if ((left && NSMinX(other.frame) < NSMinX(display.frame)) ||
        (!left && NSMaxX(other.frame) > NSMaxX(display.frame)))
      display = other;
  }
  Check(display != nil, "no screen. Run in an active GUI login");
  NSWindow* w = MakeWindow(display);
  Pump(0.25);
  Check(w.isVisible, "window visibility");
  CheckPolicy(w);
  NativeMacPipBehavior* owner = Controller(w);
  ConfigureNativeMacPipWindow(w, false);
  Check(owner && owner == Controller(w), "duplicate configure is idempotent");
  const auto old = w.collectionBehavior;
  w.collectionBehavior = (old & ~NSWindowCollectionBehaviorCanJoinAllSpaces) |
                         NSWindowCollectionBehaviorMoveToActiveSpace;
  [owner refreshPolicy];
  Check(w.collectionBehavior & NSWindowCollectionBehaviorMoveToActiveSpace,
        "do not overwrite Chromium's temporary fullscreen flags");
  w.collectionBehavior = old & ~NSWindowCollectionBehaviorIgnoresCycle;
  Pump(0.35);
  CheckPolicy(w);

  // Cover both the default position and an explicit Command placement.
  if (!left) {
    const PipRect before = ToRect(w.frame);
    [w setFrameOrigin:NSMakePoint(before.x + 24, before.y - 16)];
    const mac_pip::Point mouse{NSMidX(w.frame), NSMidY(w.frame)};
    [owner dropFrom:before at:mouse screen:Geometry(w) command:YES];
  }
  const PipRect saved = ToRect(w.frame);
  const PipScreen s = Geometry(w);
  Check(mac_pip::Contains(s.work, saved), "test display too small");
  const double boundary = left ? s.bounds.x : s.bounds.x + s.bounds.width;
  const mac_pip::Point point{boundary + (left ? 2 : -2),
                             saved.y + saved.height / 2};
  auto push = [&](bool command) {
    [w setFrameOrigin:NSMakePoint(boundary - saved.width / 2, saved.y)];
    [owner dropFrom:saved at:point screen:s command:command];
  };
  auto restored = [&]() {
    Check(!Grip(w), "leftover handle");
    Check(mac_pip::NearlySame(ToRect(w.frame), saved), "visible frame restore");
  };

  push(false);
  Pump();
  const auto target = mac_pip::TuckedFrame(saved, s, side);
  Check(target && mac_pip::NearlySame(ToRect(w.frame), *target),
        "OS did not accept intended offscreen bounds");
  NativeMacPipGrip* button = Grip(w);
  Check(button && button.window == w && !button.hidden, "reachable handle");
  Check(button.leftEdge == left, "chevron direction");
  Check(button.accessibilityLabel.length > 0, "accessibility label");
  NSRect screenRect = [w convertRectToScreen:
      [button convertRect:button.bounds toView:nil]];
  NSRect overlap = NSIntersectionRect(screenRect, display.visibleFrame);
  Check(NSWidth(overlap) >= mac_pip::kGrip - 1 && NSHeight(overlap) >= 28,
        "restore handle clipped by the screen");
  [button performClick:nil];
  Pump();
  restored();

  if (!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
    push(false);
    Pump();
    Check(Grip(w) != nil, "tuck before display change during restore");
    [owner restore:nil];
    [NSNotificationCenter.defaultCenter
        postNotificationName:NSWindowDidChangeScreenNotification
                      object:w];
    NSTimer* pending = [owner reconcileTimerForTesting];
    Check(pending.isValid, "display change schedules reflow during restore");
    [pending fire];
    Pump();
    restored();
  }

  // Interrupt a free-placement restore before its first animation tick.
  push(false);
  Pump();
  Check(Grip(w) != nil, "tuck before interrupted restore");
  [owner restore:nil];
  NSRect resized = w.frame;
  resized.size = NSMakeSize(320, 180);
  const PipRect expected = mac_pip::ClampToWorkArea(
      {saved.x, saved.y, NSWidth(resized), NSHeight(resized)}, s.work);
  [w setFrame:resized display:YES];
  Pump();
  Check(!Grip(w) && mac_pip::NearlySame(ToRect(w.frame), expected),
        "resize during restore preserves destination origin and new size");
  [w setFrame:NSMakeRect(saved.x, saved.y, saved.width, saved.height)
       display:YES];
  restored();

  push(false);
  [owner setForced:YES];  // Interrupt the slide, including Reduce Motion.
  [owner setOverlayVisible:YES];
  [owner setForced:NO];
  Pump();
  restored();
  push(false);
  Pump();
  Check(!Grip(w), "overlay must inhibit tucking after forced tuck ends");
  [w setFrameOrigin:NSMakePoint(saved.x, saved.y)];
  [owner setOverlayVisible:NO];
  push(false);
  Pump();
  Check(Grip(w) != nil, "tucking re-enabled");
  [owner setOverlayVisible:YES];
  restored();
  [owner setOverlayVisible:NO];
  push(true);
  Pump();
  Check(!Grip(w) && mac_pip::Contains(s.work, ToRect(w.frame), 1),
        "Command-free placement");
  [w setFrameOrigin:NSMakePoint(saved.x, saved.y)];
  push(false);
  Pump();
  Check(Grip(w) != nil, "tuck before detach");
  DetachNativeMacPipWindow(w);
  DetachNativeMacPipWindow(w);
  restored();
  Check(!Controller(w), "detach cleared association");
  ConfigureNativeMacPipWindow(w, false);
  Check(Controller(w) && owner != Controller(w), "window reuse");
  owner = Controller(w);
  push(false);
  [w close];  // During an animation.
  Pump();
  Check(!Controller(w) && !Grip(w), "cleanup on close");
  std::printf("PASS %s edge, restore, policy, interruption, reuse and close\n",
              left ? "left" : "right");
}

// Fire the real one-shot timers directly so the test does not depend on
// animation duration or wall-clock scheduling on the test machine.
void TestDeferredReflow(bool forced_last) {
  NSWindow* w = MakeWindow(NSScreen.screens.firstObject);
  Pump(0.25);
  NativeMacPipBehavior* owner = Controller(w);
  const PipRect saved = ToRect(w.frame);
  const PipScreen screen = Geometry(w);
  Check(mac_pip::Contains(screen.work, saved), "test display too small");
  [w setFrameOrigin:NSMakePoint(saved.x + 24, saved.y + 24)];
  const PipRect moved = ToRect(w.frame);
  const mac_pip::Point mouse{moved.x + moved.width / 2,
                             moved.y + moved.height / 2};
  const auto corner = mac_pip::NearestCorner(moved, screen.work);
  const auto target = mac_pip::PlaceAtCorner(moved, screen.work, corner);
  [owner dropFrom:saved at:mouse screen:screen command:NO];
  Pump();
  Check(mac_pip::NearlySame(ToRect(w.frame), target), "dock before blockers");
  [owner setOverlayVisible:YES];
  [owner setForced:YES];
  [w setFrameOrigin:NSMakePoint(saved.x, saved.y)];
  [NSNotificationCenter.defaultCenter
      postNotificationName:NSWindowDidChangeScreenNotification
                    object:w];
  NSTimer* blocked = [owner reconcileTimerForTesting];
  Check(blocked.isValid, "display change schedules reflow");
  [blocked fire];
  Check(mac_pip::NearlySame(ToRect(w.frame), saved), "reflow while blocked");

  if (forced_last) {
    [owner setOverlayVisible:NO];
  } else {
    [owner setForced:NO];
  }
  Check(![owner canTuck] && ![owner reconcileTimerForTesting],
        "first blocker release must not reflow");
  if (forced_last) {
    [owner setForced:NO];
  } else {
    [owner setOverlayVisible:NO];
  }
  NSTimer* pending = [owner reconcileTimerForTesting];
  Check(pending.isValid && mac_pip::NearlySame(ToRect(w.frame), saved),
        "last blocker release must rearm deferred reflow");
  if (forced_last) {
    // Emulate a bounds update from Chromium's subsequent untuck animation.
    [NSNotificationCenter.defaultCenter
        postNotificationName:NSWindowDidMoveNotification
                      object:w];
    Check(!pending.isValid, "external move must postpone reflow");
    pending = [owner reconcileTimerForTesting];
    Check(pending.isValid, "external move must leave reflow scheduled");
  }
  [pending fire];
  Check(mac_pip::NearlySame(ToRect(w.frame), target),
        "pending reflow resumes after final blocker and bounds settle");
  [w close];
  Pump();
  std::printf("PASS deferred reflow, %s clears last\n",
              forced_last ? "forced tuck" : "permission overlay");
}
}  // namespace

#include "mac_fullscreen.inc"

int main() {
  @autoreleasepool {
    NSApplication* app = NSApplication.sharedApplication;
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app finishLaunching];
    Check(NSScreen.screens.count > 0, "a logged-in desktop is required");
    NSArray<NSString*>* args = NSProcessInfo.processInfo.arguments;
    if (args.count >= 3 && [args[1] isEqualToString:@"--host"])
      return RunFullscreenHost(args[2]);
    if (args.count >= 3 && [args[1] isEqualToString:@"--observe"])
      return RunFullscreenObserver(args[2]);
    if (args.count == 2 && [args[1] isEqualToString:@"--auto"]) {
      TestEdge(Edge::kLeft);
      TestEdge(Edge::kRight);
      TestDeferredReflow(true);
      TestDeferredReflow(false);
      return 0;
    }
    NSWindow* w = MakeWindow(NSScreen.mainScreen);
    NSTextField* label = [NSTextField wrappingLabelWithString:
        @"Drag the window past a side, then click the chevron. Hold ⌘ to "
         "place it freely. Try another app in fullscreen. Close to quit."];
    label.frame = NSInsetRect(w.contentView.bounds, 36, 54);
    label.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [w.contentView addSubview:label];
    id token = [NSNotificationCenter.defaultCenter
        addObserverForName:NSWindowWillCloseNotification object:w
                     queue:nil usingBlock:^(NSNotification* note) {
                       [NSApp terminate:nil];
                     }];
    [app run];
    [NSNotificationCenter.defaultCenter removeObserver:token];
  }
  return 0;
}
