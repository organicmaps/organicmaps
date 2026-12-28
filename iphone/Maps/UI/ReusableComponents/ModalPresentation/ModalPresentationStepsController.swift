protocol ModalPresentationStep: Equatable {
  static var hidden: Self { get }
}

private enum Constants {
  static let slowSwipeVelocity: CGFloat = 500
  static let fastSwipeDownVelocity: CGFloat = 4000
  static let fastSwipeUpVelocity: CGFloat = 3000
  static let minRecognizedTranslation: CGFloat = 50
  static let maxRecognizedTranslation: CGFloat = 200
}

final class ModalPresentationStepsController<Step: ModalPresentationStep> {
  enum StepUpdate {
    case didClose
    case didUpdateFrame(CGRect)
    case didUpdateStep(Step)
  }

  private weak var presentedView: UIView?
  private weak var containerViewController: UIViewController?
  private var currentStep: Step

  var stepStrategy: any ModalPresentationStepStrategy<Step>
  var didUpdateHandler: ((StepUpdate) -> Void)?
  var maxAvailableFrame: CGRect { frame(for: topStep) }

  private var initialTranslationY: CGFloat = .zero
  private var isPanning: Bool = false
  private var reportedSidePanelLayout: Bool?
  private var reportedVerticalSizeClass: UIUserInterfaceSizeClass?
  private var topStep: Step { stepStrategy.steps.first ?? .hidden }

  init(presentedView: UIView,
       containerViewController: UIViewController,
       stepStrategy: any ModalPresentationStepStrategy<Step>,
       currentStep: Step,
       didUpdateHandler: @escaping ((StepUpdate) -> Void)) {
    self.presentedView = presentedView
    self.containerViewController = containerViewController
    self.stepStrategy = stepStrategy
    self.currentStep = currentStep
    self.didUpdateHandler = didUpdateHandler
  }

  func setInitialState() {
    setStep(.hidden, animation: .none)
  }

  func close(completion: (() -> Void)? = nil) {
    setStep(.hidden, animation: .slide, completion: completion)
  }

  func updateFrame() {
    // The visible step may need to update its behavior when the panel changes layout.
    if currentStep != .hidden, let reportedSidePanelLayout,
       reportedSidePanelLayout != usesSidePanelLayout || reportedVerticalSizeClass != verticalSizeClass {
      reportStep()
    }
    let newFrame = frame(for: currentStep)
    presentedView?.frame = newFrame
    didUpdateHandler?(.didUpdateFrame(newFrame))
  }

  func handlePan(_ gesture: UIPanGestureRecognizer) {
    guard let presentedView, containerViewController != nil else { return }
    let translation = gesture.translation(in: presentedView)
    let velocity = gesture.velocity(in: presentedView)
    var currentFrame = presentedView.frame

    switch gesture.state {
    case .began:
      initialTranslationY = presentedView.frame.origin.y
      isPanning = true
    case .changed:
      let newY = max(max(initialTranslationY + translation.y, 0), maxAvailableFrame.origin.y)
      currentFrame.origin.y = newY
      presentedView.frame = currentFrame
      didUpdateHandler?(.didUpdateFrame(currentFrame))
    case .ended:
      let nextStep: Step
      if velocity.y > Constants.fastSwipeDownVelocity {
        nextStep = .hidden
      } else if velocity.y < -Constants.fastSwipeUpVelocity {
        nextStep = topStep
      } else if abs(translation.y) > Constants.maxRecognizedTranslation {
        nextStep = nearestStep(for: currentFrame.origin.y)
      } else if velocity.y > Constants.slowSwipeVelocity, translation.y > Constants.minRecognizedTranslation {
        // On unfolded Duo, the compact stop shares the regular frame. Skip it so the panel moves.
        let lower = stepStrategy.lowerTo(currentStep)
        nextStep = frame(for: lower).minY == frame(for: currentStep).minY ? stepStrategy.lowerTo(lower) : lower
      } else if velocity.y < -Constants.slowSwipeVelocity, translation.y < -Constants.minRecognizedTranslation {
        nextStep = stepStrategy.upperTo(currentStep)
      } else {
        nextStep = nearestStep(for: currentFrame.origin.y)
      }

      guard nextStep != .hidden else {
        didUpdateHandler?(.didClose)
        return
      }

      let stopsAtTop = frame(for: nextStep).minY <= minimumTop
      let shouldBounce = !stopsAtTop && abs(velocity.y) > Constants.slowSwipeVelocity
      let animation: PresentationStepChangeAnimation = shouldBounce ? .slideAndBounce : .slide
      setStep(nextStep, animation: animation)
    case .cancelled:
      setStep(currentStep, animation: .slide)
    case .failed:
      isPanning = false
    default:
      break
    }
  }

  func setStep(_ step: Step, forced: Bool = false, completion: (() -> Void)? = nil) {
    guard currentStep != step || (forced && !isPanning) else { return }
    setStep(step, animation: .slide, completion: completion)
  }

  private func setStep(_ step: Step,
                       animation: PresentationStepChangeAnimation,
                       completion: (() -> Void)? = nil) {
    guard let presentedView else { return }
    currentStep = step

    let frame = frame(for: step)
    reportStep()
    didUpdateHandler?(.didUpdateFrame(frame))

    ModalPresentationAnimator.animate(with: animation) {
      presentedView.frame = frame
    } completion: { [weak self] _ in
      self?.isPanning = false
      completion?()
    }
  }

  private func reportStep() {
    reportedSidePanelLayout = usesSidePanelLayout
    reportedVerticalSizeClass = verticalSizeClass
    didUpdateHandler?(.didUpdateStep(currentStep))
  }

  private var usesSidePanelLayout: Bool { containerViewController?.view.usesTabletLayout ?? false }
  private var verticalSizeClass: UIUserInterfaceSizeClass? { containerViewController?.traitCollection.verticalSizeClass }

  private var minimumTop: CGFloat {
    guard let containerView = containerViewController?.view else { return 0 }
    return containerView.usesTabletLayout ? 0 : containerView.safeAreaInsets.top
  }

  private func frame(for step: Step) -> CGRect {
    guard let presentedView, let containerViewController else { return .zero }
    var frame = stepStrategy.frame(step, for: presentedView, in: containerViewController)
    if step != .hidden {
      frame.origin.y = max(frame.minY, minimumTop)
    }
    return frame
  }

  private func nearestStep(for positionY: CGFloat) -> Step {
    let steps = stepStrategy.steps
    guard !steps.isEmpty else { return currentStep }

    var bestStep = steps.contains(currentStep) ? currentStep : steps[0]
    var bestDistance = abs(frame(for: bestStep).origin.y - positionY)

    for step in steps where step != bestStep {
      let distance = abs(frame(for: step).origin.y - positionY)
      if distance < bestDistance {
        bestStep = step
        bestDistance = distance
      }
    }

    return bestStep
  }
}
