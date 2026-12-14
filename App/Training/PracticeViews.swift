import ChessCore
import SwiftData
import SwiftUI

/// Positions from reviewed games: guess the engine's move, or judge who is better.
struct GuessTheMoveView: View {
    enum Mode { case predict, evaluate }
    let mode: Mode
    @Query(sort: \GameRecord.date, order: .reverse) private var games: [GameRecord]
    @State private var board = BoardModel()
    @State private var current: (input: ReviewInput, ply: Int)?
    @State private var feedback = ""
    @State private var score = (right: 0, total: 0)

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                Text(mode == .predict ? "Play the move the engine liked best." : "Who is better in this position?").font(.headline)
                BoardView(model: board)
                if mode == .evaluate {
                    HStack {
                        Button("White") { judge(1) }.buttonStyle(PillButtonStyle())
                        Button("Equal") { judge(0) }.buttonStyle(PillButtonStyle())
                        Button("Black") { judge(-1) }.buttonStyle(PillButtonStyle())
                    }
                }
                if !feedback.isEmpty { Text(feedback).font(.subheadline) }
                Text("Score \(score.right)/\(score.total)").font(.caption).foregroundStyle(.secondary)
                Button("Next position") { next() }.buttonStyle(.borderedProminent)
            }
            .padding()
        }
        .navigationTitle(mode == .predict ? "Guess the move" : "Who is better?")
        .onAppear { next() }
    }

    private var pool: [ReviewInput] {
        games.compactMap { $0.reviewInputJSON?.data(using: .utf8) }.compactMap { try? JSONDecoder().decode(ReviewInput.self, from: $0) }
    }

    private func next() {
        feedback = ""
        let inputs = pool
        guard let input = inputs.randomElement(), let game = try? ChessGame(pgn: input.pgn) else {
            feedback = "Review some games first; their analysed positions are used here."
            return
        }
        let candidates = input.analysis.indices.filter { input.analysis[$0].valid && $0 < game.plyCount && $0 >= 8 }
        guard let ply = candidates.randomElement() else {
            feedback = "Not enough analysed positions yet."
            return
        }
        while game.plyCount > ply { game.undo() }
        board.replace(with: game)
        board.interactive = mode == .predict
        board.flipped = game.sideToMove == .black
        current = (input, ply)
        board.onUserMove = { uci in
            guard let current else { return }
            let a = current.input.analysis[current.ply]
            let ok = uci == a.best || a.alternatives.contains { $0.move == uci && abs($0.score - a.score) <= 30 && $0.mate == a.mate }
            score.total += 1
            if ok { score.right += 1 }
            feedback = ok ? "Yes — the engine agrees." : "The engine preferred \(a.best) (\(UCIScore(mate: a.mate, score: a.score).display))."
            board.undo()
            board.interactive = false
        }
    }

    private func judge(_ answer: Int) {
        guard let current else { return }
        let a = current.input.analysis[current.ply]
        let whiteToMove = board.sideToMove == .white
        let forWhite = whiteToMove ? a.score : -a.score
        let truth: Int = a.mate ? (forWhite > 0 ? 1 : -1) : (forWhite > 70 ? 1 : (forWhite < -70 ? -1 : 0))
        score.total += 1
        if truth == answer { score.right += 1 }
        let text = whiteScoreText(UCIScore(mate: a.mate, score: a.score), whiteToMove: whiteToMove)
        feedback = (truth == answer ? "Right. " : "Not quite. ") + "Engine evaluation \(text) (equal means within ±0.70)."
    }
}

/// Practise a named opening line from the ECO table against the app.
struct OpeningPracticeView: View {
    @Environment(AppServices.self) private var services
    @State private var query = ""
    @State private var results: [OpeningName] = []
    @State private var line: OpeningName?
    @State private var asWhite = true
    @State private var board = BoardModel()
    @State private var feedback = ""

    var body: some View {
        Form {
            Section("Find an opening") {
                TextField("Name or ECO code (e.g. Najdorf, C42)", text: $query)
                    .onSubmit { results = services.openings?.search(query) ?? [] }
                ForEach(results, id: \.self) { o in
                    Button("\(o.eco) \(o.name)") { start(o) }
                }
            }
            if let line {
                Section("\(line.eco) \(line.name)") {
                    Picker("Play as", selection: $asWhite) {
                        Text("White").tag(true)
                        Text("Black").tag(false)
                    }
                    .pickerStyle(.segmented)
                    .onChange(of: asWhite) { _, _ in start(line) }
                    BoardView(model: board).frame(maxWidth: 360)
                    if !feedback.isEmpty { Text(feedback) }
                }
            }
        }
        .navigationTitle("Opening practice")
    }

    private func start(_ opening: OpeningName) {
        line = opening
        board.newGame()
        board.flipped = !asWhite
        board.userColor = asWhite ? .white : .black
        board.interactive = true
        feedback = "Play the line's moves."
        board.onUserMove = { uci in check(uci) }
        autoPlay()
    }

    private func check(_ uci: String) {
        guard let moves = line?.moves else { return }
        let index = board.uciHistory.count - 1
        guard index < moves.count else { return }
        if moves[index] == uci {
            feedback = index + 1 >= moves.count ? "Line complete." : "Correct."
            autoPlay()
        } else {
            board.undo()
            feedback = "That leaves the line. Try again."
        }
    }

    /// Plays the opponent's book moves.
    private func autoPlay() {
        guard let moves = line?.moves else { return }
        while board.uciHistory.count < moves.count && (board.sideToMove == .white) != asWhite {
            guard board.play(moves[board.uciHistory.count]) else { break }
        }
        if board.uciHistory.count >= moves.count { board.interactive = false; feedback = "Line complete." }
    }
}
