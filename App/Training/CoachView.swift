import ChessCore
import SwiftData
import SwiftUI

struct CoachView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Query(sort: \ExerciseRecord.created) private var exercises: [ExerciseRecord]
    @Query private var profiles: [PlayerProfileRecord]
    @Query(sort: \GameRecord.date, order: .reverse) private var games: [GameRecord]
    @State private var estimating = false
    @State private var estimateMessage = ""

    private var decoded: [(ExerciseRecord, Exercise)] {
        exercises.compactMap { record in
            guard let data = record.json.data(using: .utf8), let e = try? JSONDecoder().decode(Exercise.self, from: data) else { return nil }
            return (record, e)
        }
    }

    /// Adaptive daily set: five unsolved exercises; when the user solves most attempts,
    /// smaller mistakes (harder to spot) come first.
    private var daily: [(ExerciseRecord, Exercise)] {
        let attempts = exercises.reduce(0) { $0 + $1.attempts }
        let solved = exercises.filter(\.solved).count
        let rate = attempts > 0 ? Double(solved) / Double(attempts) : 0.5
        let open = decoded.filter { !$0.0.solved }
        let sorted = open.sorted { rate > 0.7 ? $0.0.difficulty < $1.0.difficulty : $0.0.difficulty > $1.0.difficulty }
        return Array(sorted.prefix(5))
    }

    var body: some View {
        List {
            Section("Daily exercises") {
                if daily.isEmpty {
                    Text("Exercises come from mistakes in your reviewed games. Review a game in Game history to create some.")
                        .font(.footnote).foregroundStyle(.secondary)
                }
                ForEach(daily, id: \.0.id) { record, exercise in
                    NavigationLink { ExerciseView(record: record, exercise: exercise) } label: { ExerciseRow(exercise: exercise, record: record) }
                }
            }
            Section("Practice by type") {
                NavigationLink("Tactics (\(decoded.filter { $0.1.theme != "quiet" }.count))") {
                    ExerciseListView(title: "Tactics", items: decoded.filter { $0.1.theme != "quiet" })
                }
                NavigationLink("Endgames (\(decoded.filter { isEndgameFEN($0.1.fen) }.count))") {
                    ExerciseListView(title: "Endgames", items: decoded.filter { isEndgameFEN($0.1.fen) })
                }
                NavigationLink("Quiet moves (\(decoded.filter { $0.1.theme == "quiet" }.count))") {
                    ExerciseListView(title: "Quiet moves", items: decoded.filter { $0.1.theme == "quiet" })
                }
                NavigationLink("Guess the move") { GuessTheMoveView(mode: .predict) }
                NavigationLink("Who is better?") { GuessTheMoveView(mode: .evaluate) }
                NavigationLink("Opening practice") { OpeningPracticeView() }
            }
            Section("Your profile") {
                if let profile = profiles.first, let data = profile.json.data(using: .utf8),
                   let parsed = try? JSONDecoder().decode(PlayerProfileSummary.self, from: data) {
                    ForEach(parsed.insights ?? [], id: \.self) { Text($0).font(.footnote) }
                    if let rating = profile.estimatedMaiaRating, let rate = profile.maiaMatchRate, let n = profile.maiaPositions {
                        Text("Your moves match Maia \(rating) most often (\(Int(rate * 100))% of \(n) positions). This is a style match on Lichess rating bands, not a rating.")
                            .font(.footnote)
                    }
                } else {
                    Text("Set “You played” on reviewed games to build your profile.").font(.footnote).foregroundStyle(.secondary)
                }
                Button(estimating ? "Estimating…" : "Estimate my level from my games") { Task { await estimateLevel() } }
                    .disabled(estimating)
                if !estimateMessage.isEmpty { Text(estimateMessage).font(.caption) }
            }
            Section("Personalised opponents (Play tab)") {
                let rating = profiles.first?.estimatedMaiaRating ?? services.settings.trainingRating
                Text("Your level: Human AI \(rating)").font(.footnote)
                Text("Stronger version: Human AI \(min(1900, rating + 200))").font(.footnote)
                Text("Contrasting styles: pick a personality opposite to yours, e.g. Positional strategist vs Aggressive attacker.").font(.footnote)
                Button("Use \(rating) as my training rating") { services.settings.trainingRating = rating }
            }
        }
        .navigationTitle("Coach")
    }

    /// For each validated Maia model, how often its top move equals the user's move in the
    /// user's own games. The best-matching band is reported (Maia paper method).
    private func estimateLevel() async {
        estimating = true
        defer { estimating = false }
        let mine = games.filter { $0.userIsWhite != nil }
        guard !mine.isEmpty else {
            estimateMessage = "Mark which side you played in some games first."
            return
        }
        var samples: [(ChessGame, String)] = []
        for record in mine.prefix(30) {
            guard let game = try? ChessGame(pgn: record.pgn), let replay = try? ChessGame(fen: game.startFen) else { continue }
            let userWhite = record.userIsWhite ?? true
            for uci in game.uciHistory {
                if (replay.sideToMove == .white) == userWhite { samples.append((replay.copy(), uci)) }
                guard (try? replay.play(uci: uci)) != nil else { break }
            }
        }
        guard samples.count >= 20 else {
            estimateMessage = "Need at least 20 of your moves; found \(samples.count)."
            return
        }
        var best = (rating: 0, rate: -1.0)
        for rating in HumanEngine.validatedRatings {
            guard let net = services.maia(rating) else { continue }
            let rate = await Task.detached(priority: .utility) { () -> Double in
                var hits = 0
                for (game, played) in samples where (try? net.policy(for: game))?.moves.first?.uci == played { hits += 1 }
                return Double(hits) / Double(samples.count)
            }.value
            if rate > best.rate { best = (rating, rate) }
        }
        let profile = profiles.first ?? {
            let p = PlayerProfileRecord()
            context.insert(p)
            return p
        }()
        profile.estimatedMaiaRating = best.rating
        profile.maiaMatchRate = best.rate
        profile.maiaPositions = samples.count
        try? context.save()
        estimateMessage = "Done."
    }
}

struct PlayerProfileSummary: Decodable {
    let insights: [String]?
}

func isEndgameFEN(_ fen: String) -> Bool {
    let placement = fen.split(separator: " ").first ?? ""
    let queens = placement.filter { $0 == "Q" || $0 == "q" }.count
    let pieces = placement.filter { "RrBbNnQq".contains($0) }.count
    return (queens == 0 && pieces <= 4) || pieces <= 2
}

struct ExerciseRow: View {
    let exercise: Exercise
    let record: ExerciseRecord

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text("Find a better move than \(exercise.played)").font(.subheadline)
            Text("Theme hidden until you ask for a hint · tried \(record.attempts)×" + (record.solved ? " · solved" : ""))
                .font(.caption).foregroundStyle(.secondary)
        }
    }
}

struct ExerciseListView: View {
    let title: String
    let items: [(ExerciseRecord, Exercise)]

    var body: some View {
        List(items, id: \.0.id) { record, exercise in
            NavigationLink { ExerciseView(record: record, exercise: exercise) } label: { ExerciseRow(exercise: exercise, record: record) }
        }
        .navigationTitle(title)
    }
}

struct ExerciseView: View {
    @Environment(\.modelContext) private var context
    let record: ExerciseRecord
    let exercise: Exercise
    @State private var board = BoardModel()
    @State private var hintLevel = 0
    @State private var feedback = ""
    @State private var solved = false

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                Text("You played \(exercise.played) here. Find a stronger move.").font(.headline)
                BoardView(model: board)
                if !feedback.isEmpty { Text(feedback).font(.subheadline) }
                if hintLevel > 0 { Text(exercise.hint(level: hintLevel)).font(.footnote).foregroundStyle(Theme.secondary) }
                HStack {
                    Button("Hint") { hintLevel = min(3, hintLevel + 1) }.buttonStyle(PillButtonStyle()).disabled(solved || hintLevel >= 3)
                    Button("Reset") { setUp() }.buttonStyle(PillButtonStyle())
                }
                if solved {
                    Card {
                        Text("Why it works").font(.headline)
                        Text("Engine line: \(exercise.line.joined(separator: " "))").font(.system(.footnote, design: .monospaced))
                        Text(String(format: "Your game move lost %.0f%% winning chances.", exercise.winLoss)).font(.footnote)
                    }
                }
            }
            .padding()
        }
        .navigationTitle("Exercise")
        .onAppear { setUp() }
    }

    private func setUp() {
        guard let game = try? ChessGame(fen: exercise.fen) else { return }
        board.replace(with: game)
        board.interactive = !solved
        board.userColor = game.sideToMove
        board.flipped = game.sideToMove == .black
        board.onUserMove = { uci in check(uci) }
    }

    private func check(_ uci: String) {
        record.attempts += 1
        record.lastAttempt = .now
        if exercise.accepts(uci) {
            feedback = uci == exercise.solution ? "Correct!" : "Correct — this move is as good as the engine's \(exercise.solutionSan)."
            solved = true
            record.solved = true
            board.interactive = false
        } else {
            feedback = "Not this one. Try again or take a hint."
            board.undo()
        }
        try? context.save()
    }
}
