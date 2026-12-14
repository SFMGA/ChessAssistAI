import CChessCore
import Foundation

public struct UCIScore: Codable, Equatable, Sendable {
    public var mate: Bool
    public var score: Int

    public init(mate: Bool, score: Int) {
        self.mate = mate
        self.score = score
    }

    /// Text such as "+0.34" or "#3" / "#-2", from the side to move's point of view.
    public var display: String {
        if mate { return score > 0 ? "#\(score)" : "#\(score)" }
        return String(format: "%+.2f", Double(score) / 100)
    }

    /// The same score seen from the other side.
    public var negated: UCIScore { UCIScore(mate: mate, score: -score) }
}

public struct UCIInfo: Decodable, Sendable {
    public let depth: Int?
    public let seldepth: Int?
    public let multipv: Int?
    public let score: UCIScore?
    public let lowerbound: Bool?
    public let upperbound: Bool?
    public let wdl: [Int]?
    public let nodes: Double?
    public let nps: Double?
    public let time: Double?
    public let hashfull: Int?
    public let pv: [String]?
    public let string: String?

    /// nil for lines that are not "info" lines.
    public static func parse(_ line: String) -> UCIInfo? {
        guard line.hasPrefix("info") else { return nil }
        return try? decodeResult(UCIInfo.self, from: ca_uci_parse_info_json(line))
    }
}

public struct UCIOption: Decodable, Sendable, Identifiable {
    public let name: String
    public let type: String
    public let `default`: String
    public let min: Double?
    public let max: Double?
    public let vars: [String]
    public var id: String { name }

    public static func parse(_ line: String) -> UCIOption? {
        guard line.hasPrefix("option") else { return nil }
        return try? decodeResult(UCIOption.self, from: ca_uci_parse_option_json(line))
    }
}

public enum UCIBestMove {
    /// ("e2e4", "e7e5") from "bestmove e2e4 ponder e7e5".
    public static func parse(_ line: String) -> (move: String, ponder: String?)? {
        let parts = line.split(separator: " ")
        guard parts.count >= 2, parts[0] == "bestmove" else { return nil }
        let ponder = parts.count >= 4 && parts[2] == "ponder" ? String(parts[3]) : nil
        return (String(parts[1]), ponder)
    }
}
