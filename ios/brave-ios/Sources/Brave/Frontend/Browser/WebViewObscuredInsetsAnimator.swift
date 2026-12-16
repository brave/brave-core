// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import QuartzCore
import UIKit
import Web

/// Applies a web view's obscured insets, springing them per frame when they change inside a UIKit
/// animation block.
///
/// `CRWWebViewProxy.obscuredInsets` no longer animates on its own (Chromium removed
/// `CRWViewportInsetsAnimator`), so insets set while the toolbars animate would jump to their final
/// value, and pin a page scrolled to the top to it, while the toolbars are still moving.
@MainActor final class WebViewObscuredInsetsAnimator: NSObject {
  private struct Animation {
    weak var webViewProxy: (any WebViewProxy)?
    var start: UIEdgeInsets
    var target: UIEdgeInsets
    var current: UIEdgeInsets
    var duration: TimeInterval
    var startTime: CFTimeInterval
  }

  private let currentTime: @MainActor () -> CFTimeInterval
  private var animation: Animation?
  private var displayLink: CADisplayLink?

  /// - parameter currentTime: The clock animations start on; `CACurrentMediaTime()` by default.
  init(currentTime: @escaping @MainActor () -> CFTimeInterval = CACurrentMediaTime) {
    self.currentTime = currentTime
    super.init()
  }

  /// Whether the insets are currently being interpolated
  var isAnimating: Bool {
    animation != nil
  }

  /// Sets the obscured insets of `webViewProxy`.
  ///
  /// When `duration` is positive (by default, when called inside a UIKit animation block) they
  /// spring from their current value to `insets` over it. Setting the insets already being animated
  /// to leaves the animation alone. Any other value replaces it, starting from where it was.
  func setObscuredInsets(
    _ insets: UIEdgeInsets,
    on webViewProxy: any WebViewProxy,
    duration: TimeInterval = UIView.inheritedAnimationDuration
  ) {
    var start = webViewProxy.obscuredInsets
    if let animation, animation.webViewProxy === webViewProxy {
      if animation.target == insets {
        return
      }
      start = animation.current
    }
    stop()

    if duration > 0, start != insets {
      animation = Animation(
        webViewProxy: webViewProxy,
        start: start,
        target: insets,
        current: start,
        duration: duration,
        startTime: currentTime()
      )
      let displayLink = CADisplayLink(target: self, selector: #selector(displayLinkFired(_:)))
      displayLink.add(to: .main, forMode: .common)
      self.displayLink = displayLink
    } else {
      webViewProxy.obscuredInsets = insets
    }
  }

  /// Ends any animation where it is, leaving the web view's insets as last applied
  func stop() {
    displayLink?.invalidate()
    displayLink = nil
    animation = nil
  }

  /// Applies the insets for the frame displayed at `time`
  func step(at time: CFTimeInterval) {
    guard var animation else { return }
    guard let webViewProxy = animation.webViewProxy else {
      stop()
      return
    }
    let elapsed = max(0, time - animation.startTime)
    if elapsed >= animation.duration {
      stop()
      webViewProxy.obscuredInsets = animation.target
      return
    }
    animation.current = animation.start.interpolated(
      to: animation.target,
      progress: CGFloat(Self.springProgress(elapsed: elapsed, duration: animation.duration))
    )
    self.animation = animation
    webViewProxy.obscuredInsets = animation.current
  }

  @objc private func displayLinkFired(_ displayLink: CADisplayLink) {
    // Target the frame being composed, which is the one that will be displayed
    step(at: displayLink.targetTimestamp > 0 ? displayLink.targetTimestamp : displayLink.timestamp)
  }

  /// Empirically derived factor relating a UIKit spring's duration to its angular frequency: UIKit
  /// treats the duration as the point at which the spring has visually settled, not a hard stop.
  private static let springSettlingFactor = 9.233414

  /// The unit step response of a critically damped spring at `elapsed` seconds, matching UIKit's
  /// `usingSpringWithDamping: 1` curve
  static func springProgress(elapsed: TimeInterval, duration: TimeInterval) -> Double {
    if duration <= 0 || elapsed >= duration {
      return 1
    }
    if elapsed <= 0 {
      return 0
    }
    let omega = springSettlingFactor / duration
    return 1 - (1 + omega * elapsed) * exp(-omega * elapsed)
  }
}

extension UIEdgeInsets {
  fileprivate func interpolated(to target: UIEdgeInsets, progress: CGFloat) -> UIEdgeInsets {
    func value(_ start: CGFloat, _ end: CGFloat) -> CGFloat {
      max(0, start + (end - start) * progress)
    }
    return UIEdgeInsets(
      top: value(top, target.top),
      left: value(left, target.left),
      bottom: value(bottom, target.bottom),
      right: value(right, target.right)
    )
  }
}
