import AVFoundation
import ChessCore
import CoreTransferable
import PhotosUI
import SwiftData
import SwiftUI
import UniformTypeIdentifiers

/// A video picked from the photo library, copied into a temporary file.
struct PickedMovie: Transferable {
    let url: URL

    static var transferRepresentation: some TransferRepresentation {
        FileRepresentation(contentType: .movie) { movie in
            SentTransferredFile(movie.url)
        } importing: { received in
            let copy = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString + "-" + received.file.lastPathComponent)
            try FileManager.default.copyItem(at: received.file, to: copy)
            return PickedMovie(url: copy)
        }
    }
}

/// Reconstructs a game from a screen recording of a 2D board.
enum VideoGameReader {
    struct Output {
        var game: ChessGame
        var framesRead: Int
        var warnings: [String]
    }

    static func read(url: URL, calibration: GrayImage, startFEN: String, framesPerSecond: Double = 2,
                     progress: @escaping (Double) -> Void) async throws -> Output {
        let asset = AVURLAsset(url: url)
        guard let track = try await asset.loadTracks(withMediaType: .video).first else {
            throw ChessError(message: "The file has no video track.")
        }
        let duration = try await asset.load(.duration).seconds
        let reader = try AVAssetReader(asset: asset)
        let output = AVAssetReaderTrackOutput(track: track, outputSettings: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
        ])
        output.alwaysCopiesSampleData = false
        reader.add(output)
        guard reader.startReading() else { throw ChessError(message: reader.error?.localizedDescription ?? "Cannot read the video.") }

        let start = startFEN.isEmpty ? try ChessGame() : try ChessGame(fen: startFEN)
        let classifier = try DigitalPieceClassifier(calibration: calibration)
        let sync = LiveSynchronizer(start: start, stableFrames: 2)
        var location: (x: Int, y: Int, size: Int)?
        var flipped: Bool?
        var lastSampled = -Double.infinity
        var previous: GrayImage?
        var frames = 0
        var warnings: [String] = []

        while let sample = output.copyNextSampleBuffer() {
            let time = CMSampleBufferGetPresentationTimeStamp(sample).seconds
            guard time - lastSampled >= 1.0 / framesPerSecond, let buffer = CMSampleBufferGetImageBuffer(sample) else { continue }
            lastSampled = time
            if duration > 0 { progress(min(1, time / duration)) }
            guard let gray = ImageTools.luma(buffer, downscale: 2) else { continue }
            if location == nil { location = BoardVision.locateDigitalBoard(gray) }
            guard let loc = location,
                  var rectified = BoardVision.warp(gray, corners: BoardVision.corners(x: loc.x, y: loc.y, size: loc.size)) else { continue }
            if flipped == nil {
                let normal = classifier.classify(rectified).confidence.reduce(0, +)
                let rotated = GrayImage(width: rectified.width, height: rectified.height, pixels: rectified.pixels.reversed())
                flipped = classifier.classify(rotated).confidence.reduce(0, +) > normal
            }
            if flipped == true {
                rectified = GrayImage(width: rectified.width, height: rectified.height, pixels: rectified.pixels.reversed())
            }
            let stable = previous.map { BoardVision.meanAbsoluteDifference($0, rectified) < 3 } ?? false
            previous = rectified
            frames += 1
            let result = classifier.classify(rectified)
            if let event = sync.process(FrameObservation(stable: stable, obstructed: false, aligned: true,
                                                         labels: result.labels, confidence: result.confidence)) {
                switch event.type {
                case .moveApplied, .takebackApplied, .promotionAssumed:
                    // The position is confirmed: refine the piece templates from this frame.
                    classifier.learn(rectified, placement: sync.game().placement)
                case .unexplainedChange, .ambiguousMove:
                    warnings.append(String(format: "%.1f s: ", time) + (event.type == .ambiguousMove
                        ? "ambiguous move (\(event.candidates.joined(separator: ", ")))" : "unrecognised change"))
                default:
                    break
                }
            }
            if Task.isCancelled { break }
        }
        if location == nil { warnings.append("No chessboard was found in the video.") }
        return Output(game: sync.game(), framesRead: frames, warnings: warnings)
    }
}

struct VideoImportView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Query(sort: \RecognitionProfile.created, order: .reverse) private var profiles: [RecognitionProfile]
    @State private var item: PhotosPickerItem?
    @State private var selectedProfileID: UUID?
    @State private var startFEN = ""
    @State private var progress = 0.0
    @State private var running = false
    @State private var board = BoardModel()
    @State private var warnings: [String] = []
    @State private var message = ""
    @State private var analysis: AnalysisController?

    var body: some View {
        Form {
            Section("Board style") {
                let digital = profiles.filter { $0.kind == "digital" }
                if digital.isEmpty {
                    Text("Create a board profile first (Analyze › Import screenshot).").font(.footnote)
                } else {
                    Picker("Profile", selection: $selectedProfileID) {
                        ForEach(digital) { Text($0.name).tag(Optional($0.id)) }
                    }
                }
                TextField("Start position FEN (empty = standard)", text: $startFEN)
                    .font(.system(.footnote, design: .monospaced))
                    .autocorrectionDisabled()
                    .textInputAutocapitalization(.never)
            }
            Section("Recording") {
                PhotosPicker("Choose a screen recording", selection: $item, matching: .videos)
                    .disabled(profiles.isEmpty || running)
                if running { ProgressView(value: progress) }
                if !message.isEmpty { Text(message).font(.footnote) }
                ForEach(warnings.prefix(20), id: \.self) { Text($0).font(.caption).foregroundStyle(Theme.warning) }
            }
            if !board.sanHistory.isEmpty {
                Section("Reconstructed game") {
                    BoardView(model: board).frame(maxWidth: 360)
                    GameControlsRow(board: board)
                    Text(board.numberedMoves).font(.system(.footnote, design: .monospaced)).textSelection(.enabled)
                    Button("Save to history") { save() }
                    ShareLink(item: board.pgn, preview: SharePreview("PGN"))
                }
                if let analysis {
                    Section("Analysis") { AnalysisLinesView(analysis: analysis, board: board) }
                }
            }
        }
        .navigationTitle("Import video")
        .onAppear { if analysis == nil { analysis = AnalysisController(services: services) } }
        .onChange(of: item) { _, newValue in Task { await process(newValue) } }
        .onChange(of: board.revision) { _, _ in analysis?.positionChanged(board) }
    }

    private func process(_ item: PhotosPickerItem?) async {
        guard let item else { return }
        guard let profile = profiles.first(where: { $0.id == selectedProfileID }) ?? profiles.first(where: { $0.kind == "digital" }) else { return }
        running = true
        defer { running = false }
        message = "Reading video…"
        do {
            guard let movie = try await item.loadTransferable(type: PickedMovie.self) else {
                message = "Could not load the video."
                return
            }
            defer { try? FileManager.default.removeItem(at: movie.url) }
            let size = BoardVision.rectifiedSize
            let calibration = GrayImage(width: size, height: size, pixels: [UInt8](profile.calibrationImage))
            let fen = startFEN.trimmingCharacters(in: .whitespacesAndNewlines)
            let output = try await Task.detached(priority: .userInitiated) {
                try await VideoGameReader.read(url: movie.url, calibration: calibration, startFEN: fen) { value in
                    Task { @MainActor in progress = value }
                }
            }.value
            board.replace(with: output.game)
            warnings = output.warnings
            message = "Read \(output.framesRead) frames, recognised \(output.game.plyCount) moves."
        } catch {
            message = "\(error)"
        }
    }

    private func save() {
        let opening = services.openings?.classify(board.game)
        let record = GameRecord(white: "White", black: "Black", result: board.result, pgn: board.pgn,
                                sessionTypeRaw: SessionType.importedMediaReview.rawValue, source: "Imported video",
                                eco: opening?.eco ?? "", openingName: opening?.name ?? "", plyCount: board.sanHistory.count,
                                userIsWhite: nil)
        context.insert(record)
        try? context.save()
        message = "Saved."
    }
}
