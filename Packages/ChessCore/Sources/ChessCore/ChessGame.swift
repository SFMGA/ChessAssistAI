import CChessCore
import Foundation

public enum PieceColor: Sendable, Equatable {
    case white
    case black

    public var opposite: PieceColor { self == .white ? .black : .white }
}

public enum PieceKind: Character, Sendable, CaseIterable {
    case pawn = "p"
    case knight = "n"
    case bishop = "b"
    case rook = "r"
    case queen = "q"
    case king = "k"
}

public struct Piece: Sendable, Equatable {
    public let color: PieceColor
    public let kind: PieceKind

    public init(color: PieceColor, kind: PieceKind) {
        self.color = color
        self.kind = kind
    }

    /// Board character used by the core: upper case white, lower case black.
    init?(boardCharacter: Character) {
        guard let kind = PieceKind(rawValue: Character(boardCharacter.lowercased())) else { return nil }
        self.kind = kind
        self.color = boardCharacter.isUppercase ? .white : .black
    }
}

/// Values match the CA_STATUS_* constants in chess_core.h.
public enum GameStatus: Int32, Sendable {
    case ongoing = 0
    case checkmate = 1
    case stalemate = 2
    case insufficientMaterial = 3
    case fivefoldRepetition = 4
    case seventyFiveMoveRule = 5
    case resignation = 6
    case timeout = 7
    case drawClaimed = 8
    case drawAgreed = 9
    case resultFromRecord = 10
}

public struct ChessError: Error, Equatable, Sendable, CustomStringConvertible, LocalizedError {
    public let message: String
    public var description: String { message }
    public var errorDescription: String? { message }

    public init(message: String) {
        self.message = message
    }
}

/// Square indices: 0 = a1, 7 = h1, 56 = a8, 63 = h8.
public enum Square {
    public static func name(_ index: Int) -> String {
        let files = Array("abcdefgh")
        return "\(files[index % 8])\(index / 8 + 1)"
    }

    public static func index(_ name: Substring) -> Int? {
        let chars = Array(name)
        guard chars.count == 2,
              let fileAscii = chars[0].asciiValue, let rankAscii = chars[1].asciiValue,
              fileAscii >= 97, fileAscii <= 104, rankAscii >= 49, rankAscii <= 56 else { return nil }
        return Int(rankAscii - 49) * 8 + Int(fileAscii - 97)
    }
}

/// One game wrapped around the C++ core. Not thread-safe: use it from one actor.
public final class ChessGame {
    let handle: OpaquePointer

    /// Takes ownership of a handle created by the C API.
    init(takingOwnershipOf handle: OpaquePointer) {
        self.handle = handle
    }

    /// Independent copy (same start position and moves).
    public func copy() -> ChessGame {
        // Rebuilding from PGN keeps the start position and history; the PGN comes from this
        // game, so parsing cannot fail.
        if let copy = try? ChessGame(pgn: pgn) { return copy }
        return try! ChessGame(fen: fen)
    }

    public init(fen: String? = nil) throws {
        var created: OpaquePointer?
        let error = ChessGame.withErrorBuffer { buffer, size in
            created = ca_game_create(fen ?? "", buffer, size)
            return created != nil
        }
        guard let created else { throw error ?? ChessError(message: "Could not create game") }
        handle = created
    }

    public init(pgn: String) throws {
        var created: OpaquePointer?
        let error = ChessGame.withErrorBuffer { buffer, size in
            created = ca_game_create_from_pgn(pgn, buffer, size)
            return created != nil
        }
        guard let created else { throw error ?? ChessError(message: "Could not read PGN") }
        handle = created
    }

    deinit {
        ca_game_destroy(handle)
    }

    // MARK: Position

    public var fen: String { readString { ca_game_fen(handle, $0, $1) } }
    public var startFen: String { readString { ca_game_start_fen(handle, $0, $1) } }
    public var sideToMove: PieceColor { ca_game_side_to_move(handle) == 1 ? .black : .white }
    public var isInCheck: Bool { ca_game_in_check(handle) == 1 }
    public var status: GameStatus { GameStatus(rawValue: ca_game_status(handle)) ?? .ongoing }
    public var result: String { readString { ca_game_result(handle, $0, $1) } }

    public func piece(at square: Int) -> Piece? {
        let raw = ca_game_piece_at(handle, Int32(square))
        let character = Character(UnicodeScalar(UInt8(bitPattern: raw)))
        return Piece(boardCharacter: character)
    }

    /// 64 characters, index = square (a1 = 0): '.' empty, PNBRQK white, pnbrqk black.
    public var placement: String {
        String((0..<64).map { Character(UnicodeScalar(UInt8(bitPattern: ca_game_piece_at(handle, Int32($0))))) })
    }

    public var legalMovesUCI: [String] {
        let count = Int(ca_game_legal_move_count(handle))
        return (0..<count).map { index in readString { ca_game_legal_move_uci(handle, Int32(index), $0, $1) } }
    }

    // MARK: Moves

    public func play(uci: String) throws {
        let error = ChessGame.withErrorBuffer { buffer, size in ca_game_play_uci(handle, uci, buffer, size) == 1 }
        if let error { throw error }
    }

    public func play(san: String) throws {
        let error = ChessGame.withErrorBuffer { buffer, size in ca_game_play_san(handle, san, buffer, size) == 1 }
        if let error { throw error }
    }

    @discardableResult public func undo() -> Bool { ca_game_undo(handle) == 1 }
    @discardableResult public func redo() -> Bool { ca_game_redo(handle) == 1 }

    public var plyCount: Int { Int(ca_game_ply_count(handle)) }

    public var sanHistory: [String] {
        (0..<plyCount).map { index in readString { ca_game_san_at(handle, Int32(index), $0, $1) } }
    }

    public var uciHistory: [String] {
        (0..<plyCount).map { index in readString { ca_game_uci_at(handle, Int32(index), $0, $1) } }
    }

    // MARK: Results

    public var canClaimDraw: Bool { ca_game_can_claim_draw(handle) == 1 }
    @discardableResult public func claimDraw() -> Bool { ca_game_claim_draw(handle) == 1 }
    @discardableResult public func agreeDraw() -> Bool { ca_game_agree_draw(handle) == 1 }
    @discardableResult public func resign(_ color: PieceColor) -> Bool { ca_game_resign(handle, color == .white ? 0 : 1) == 1 }
    @discardableResult public func timeout(_ color: PieceColor) -> Bool { ca_game_timeout(handle, color == .white ? 0 : 1) == 1 }

    // MARK: PGN

    public func setTag(_ name: String, _ value: String) { ca_game_set_tag(handle, name, value) }
    public var pgn: String { readString { ca_game_pgn(handle, $0, $1) } }

    // MARK: Perft

    public static func perft(fen: String? = nil, depth: Int) throws -> UInt64 {
        var nodes: UInt64 = 0
        let error = withErrorBuffer { buffer, size in ca_perft(fen ?? "", Int32(depth), &nodes, buffer, size) == 1 }
        if let error { throw error }
        return nodes
    }

    // MARK: Helpers

    func readString(_ body: (UnsafeMutablePointer<CChar>?, Int32) -> Int32) -> String {
        let length = Int(body(nil, 0))
        var buffer = [CChar](repeating: 0, count: length + 1)
        return buffer.withUnsafeMutableBufferPointer { pointer -> String in
            _ = body(pointer.baseAddress, Int32(pointer.count))
            return String(cString: pointer.baseAddress!)
        }
    }

    /// Runs a C call that reports errors into a buffer. Returns nil on success.
    static func withErrorBuffer(_ call: (UnsafeMutablePointer<CChar>, Int32) -> Bool) -> ChessError? {
        var buffer = [CChar](repeating: 0, count: 512)
        let succeeded = buffer.withUnsafeMutableBufferPointer { pointer in
            call(pointer.baseAddress!, Int32(pointer.count))
        }
        if succeeded { return nil }
        let message = buffer.withUnsafeBufferPointer { String(cString: $0.baseAddress!) }
        return ChessError(message: message.isEmpty ? "Unknown error" : message)
    }
}
