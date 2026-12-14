import ChessCore
import PhotosUI
import SwiftData
import SwiftUI

/// Screenshot -> board recognition -> manual correction -> confirmation of side to move,
/// castling, en passant and counters (a picture does not show them) -> FEN.
struct ImportPositionSheet: View {
    @Environment(\.modelContext) private var context
    @Query(sort: \RecognitionProfile.created, order: .reverse) private var profiles: [RecognitionProfile]
    let onDone: (String) -> Void

    @State private var item: PhotosPickerItem?
    @State private var calibrationItem: PhotosPickerItem?
    @State private var selectedProfileID: UUID?
    @State private var draft = PositionDraft()
    @State private var uncertain: Set<Int> = []
    @State private var status = "Choose a screenshot of a 2D chessboard."
    @State private var paletteChoice: Character = "."
    @State private var recognised = false
    @State private var profileName = ""

    private var digitalProfiles: [RecognitionProfile] { profiles.filter { $0.kind == "digital" } }

    var body: some View {
        NavigationStack {
            Form {
                Section("Board appearance") {
                    if digitalProfiles.isEmpty {
                        Text("To recognise pieces, the app first learns the board and piece style from a screenshot of the starting position taken in the same app.")
                            .font(.footnote)
                    } else {
                        Picker("Profile", selection: $selectedProfileID) {
                            ForEach(digitalProfiles) { Text($0.name).tag(Optional($0.id)) }
                        }
                    }
                    TextField("New profile name", text: $profileName)
                    PhotosPicker("Learn from a start-position screenshot", selection: $calibrationItem, matching: .images)
                }
                Section("Screenshot") {
                    PhotosPicker("Choose screenshot", selection: $item, matching: .images)
                        .disabled(digitalProfiles.isEmpty)
                    Text(status).font(.footnote).foregroundStyle(.secondary)
                }
                if recognised {
                    Section("Correct the pieces (tap a piece, then squares)") {
                        PiecePalette(selection: $paletteChoice)
                        EditableBoard(draft: $draft, uncertain: uncertain, brush: paletteChoice)
                            .frame(maxWidth: 360)
                    }
                    Section("Information a picture cannot show") {
                        Picker("Side to move", selection: $draft.whiteToMove) {
                            Text("White").tag(true)
                            Text("Black").tag(false)
                        }
                        .pickerStyle(.segmented)
                        let possible = draft.castlingPossible
                        Toggle("White O-O", isOn: $draft.whiteKingside).disabled(!possible.wk)
                        Toggle("White O-O-O", isOn: $draft.whiteQueenside).disabled(!possible.wq)
                        Toggle("Black O-O", isOn: $draft.blackKingside).disabled(!possible.bk)
                        Toggle("Black O-O-O", isOn: $draft.blackQueenside).disabled(!possible.bq)
                        Picker("En passant square", selection: $draft.enPassant) {
                            Text("None").tag("-")
                            ForEach(draft.enPassantCandidates, id: \.self) { Text($0).tag($0) }
                        }
                        Stepper("Half-move clock: \(draft.halfmoveClock)", value: $draft.halfmoveClock, in: 0...150)
                        Stepper("Move number: \(draft.fullmoveNumber)", value: $draft.fullmoveNumber, in: 1...500)
                    }
                    Section {
                        Text(draft.fen).font(.system(.caption, design: .monospaced)).textSelection(.enabled)
                        if let error = draft.validationError { Text(error).foregroundStyle(Theme.error).font(.footnote) }
                        Button("Use this position") { onDone(draft.fen) }
                            .disabled(draft.validationError != nil)
                    }
                }
            }
            .navigationTitle("Import position")
            .onChange(of: item) { _, newValue in Task { await recognise(newValue) } }
            .onChange(of: calibrationItem) { _, newValue in Task { await calibrate(newValue) } }
            .onChange(of: draft.whiteToMove) { _, _ in
                if !draft.enPassantCandidates.contains(draft.enPassant) { draft.enPassant = "-" }
            }
            .onAppear { selectedProfileID = selectedProfileID ?? digitalProfiles.first?.id }
        }
    }

    private func loadGray(_ item: PhotosPickerItem?) async -> GrayImage? {
        guard let item, let data = try? await item.loadTransferable(type: Data.self), let image = UIImage(data: data) else { return nil }
        return ImageTools.grayscale(image)
    }

    private func calibrate(_ item: PhotosPickerItem?) async {
        guard let gray = await loadGray(item) else {
            status = "Could not read that image."
            return
        }
        guard let found = BoardVision.locateDigitalBoard(gray),
              let rectified = BoardVision.warp(gray, corners: BoardVision.corners(x: found.x, y: found.y, size: found.size)) else {
            status = "No chessboard found in the calibration image. Crop it so the board is clearly visible."
            return
        }
        let whiteAtBottom = BoardVision.whiteAtBottom(rectified)
        let oriented = whiteAtBottom ? rectified : rotate180(rectified)
        do {
            _ = try DigitalPieceClassifier(calibration: oriented)
        } catch {
            status = "Calibration failed: \(error)"
            return
        }
        let profile = RecognitionProfile(name: profileName.isEmpty ? "Board \(digitalProfiles.count + 1)" : profileName,
                                         kind: "digital", calibrationImage: Data(oriented.pixels), whiteAtBottom: whiteAtBottom)
        context.insert(profile)
        try? context.save()
        selectedProfileID = profile.id
        status = "Learned board style “\(profile.name)”. Now choose a screenshot."
    }

    private func recognise(_ item: PhotosPickerItem?) async {
        guard let profile = digitalProfiles.first(where: { $0.id == selectedProfileID }) ?? digitalProfiles.first else { return }
        guard let gray = await loadGray(item) else {
            status = "Could not read that image."
            return
        }
        guard let found = BoardVision.locateDigitalBoard(gray),
              let rectified = BoardVision.warp(gray, corners: BoardVision.corners(x: found.x, y: found.y, size: found.size)) else {
            status = "No chessboard found. Try a screenshot where the whole board is visible."
            return
        }
        let size = BoardVision.rectifiedSize
        guard profile.calibrationImage.count == size * size,
              let classifier = try? DigitalPieceClassifier(calibration: GrayImage(width: size, height: size, pixels: [UInt8](profile.calibrationImage)))
        else {
            status = "The saved profile is damaged; create it again."
            return
        }
        // Try both orientations and keep the one the classifier is more confident about.
        let normal = classifier.classify(rectified)
        let flippedImage = rotate180(rectified)
        let flipped = classifier.classify(flippedImage)
        let useFlipped = flipped.confidence.reduce(0, +) > normal.confidence.reduce(0, +)
        let result = useFlipped ? flipped : normal
        draft = PositionDraft()
        draft.placement = result.labels.map { Character(UnicodeScalar(UInt8(bitPattern: $0))) }.map { $0 == "?" ? "." : $0 }
        uncertain = Set((0..<64).filter { result.confidence[$0] < 0.15 })
        let possible = draft.castlingPossible
        // Castling rights default to what the placement allows; the user confirms them.
        draft.whiteKingside = possible.wk
        draft.whiteQueenside = possible.wq
        draft.blackKingside = possible.bk
        draft.blackQueenside = possible.bq
        recognised = true
        status = "Recognised \(64 - uncertain.count) of 64 squares with confidence" + (useFlipped ? " (board shown from Black's side)." : ".")
            + (uncertain.isEmpty ? "" : " Check the squares outlined in orange.")
    }

    private func rotate180(_ image: GrayImage) -> GrayImage {
        GrayImage(width: image.width, height: image.height, pixels: image.pixels.reversed())
    }
}

struct PiecePalette: View {
    @Binding var selection: Character
    private let options: [Character] = Array(".PNBRQKpnbrqk")

    var body: some View {
        ScrollView(.horizontal) {
            HStack {
                ForEach(options, id: \.self) { c in
                    Button {
                        selection = c
                    } label: {
                        Group {
                            if c == "." {
                                Image(systemName: "eraser")
                            } else if let p = pieceFor(c) {
                                PieceGlyph(piece: p, style: .solid, size: 30)
                            }
                        }
                        .frame(width: 36, height: 36)
                        .background(selection == c ? Theme.primary.opacity(0.3) : Theme.elevated, in: RoundedRectangle(cornerRadius: 6))
                    }
                    .buttonStyle(.plain)
                }
            }
        }
    }
}

func pieceFor(_ c: Character) -> Piece? {
    guard c != ".", let kind = PieceKind(rawValue: Character(c.lowercased())) else { return nil }
    return Piece(color: c.isUppercase ? .white : .black, kind: kind)
}

struct EditableBoard: View {
    @Binding var draft: PositionDraft
    let uncertain: Set<Int>
    let brush: Character

    var body: some View {
        GeometryReader { geo in
            let cell = min(geo.size.width, geo.size.height) / 8
            VStack(spacing: 0) {
                ForEach(0..<8, id: \.self) { row in
                    HStack(spacing: 0) {
                        ForEach(0..<8, id: \.self) { col in
                            let sq = (7 - row) * 8 + col
                            ZStack {
                                Rectangle().fill((sq % 8 + sq / 8) % 2 == 1 ? BoardTheme.green.light : BoardTheme.green.dark)
                                if let p = pieceFor(draft.placement[sq]) { PieceGlyph(piece: p, style: .solid, size: cell) }
                                if uncertain.contains(sq) { Rectangle().stroke(Theme.warning, lineWidth: 3) }
                            }
                            .frame(width: cell, height: cell)
                            .onTapGesture { draft.placement[sq] = brush }
                        }
                    }
                }
            }
        }
        .aspectRatio(1, contentMode: .fit)
    }
}
