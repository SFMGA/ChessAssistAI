import ChessCore
import CoreMedia
import Foundation
import ReplayKit

/// Broadcast upload extension: recognises a 2D board in the captured screen and records
/// the moves into the App Group container. It never runs an engine: the app only allows
/// analysis of captured games after the session has ended.
final class SampleHandler: RPBroadcastSampleHandler {
    private var classifier: DigitalPieceClassifier?
    private var synchronizer: LiveSynchronizer?
    private var location: (x: Int, y: Int, size: Int)?
    private var flipped: Bool?
    private var previous: GrayImage?
    private var lastProcessed = Date.distantPast
    private var interval = 0.25
    private var moves: [String] = []
    private var status = "Waiting for the board…"
    private var uncertain: [Int] = []

    override func broadcastStarted(withSetupInfo setupInfo: [String: NSObject]?) {
        guard let request = AppGroup.read(AppGroup.CaptureRequest.self, from: AppGroup.requestURL) else {
            finish(with: "No capture request: prepare the capture in the app first.")
            return
        }
        interval = 1.0 / Double(max(1, request.framesPerSecond))
        let size = BoardVision.rectifiedSize
        guard let image = request.profileImage, image.count == size * size,
              let classifier = try? DigitalPieceClassifier(calibration: GrayImage(width: size, height: size, pixels: [UInt8](image)))
        else {
            finish(with: "The board profile is missing or damaged.")
            return
        }
        self.classifier = classifier
        let start = request.startFEN.isEmpty ? try? ChessGame() : try? ChessGame(fen: request.startFEN)
        guard let start else {
            finish(with: "The start position is not valid.")
            return
        }
        synchronizer = LiveSynchronizer(start: start, stableFrames: 2)
        publish(finished: false)
    }

    override func processSampleBuffer(_ sampleBuffer: CMSampleBuffer, with sampleBufferType: RPSampleBufferType) {
        guard sampleBufferType == .video, let classifier, let sync = synchronizer else { return }
        let now = Date()
        guard now.timeIntervalSince(lastProcessed) >= interval, let buffer = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        lastProcessed = now
        // Half resolution keeps memory well below the extension limit.
        guard let gray = ImageTools.luma(buffer, downscale: 2) else { return }
        if location == nil {
            location = BoardVision.locateDigitalBoard(gray)
            status = location == nil ? "No board visible yet." : "Board found. Recording moves."
        }
        guard let loc = location,
              var rectified = BoardVision.warp(gray, corners: BoardVision.corners(x: loc.x, y: loc.y, size: loc.size)) else { return }
        if flipped == nil {
            let rotated = GrayImage(width: rectified.width, height: rectified.height, pixels: rectified.pixels.reversed())
            flipped = classifier.classify(rotated).confidence.reduce(0, +) > classifier.classify(rectified).confidence.reduce(0, +)
        }
        if flipped == true {
            rectified = GrayImage(width: rectified.width, height: rectified.height, pixels: rectified.pixels.reversed())
        }
        let stable = previous.map { BoardVision.meanAbsoluteDifference($0, rectified) < 3 } ?? false
        previous = rectified
        let result = classifier.classify(rectified)
        guard let event = sync.process(FrameObservation(stable: stable, obstructed: false, aligned: true,
                                                        labels: result.labels, confidence: result.confidence)) else { return }
        switch event.type {
        case .moveApplied, .takebackApplied, .promotionAssumed:
            classifier.learn(rectified, placement: sync.game().placement)
            moves = sync.game().sanHistory
            status = "Recording: \(moves.count) moves."
            uncertain = []
            publish(finished: false)
        case .unexplainedChange:
            // Another screen (menu, other app) or the board moved: look for it again.
            location = nil
            flipped = nil
            uncertain = event.squares
            status = "Board not recognised; searching again."
            publish(finished: false)
        case .ambiguousMove:
            uncertain = event.squares
            status = "Ambiguous move: \(event.candidates.joined(separator: ", "))."
            publish(finished: false)
        default:
            break
        }
    }

    override func broadcastFinished() {
        status = "Capture finished."
        publish(finished: true)
    }

    private func publish(finished: Bool) {
        let game = synchronizer?.game()
        let state = AppGroup.CaptureState(updated: Date(), status: status, boardFound: location != nil, pgn: game?.pgn ?? "",
                                          fen: game?.fen ?? "", moves: game?.sanHistory ?? [], uncertainSquares: uncertain,
                                          finished: finished)
        AppGroup.write(state, to: AppGroup.stateURL)
    }

    private func finish(with message: String) {
        status = message
        publish(finished: true)
        finishBroadcastWithError(NSError(domain: "ChessAssistCapture", code: 1, userInfo: [NSLocalizedDescriptionKey: message]))
    }
}
