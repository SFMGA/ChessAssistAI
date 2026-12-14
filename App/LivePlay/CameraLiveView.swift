import AVFoundation
import ChessCore
import SwiftData
import SwiftUI

/// Live physical-board session: calibration, tracking, recording and (training sessions
/// only) analysis.
@MainActor
@Observable
final class PhysicalSessionModel {
    enum Phase { case permission, calibrating, tracking, finished }

    let sessionType: SessionType
    let pipeline = CameraPipeline()
    let board = BoardModel()
    var phase: Phase = .permission
    var corners: BoardCorners?
    var frameSize = (width: 0, height: 0)
    var status = LiveFrameStatus()
    var lastEvent: SyncEvent?
    var message = ""
    var cameraError: String?
    var startFEN = ""
    var changeThreshold: Float = 0.3
    var savedRecordID: UUID?

    init(sessionType: SessionType) {
        self.sessionType = sessionType
        board.interactive = false
        pipeline.onStatus = { [weak self] s in MainActor.assumeIsolated { self?.status = s } }
        pipeline.onEvent = { [weak self] event, game in MainActor.assumeIsolated { self?.handle(event, game) } }
        pipeline.onRectangle = { [weak self] corners, w, h in
            MainActor.assumeIsolated {
                self?.frameSize = (w, h)
                if let corners { self?.corners = corners } else { self?.message = "No board outline found; drag the corners by hand." }
            }
        }
        pipeline.onRecalibrated = { [weak self] corners in
            MainActor.assumeIsolated {
                self?.corners = corners
                self?.message = "Camera moved: board outline updated automatically."
            }
        }
    }

    var capabilities: SessionCapabilities {
        SessionCapabilities.of(sessionType, source: .camera, gameFinished: phase == .finished)
    }

    func requestCamera() async {
        let granted: Bool
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized: granted = true
        case .notDetermined: granted = await AVCaptureDevice.requestAccess(for: .video)
        default: granted = false
        }
        guard granted else {
            cameraError = "Camera access is off. Allow it in Settings › Privacy › Camera to track a physical board."
            return
        }
        do {
            try pipeline.configure()
            pipeline.start()
            phase = .calibrating
            pipeline.requestRectangle()
        } catch {
            cameraError = error.localizedDescription
        }
    }

    func rotateOrientation() {
        guard let c = corners else { return }
        // Rotate which corner is a1 by 90 degrees (the board may be seen from any side).
        corners = BoardCorners(a8: c.points[3], h8: c.points[0], h1: c.points[1], a1: c.points[2])
    }

    func startTracking(fps: Int) {
        guard let corners else { return }
        let fen = startFEN.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let game = fen.isEmpty ? try? ChessGame() : try? ChessGame(fen: fen) else {
            message = "The starting position is not a valid FEN."
            return
        }
        board.replace(with: game)
        board.setTag("Event", sessionType == .physicalBoardTraining ? "Assisted training game (physical board)" : "Recorded game (physical board)")
        board.setTag("Date", GameController.pgnDate(.now))
        pipeline.setFramesPerSecond(fps)
        pipeline.beginTracking(game: game, corners: corners, changeThreshold: changeThreshold)
        phase = .tracking
        message = "Tracking. Keep the camera still; moves are confirmed when the board is stable."
    }

    func handle(_ event: SyncEvent, _ game: ChessGame) {
        lastEvent = event
        switch event.type {
        case .moveApplied:
            board.replace(with: game)
            message = "Move: \(event.san ?? event.uci ?? "")"
        case .promotionAssumed:
            board.replace(with: game)
            message = "Promotion recorded as a queen. Correct it below if another piece was chosen."
        case .takebackApplied:
            board.replace(with: game)
            message = "Take-back detected."
        case .ambiguousMove:
            message = "Several moves fit: \(event.candidates.joined(separator: ", ")). Choose the right one below."
        case .unexplainedChange:
            message = "Something changed that no legal move explains (squares: \(event.squares.map { Square.name($0) }.joined(separator: " "))). Fix the board or correct the move below."
        case .misalignedBoard:
            message = "The board no longer lines up. Hold the camera still or recalibrate."
        default:
            break
        }
        board.markedSquares = Set(event.squares)
    }

    func correct(with uci: String) {
        pipeline.applyUserMove(uci) { [weak self] result in
            MainActor.assumeIsolated {
                switch result {
                case .success(let game):
                    self?.board.replace(with: game)
                    self?.message = "Move entered."
                case .failure(let error):
                    self?.message = "\(error)"
                }
            }
        }
    }

    func undo() {
        pipeline.undoLastMove { [weak self] game in
            MainActor.assumeIsolated {
                if let game { self?.board.replace(with: game) }
            }
        }
    }

    func finish(context: ModelContext, services: AppServices) {
        pipeline.endTracking()
        pipeline.stop()
        phase = .finished
        guard savedRecordID == nil, !board.sanHistory.isEmpty else { return }
        let opening = services.openings?.classify(board.game)
        let record = GameRecord(white: "White", black: "Black", result: board.result, pgn: board.pgn, sessionTypeRaw: sessionType.rawValue,
                                source: "Camera (physical board)", eco: opening?.eco ?? "", openingName: opening?.name ?? "",
                                plyCount: board.sanHistory.count, userIsWhite: nil)
        context.insert(record)
        try? context.save()
        savedRecordID = record.id
    }
}

struct CameraLiveView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @State private var model: PhysicalSessionModel
    @State private var analysis: AnalysisController?
    @State private var manualMove = ""

    init(sessionType: SessionType) {
        _model = State(initialValue: PhysicalSessionModel(sessionType: sessionType))
    }

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                banner
                if let error = model.cameraError {
                    Text(error).foregroundStyle(Theme.error)
                }
                ZStack {
                    CameraPreview(session: model.pipeline.session)
                    if let corners = model.corners, model.frameSize.width > 0 {
                        CornerOverlay(corners: Binding(get: { corners }, set: { model.corners = $0 }),
                                      frameWidth: model.frameSize.width, frameHeight: model.frameSize.height,
                                      editable: model.phase == .calibrating)
                    }
                }
                .aspectRatio(9.0 / 16.0, contentMode: .fit)
                .frame(maxHeight: 420)
                .clipShape(RoundedRectangle(cornerRadius: 12))

                statusRow
                if !model.message.isEmpty { Text(model.message).font(.footnote) }

                switch model.phase {
                case .permission:
                    Button("Start camera") { Task { await model.requestCamera() } }.buttonStyle(.borderedProminent)
                case .calibrating:
                    calibrationControls
                case .tracking, .finished:
                    BoardView(model: model.board, uncertainSquares: model.board.markedSquares)
                    trackingControls
                    if model.capabilities.liveEngineAnalysis || model.phase == .finished, let analysis {
                        AnalysisLinesView(analysis: analysis, board: model.board)
                    }
                    Card {
                        Text("Moves").font(.headline)
                        Text(model.board.sanHistory.isEmpty ? "No moves yet" : model.board.numberedMoves)
                            .font(.system(.body, design: .monospaced)).textSelection(.enabled)
                    }
                }
            }
            .padding()
        }
        .navigationTitle(model.sessionType.title)
        .onAppear {
            if analysis == nil { analysis = AnalysisController(services: services) }
        }
        .onDisappear { model.pipeline.stop() }
        .onChange(of: model.board.revision) { _, _ in
            if model.capabilities.liveEngineAnalysis || model.phase == .finished { analysis?.positionChanged(model.board) }
        }
        .toolbar {
            ShareLink(item: model.board.pgn, preview: SharePreview("Recorded game")) { Image(systemName: "square.and.arrow.up") }
        }
    }

    private var banner: some View {
        HStack {
            Image(systemName: model.capabilities.liveEngineAnalysis ? "cpu" : "record.circle")
            Text(model.capabilities.assistanceLabel).font(.footnote.weight(.semibold))
            Spacer()
        }
        .padding(10)
        .background(model.capabilities.liveEngineAnalysis ? Theme.warning.opacity(0.25) : Theme.elevated,
                    in: RoundedRectangle(cornerRadius: 10))
    }

    private var statusRow: some View {
        HStack(spacing: 8) {
            StatusBadge(text: model.status.stable ? "Stable" : "Moving", color: model.status.stable ? Theme.primary : Theme.warning)
            if model.status.obstructed { StatusBadge(text: model.status.handDetected ? "Hand" : "Obstructed", color: Theme.warning) }
            if !model.status.aligned { StatusBadge(text: "Misaligned", color: Theme.error) }
            Spacer()
            Text("\(model.status.processedFrames) frames · \(Int(model.status.processingMs)) ms")
                .font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
        }
    }

    private var calibrationControls: some View {
        Card {
            Text("Calibrate").font(.headline)
            Text("Point the camera at the board from above. Drag the four corners onto the board's outer corners. The corner marked a1 must be White's queen-side rook corner; use Rotate if it is not.")
                .font(.footnote)
            HStack {
                Button("Detect outline") { model.pipeline.requestRectangle() }.buttonStyle(.bordered)
                Button("Rotate a1") { model.rotateOrientation() }.buttonStyle(.bordered)
            }
            TextField("Starting position FEN (empty = standard start)", text: $model.startFEN)
                .font(.system(.footnote, design: .monospaced))
                .autocorrectionDisabled()
                .textInputAutocapitalization(.never)
            Stepper("Change sensitivity: \(String(format: "%.2f", model.changeThreshold))", value: $model.changeThreshold, in: 0.1...0.8, step: 0.05)
            Text("Lower values notice smaller changes but react more to shadows. Not yet calibrated on real boards.")
                .font(.caption2).foregroundStyle(.secondary)
            Button("Start tracking") { model.startTracking(fps: services.limits.framesPerSecond) }
                .buttonStyle(.borderedProminent)
                .disabled(model.corners == nil || !BoardVision.isPlausible(model.corners!, width: model.frameSize.width, height: model.frameSize.height))
        }
    }

    private var trackingControls: some View {
        Card {
            Text("Corrections").font(.headline)
            if let event = model.lastEvent, event.type == .ambiguousMove {
                ForEach(event.candidates, id: \.self) { uci in
                    Button("Play \(uci)") { model.correct(with: uci) }.buttonStyle(.bordered)
                }
            }
            HStack {
                TextField("Enter a move (UCI, e.g. e2e4)", text: $manualMove)
                    .autocorrectionDisabled()
                    .textInputAutocapitalization(.never)
                Button("Apply") {
                    model.correct(with: manualMove.trimmingCharacters(in: .whitespaces).lowercased())
                    manualMove = ""
                }
            }
            HStack {
                Button("Undo last move") { model.undo() }.buttonStyle(.bordered)
                Button(model.phase == .finished ? "Finished" : "Finish session") { model.finish(context: context, services: services) }
                    .buttonStyle(.borderedProminent)
                    .disabled(model.phase == .finished)
            }
            if model.savedRecordID != nil { Text("Saved to Game history.").font(.caption).foregroundStyle(Theme.primary) }
        }
    }
}

/// AVCaptureVideoPreviewLayer in SwiftUI, showing the whole frame (aspect fit).
struct CameraPreview: UIViewRepresentable {
    let session: AVCaptureSession

    final class PreviewView: UIView {
        override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
        var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
    }

    func makeUIView(context: Context) -> PreviewView {
        let view = PreviewView()
        view.previewLayer.session = session
        view.previewLayer.videoGravity = .resizeAspect
        if let connection = view.previewLayer.connection, connection.isVideoRotationAngleSupported(90) {
            connection.videoRotationAngle = 90
        }
        view.backgroundColor = .black
        return view
    }

    func updateUIView(_ uiView: PreviewView, context: Context) {}
}

/// Draggable board corners drawn over the aspect-fit preview.
struct CornerOverlay: View {
    @Binding var corners: BoardCorners
    let frameWidth: Int
    let frameHeight: Int
    let editable: Bool

    var body: some View {
        GeometryReader { geo in
            let rect = AVMakeRect(aspectRatio: CGSize(width: frameWidth, height: frameHeight),
                                  insideRect: CGRect(origin: .zero, size: geo.size))
            let sx = rect.width / CGFloat(frameWidth), sy = rect.height / CGFloat(frameHeight)
            let points = corners.points.map { CGPoint(x: rect.minX + CGFloat($0.x) * sx, y: rect.minY + CGFloat($0.y) * sy) }
            ZStack {
                Path { p in
                    p.addLines(points)
                    p.closeSubpath()
                }
                .stroke(Theme.primary, lineWidth: 2)
                ForEach(0..<4, id: \.self) { i in
                    let labels = ["a8", "h8", "h1", "a1"]
                    Text(labels[i])
                        .font(.caption2.weight(.bold))
                        .padding(4)
                        .background(i == 3 ? Theme.warning : Theme.primary, in: Circle())
                        .position(points[i])
                        .gesture(DragGesture().onChanged { value in
                            guard editable else { return }
                            let x = (value.location.x - rect.minX) / sx, y = (value.location.y - rect.minY) / sy
                            corners.points[i] = CGPointCodable(x: Double(min(max(0, x), CGFloat(frameWidth))),
                                                               y: Double(min(max(0, y), CGFloat(frameHeight))))
                        })
                }
            }
        }
    }
}
