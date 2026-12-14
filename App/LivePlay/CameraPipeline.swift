import AVFoundation
import ChessCore
import Foundation
import Vision

/// Frame-processing results delivered to the UI (main actor).
struct LiveFrameStatus: Equatable {
    var processedFrames = 0
    var stable = false
    var obstructed = false
    var aligned = true
    var changedSquares: [Int] = []
    var processingMs = 0.0
    var handDetected = false
}

/// Owns the camera and the per-frame vision work. Frames are processed on a private
/// serial queue; events are forwarded to `onEvent` on the main queue.
final class CameraPipeline: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate, @unchecked Sendable {
    let session = AVCaptureSession()
    private let queue = DispatchQueue(label: "camera.frames", qos: .userInitiated)
    private let output = AVCaptureVideoDataOutput()

    // State below is only touched on `queue`.
    private var corners: BoardCorners?
    private var synchronizer: LiveSynchronizer?
    private var reference: SquareSnapshot?
    private var previousReference: SquareSnapshot?
    private var lastRectified: GrayImage?
    private var baselineAlignment = 0.0
    private var lastProcessed = Date.distantPast
    private var minimumInterval = 0.1
    private var frameSize = (width: 0, height: 0)
    private var status = LiveFrameStatus()
    private var misalignedSince: Date?
    private var tracking = false

    var onEvent: ((SyncEvent, ChessGame) -> Void)?
    var onStatus: ((LiveFrameStatus) -> Void)?
    var onRectangle: ((BoardCorners?, Int, Int) -> Void)?
    var onRecalibrated: ((BoardCorners) -> Void)?
    private var wantsRectangle = false

    func configure() throws {
        session.beginConfiguration()
        defer { session.commitConfiguration() }
        session.sessionPreset = .hd1280x720
        guard let device = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .back) else {
            throw NSError(domain: "Camera", code: 1, userInfo: [NSLocalizedDescriptionKey: "No back camera available."])
        }
        let input = try AVCaptureDeviceInput(device: device)
        guard session.canAddInput(input) else {
            throw NSError(domain: "Camera", code: 2, userInfo: [NSLocalizedDescriptionKey: "Cannot use the camera input."])
        }
        session.addInput(input)
        output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarFullRange]
        output.alwaysDiscardsLateVideoFrames = true
        output.setSampleBufferDelegate(self, queue: queue)
        guard session.canAddOutput(output) else {
            throw NSError(domain: "Camera", code: 3, userInfo: [NSLocalizedDescriptionKey: "Cannot read camera frames."])
        }
        session.addOutput(output)
        if let connection = output.connection(with: .video), connection.isVideoRotationAngleSupported(90) {
            connection.videoRotationAngle = 90  // portrait frames
        }
        try device.lockForConfiguration()
        if device.isFocusModeSupported(.continuousAutoFocus) { device.focusMode = .continuousAutoFocus }
        if device.isExposureModeSupported(.continuousAutoExposure) { device.exposureMode = .continuousAutoExposure }
        device.unlockForConfiguration()
    }

    func start() { queue.async { [session] in if !session.isRunning { session.startRunning() } } }
    func stop() { queue.async { [session] in if session.isRunning { session.stopRunning() } } }

    func setFramesPerSecond(_ fps: Int) {
        queue.async { self.minimumInterval = 1.0 / Double(max(1, fps)) }
    }

    /// Asks for one board-rectangle suggestion from the next frame.
    func requestRectangle() {
        queue.async { self.wantsRectangle = true }
    }

    /// Starts move tracking from a known position with the given corners (a8, h8, h1, a1).
    func beginTracking(game: ChessGame, corners: BoardCorners, changeThreshold: Float) {
        let start = game.copy()
        queue.async {
            self.corners = corners
            self.synchronizer = LiveSynchronizer(start: start, changeThreshold: changeThreshold, stableFrames: 3)
            self.reference = nil
            self.previousReference = nil
            self.lastRectified = nil
            self.baselineAlignment = 0
            self.tracking = true
        }
    }

    func endTracking() {
        queue.async { self.tracking = false }
    }

    /// Manual correction from the user.
    func applyUserMove(_ uci: String, completion: @escaping (Result<ChessGame, Error>) -> Void) {
        queue.async {
            guard let sync = self.synchronizer else { return }
            do {
                try sync.applyUserMove(uci)
                let game = sync.game()
                DispatchQueue.main.async { completion(.success(game)) }
            } catch {
                DispatchQueue.main.async { completion(.failure(error)) }
            }
        }
    }

    func undoLastMove(completion: @escaping (ChessGame?) -> Void) {
        queue.async {
            guard let sync = self.synchronizer, sync.undo() else {
                DispatchQueue.main.async { completion(nil) }
                return
            }
            let game = sync.game()
            DispatchQueue.main.async { completion(game) }
        }
    }

    // MARK: - Frames

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        guard let pixelBuffer = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        let now = Date()
        if wantsRectangle {
            wantsRectangle = false
            detectRectangle(pixelBuffer)
        }
        guard tracking, now.timeIntervalSince(lastProcessed) >= minimumInterval, let corners, let sync = synchronizer else { return }
        lastProcessed = now
        let started = Date()

        CVPixelBufferLockBaseAddress(pixelBuffer, .readOnly)
        let width = CVPixelBufferGetWidthOfPlane(pixelBuffer, 0), height = CVPixelBufferGetHeightOfPlane(pixelBuffer, 0)
        let stride = CVPixelBufferGetBytesPerRowOfPlane(pixelBuffer, 0)
        var rectified: GrayImage?
        if let base = CVPixelBufferGetBaseAddressOfPlane(pixelBuffer, 0) {
            rectified = BoardVision.warp(base: base.assumingMemoryBound(to: UInt8.self), width: width, height: height, stride: stride,
                                         corners: corners)
        }
        CVPixelBufferUnlockBaseAddress(pixelBuffer, .readOnly)
        frameSize = (width, height)
        guard let rectified, let snapshot = SquareSnapshot(rectified) else { return }

        let hand = handInsideBoard(pixelBuffer, corners: corners, width: width, height: height)
        let stable = lastRectified.map { BoardVision.meanAbsoluteDifference($0, rectified) < 4.0 } ?? false
        lastRectified = rectified
        let alignment = BoardVision.gridAlignment(rectified)
        if baselineAlignment == 0 && stable && !hand { baselineAlignment = alignment }
        let aligned = baselineAlignment == 0 || alignment > 0.6 * baselineAlignment

        if sync.needsReference && stable && !hand && aligned {
            previousReference = reference
            reference = snapshot
            sync.referenceTaken()
        }
        var observation = FrameObservation(stable: stable, obstructed: hand, aligned: aligned)
        var changed: [Int] = []
        if let reference {
            let change = reference.changes(to: snapshot)
            changed = (0..<64).filter { change[$0] > 0.3 }
            observation.change = change
            if let previousReference { observation.changeVsPrevious = previousReference.changes(to: snapshot) }
            // Many squares changing at once: a hand or object, not a move.
            if changed.count > 6 { observation.obstructed = true }
        }
        status.processedFrames += 1
        status.stable = stable
        status.obstructed = observation.obstructed
        status.aligned = aligned
        status.changedSquares = changed
        status.handDetected = hand
        status.processingMs = Date().timeIntervalSince(started) * 1000
        let statusCopy = status
        DispatchQueue.main.async { self.onStatus?(statusCopy) }

        if !aligned {
            if misalignedSince == nil { misalignedSince = now }
            if let since = misalignedSince, now.timeIntervalSince(since) > 1.0 {
                misalignedSince = now
                tryAutomaticRecalibration(pixelBuffer)
            }
        } else {
            misalignedSince = nil
        }

        guard reference != nil, let event = sync.process(observation) else { return }
        switch event.type {
        case .moveApplied, .takebackApplied, .promotionAssumed, .ambiguousMove, .unexplainedChange, .misalignedBoard:
            let game = sync.game()
            DispatchQueue.main.async { self.onEvent?(event, game) }
        default:
            break
        }
    }

    /// Hand pose detection (Vision) restricted to the board area.
    private func handInsideBoard(_ buffer: CVPixelBuffer, corners: BoardCorners, width: Int, height: Int) -> Bool {
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 2
        let handler = VNImageRequestHandler(cvPixelBuffer: buffer, orientation: .up)
        guard (try? handler.perform([request])) != nil, let hands = request.results, !hands.isEmpty else { return false }
        let xs = corners.points.map(\.x), ys = corners.points.map(\.y)
        let minX = xs.min() ?? 0, maxX = xs.max() ?? 0, minY = ys.min() ?? 0, maxY = ys.max() ?? 0
        for hand in hands {
            guard let points = try? hand.recognizedPoints(.all) else { continue }
            for point in points.values where point.confidence > 0.3 {
                // Vision uses normalised coordinates with the origin at the bottom left.
                let x = point.location.x * Double(width), y = (1 - point.location.y) * Double(height)
                if x >= minX && x <= maxX && y >= minY && y <= maxY { return true }
            }
        }
        return false
    }

    private func rectangle(in buffer: CVPixelBuffer) -> BoardCorners? {
        let request = VNDetectRectanglesRequest()
        request.minimumAspectRatio = 0.6
        request.maximumAspectRatio = 1.0
        request.minimumSize = 0.3
        request.quadratureTolerance = 35
        request.maximumObservations = 1
        let handler = VNImageRequestHandler(cvPixelBuffer: buffer, orientation: .up)
        guard (try? handler.perform([request])) != nil, let r = request.results?.first else { return nil }
        let w = Double(CVPixelBufferGetWidth(buffer)), h = Double(CVPixelBufferGetHeight(buffer))
        func p(_ point: CGPoint) -> CGPointCodable { CGPointCodable(x: point.x * w, y: (1 - point.y) * h) }
        // Top-left etc. in image coordinates; White is assumed at the bottom until the user confirms.
        return BoardCorners(a8: p(r.topLeft), h8: p(r.topRight), h1: p(r.bottomRight), a1: p(r.bottomLeft))
    }

    private func detectRectangle(_ buffer: CVPixelBuffer) {
        let found = rectangle(in: buffer)
        let w = CVPixelBufferGetWidth(buffer), h = CVPixelBufferGetHeight(buffer)
        DispatchQueue.main.async { self.onRectangle?(found, w, h) }
    }

    /// After the camera moved: accept a new rectangle only if the board lines up well again.
    private func tryAutomaticRecalibration(_ buffer: CVPixelBuffer) {
        guard var candidate = rectangle(in: buffer), let old = corners else { return }
        // Keep the user's orientation: rotate the candidate so a1 stays closest to the old a1.
        var best = candidate, bestDistance = Double.greatestFiniteMagnitude
        for _ in 0..<4 {
            let d = hypot(candidate.points[3].x - old.points[3].x, candidate.points[3].y - old.points[3].y)
            if d < bestDistance { bestDistance = d; best = candidate }
            candidate = BoardCorners(a8: candidate.points[3], h8: candidate.points[0], h1: candidate.points[1], a1: candidate.points[2])
        }
        CVPixelBufferLockBaseAddress(buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddressOfPlane(buffer, 0),
              let rect = BoardVision.warp(base: base.assumingMemoryBound(to: UInt8.self), width: CVPixelBufferGetWidthOfPlane(buffer, 0),
                                          height: CVPixelBufferGetHeightOfPlane(buffer, 0),
                                          stride: CVPixelBufferGetBytesPerRowOfPlane(buffer, 0), corners: best),
              BoardVision.gridAlignment(rect) > 0.8 * baselineAlignment else { return }
        corners = best
        lastRectified = nil
        // The reference was taken with the old geometry; take a new one at the next stable frame.
        reference = nil
        previousReference = nil
        let newCorners = best
        DispatchQueue.main.async { self.onRecalibrated?(newCorners) }
        synchronizerNeedsReference()
    }

    private func synchronizerNeedsReference() {
        // A user "move" of nothing is not possible; rebuild the synchroniser on the same game
        // so it asks for a new reference snapshot.
        guard let sync = synchronizer else { return }
        synchronizer = LiveSynchronizer(start: sync.game(), changeThreshold: 0.3, stableFrames: 3)
    }
}
