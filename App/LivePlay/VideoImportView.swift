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

    /// calibration: a saved board profile, or nil to calibrate from the video itself (the
    /// first steady frame with a board must then show the start position).
    static func read(url: URL, calibration: GrayImage?, startFEN: String, framesPerSecond: Double = 2,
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
        var classifier: DigitalPieceClassifier?
        if let calibration { classifier = try DigitalPieceClassifier(calibration: calibration) }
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
            guard let classifier else {
                // Self-calibration: wait for two identical frames, then learn the pieces from
                // the start position, turning the board if Black is at the bottom.
                if let last = previous, BoardVision.meanAbsoluteDifference(last, rectified) < 3 {
                    let turn = blackAtBottom(rectified)
                    if turn { rectified = rotated(rectified) }
                    classifier = try DigitalPieceClassifier(calibration: rectified, placement: start.placement)
                    flipped = turn
                    frames += 1
                }
                previous = rectified
                continue
            }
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
        else if classifier == nil { warnings.append("The board never stayed still in the start position, so the pieces could not be learned. Start recording before the first move, or create a board profile.") }
        return Output(game: sync.game(), framesRead: frames, warnings: warnings)
    }

    static func rotated(_ image: GrayImage) -> GrayImage {
        GrayImage(width: image.width, height: image.height, pixels: image.pixels.reversed())
    }

    /// In the start position, the two bottom ranks hold one side's pieces and the two top
    /// ranks the other's, on the same pattern of light and dark squares. White pieces are
    /// drawn lighter than Black ones, so a darker bottom half means Black is at the bottom.
    static func blackAtBottom(_ image: GrayImage) -> Bool {
        let cell = image.width / 8
        func pieceBrightness(rows: [Int]) -> Double {
            var total = 0.0
            var count = 0
            for row in rows {
                for column in 0..<8 {
                    // Centre half of the square, where the piece is drawn.
                    for y in (row * cell + cell / 4)..<(row * cell + 3 * cell / 4) {
                        for x in (column * cell + cell / 4)..<(column * cell + 3 * cell / 4) {
                            total += Double(image.pixels[y * image.width + x])
                            count += 1
                        }
                    }
                }
            }
            return count > 0 ? total / Double(count) : 0
        }
        return pieceBrightness(rows: [6, 7]) < pieceBrightness(rows: [0, 1])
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
                Picker("Profile", selection: $selectedProfileID) {
                    Text("Learn from the video").tag(UUID?.none)
                    ForEach(digital) { Text($0.name).tag(Optional($0.id)) }
                }
                if selectedProfileID == nil {
                    Text("Start the recording before the first move: the pieces are learned from the start position.")
                        .font(.footnote).foregroundStyle(.secondary)
                }
                TextField("Start position FEN (empty = standard)", text: $startFEN)
                    .font(.system(.footnote, design: .monospaced))
                    .autocorrectionDisabled()
                    .textInputAutocapitalization(.never)
            }
            Section("Recording") {
                PhotosPicker("Choose a screen recording", selection: $item, matching: .videos)
                    .disabled(running)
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
        let profile = profiles.first(where: { $0.id == selectedProfileID })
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
            let calibration = profile.map { GrayImage(width: size, height: size, pixels: [UInt8]($0.calibrationImage)) }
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
