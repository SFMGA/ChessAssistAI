import ChessCore
import EngineKit
import SwiftData
import SwiftUI

struct PlayView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @State private var controller: GameController?
    @State private var showSetup = true

    var body: some View {
        NavigationStack {
            Group {
                if let controller {
                    if showSetup {
                        NewGameView(controller: controller) {
                            controller.start(context: context)
                            showSetup = false
                        }
                    } else {
                        GameScreen(controller: controller, onNewGame: { showSetup = true })
                    }
                } else {
                    ProgressView()
                }
            }
            .navigationTitle("Play")
            .background(Theme.background)
            .onAppear {
                if controller == nil { controller = GameController(services: services) }
            }
        }
    }
}

/// Game setup: players, strength, personality, time control, start position.
struct NewGameView: View {
    @Environment(AppServices.self) private var services
    @Bindable var controller: GameController
    let onStart: () -> Void
    @State private var whiteChoice = PlayerChoice.human
    @State private var blackChoice = PlayerChoice.humanAI
    @State private var whiteRating = 1500
    @State private var blackRating = 1500
    @State private var whitePersonality = Personality.balanced
    @State private var blackPersonality = Personality.balanced
    @State private var timeIndex = 0
    @State private var useCustomTime = false
    @State private var fen = ""

    enum PlayerChoice: String, CaseIterable, Identifiable {
        case human = "Human", humanAI = "Human AI (Maia)", stockfish18 = "Stockfish 18", stockfish19 = "Stockfish 19", rodent = "Rodent IV"
        var id: String { rawValue }
        var engine: EngineID? {
            switch self {
            case .stockfish18: return .stockfish18
            case .stockfish19: return .stockfish19
            case .rodent: return .rodent4
            default: return nil
            }
        }
    }

    var body: some View {
        Form {
            playerSection("White", choice: $whiteChoice, rating: $whiteRating, personality: $whitePersonality)
            playerSection("Black", choice: $blackChoice, rating: $blackRating, personality: $blackPersonality)
            Section("Time control") {
                Picker("Preset", selection: $timeIndex) {
                    ForEach(TimeControl.presets.indices, id: \.self) { Text(TimeControl.presets[$0].name).tag($0) }
                }
                .disabled(useCustomTime)
                Toggle("Custom", isOn: $useCustomTime)
                if useCustomTime {
                    Stepper("Base: \(controller.customBaseMinutes) min", value: $controller.customBaseMinutes, in: 1...180)
                    Stepper("Increment: \(controller.customIncrementSeconds) s", value: $controller.customIncrementSeconds, in: 0...60)
                }
                if TimeControl.presets[timeIndex].isUntimed && !useCustomTime {
                    Stepper("Engine time per move: \(controller.engineMoveTimeMs) ms", value: $controller.engineMoveTimeMs,
                            in: 100...30000, step: 100)
                }
            }
            Section("Automatic play") {
                Stepper("Delay between computer moves: \(controller.simulationDelayMs) ms", value: $controller.simulationDelayMs,
                        in: 0...5000, step: 100)
                Toggle("Use opening books for Human AI", isOn: $controller.useBook)
            }
            Section("Start position (optional FEN)") {
                TextField("Standard start position", text: $fen, axis: .vertical)
                    .font(.system(.footnote, design: .monospaced))
                    .autocorrectionDisabled()
                    .textInputAutocapitalization(.never)
            }
            Section {
                Button {
                    controller.white = player(whiteChoice, rating: whiteRating, personality: whitePersonality)
                    controller.black = player(blackChoice, rating: blackRating, personality: blackPersonality)
                    if useCustomTime { controller.setCustomTimeControl() } else { controller.timeControl = TimeControl.presets[timeIndex] }
                    controller.startFEN = fen.trimmingCharacters(in: .whitespacesAndNewlines)
                    onStart()
                } label: {
                    Label("Start game", systemImage: "play.fill").frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .tint(Theme.primary)
                .disabled(!choiceAvailable(whiteChoice) || !choiceAvailable(blackChoice))
                .accessibilityIdentifier("startGameButton")
                if let error = controller.errorText { Text(error).foregroundStyle(Theme.error).font(.footnote) }
            }
        }
    }

    @ViewBuilder
    private func playerSection(_ title: String, choice: Binding<PlayerChoice>, rating: Binding<Int>,
                               personality: Binding<Personality>) -> some View {
        Section(title) {
            Picker("Player", selection: choice) {
                ForEach(PlayerChoice.allCases) { option in
                    Text(option.rawValue + (choiceAvailable(option) ? "" : " (unavailable)")).tag(option)
                }
            }
            if choice.wrappedValue == .humanAI {
                Picker("Rating (Lichess)", selection: rating) {
                    ForEach(HumanEngine.validatedRatings, id: \.self) { Text("\($0)").tag($0) }
                }
                Picker("Personality", selection: personality) {
                    ForEach(Personality.allCases.filter { $0 != .custom }) { Text($0.name).tag($0) }
                }
                Text("Maia models cover Lichess ratings 1100–1900. Their argmax play is stronger than the rating; sampling (used here) follows the human move distribution.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            if let engine = choice.wrappedValue.engine {
                EngineStrengthSummary(engine: engine)
            }
        }
    }

    private func choiceAvailable(_ c: PlayerChoice) -> Bool {
        switch c {
        case .human: return true
        case .humanAI: return services.resources.maiaDirectory != nil
        default: return c.engine.map(services.engines.isAvailable) ?? false
        }
    }

    private func player(_ c: PlayerChoice, rating: Int, personality: Personality) -> PlayerKind {
        switch c {
        case .human: return .human
        case .humanAI: return .humanAI(rating: rating, personality: personality)
        default: return .engine(c.engine ?? .stockfish19)
        }
    }
}

struct EngineStrengthSummary: View {
    @Environment(AppServices.self) private var services
    let engine: EngineID

    var body: some View {
        let config = services.engines.config(engine)
        VStack(alignment: .leading, spacing: 4) {
            if engine == .rodent4 {
                Text("Personality: \(config.rodentPersonality == "---" ? "default" : config.rodentPersonality)")
            } else {
                Text("Skill level \(config.skillLevel)" + (config.limitStrength ? ", UCI_Elo \(config.elo)" : ""))
            }
            Text("Change strength in More › Engines. Engine Elo values are the engine's own scale, not Chess.com, Lichess or FIDE ratings.")
                .font(.caption).foregroundStyle(.secondary)
        }
    }
}

/// The running game.
struct GameScreen: View {
    @Environment(AppServices.self) private var services
    @Bindable var controller: GameController
    let onNewGame: () -> Void
    @State private var analysis: AnalysisController?
    @State private var showEngine = true

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                assistanceBanner
                if controller.capabilities.liveEngineAnalysis || controller.state == .finished {
                    Toggle("Analysis overlay (arrows, eval bar, human move %)", isOn: $showEngine)
                        .font(.footnote)
                        .disabled(analysisEngine == nil)
                        .accessibilityIdentifier("overlayToggle")
                }
                clockRow(top: true)
                HStack(spacing: 6) {
                    if showAnalysis, services.settings.showEvaluationBar {
                        let snap = analysis?.current(for: controller.board.fen)
                        let share = snap?.lines.first.map { s -> Double in
                            let v = expectedScore(s.score)
                            return controller.board.sideToMove == .white ? v : 1 - v
                        }
                        EvaluationBar(whiteShare: share,
                                      label: snap?.lines.first.map { whiteScoreText($0.score, whiteToMove: controller.board.sideToMove == .white) } ?? "",
                                      flipped: controller.board.flipped)
                    }
                    BoardView(model: controller.board)
                }
                clockRow(top: false)
                Text(controller.board.statusText)
                    .font(.headline)
                    .foregroundStyle(controller.board.status == .ongoing ? Theme.text : Theme.warning)
                if controller.thinking { ProgressView("Computer is thinking…") }
                if controller.bookUsed { Text("Book move").font(.caption).foregroundStyle(Theme.secondary) }
                if let error = controller.errorText { Text(error).foregroundStyle(Theme.error).font(.footnote) }
                controls
                if showAnalysis, let analysis {
                    HumanProbabilitiesView(analysis: analysis, board: controller.board)
                    AnalysisLinesView(analysis: analysis, board: controller.board)
                }
                Card {
                    Text("Moves").font(.headline)
                    Text(controller.board.sanHistory.isEmpty ? "No moves yet" : controller.board.numberedMoves)
                        .font(.system(.body, design: .monospaced))
                        .textSelection(.enabled)
                }
                if let decision = controller.lastDecision {
                    HumanDecisionCard(decision: decision)
                }
            }
            .padding()
        }
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                ShareLink(item: controller.board.pgn, preview: SharePreview("Game PGN")) {
                    Label("Export PGN", systemImage: "square.and.arrow.up")
                }
                .accessibilityIdentifier("exportPGN")
            }
        }
        .onAppear {
            showEngine = services.settings.playOverlayOn
            if analysis == nil { analysis = AnalysisController(services: services) }
            refreshAnalysis()
        }
        .onChange(of: controller.board.revision) { _, _ in refreshAnalysis() }
        .onChange(of: controller.state) { _, _ in refreshAnalysis() }
        .onChange(of: showEngine) { _, on in
            services.settings.playOverlayOn = on
            refreshAnalysis()
        }
        .onChange(of: analysis?.current(for: controller.board.fen)) { _, _ in updateArrows() }
    }

    private func refreshAnalysis() {
        guard let analysis else { return }
        if showAnalysis, let engine = analysisEngine {
            analysis.engine = engine
            analysis.positionChanged(controller.board)
        } else {
            analysis.stop()
        }
        updateArrows()
    }

    /// Best-move arrows from the analysis engine, drawn on the app's own board only.
    private func updateArrows() {
        guard showAnalysis, let snap = analysis?.current(for: controller.board.fen) else {
            if !controller.board.arrows.isEmpty { controller.board.arrows = [] }
            return
        }
        let arrows: [BoardArrow] = snap.lines.prefix(services.settings.arrowCount).enumerated().compactMap { index, line in
            guard let uci = line.pv.first, let from = Square.index(uci.prefix(2)), let to = Square.index(uci.dropFirst(2).prefix(2))
            else { return nil }
            return BoardArrow(from: from, to: to, weight: index == 0 ? 1 : 0.5)
        }
        if arrows != controller.board.arrows { controller.board.arrows = arrows }
    }

    /// Live analysis only where the session policy allows it, only when the user asked for
    /// it, and only with an engine that is not one of the players (they would share it).
    private var showAnalysis: Bool {
        let caps = controller.capabilities
        let allowed = controller.state == .finished ? caps.postGameAnalysis : caps.liveEngineAnalysis
        return allowed && showEngine && analysisEngine != nil
    }

    private var analysisEngine: EngineID? {
        let playing: Set<EngineID> = Set([controller.white, controller.black].compactMap { (player: PlayerKind) -> EngineID? in
            if case .engine(let id) = player { return id }
            return nil
        })
        return services.engines.availableEngines.first { !playing.contains($0) }
    }

    private var assistanceBanner: some View {
        let caps = controller.capabilities
        return HStack {
            Image(systemName: caps.liveEngineAnalysis ? "cpu" : "lock.shield")
            Text(caps.assistanceLabel).font(.footnote.weight(.semibold))
            Spacer()
        }
        .padding(10)
        .background(Theme.elevated, in: RoundedRectangle(cornerRadius: 10))
    }

    @ViewBuilder
    private func clockRow(top: Bool) -> some View {
        // The top clock belongs to the side at the top of the board.
        let topIsBlack = !controller.board.flipped
        let isBlack = top == topIsBlack
        HStack {
            Text(isBlack ? controller.black.name : controller.white.name).font(.subheadline)
            Spacer()
            if controller.timed {
                Text(formatClock(isBlack ? controller.blackMs : controller.whiteMs))
                    .font(.system(.title3, design: .monospaced).weight(.semibold))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 4)
                    .background((controller.board.sideToMove == (isBlack ? .black : .white) && controller.state == .running
                                 ? Theme.primary : Theme.elevated).opacity(0.8),
                                in: RoundedRectangle(cornerRadius: 8))
            }
        }
    }

    private var controls: some View {
        VStack(spacing: 8) {
            HStack(spacing: 8) {
                switch controller.state {
                case .running:
                    Button { controller.pause() } label: { Label("Pause", systemImage: "pause.fill") }.buttonStyle(PillButtonStyle())
                case .paused:
                    Button { controller.resume() } label: { Label("Resume", systemImage: "play.fill") }.buttonStyle(PillButtonStyle())
                default:
                    EmptyView()
                }
                Button { controller.stop() } label: { Label("Stop", systemImage: "stop.fill") }.buttonStyle(PillButtonStyle())
                    .disabled(controller.state == .finished)
                Button { controller.restart() } label: { Label("Restart", systemImage: "arrow.counterclockwise") }.buttonStyle(PillButtonStyle())
                Button { onNewGame() } label: { Label("New", systemImage: "plus") }.buttonStyle(PillButtonStyle())
            }
            if controller.state == .running {
                HStack(spacing: 8) {
                    Button { controller.undoMove() } label: { Label("Take back", systemImage: "arrow.uturn.backward") }
                        .buttonStyle(PillButtonStyle())
                    Button { controller.resign() } label: { Label("Resign", systemImage: "flag") }.buttonStyle(PillButtonStyle())
                    Button { controller.offerDrawAccepted() } label: { Label("Draw", systemImage: "equal.circle") }
                        .buttonStyle(PillButtonStyle())
                    Button { controller.board.flipped.toggle() } label: { Label("Flip", systemImage: "arrow.up.arrow.down") }
                        .buttonStyle(PillButtonStyle())
                }
            }
            if controller.sessionType == .engineVsEngine {
                Stepper("Speed: \(controller.simulationDelayMs) ms between moves", value: $controller.simulationDelayMs, in: 0...5000, step: 100)
                    .font(.footnote)
            }
        }
    }
}

/// What the Human AI considered for its last move.
struct HumanDecisionCard: View {
    let decision: HumanDecision

    var body: some View {
        Card {
            Text("Human AI: last decision").font(.headline)
            Text("Played \(decision.san). Sampling temperature \(String(format: "%.2f", decision.temperature))"
                 + (decision.referenceWeight > 0 ? ", blended \(Int(decision.referenceWeight * 100))% with another rating band" : ""))
                .font(.caption).foregroundStyle(.secondary)
            ForEach(decision.candidates.prefix(5)) { c in
                HStack {
                    Text(c.san).font(.system(.body, design: .monospaced)).frame(width: 64, alignment: .leading)
                    ProgressView(value: c.final).tint(Theme.secondary)
                    Text("\(Int((c.final * 100).rounded()))%").font(.caption.monospacedDigit()).frame(width: 40)
                }
            }
            Text("Probabilities describe how likely a human at this level is to play a move, not how good it is.")
                .font(.caption2).foregroundStyle(.secondary)
        }
    }
}
