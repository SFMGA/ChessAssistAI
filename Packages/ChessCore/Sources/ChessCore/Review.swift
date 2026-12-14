import CChessCore
import Foundation

/// Engine analysis of one position, side to move's point of view.
public struct PositionAnalysis: Codable, Sendable {
    public struct Alternative: Codable, Sendable {
        public var move: String
        public var mate: Bool
        public var score: Int
        public init(move: String, score: UCIScore) {
            self.move = move
            mate = score.mate
            self.score = score.score
        }
    }
    public var valid: Bool
    public var mate: Bool = false
    public var score: Int = 0
    public var best: String = ""
    public var pv: [String] = []
    public var depth: Int = 0
    public var alternatives: [Alternative] = []

    public static let missing = PositionAnalysis(valid: false)

    public init(valid: Bool) {
        self.valid = valid
    }

    public init(score: UCIScore, best: String, pv: [String], depth: Int, alternatives: [Alternative] = []) {
        valid = true
        mate = score.mate
        self.score = score.score
        self.best = best
        self.pv = pv
        self.depth = depth
        self.alternatives = alternatives
    }
}

public struct ReviewInput: Codable, Sendable {
    public var pgn: String
    public var analysis: [PositionAnalysis]  // one per position: moves + 1
    public var book: [Bool]?
    public var times: [Int]?

    public init(pgn: String, analysis: [PositionAnalysis], book: [Bool]? = nil, times: [Int]? = nil) {
        self.pgn = pgn
        self.analysis = analysis
        self.book = book
        self.times = times
    }
}

public struct Exercise: Codable, Sendable, Identifiable, Hashable {
    public let fen: String
    public let solution: String
    public let solutionSan: String
    public let line: [String]
    public let acceptable: [String]
    public let theme: String
    public let winLoss: Double
    public let played: String
    public let ply: Int
    public var id: String { fen + solution }

    public func accepts(_ uci: String) -> Bool { acceptable.contains(uci) }

    public func hint(level: Int) -> String {
        takeCString(ca_exercise_hint(encodeJSON(self), Int32(level)))
    }
}

public struct ReviewResult: Codable, Sendable {
    public struct Move: Codable, Sendable, Identifiable {
        public let ply: Int
        public let san: String
        public let uci: String
        public let white: Bool
        public let `class`: String
        public let analysed: Bool
        public let winBefore: Double
        public let winAfter: Double
        public let winLoss: Double
        public let accuracy: Double
        public let cpLoss: Int
        public let best: String
        public let explanation: String
        public var id: Int { ply }
    }
    public struct Phase: Codable, Sendable {
        public let accuracy: Double  // -1 when there were no moves in that phase
        public let moves: Int
    }
    public struct Side: Codable, Sendable {
        public let moves: Int
        public let accuracy: Double
        public let harmonicAccuracy: Double
        public let averageCpLoss: Double
        public let counts: [String: Int]
        public let phases: [Phase]
    }
    public let moves: [Move]
    public let white: Side
    public let black: Side
    public let critical: [Int]
    public let graph: [Double?]  // White's win % after each ply; nil when not analysed
    public let exercisesWhite: [Exercise]
    public let exercisesBlack: [Exercise]
}

public enum GameReviewer {
    public static func review(_ input: ReviewInput) throws -> ReviewResult {
        try decodeResult(ReviewResult.self, from: ca_review_json(encodeJSON(input)))
    }

    /// Adds a reviewed game to an accumulated profile (JSON kept opaque by the app).
    public static func addToProfile(profileJSON: String, input: ReviewInput, playerIsWhite: Bool, opening: String,
                                    result: String) throws -> PlayerProfile {
        let text = takeCString(ca_profile_add_game_json(profileJSON, encodeJSON(input), playerIsWhite ? 0 : 1, opening, result))
        let data = Data(text.utf8)
        var profile = try JSONDecoder().decode(PlayerProfile.self, from: data)
        profile.rawJSON = text
        return profile
    }
}

public struct PlayerProfile: Codable, Sendable {
    public let games: Int
    public let moves: Int
    public let accuracySum: Double
    public let cpLossSum: Double
    public let phaseAccuracySum: [Double]
    public let phaseMoves: [Int]
    public let counts: [String: Int]
    public let missedTactics: Int
    public let insights: [String]
    public var rawJSON: String = "{}"

    enum CodingKeys: String, CodingKey {
        case games, moves, accuracySum, cpLossSum, phaseAccuracySum, phaseMoves, counts, missedTactics, insights
    }

    public var averageAccuracy: Double? { moves > 0 ? accuracySum / Double(moves) : nil }
    public var averageCpLoss: Double? { moves > 0 ? cpLossSum / Double(moves) : nil }
}
