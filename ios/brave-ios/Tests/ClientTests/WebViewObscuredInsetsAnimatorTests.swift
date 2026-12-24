// Copyright 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

import UIKit
import Web
import XCTest

@testable import Brave

@MainActor class WebViewObscuredInsetsAnimatorTests: XCTestCase {
  private var time: CFTimeInterval = 100
  private var animator: WebViewObscuredInsetsAnimator!
  private var proxy: FakeWebViewProxy!

  private let collapsed = UIEdgeInsets(top: 50, left: 0, bottom: 20, right: 0)
  private let expanded = UIEdgeInsets(top: 100, left: 0, bottom: 80, right: 0)

  override func setUp() {
    super.setUp()
    time = 100
    animator = WebViewObscuredInsetsAnimator(currentTime: { [unowned self] in self.time })
    proxy = FakeWebViewProxy()
    proxy.obscuredInsets = collapsed
  }

  override func tearDown() {
    animator.stop()
    super.tearDown()
  }

  func testSetsInsetsImmediatelyOutsideAnimation() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0)
    XCTAssertEqual(proxy.obscuredInsets, expanded)
    XCTAssertFalse(animator.isAnimating)
  }

  func testNoAnimationWithoutAnimationBlock() {
    animator.setObscuredInsets(expanded, on: proxy)
    XCTAssertEqual(proxy.obscuredInsets, expanded)
    XCTAssertFalse(animator.isAnimating)
  }

  func testInheritsAnimationBlockDuration() {
    UIView.animate(withDuration: 0.25) {
      self.animator.setObscuredInsets(self.expanded, on: self.proxy)
    }
    XCTAssertTrue(animator.isAnimating)
    XCTAssertEqual(proxy.obscuredInsets, collapsed)
  }

  func testSpringsToTarget() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    XCTAssertTrue(animator.isAnimating)
    // Nothing is applied until a frame is displayed
    XCTAssertEqual(proxy.obscuredInsets, collapsed)

    var previous = collapsed.top
    for frame in 1..<10 {
      animator.step(at: 100 + Double(frame) * 0.025)
      let top = proxy.obscuredInsets.top
      XCTAssertGreaterThan(top, previous)
      XCTAssertLessThan(top, expanded.top)
      previous = top
    }
    XCTAssertTrue(animator.isAnimating)

    animator.step(at: 100.25)
    XCTAssertEqual(proxy.obscuredInsets, expanded)
    XCTAssertFalse(animator.isAnimating)
  }

  func testSpringsDownwards() {
    proxy.obscuredInsets = expanded
    animator.setObscuredInsets(collapsed, on: proxy, duration: 0.25)
    animator.step(at: 100.05)
    XCTAssertLessThan(proxy.obscuredInsets.top, expanded.top)
    XCTAssertGreaterThan(proxy.obscuredInsets.top, collapsed.top)
    XCTAssertLessThan(proxy.obscuredInsets.bottom, expanded.bottom)
    XCTAssertGreaterThan(proxy.obscuredInsets.bottom, collapsed.bottom)
    animator.step(at: 101)
    XCTAssertEqual(proxy.obscuredInsets, collapsed)
  }

  func testSameTargetKeepsAnimating() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    animator.step(at: 100.05)
    let midway = proxy.obscuredInsets

    // A layout outside of the animation block, or a repeated one inside it
    animator.setObscuredInsets(expanded, on: proxy, duration: 0)
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    XCTAssertTrue(animator.isAnimating)
    XCTAssertEqual(proxy.obscuredInsets, midway)

    animator.step(at: 100.25)
    XCTAssertEqual(proxy.obscuredInsets, expanded)
  }

  func testNewTargetOutsideAnimationSnapsToIt() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    animator.step(at: 100.05)

    let other = UIEdgeInsets(top: 10, left: 0, bottom: 10, right: 0)
    animator.setObscuredInsets(other, on: proxy, duration: 0)
    XCTAssertEqual(proxy.obscuredInsets, other)
    XCTAssertFalse(animator.isAnimating)
  }

  func testNewTargetInsideAnimationContinuesFromCurrentInsets() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    animator.step(at: 100.05)
    let midway = proxy.obscuredInsets

    time = 100.05
    animator.setObscuredInsets(collapsed, on: proxy, duration: 0.25)
    XCTAssertTrue(animator.isAnimating)
    XCTAssertEqual(proxy.obscuredInsets, midway)

    animator.step(at: 100.1)
    XCTAssertLessThan(proxy.obscuredInsets.top, midway.top)
    XCTAssertGreaterThan(proxy.obscuredInsets.top, collapsed.top)

    animator.step(at: 100.3)
    XCTAssertEqual(proxy.obscuredInsets, collapsed)
  }

  func testEqualInsetsInsideAnimationAreAppliedWithoutAnimating() {
    animator.setObscuredInsets(collapsed, on: proxy, duration: 0.25)
    XCTAssertFalse(animator.isAnimating)
    XCTAssertEqual(proxy.obscuredInsets, collapsed)
  }

  func testChangingWebViewEndsAnimation() {
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    animator.step(at: 100.05)

    let other = FakeWebViewProxy()
    animator.setObscuredInsets(expanded, on: other, duration: 0)
    XCTAssertEqual(other.obscuredInsets, expanded)
    XCTAssertFalse(animator.isAnimating)
  }

  func testReleasedWebViewEndsAnimation() {
    var released: FakeWebViewProxy? = FakeWebViewProxy()
    animator.setObscuredInsets(expanded, on: released!, duration: 0.25)
    XCTAssertTrue(animator.isAnimating)
    released = nil
    animator.step(at: 100.05)
    XCTAssertFalse(animator.isAnimating)
  }

  func testInsetsNeverGoNegative() {
    proxy.obscuredInsets = UIEdgeInsets(top: 0, left: 0, bottom: 0, right: 0)
    animator.setObscuredInsets(expanded, on: proxy, duration: 0.25)
    for frame in 0...25 {
      animator.step(at: 100 + Double(frame) * 0.01)
      let insets = proxy.obscuredInsets
      XCTAssertGreaterThanOrEqual(min(insets.top, insets.left, insets.bottom, insets.right), 0)
    }
  }

  func testSpringProgress() {
    typealias Animator = WebViewObscuredInsetsAnimator
    XCTAssertEqual(Animator.springProgress(elapsed: -1, duration: 0.25), 0)
    XCTAssertEqual(Animator.springProgress(elapsed: 0, duration: 0.25), 0)
    XCTAssertEqual(Animator.springProgress(elapsed: 0.25, duration: 0.25), 1)
    XCTAssertEqual(Animator.springProgress(elapsed: 1, duration: 0.25), 1)
    XCTAssertEqual(Animator.springProgress(elapsed: 0.1, duration: 0), 1)
    // Critically damped: monotonic with no overshoot, and visibly settled by the duration
    var previous = 0.0
    for frame in 1..<25 {
      let progress = Animator.springProgress(elapsed: Double(frame) * 0.01, duration: 0.25)
      XCTAssertGreaterThan(progress, previous)
      XCTAssertLessThan(progress, 1)
      previous = progress
    }
    XCTAssertGreaterThan(previous, 0.99)
  }
}

private final class FakeWebViewProxy: WebViewProxy {
  var scrollView: UIScrollView? { nil }
  var bounds: CGRect { .zero }
  var frame: CGRect { .zero }
  var isKeyboardVisible: Bool { false }
  var obscuredInsets: UIEdgeInsets = .zero
  func updateMinimumViewportInset(_ minInset: UIEdgeInsets, maximumViewportInset: UIEdgeInsets) {}
  func overrideLayoutParameters(
    obscuredInsets: UIEdgeInsets,
    minimumViewportInset: UIEdgeInsets,
    maximumViewportInset: UIEdgeInsets
  ) {}
  func clearOverrideLayoutParameters() {}
  func becomeFirstResponder() -> Bool { false }
}
