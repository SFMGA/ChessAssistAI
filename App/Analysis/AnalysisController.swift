import ChessCore
import EngineKit
import Foundation
import Observation

/// Keeps engine analysis and Maia probabilities in step with one board. Every result is
/// stored with the FEN it was computed for; the views only show results whose FEN equals
/// the board's current FEN, so stale evaluations never appear.
@MainActor
@Observable
final class AnalysisController {
    var engine: EngineID
    var multiPV = 3
    var depthLimit = 22
    var humanRating = 1500
    var enabled = true

    private(set) var snapshot: AnalysisSnapshot?
    private(set) var humanPolicy: (fen: String, policy: MaiaPolicy)?
    private(set) var error: String?
    private(set) var evaluationHistory: [Int: Double] = [:]  // ply -> White's expected score 0...1
    private var task: Task<Void, Never>?
    private var humanTask: Task<Void, Never>?
    private let services: AppServices

    init(services: AppServices) {
        self.services = services
        engine = services.settings.defaultEngine
        humanRating = HumanEngine.validatedRating(for: services.settings.trainingRating) ?? 1500
    }

    /// Lines for the given position, or nil when the latest result belongs to another position.
    func current(for fen: String) -> AnalysisSnapshot? {
        guard let s = snapshot, s.fen == fen else { return nil }
        return s
    }

    func humanProbabilities(for fen: String) -> MaiaPolicy? {
        guard let h = humanPolicy, h.fen == fen else { return nil }
        return h.policy
    }

    /// Restarts analysis for the board's position.
    func positionChanged(_ board: BoardModel) {
        task?.cancel()
        humanTask?.cancel()
        guard enabled else {
            stop()
            return
        }
        let game = board.game.copy()
        let fen = game.fen
        let ply = board.uciHistory.count
        let whiteToMove = game.sideToMove == .white
        error = nil
        guard game.status == .ongoing else {
            snapshot = nil
            return
        }
        let engineID = engine, lines = multiPV, depth = depthLimit
        task = Task { [weak self] in
            guard let self else { return }
            do {
                let session = try await self.services.engines.session(engineID)
                for await update in await session.analyze(game: game, limit: .depth(depth), multiPV: lines) {
                    if Task.isCancelled { break }
                    guard update.fen == fen else { continue }
                    self.snapshot = update
                    if let top = update.lines.first {
                        let stm = expectedScore(top.score)
                        self.evaluationHistory[ply] = whiteToMove ? stm : 1 - stm
                    }
                }
            } catch {
                if !Task.isCancelled { self.error = "\(error)" }
            }
        }
        let rating = humanRating
        humanTask = Task { [weak self] in
            guard let self, let net = self.services.maia(rating) else { return }
            let policy = await Task.detached(priority: .userInitiated) { try? net.policy(for: game) }.value
            if Task.isCancelled { return }
            if let policy { self.humanPolicy = (fen, policy) }
        }
    }

    func stop() {
        task?.cancel()
        humanTask?.cancel()
        let engineID = engine
        Task { await services.engines.runningSession(engineID)?.stopSearch() }
    }

    func resetHistory() {
        evaluationHistory = [:]
    }
}

/// Expected score for the side to move (0...1) from a UCI score, using the same
/// logistic curve as the review module.
func expectedScore(_ score: UCIScore) -> Double {
    if score.mate { return score.score > 0 ? 1 : 0 }
    let cp = Double(max(-1000, min(1000, score.score)))
    return 0.5 + 0.5 * (2 / (1 + exp(-0.00368208 * cp)) - 1)
}

/// "+1.23" / "#5" from White's point of view.
func whiteScoreText(_ score: UCIScore, whiteToMove: Bool) -> String {
    (whiteToMove ? score : score.negated).display
}
