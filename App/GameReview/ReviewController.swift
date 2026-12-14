import ChessCore
import EngineKit
import Foundation
import Observation
import SwiftData

/// Analyses every position of a stored game with an engine and runs the review module.
@MainActor
@Observable
final class ReviewController {
    private(set) var progress = 0.0
    private(set) var running = false
    private(set) var error: String?
    private(set) var result: ReviewResult?
    var depth = 14
    var engine: EngineID
    private var task: Task<Void, Never>?
    private let services: AppServices

    init(services: AppServices) {
        self.services = services
        engine = services.settings.defaultEngine
    }

    func load(_ record: GameRecord) {
        if let json = record.reviewJSON, let data = json.data(using: .utf8) {
            result = try? JSONDecoder().decode(ReviewResult.self, from: data)
        } else {
            result = nil
        }
    }

    func cancel() {
        task?.cancel()
        running = false
    }

    func review(_ record: GameRecord, context: ModelContext) {
        guard !running else { return }
        guard services.engines.isAvailable(engine) else {
            error = "\(engine.displayName) is not available in this build."
            return
        }
        guard let game = try? ChessGame(pgn: record.pgn) else {
            error = "The stored PGN could not be read."
            return
        }
        running = true
        error = nil
        progress = 0
        let depth = self.depth, engineID = engine
        task = Task { [weak self] in
            guard let self else { return }
            defer { self.running = false }
            do {
                let session = try await self.services.engines.session(engineID)
                try await session.newGame()
                // Rebuild the game position by position from its start.
                let replay = try ChessGame(fen: game.startFen)
                let moves = game.uciHistory
                var analysis: [PositionAnalysis] = []
                var book: [Bool] = []
                var stillBook = true
                for index in 0...moves.count {
                    if Task.isCancelled { return }
                    if replay.status == .ongoing && !replay.legalMovesUCI.isEmpty {
                        let snap = await session.search(game: replay, limit: .depth(depth), multiPV: 3)
                        if let snap, let top = snap.lines.first, let best = snap.bestMove ?? top.pv.first {
                            let alternatives = snap.lines.dropFirst().compactMap { line -> PositionAnalysis.Alternative? in
                                guard let move = line.pv.first else { return nil }
                                return PositionAnalysis.Alternative(move: move, score: line.score)
                            }
                            analysis.append(PositionAnalysis(score: top.score, best: best, pv: top.pv, depth: top.depth,
                                                             alternatives: alternatives))
                        } else {
                            analysis.append(.missing)
                        }
                    } else {
                        analysis.append(.missing)
                    }
                    self.progress = Double(index + 1) / Double(moves.count + 1)
                    if index < moves.count {
                        try replay.play(uci: moves[index])
                        stillBook = stillBook && (self.services.openings?.isTheory(replay) ?? false)
                        book.append(stillBook)
                    }
                }
                let input = ReviewInput(pgn: record.pgn, analysis: analysis, book: book,
                                        times: record.moveTimesMs.count == moves.count ? record.moveTimesMs : nil)
                let result = try GameReviewer.review(input)
                self.result = result
                record.reviewJSON = encodeToString(result)
                record.reviewInputJSON = encodeToString(input)
                record.reviewedAt = .now
                self.storeExercises(result, record: record, context: context)
                self.updateProfile(record: record, input: input, context: context)
                try? context.save()
            } catch {
                if !Task.isCancelled { self.error = "\(error)" }
            }
        }
    }

    /// Mistakes in the user's own moves become exercises (both sides when the user's colour is unknown).
    private func storeExercises(_ result: ReviewResult, record: GameRecord, context: ModelContext) {
        var exercises: [Exercise] = []
        switch record.userIsWhite {
        case .some(true): exercises = result.exercisesWhite
        case .some(false): exercises = result.exercisesBlack
        case .none: exercises = result.exercisesWhite + result.exercisesBlack
        }
        let gameID: UUID? = record.id
        let existing = (try? context.fetch(FetchDescriptor<ExerciseRecord>(predicate: #Predicate<ExerciseRecord> { $0.sourceGameID == gameID }))) ?? []
        for e in existing { context.delete(e) }
        for exercise in exercises {
            context.insert(ExerciseRecord(json: encodeToString(exercise), kind: "tactic", sourceGameID: record.id, difficulty: exercise.winLoss))
        }
    }

    private func updateProfile(record: GameRecord, input: ReviewInput, context: ModelContext) {
        guard let userIsWhite = record.userIsWhite else { return }
        let profile = (try? context.fetch(FetchDescriptor<PlayerProfileRecord>()))?.first ?? {
            let p = PlayerProfileRecord()
            context.insert(p)
            return p
        }()
        guard !profile.gameIDs.contains(record.id) else { return }
        if let updated = try? GameReviewer.addToProfile(profileJSON: profile.json, input: input, playerIsWhite: userIsWhite,
                                                        opening: record.openingName, result: record.result) {
            profile.json = updated.rawJSON
            profile.gameIDs.append(record.id)
            profile.updated = .now
        }
    }
}

func encodeToString<T: Encodable>(_ value: T) -> String {
    guard let data = try? JSONEncoder().encode(value) else { return "{}" }
    return String(data: data, encoding: .utf8) ?? "{}"
}
