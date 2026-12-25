// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// AppKit adapter for the existing Chromium video overlay. Main thread only.
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#ifndef MAC_PIP_STANDALONE_TEST
#include "base/command_line.h"
#include "brave/browser/ui/views/overlay/mac_pip/mac_pip_behavior.h"
#include "brave/browser/ui/views/overlay/mac_pip/mac_pip_state.h"
#include "ui/base/l10n/l10n_util_mac.h"
#include "ui/base/ui_base_types.h"
#include "ui/strings/grit/ui_strings.h"
#include "ui/views/widget/widget.h"
#else
#include "mac_pip_state.h"
#endif

namespace {
using mac_pip::Edge;
using PipRect = mac_pip::Rect;
using PipScreen = mac_pip::Screen;
char kMacPipBehaviorKey;
constexpr NSTimeInterval kSlideDuration = 0.19;

PipRect ToRect(NSRect r) {
  return {NSMinX(r), NSMinY(r), NSWidth(r), NSHeight(r)};
}

bool LeftDown() {
  return (NSEvent.pressedMouseButtons & 1u) != 0;
}
bool CommandDown() {
  return (NSEvent.modifierFlags & NSEventModifierFlagCommand) != 0;
}

// NSScreen.mainScreen can refer to the key window on a different display.
// Prefer the user's drop display, then the current display, then a live
// fallback. Never cache NSScreen objects across a display reconfiguration.
PipScreen Geometry(NSWindow* window, bool at_cursor = false) {
  NSArray<NSScreen*>* displays = NSScreen.screens;
  NSScreen* selected = nil;
  if (at_cursor) {
    const NSPoint cursor = NSEvent.mouseLocation;
    for (NSScreen* display in displays) {
      if (NSPointInRect(cursor, display.frame)) {
        selected = display;
        break;
      }
    }
  }
  NSScreen* current = window.screen;
  if (!selected && current && [displays containsObject:current])
    selected = current;
  if (!selected)
    selected = displays.firstObject;
  if (!selected)
    return {};
  PipScreen screen{ToRect(selected.frame), ToRect(selected.visibleFrame), {}};
  for (NSScreen* display in displays) {
    if (display != selected)
      screen.others.push_back(ToRect(display.frame));
  }
  return screen;
}

bool ApplyWindowPolicy(NSWindow* window) {
  NSWindowCollectionBehavior behavior = window.collectionBehavior;
  // Chromium temporarily exchanges CanJoinAllSpaces for MoveToActiveSpace
  // during a browser fullscreen transition. Let it finish the exchange.
  if (behavior & NSWindowCollectionBehaviorMoveToActiveSpace)
    return false;
  behavior &= ~(NSWindowCollectionBehaviorParticipatesInCycle |
                NSWindowCollectionBehaviorFullScreenPrimary |
                NSWindowCollectionBehaviorFullScreenNone);
  behavior |= NSWindowCollectionBehaviorCanJoinAllSpaces |
              NSWindowCollectionBehaviorFullScreenAuxiliary |
              NSWindowCollectionBehaviorIgnoresCycle;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 130000
  if (@available(macOS 13.0, *)) {
    behavior &= ~(NSWindowCollectionBehaviorPrimary |
                  NSWindowCollectionBehaviorAuxiliary);
    behavior |= NSWindowCollectionBehaviorCanJoinAllApplications;
  }
#endif
  if (behavior != window.collectionBehavior)
    window.collectionBehavior = behavior;
  return true;
}

NSTimer* StartTimer(NSTimeInterval interval, BOOL repeats,
                    void (^callback)(NSTimer*)) {
  NSTimer* timer = [NSTimer timerWithTimeInterval:interval
                                         repeats:repeats
                                           block:callback];
  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
  return timer;
}
}  // namespace

// This is an ordinary accessibility button in the existing window. The
// exposed slice has the same Spaces, level, lifetime and corner mask as PiP.
// It remains usable without a second floating panel or window transparency.
@interface NativeMacPipGrip : NSButton
@property(nonatomic) BOOL leftEdge;
@end

@implementation NativeMacPipGrip
@synthesize leftEdge = _leftEdge;
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  return YES;
}
- (BOOL)mouseDownCanMoveWindow {
  return NO;
}
- (void)drawRect:(NSRect)dirtyRect {
  NSRect r = self.bounds;
  const BOOL solid =
      NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
  [[NSColor colorWithWhite:(self.isHighlighted ? 0.23 : 0.1)
                     alpha:(solid ? 1.0 : 0.58)] setFill];
  NSRectFill(r);
  const CGFloat x = self.leftEdge ? NSMaxX(r) - mac_pip::kGrip / 2
                                  : NSMinX(r) + mac_pip::kGrip / 2;
  const CGFloat y = NSMidY(r);
  const CGFloat direction = self.leftEdge ? 1 : -1;
  NSBezierPath* path = [NSBezierPath bezierPath];
  path.lineWidth = 2.8;
  path.lineCapStyle = NSLineCapStyleRound;
  path.lineJoinStyle = NSLineJoinStyleRound;
  [path moveToPoint:NSMakePoint(x - direction * 3, y - 7)];
  [path lineToPoint:NSMakePoint(x + direction * 3, y)];
  [path lineToPoint:NSMakePoint(x - direction * 3, y + 7)];
  [NSColor.whiteColor setStroke];
  [path stroke];
}
@end

@interface NativeMacPipBehavior : NSObject
- (instancetype)initWithWindow:(NSWindow*)window;
- (void)refreshPolicy;
- (BOOL)canTuck;
- (void)setForced:(BOOL)forced;
- (void)setOverlayVisible:(BOOL)visible;
- (void)detach;
- (void)restore:(id)sender;
- (void)reconcile;
- (void)requestReconcile;
#ifdef MAC_PIP_STANDALONE_TEST
- (NSTimer*)reconcileTimerForTesting;
#endif
- (void)pollDrag;
- (void)tick;
- (NSEvent*)handleEvent:(NSEvent*)event;
- (void)moveTo:(PipRect)target animated:(BOOL)animated;
- (void)finishMove;
- (void)dropFrom:(PipRect)initial
              at:(mac_pip::Point)mouse
          screen:(const PipScreen&)screen
         command:(BOOL)command;
@end

@implementation NativeMacPipBehavior {
  __weak NSWindow* _window;
  mac_pip::DockState _state;
  mac_pip::FrameCorrectionGuard _corrections;
  NativeMacPipGrip* _grip;
  NSVisualEffectView* _backdrop;
  id _monitor;
  NSTimer* _poll;
  NSTimer* _motion;
  NSTimer* _settle;
  PipRect _initial;
  PipRect _from;
  PipRect _goal;
  NSTimeInterval _started;
  BOOL _command;
  BOOL _resizing;
  BOOL _applying;
  BOOL _stopped;
  BOOL _restoringPress;
  BOOL _needsReflow;
  NSUInteger _retries;
}

- (instancetype)initWithWindow:(NSWindow*)window {
  if ((self = [super init])) {
    _window = window;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(willMove:)
                   name:NSWindowWillMoveNotification object:window];
    [center addObserver:self selector:@selector(didMove:)
                   name:NSWindowDidMoveNotification object:window];
    [center addObserver:self selector:@selector(willResize:)
                   name:NSWindowWillStartLiveResizeNotification object:window];
    [center addObserver:self selector:@selector(didResize:)
                   name:NSWindowDidEndLiveResizeNotification object:window];
    [center addObserver:self selector:@selector(sizeChanged:)
                   name:NSWindowDidResizeNotification object:window];
    [center addObserver:self selector:@selector(willClose:)
                   name:NSWindowWillCloseNotification object:window];
    [center addObserver:self selector:@selector(environmentChanged:)
                   name:NSWindowDidChangeScreenNotification object:window];
    [center addObserver:self selector:@selector(environmentChanged:)
                   name:NSApplicationDidChangeScreenParametersNotification
                 object:nil];
    NSNotificationCenter* workspace = NSWorkspace.sharedWorkspace.notificationCenter;
    [workspace addObserver:self selector:@selector(environmentChanged:)
                      name:NSWorkspaceActiveSpaceDidChangeNotification object:nil];
    [workspace addObserver:self selector:@selector(environmentChanged:)
                      name:NSWorkspaceDidWakeNotification object:nil];
    __weak NativeMacPipBehavior* weakSelf = self;
    _monitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown |
                                             NSEventMaskLeftMouseUp |
                                             NSEventMaskLeftMouseDragged |
                                             NSEventMaskKeyDown
        handler:^NSEvent*(NSEvent* event) {
          NativeMacPipBehavior* owner = weakSelf;
          return owner ? [owner handleEvent:event] : event;
        }];
  }
  return self;
}

- (void)dealloc {
  [_poll invalidate];
  [_settle invalidate];
  [_motion invalidate];
  if (_monitor)
    [NSEvent removeMonitor:_monitor];
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
}

- (void)stopPolling {
  [_poll invalidate];
  _poll = nil;
}

- (void)cancelMotion {
  [_motion invalidate];
  _motion = nil;
}

- (void)removeGrip {
  [_backdrop removeFromSuperview];
  _backdrop = nil;
  _grip.target = nil;
  [_grip removeFromSuperview];
  _grip = nil;
}

- (void)placeImmediately:(PipRect)target {
  NSWindow* window = _window;
  if (!window || !mac_pip::IsValid(target))
    return;
  const NSPoint current = window.frame.origin;
  if (std::abs(current.x - target.x) < 0.25 &&
      std::abs(current.y - target.y) < 0.25)
    return;
  const BOOL wasApplying = _applying;
  _applying = YES;
  [window setFrameOrigin:NSMakePoint(target.x, target.y)];
  _applying = wasApplying;
}

// An interrupted restore must finish now, or Chromium could save a
// half-offscreen frame as the return location for a modal dialog.
- (void)yieldToBrowser:(std::optional<PipRect>)restore {
  [self stopPolling];
  const bool inFlight = _motion != nil;
  [self cancelMotion];
  [self removeGrip];
  if (restore)
    [self placeImmediately:*restore];
  else if (inFlight)
    [self placeImmediately:_goal];
}

- (void)setForced:(BOOL)forced {
  NSWindow* w = _window;
  if (_stopped || !w)
    return;
  auto visible = _state.SetForced(forced, ToRect(w.frame), Geometry(w));
  if (forced) {
    [self yieldToBrowser:visible];
  } else if (!_state.blocked() && _needsReflow) {
    [self requestReconcile];
  }
}

- (void)setOverlayVisible:(BOOL)visible {
  NSWindow* w = _window;
  if (_stopped || !w)
    return;
  auto restore = _state.SetPrompt(visible, ToRect(w.frame), Geometry(w));
  if (visible) {
    [self yieldToBrowser:restore];
  } else if (!_state.blocked() && _needsReflow) {
    [self requestReconcile];
  }
}

- (void)detach {
  if (_stopped)
    return;
  _stopped = YES;
  [NSNotificationCenter.defaultCenter removeObserver:self];
  [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
  [_settle invalidate];
  _settle = nil;
  if (_monitor) {
    [NSEvent removeMonitor:_monitor];
    _monitor = nil;
  }
  NSWindow* w = _window;
  [self yieldToBrowser:_state.Detach(ToRect(w.frame), Geometry(w))];
  _window = nil;
}

- (void)willClose:(NSNotification*)note {
  NSWindow* window = _window;
  [self detach];
  if (window && objc_getAssociatedObject(window, &kMacPipBehaviorKey) == self)
    objc_setAssociatedObject(window, &kMacPipBehaviorKey, nil,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

- (void)refreshPolicy {
  NSWindow* w = _window;
  if (_stopped || !w)
    return;
  if (ApplyWindowPolicy(w)) {
    _retries = 0;
  } else if (_retries < 4) {
    ++_retries;
    [self requestReconcile];
  }
}

- (void)requestReconcile {
  if (_stopped)
    return;
  [_settle invalidate];
  __weak NativeMacPipBehavior* weakSelf = self;
  _settle = StartTimer(0.18, NO, ^(NSTimer* timer) {
    [weakSelf reconcile];
  });
}

#ifdef MAC_PIP_STANDALONE_TEST
- (NSTimer*)reconcileTimerForTesting {
  return _settle;
}
#endif

- (void)environmentChanged:(NSNotification*)note {
  _retries = 0;
  _needsReflow = YES;
  [self requestReconcile];
}

- (void)reconcile {
  [_settle invalidate];
  _settle = nil;
  NSWindow* window = _window;
  if (_stopped || !window)
    return;
  [self refreshPolicy];
  if (_state.blocked() || !window.isVisible)
    return;
  if (_poll || _resizing || window.inLiveResize)
    return;  // The end of a gesture reconciles the new geometry.
  if (_motion)
    return;  // Reflow after the current move reaches its destination.
  if (!_needsReflow && !_state.tucked())
    return;
  _needsReflow = NO;
  PipScreen screen = Geometry(window);
  if (!mac_pip::GoodScreen(screen)) {
    // A display switch can briefly report an empty list of screens.
    // Restore the cached location if there is no safe edge to display.
    if (_state.tucked())
      [self restore:nil];
    return;
  }
  const PipRect current = ToRect(window.frame);
  auto target = _state.Reflow(current, screen);
  if (target && _state.tucked() && !mac_pip::NearlySame(current, *target) &&
      !_corrections.Allow(NSProcessInfo.processInfo.systemUptime)) {
    [self restore:nil];
    return;
  }
  if (target)
    [self moveTo:*target animated:NO];
}

// Restore clears the tucked state before the slide finishes. A free window
// has no corner to recompute, so preserve the destination instead of clamping
// the intermediate frame. placeImmediately: changes only the origin.
- (void)interruptMotionForResize {
  if (!_motion) {
    return;
  }
  const PipRect goal = _goal;
  [self cancelMotion];
  if (!_state.tucked() && !_state.corner()) {
    [self placeImmediately:goal];
  }
}

- (void)willResize:(NSNotification*)note {
  if (_state.blocked())
    return;
  _resizing = YES;
  [self stopPolling];
  [self interruptMotionForResize];
  if (_state.tucked()) {
    NSWindow* w = _window;
    auto restore = _state.Restore(ToRect(w.frame), Geometry(w));
    [self removeGrip];
    if (restore)
      [self placeImmediately:*restore];
  }
}

- (void)didResize:(NSNotification*)note {
  _resizing = NO;
  _needsReflow = YES;
  [self requestReconcile];
}

- (void)sizeChanged:(NSNotification*)note {
  if (!_applying && !_resizing && !_state.blocked() &&
      (_state.tucked() || _state.corner() || _motion || _needsReflow)) {
    [self interruptMotionForResize];
    _needsReflow = YES;
    [self requestReconcile];
  }
}

- (BOOL)canTuck {
  return !_stopped && !_state.blocked() && !_state.tucked();
}

- (void)beginDrag {
  NSWindow* window = _window;
  if (!window || !window.isVisible || ![self canTuck] ||
      _poll || _applying || _resizing || _restoringPress ||
      window.inLiveResize || !LeftDown() ||
      !NSPointInRect(NSEvent.mouseLocation, window.frame))
    return;
  if (_motion) {
    // A click during a restore must not strand the video offscreen.
    const PipRect goal = _goal;
    [self cancelMotion];
    [self placeImmediately:goal];
    if (_stopped || _state.blocked())
      return;
  }
  _initial = ToRect(window.frame);
  _command = CommandDown();
  __weak NativeMacPipBehavior* weakSelf = self;
  // AppKit consumes mouse-up during some native drags. Poll the public
  // button state only during a candidate move, including event tracking.
  _poll = StartTimer(1.0 / 45, YES, ^(NSTimer* timer) {
    NativeMacPipBehavior* strongSelf = weakSelf;
    if (strongSelf)
      [strongSelf pollDrag];
    else
      [timer invalidate];
  });
}

- (NSEvent*)handleEvent:(NSEvent*)event {
  NSWindow* w = _window;
  if (event.type == NSEventTypeLeftMouseDown)
    _restoringPress = NO;
  if (!w || _stopped || _state.blocked() || event.window != w)
    return event;
  if (_restoringPress && (event.type == NSEventTypeLeftMouseDragged ||
                          event.type == NSEventTypeLeftMouseUp)) {
    if (event.type == NSEventTypeLeftMouseUp)
      _restoringPress = NO;
    return nil;
  }
  if (event.type == NSEventTypeLeftMouseDown) {
    if (_state.tucked()) {
      // Consume the press even in the native resize border so a click or an
      // inward drag cannot reach a play/close button underneath the grip.
      _restoringPress = YES;
      [self restore:nil];
      return nil;
    }
    [self beginDrag];
  } else if (event.type == NSEventTypeKeyDown && _state.tucked() &&
             !(event.modifierFlags & (NSEventModifierFlagCommand |
                                      NSEventModifierFlagControl |
                                      NSEventModifierFlagOption)) &&
             (event.keyCode == 53 || event.keyCode == 36 ||
              event.keyCode == 76 || event.keyCode == 49)) {
    [self restore:nil];
    return nil;
  }
  return event;
}

- (void)willMove:(NSNotification*)note {
  [self beginDrag];
}

- (void)didMove:(NSNotification*)note {
  if (_applying || _stopped || _state.blocked())
    return;
  if (_poll && LeftDown())
    _command = CommandDown();
  // Chromium animates its own untuck after clearing the forced flag.
  // Restart the pending reflow on each external move until bounds settle.
  if (!_motion && !_poll && !_resizing) {
    NSWindow* window = _window;
    if (_needsReflow ||
        (_state.tucked() && !mac_pip::NearlySame(ToRect(window.frame), _goal))) {
      [self requestReconcile];
    }
  }
}

- (void)pollDrag {
  NSWindow* w = _window;
  if (!_poll || !w || !w.isVisible || _state.blocked() || _resizing ||
      w.inLiveResize) {
    [self stopPolling];
    return;
  }
  if (LeftDown()) {
    _command = CommandDown();
    return;
  }
  [self stopPolling];
  NSPoint mouse = NSEvent.mouseLocation;
  const mac_pip::Point point{mouse.x, mouse.y};
  [self dropFrom:_initial at:point screen:Geometry(w, true)
         command:(_command || CommandDown())];
  if (_needsReflow)
    [self requestReconcile];
}

- (void)dropFrom:(PipRect)initial
              at:(mac_pip::Point)mouse
          screen:(const PipScreen&)screen
         command:(BOOL)command {
  NSWindow* w = _window;
  if (!w || _stopped || _resizing || !w.isVisible)
    return;
  auto target = _state.Drop(initial, ToRect(w.frame), mouse, screen, command);
  if (target) {
    _corrections = {};
    [self moveTo:*target animated:!command];
  }
}

- (void)restore:(id)sender {
  NSWindow* w = _window;
  if (_stopped || !w || _state.blocked())
    return;
  auto target = _state.Restore(ToRect(w.frame), Geometry(w));
  if (!target)
    return;
  [self removeGrip];
  [self moveTo:*target animated:w.isVisible];
}

- (void)moveTo:(PipRect)target animated:(BOOL)animated {
  NSWindow* w = _window;
  if (!w || _stopped || _state.blocked())
    return;
  [self cancelMotion];
  if (!_state.tucked())
    [self removeGrip];
  _from = ToRect(w.frame);
  _goal = target;
  if (!mac_pip::IsValid(_goal) || !mac_pip::IsValid(_from)) {
    if (_state.tucked())
      [self restore:nil];
    return;
  }
  if (!animated || mac_pip::NearlySame(_from, _goal) ||
      NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
    [self placeImmediately:_goal];
    [self finishMove];
    return;
  }
  _started = NSProcessInfo.processInfo.systemUptime;
  __weak NativeMacPipBehavior* weakSelf = self;
  _motion = StartTimer(1.0 / 60, YES, ^(NSTimer* timer) {
    NativeMacPipBehavior* owner = weakSelf;
    if (owner)
      [owner tick];
    else
      [timer invalidate];
  });
}

- (void)tick {
  NSWindow* w = _window;
  if (!_motion || !w || _stopped || _state.blocked()) {
    [self cancelMotion];
    return;
  }
  const double progress =
      (NSProcessInfo.processInfo.systemUptime - _started) / kSlideDuration;
  if (progress >= 1 || !w.isVisible || progress < 0 ||
      NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
    [self cancelMotion];
    [self placeImmediately:_goal];
    [self finishMove];
    if (_needsReflow)
      [self requestReconcile];
  } else {
    [self placeImmediately:mac_pip::Slide(_from, _goal, progress)];
  }
}

// A grip must be physically reachable. Verify the applied frame before
// mounting it and fall back to the last visible position on OS clamping,
// a topology change, or a missing native content view.
- (void)finishMove {
  if (_stopped || _state.blocked() || !_state.tucked())
    return;
  NSWindow* w = _window;
  NSView* content = w.contentView;
  PipScreen screen = Geometry(w);
  PipRect actual = ToRect(w.frame);
  auto safe = mac_pip::TuckedFrame(actual, screen, *_state.edge());
  if (!w || !content || !safe || !mac_pip::NearlySame(actual, _goal) ||
      !mac_pip::NearlySame(actual, *safe)) {
    auto visible = _state.Restore(actual, screen);
    [self removeGrip];
    if (visible)
      [self placeImmediately:*visible];
    return;
  }
  const BOOL left = *_state.edge() == Edge::kLeft;
  NSRect bounds = content.bounds;
  const double inset = left
      ? screen.work.x - screen.bounds.x
      : screen.bounds.x + screen.bounds.width - screen.work.x - screen.work.width;
  const CGFloat width = mac_pip::kGrip + std::max(0.0, inset);
  if (NSWidth(bounds) < width || NSHeight(bounds) < 28) {
    [self restore:nil];
    return;
  }
  // Fill the exposed strip with an inset, high-contrast inward chevron.
  // Extend under a side Dock as well, without shifting the click target.
  const CGFloat x = left ? NSMaxX(bounds) - width : NSMinX(bounds);
  NSRect gripFrame = NSMakeRect(x, NSMinY(bounds), width, NSHeight(bounds));
  if (!_grip) {
    _backdrop = [[NSVisualEffectView alloc] initWithFrame:gripFrame];
    _backdrop.blendingMode = NSVisualEffectBlendingModeWithinWindow;
    _backdrop.material = NSVisualEffectMaterialHUDWindow;
    _backdrop.state = NSVisualEffectStateActive;
    _grip = [[NativeMacPipGrip alloc] initWithFrame:gripFrame];
    _grip.bordered = NO;
    _grip.title = @"";
#ifdef MAC_PIP_STANDALONE_TEST
    NSString* restoreLabel = @"Restore Picture in Picture";
#else
    NSString* restoreLabel = l10n_util::GetNSString(IDS_APP_ACCNAME_RESTORE);
#endif
    _grip.toolTip = restoreLabel;
    [_grip setAccessibilityLabel:restoreLabel];
    _grip.target = self;
    _grip.action = @selector(restore:);
    _grip.wantsLayer = YES;
  }
  _grip.frame = gripFrame;
  _grip.leftEdge = left;
  _grip.autoresizingMask = NSViewHeightSizable |
      (left ? NSViewMinXMargin : NSViewMaxXMargin);
  _backdrop.frame = gripFrame;
  _backdrop.autoresizingMask = _grip.autoresizingMask;
  if (_grip.superview != content || _backdrop.superview != content) {
    [_backdrop removeFromSuperview];
    [content addSubview:_backdrop positioned:NSWindowAbove relativeTo:nil];
    [_grip removeFromSuperview];
    [content addSubview:_grip positioned:NSWindowAbove relativeTo:nil];
  }
  _grip.needsDisplay = YES;
  NSRect visible = NSIntersectionRect(
      [w convertRectToScreen:[_grip convertRect:_grip.bounds toView:nil]],
      w.screen.visibleFrame);
  if (_grip.window != w || _grip.hidden ||
      NSWidth(visible) < mac_pip::kGrip - 3 || NSHeight(visible) < 28) {
    [self restore:nil];
  }
}

@end

namespace {
NativeMacPipBehavior* Controller(NSWindow* window) {
  return window ? objc_getAssociatedObject(window, &kMacPipBehaviorKey) : nil;
}

void ConfigureNativeMacPipWindow(NSWindow* window, bool forced) {
  if (!window)
    return;
  NativeMacPipBehavior* behavior = Controller(window);
  if (!behavior) {
    behavior = [[NativeMacPipBehavior alloc] initWithWindow:window];
    objc_setAssociatedObject(window, &kMacPipBehaviorKey, behavior,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  [behavior setForced:forced];
  [behavior refreshPolicy];
}

void DetachNativeMacPipWindow(NSWindow* window) {
  NativeMacPipBehavior* behavior = Controller(window);
  if (behavior) {
    [behavior detach];
    if (Controller(window) == behavior)
      objc_setAssociatedObject(window, &kMacPipBehaviorKey, nil,
                              OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
}

#ifndef MAC_PIP_STANDALONE_TEST
NSWindow* NativeWindow(views::Widget* widget) {
  return widget ? widget->GetNativeWindow().GetNativeNSWindow() : nil;
}
#endif
}  // namespace

#ifndef MAC_PIP_STANDALONE_TEST
namespace mac_pip {
void Configure(views::Widget* widget, bool forced) {
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "disable-mac-corner-pip"))
    return;
  NSWindow* window = NativeWindow(widget);
  if (!window || window.parentWindow)
    return;
  // Never raise above the browser's chosen floating level. Restrict this
  // call to the floating top-level widget as required by views::Widget.
  if (widget->GetZOrderLevel() == ui::ZOrderLevel::kFloatingWindow)
    widget->SetActivationIndependence(true);
  // Apply mutually exclusive flags in one assignment. The AppKit policy
  // includes FullScreenAuxiliary, the same role used by Chromium's bridge.
  ConfigureNativeMacPipWindow(window, forced);
}

void SetForcedTucking(views::Widget* widget, bool forced) {
  [Controller(NativeWindow(widget)) setForced:forced];
}

void SetOverlayVisible(views::Widget* widget, bool visible) {
  [Controller(NativeWindow(widget)) setOverlayVisible:visible];
}

void Detach(views::Widget* widget) {
  DetachNativeMacPipWindow(NativeWindow(widget));
}

bool CanTuckForTesting(views::Widget* widget) {
  return [Controller(NativeWindow(widget)) canTuck];
}
}  // namespace mac_pip
#endif
