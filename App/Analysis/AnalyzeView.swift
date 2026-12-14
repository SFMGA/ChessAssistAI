import Charts
import ChessCore
import EngineKit
import PhotosUI
import SwiftData
import SwiftUI

enum DisplayMode: String, CaseIterable, Identifiable {
    case normal = "Normal", professional = "Professional", boardView = "Board", presentation = "Presentation", training = "Training"
    var id: String { rawValue }
}

struct AnalyzeView: View {
    @Environment(AppServices.self) private var services
    @State private var board = BoardModel()
    @State private var analysis: AnalysisController?
    @State private var mode = DisplayMode.normal
    @State private var input = ""
    @State private var showImport = false
    @State private var revealed = false
    @State private var presentationArrows = true
    @State private var presentationEval = true
    @State private var guessResult: String?
    @State private var keepFeedback = false

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 12) {
                    Picker("Display", selection: $mode) {
                        ForEach(DisplayMode.allCases) { Text($0.rawValue).tag($0) }
                    }
                    .pickerStyle(.segmented)
                    .accessibilityIdentifier("displayModePicker")

                    if mode != .presentation && mode != .boardView { loadCard }
                    boardArea
                    GameControlsRow(board: board)
                    if let analysis { modePanels(analysis) }
                }
                .padding()
            }
            .background(Theme.background)
            .navigationTitle("Analyze")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Menu {
                        ShareLink(item: board.pgn, preview: SharePreview("PGN")) { Label("Export PGN", systemImage: "doc.text") }
                        ShareLink(item: board.fen, preview: SharePreview("FEN")) { Label("Export FEN", systemImage: "number") }
                        Button { showImport = true } label: { Label("Import screenshot", systemImage: "photo") }
                    } label: {
                        Image(systemName: "ellipsis.circle")
                    }
                }
            }
            .sheet(isPresented: $showImport) {
                ImportPositionSheet { fen in
                    board.load(fen)
                    showImport = false
                }
            }
            .onAppear {
                if analysis == nil { analysis = AnalysisController(services: services) }
                refresh()
            }
            .onChange(of: board.revision) { _, _ in
                if keepFeedback {
                    keepFeedback = false
                } else {
                    revealed = false
                    guessResult = nil
                }
                refresh()
            }
            .onChange(of: mode) { _, _ in refresh() }
        }
    }

    private var analysisVisible: Bool { mode != .training || revealed }

    private func refresh() {
        guard let analysis else { return }
        analysis.positionChanged(board)
        updateArrows()
    }

    private func updateArrows() {
        guard let analysis else { return }
        let show = analysisVisible && (mode != .presentation || presentationArrows) && mode != .boardView
        guard show, let snap = analysis.current(for: board.fen) else {
            board.arrows = []
            return
        }
        board.arrows = snap.lines.prefix(services.settings.arrowCount).enumerated().compactMap { index, line in
            guard let uci = line.pv.first, let from = Square.index(uci.prefix(2)), let to = Square.index(uci.dropFirst(2).prefix(2))
            else { return nil }
            return BoardArrow(from: from, to: to, weight: index == 0 ? 1 : 0.5)
        }
    }

    private var loadCard: some View {
        Card {
            Text("Position").font(.headline)
            TextField("Paste FEN or PGN", text: $input, axis: .vertical)
                .font(.system(.footnote, design: .monospaced))
                .lineLimit(1...6)
                .autocorrectionDisabled()
                .textInputAutocapitalization(.never)
                .accessibilityIdentifier("positionInput")
            HStack {
                Button("Load") { board.load(input) }.buttonStyle(.borderedProminent).tint(Theme.primary)
                Button("Paste") { input = UIPasteboard.general.string ?? "" }.buttonStyle(.bordered)
                Button("Start position") { board.newGame() }.buttonStyle(.bordered)
            }
            if let message = board.errorMessage { Text(message).font(.footnote).foregroundStyle(Theme.error) }
            Text(board.fen).font(.system(.caption2, design: .monospaced)).textSelection(.enabled).foregroundStyle(.secondary)
        }
    }

    @ViewBuilder
    private var boardArea: some View {
        let snap = analysis?.current(for: board.fen)
        let whiteToMove = board.sideToMove == .white
        HStack(spacing: 6) {
            let showBar = services.settings.showEvaluationBar && analysisVisible && mode != .boardView
                && (mode != .presentation || presentationEval)
            if showBar {
                EvaluationBar(whiteShare: snap?.lines.first.map { whiteToMove ? expectedScore($0.score) : 1 - expectedScore($0.score) },
                              label: snap?.lines.first.map { whiteScoreText($0.score, whiteToMove: whiteToMove) } ?? "",
                              flipped: board.flipped)
            }
            BoardView(model: board, showCoordinates: mode != .presentation)
        }
        .onChange(of: snap) { _, _ in updateArrows() }
        if mode == .boardView {
            Text(board.statusText).font(.title3.weight(.semibold))
            if let last = board.sanHistory.last { Text("Last move: \(last)").foregroundStyle(.secondary) }
        }
    }

    @ViewBuilder
    private func modePanels(_ analysis: AnalysisController) -> some View {
        switch mode {
        case .normal:
            AnalysisLinesView(analysis: analysis, board: board)
            HumanProbabilitiesView(analysis: analysis, board: board)
        case .professional:
            AnalysisLinesView(analysis: analysis, board: board, professional: true)
            HumanProbabilitiesView(analysis: analysis, board: board)
            EvaluationHistoryView(history: analysis.evaluationHistory)
        case .boardView:
            EmptyView()
        case .presentation:
            Card {
                Toggle("Arrows", isOn: $presentationArrows)
                Toggle("Evaluation bar", isOn: $presentationEval)
            }
            .onChange(of: presentationArrows) { _, _ in updateArrows() }
        case .training:
            trainingPanel(analysis)
        }
    }

    /// Attempt before reveal: the user plays a move first, then sees the engine's view.
    @ViewBuilder
    private func trainingPanel(_ analysis: AnalysisController) -> some View {
        Card {
            Text("Find the best move").font(.headline)
            Text("Make your move on the board, or reveal the analysis.").font(.footnote).foregroundStyle(.secondary)
            if let guessResult { Text(guessResult).font(.subheadline) }
            Button(revealed ? "Hide analysis" : "Reveal analysis") {
                revealed.toggle()
                updateArrows()
            }
            .buttonStyle(.bordered)
        }
        .onAppear {
            board.onUserMove = { [weak analysis] uci in
                guard let analysis else { return }
                // Compare with the analysis of the position before the move.
                let before = board.game.copy()
                before.undo()
                if let snap = analysis.current(for: before.fen), let best = snap.lines.first?.pv.first {
                    guessResult = uci == best ? "Correct: that is the engine's choice." : "The engine preferred \(best)."
                    revealed = true
                    keepFeedback = true
                    board.undo()
                } else {
                    guessResult = "Analysis was not ready for that position."
                }
            }
        }
        .onDisappear { board.onUserMove = nil }
        if revealed {
            AnalysisLinesView(analysis: analysis, board: board)
        }
    }
}

struct GameControlsRow: View {
    let board: BoardModel

    var body: some View {
        HStack(spacing: 8) {
            Button { board.undo() } label: { Label("Back", systemImage: "chevron.left") }.buttonStyle(PillButtonStyle())
            Button { board.redo() } label: { Label("Forward", systemImage: "chevron.right") }.buttonStyle(PillButtonStyle())
            Button { board.flipped.toggle() } label: { Label("Flip", systemImage: "arrow.up.arrow.down") }.buttonStyle(PillButtonStyle())
        }
    }
}

/// Engine lines (engine evaluation, not human likelihood).
struct AnalysisLinesView: View {
    @Environment(AppServices.self) private var services
    @Bindable var analysis: AnalysisController
    let board: BoardModel
    var professional = false

    var body: some View {
        Card {
            HStack {
                Text("Engine").font(.headline)
                Spacer()
                Picker("Engine", selection: $analysis.engine) {
                    ForEach(services.engines.availableEngines) { Text($0.displayName).tag($0) }
                }
                .onChange(of: analysis.engine) { _, _ in analysis.positionChanged(board) }
            }
            Stepper("Lines: \(analysis.multiPV)", value: $analysis.multiPV, in: 1...5)
                .onChange(of: analysis.multiPV) { _, _ in analysis.positionChanged(board) }
            if professional {
                Stepper("Depth limit: \(analysis.depthLimit)", value: $analysis.depthLimit, in: 6...40)
                    .onChange(of: analysis.depthLimit) { _, _ in analysis.positionChanged(board) }
            }
            if services.engines.availableEngines.isEmpty {
                Text("No search engine is available in this build. See More › Engines.").foregroundStyle(Theme.warning)
            }
            if let error = analysis.error { Text(error).font(.footnote).foregroundStyle(Theme.error) }
            if let snap = analysis.current(for: board.fen) {
                ForEach(snap.lines) { line in
                    VStack(alignment: .leading, spacing: 2) {
                        HStack {
                            Text(whiteScoreText(line.score, whiteToMove: board.sideToMove == .white))
                                .font(.system(.body, design: .monospaced).weight(.bold))
                                .frame(width: 70, alignment: .leading)
                            Text(sanLine(line.pv)).font(.system(.footnote, design: .monospaced)).lineLimit(professional ? 4 : 1)
                        }
                        if professional {
                            Text("depth \(line.depth)" + (line.wdl.map { "  W/D/L \($0.map(String.init).joined(separator: "/")) ‰" } ?? ""))
                                .font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
                        }
                    }
                }
                if professional {
                    Text("nodes \(Int(snap.nodes))  nps \(Int(snap.nps))  time \(Int(snap.timeMs)) ms  hash \(snap.hashfull)‰")
                        .font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
                }
                if snap.finished { Text("Search finished").font(.caption2).foregroundStyle(.secondary) }
            } else if board.status == .ongoing && !services.engines.availableEngines.isEmpty {
                ProgressView()
            }
        }
    }

    private func sanLine(_ pv: [String]) -> String {
        guard let game = try? ChessGame(fen: board.fen) else { return pv.joined(separator: " ") }
        var out: [String] = []
        for uci in pv.prefix(12) {
            let before = game.plyCount
            guard (try? game.play(uci: uci)) != nil, game.plyCount > before else { break }
            out.append(game.sanHistory.last ?? uci)
        }
        return out.joined(separator: " ")
    }
}

/// Maia move probabilities: how likely a human of the chosen rating is to play each move.
struct HumanProbabilitiesView: View {
    @Bindable var analysis: AnalysisController
    let board: BoardModel

    var body: some View {
        Card {
            HStack {
                Text("Human move probabilities").font(.headline)
                Spacer()
                Picker("Rating", selection: $analysis.humanRating) {
                    ForEach(HumanEngine.validatedRatings, id: \.self) { Text("\($0)").tag($0) }
                }
                .onChange(of: analysis.humanRating) { _, _ in analysis.positionChanged(board) }
            }
            if let policy = analysis.humanProbabilities(for: board.fen) {
                ForEach(policy.moves.prefix(6)) { m in
                    HStack {
                        Text(m.san).font(.system(.body, design: .monospaced)).frame(width: 64, alignment: .leading)
                        ProgressView(value: m.probability).tint(Theme.secondary)
                        Text(String(format: "%.0f%%", m.probability * 100)).font(.caption.monospacedDigit()).frame(width: 40)
                    }
                }
                Text("Maia \(analysis.humanRating) (Lichess rating band). A popular move is not necessarily a good one.")
                    .font(.caption2).foregroundStyle(.secondary)
            } else if board.status == .ongoing {
                ProgressView()
            }
        }
    }
}

struct EvaluationHistoryView: View {
    let history: [Int: Double]

    var body: some View {
        Card {
            Text("Evaluation history (White's expected score)").font(.headline)
            if history.count < 2 {
                Text("Step through a game to build the history.").font(.footnote).foregroundStyle(.secondary)
            } else {
                Chart(history.sorted(by: { $0.key < $1.key }), id: \.key) { point in
                    LineMark(x: .value("Ply", point.key), y: .value("White", point.value * 100))
                }
                .chartYScale(domain: 0...100)
                .frame(height: 140)
            }
        }
    }
}
