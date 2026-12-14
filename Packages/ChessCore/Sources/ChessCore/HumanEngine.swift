import CChessCore
import Foundation

/// A loaded Maia network (lc0 format). Thread-safe for concurrent reads.
public final class MaiaNetwork: @unchecked Sendable {
    let handle: OpaquePointer
    public let rating: Int
    public let url: URL

    public init(url: URL, rating: Int) throws {
        self.url = url
        self.rating = rating
        handle = try withCreateError { buffer, size in ca_maia_load(url.path, buffer, size) }
    }

    deinit {
        ca_maia_free(handle)
    }

    public func policy(for game: ChessGame) throws -> MaiaPolicy {
        try decodeResult(MaiaPolicy.self, from: ca_maia_policy_json(handle, game.handle))
    }
}

public struct MaiaPolicy: Decodable, Sendable {
    public struct Entry: Decodable, Sendable, Identifiable {
        public let uci: String
        public let san: String
        public let probability: Double
        public var id: String { uci }
    }
    public let moves: [Entry]
    public let wdl: [Double]
}

/// Style settings, 0...1 each, 0.5 = unchanged. See human_engine.h for what each one does.
public struct HumanStyle: Codable, Equatable, Sendable {
    public var aggressiveness = 0.5
    public var tacticalAwareness = 0.5
    public var positionalPreference = 0.5
    public var exchangePreference = 0.5
    public var kingSafety = 0.5
    public var pawnStructure = 0.5
    public var openingFamiliarity = 0.5
    public var endgameProficiency = 0.5
    public var riskTolerance = 0.5
    public var moveDiversity = 0.5

    public init() {}
}

public enum Personality: Int, CaseIterable, Codable, Identifiable, Sendable {
    case balanced, aggressiveAttacker, positionalStrategist, defensiveSpecialist, tacticalPlayer, gambitSpecialist,
         endgameSpecialist, creativePlayer, classicalPlayer, riskAverse, counterattacking, custom

    public var id: Int { rawValue }

    public var name: String {
        switch self {
        case .balanced: return "Balanced"
        case .aggressiveAttacker: return "Aggressive attacker"
        case .positionalStrategist: return "Positional strategist"
        case .defensiveSpecialist: return "Defensive specialist"
        case .tacticalPlayer: return "Tactical player"
        case .gambitSpecialist: return "Gambit specialist"
        case .endgameSpecialist: return "Endgame specialist"
        case .creativePlayer: return "Creative player"
        case .classicalPlayer: return "Classical player"
        case .riskAverse: return "Risk-averse player"
        case .counterattacking: return "Counterattacking player"
        case .custom: return "Custom"
        }
    }

    /// The preset values the C++ engine uses for this personality.
    public var style: HumanStyle {
        HumanEngine.presets[self] ?? HumanStyle()
    }
}

public struct HumanDecision: Decodable, Sendable {
    public struct Candidate: Decodable, Sendable, Identifiable {
        public let uci: String
        public let san: String
        public let model: Double
        public let reference: Double?
        public let final: Double
        public let features: [String]
        public var id: String { uci }
    }
    public let move: String
    public let san: String
    public let temperature: Double
    public let referenceWeight: Double
    public let endgame: Bool
    public let wdl: [Double]
    public let candidates: [Candidate]
}

/// Chess Assist Human AI: Maia move distribution plus style. Pure function of its inputs.
public enum HumanEngine {
    /// Validated Maia rating bands (Lichess ratings, the data Maia was trained on).
    public static let validatedRatings = Array(stride(from: 1100, through: 1900, by: 100))

    /// Nearest validated rating, or nil when the request is outside 1100-1900.
    public static func validatedRating(for requested: Int) -> Int? {
        guard requested >= 1050, requested <= 1950 else { return nil }
        return validatedRatings.min(by: { abs($0 - requested) < abs($1 - requested) })
    }

    static let presets: [Personality: HumanStyle] = {
        struct Entry: Decodable {
            let id: Int
            let style: HumanStyle
        }
        let entries = (try? decodeResult([Entry].self, from: ca_personalities_json())) ?? []
        var map: [Personality: HumanStyle] = [:]
        for e in entries {
            if let p = Personality(rawValue: e.id) { map[p] = e.style }
        }
        return map
    }()

    public static func choose(game: ChessGame, target: MaiaNetwork, stronger: MaiaNetwork?, weaker: MaiaNetwork?,
                              style: HumanStyle, seed: UInt64, deterministic: Bool) throws -> HumanDecision {
        let styleJSON = encodeJSON(style)
        return try decodeResult(HumanDecision.self, from: ca_human_choose_json(
            target.handle, stronger?.handle, weaker?.handle, game.handle, styleJSON, seed, deterministic ? 1 : 0))
    }
}
