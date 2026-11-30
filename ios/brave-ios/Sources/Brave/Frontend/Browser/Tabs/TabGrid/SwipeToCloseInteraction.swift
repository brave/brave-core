// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import UIKit

/// Closes a tab grid cell when it is swiped towards the leading edge. The cell stays where the
/// swipe left it, so the collection view removes it from there.
class SwipeToCloseInteraction: NSObject, UIInteraction {
  private(set) weak var view: UIView?
  /// Whether the view is being swiped, or is animating off screen after a swipe closed it
  private(set) var isSwiping: Bool = false {
    didSet {
      if oldValue != isSwiping {
        swipingDidChange(isSwiping)
      }
    }
  }

  private let swipingDidChange: (Bool) -> Void
  private let didClose: () -> Void
  private var initialCenter: CGPoint = .zero
  private lazy var panGesture = UIPanGestureRecognizer(target: self, action: #selector(handlePan))

  init(swipingDidChange: @escaping (Bool) -> Void = { _ in }, didClose: @escaping () -> Void) {
    self.swipingDidChange = swipingDidChange
    self.didClose = didClose
    super.init()
    panGesture.delegate = self
  }

  func willMove(to view: UIView?) {
    self.view?.removeGestureRecognizer(panGesture)
  }

  func didMove(to view: UIView?) {
    self.view = view
    view?.addGestureRecognizer(panGesture)
  }

  /// Forgets a swipe that closed the view, for when the view is reused
  func reset() {
    isSwiping = false
  }

  private func computedOffsetBasedOnRubberBandingResistance(
    distance x: CGFloat,
    constant c: CGFloat = 0.55,
    dimension d: CGFloat
  ) -> CGFloat {
    // f(x, d, c) = (x * d * c) / (d + c * x)
    //
    // where,
    // x – distance from the edge
    // c – constant (UIScrollView uses 0.55)
    // d – dimension, either width or height
    return (x * d * c) / (d + c * x)
  }

  // Distance travelled after decelerating to zero velocity at a constant rate
  private func project(
    initialVelocity: CGFloat,
    decelerationRate: CGFloat = UIScrollView.DecelerationRate.normal.rawValue
  ) -> CGFloat {
    (initialVelocity / 1000.0) * decelerationRate / (1.0 - decelerationRate)
  }

  @objc private func handlePan(_ pan: UIPanGestureRecognizer) {
    guard let view else { return }
    switch pan.state {
    case .began:
      view.layer.zPosition = 999
      initialCenter = view.center
      isSwiping = true
      let scaleAnimator = UIViewPropertyAnimator(duration: 0.5, dampingRatio: 1)
      scaleAnimator.addAnimations {
        view.transform = .init(scaleX: 1.1, y: 1.1)
      }
      scaleAnimator.startAnimation()
    case .changed:
      guard isSwiping else { return }
      let isRTL = view.traitCollection.layoutDirection == .rightToLeft
      var translation = pan.translation(in: view).x
      if isRTL {
        translation *= -1
      }
      if translation > 0 {
        // If we're attempting to drag towards the trailing edge of the screen, apply a rubber
        // banded translation
        translation = computedOffsetBasedOnRubberBandingResistance(
          distance: translation,
          dimension: view.bounds.width
        )
      }
      view.center.x = initialCenter.x + (isRTL ? -translation : translation)
    case .ended, .cancelled:
      guard isSwiping else { return }
      let isRTL = view.traitCollection.layoutDirection == .rightToLeft
      let translation = pan.translation(in: view).x
      let projectedEndTranslation = translation + project(initialVelocity: pan.velocity(in: view).x)
      let willClose =
        isRTL
        ? projectedEndTranslation > view.bounds.width
        : projectedEndTranslation < -view.bounds.width
      let containerWidth = view.superview?.bounds.width ?? view.bounds.width
      // Off the leading edge, as far out as the view was from it
      let offscreenOffset = (containerWidth - view.bounds.width) / 2
      let finalCenter =
        !willClose
        ? initialCenter.x : isRTL ? containerWidth + offscreenOffset : -offscreenOffset
      let transformDelta = finalCenter - view.center.x
      let initialVelocity = CGVector(
        dx: transformDelta.isZero ? 0 : pan.velocity(in: view).x / transformDelta,
        dy: 0
      )
      let centerAnimator = UIViewPropertyAnimator(
        duration: 0.3,
        timingParameters: UISpringTimingParameters(
          dampingRatio: 1,
          initialVelocity: initialVelocity
        )
      )
      // Ensure that the animation can't be removed when the collection view applies a snaphsot
      centerAnimator.isInterruptible = false
      centerAnimator.addAnimations {
        view.center.x = finalCenter
      }
      centerAnimator.addCompletion { _ in
        view.layer.zPosition = 0
      }
      centerAnimator.startAnimation()
      if willClose {
        // Thread-hopping helps with animation hitching
        DispatchQueue.main.async {
          self.didClose()
        }
      } else {
        // Use a separate animator for the scale transform since we don't want velocity affecting it
        let scaleAnimator = UIViewPropertyAnimator(duration: 0.3, dampingRatio: 1)
        scaleAnimator.addAnimations {
          view.transform = .identity
        }
        scaleAnimator.startAnimation()
        isSwiping = false
      }
    default:
      break
    }
  }
}

extension SwipeToCloseInteraction: UIGestureRecognizerDelegate {
  func gestureRecognizerShouldBegin(_ gestureRecognizer: UIGestureRecognizer) -> Bool {
    guard let pan = gestureRecognizer as? UIPanGestureRecognizer else { return false }
    let translation = pan.translation(in: pan.view)
    return abs(translation.x) > abs(translation.y)
  }
}
