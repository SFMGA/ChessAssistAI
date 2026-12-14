import CChessCore
import Foundation

public struct BookMove: Decodable, Sendable, Identifiable {
    public let uci: String
    public let san: String
    public let weight: Int
    public var id: String { uci }
}

public struct BookChoice: Decodable, Sendable {
    public struct Option: Decodable, Sendable {
        public let uci: String
        public let probability: Double
        public let weight: Int
    }
    public let found: Bool
    public let move: String?
    public let san: String?
    public let distribution: [Option]?
}

public struct BookSelectionOptions: Encodable, Sendable {
    public var maxBookPly = 30
    public var minWeight = 1
    public var excluded: [String] = []
    public var weightExponent = 1.0
    public var human: [String: Double] = [:]
    public var humanBlend = 0.0
    public var repertoire: [String] = []
    public var repertoireBonus = 1.0
    public var recent: [String: Int] = [:]
    public var recentPenalty = 0.0

    public init() {}
}

/// A Polyglot (.bin) opening book.
public final class OpeningBook: @unchecked Sendable {
    let handle: OpaquePointer

    public init(url: URL) throws {
        handle = try withCreateError { buffer, size in ca_book_load(url.path, buffer, size) }
    }

    /// Builds a book from PGN text (one or more games).
    public init(pgn: String, maxPly: Int, minScore: Int) throws {
        handle = try withCreateError { buffer, size in ca_book_build_from_pgn(pgn, Int32(maxPly), Int32(minScore), buffer, size) }
    }

    deinit {
        ca_book_free(handle)
    }

    public var entryCount: Int { Int(ca_book_entry_count(handle)) }

    public func save(to url: URL) -> Bool { ca_book_save(handle, url.path) == 1 }

    public func moves(for game: ChessGame) -> [BookMove] {
        (try? decodeResult([BookMove].self, from: ca_book_moves_json(handle, game.handle))) ?? []
    }

    public func choose(for game: ChessGame, options: BookSelectionOptions, seed: UInt64) -> BookChoice? {
        try? decodeResult(BookChoice.self, from: ca_book_choose_json(handle, game.handle, encodeJSON(options), seed))
    }

    public static func polyglotKey(_ game: ChessGame) -> UInt64 { ca_polyglot_key(game.handle) }
}

public struct OpeningName: Decodable, Sendable, Hashable {
    public let eco: String
    public let name: String
    public let ply: Int?
    public let moves: [String]?
}

/// ECO classification from the bundled lichess-org/chess-openings table (CC0).
public final class OpeningClassifier: @unchecked Sendable {
    let handle: OpaquePointer

    public init(tsv: String) throws {
        handle = try withCreateError { buffer, size in ca_eco_load(tsv, buffer, size) }
    }

    deinit {
        ca_eco_free(handle)
    }

    /// nil when the game never reached a named position (the core returns {}).
    public func classify(_ game: ChessGame) -> OpeningName? {
        try? decodeResult(OpeningName.self, from: ca_eco_classify_json(handle, game.handle))
    }

    /// Name of the game's current position itself (used to mark book moves).
    public func lookup(_ game: ChessGame) -> OpeningName? {
        try? decodeResult(OpeningName.self, from: ca_eco_lookup_json(handle, game.handle))
    }

    /// True when the current position lies on any named opening line, by any move order.
    public func isTheory(_ game: ChessGame) -> Bool {
        ca_eco_is_theory(handle, game.handle) == 1
    }

    public func search(_ text: String, limit: Int = 50) -> [OpeningName] {
        (try? decodeResult([OpeningName].self, from: ca_eco_search_json(handle, text, Int32(limit)))) ?? []
    }
}
