import ChessCore
import Foundation
import Observation

struct PromotionChoice: Identifiable, Equatable {
    let from: Int
    let to: Int
    var id: String { Square.name(from) + Square.name(to) }
}

struct BoardArrow: Identifiable, Equatable {
    let from: Int
    let to: Int
    let weight: Double  // 0...1, used for opacity/thickness scaling
    var id: String { "\(from)-\(to)" }
}

/// One game plus everything a board view shows. The C++ game is not observable, so the
/// model keeps a snapshot that is refreshed after every change.
@MainActor
@Observable
final class BoardModel {
    private(set) var game: ChessGame

    private(set) var pieces: [Piece?] = Array(repeating: nil, count: 64)
    private(set) var legalMoves: [String] = []
    private(set) var sanHistory: [String] = []
    private(set) var uciHistory: [String] = []
    private(set) var lastMove: (from: Int, to: Int)?
    private(set) var sideToMove: PieceColor = .white
    private(set) var isInCheck = false
    private(set) var status: GameStatus = .ongoing
    private(set) var result = "*"
    private(set) var fen = ""
    private(set) var startFen = ""
    private(set) var pgn = ""
    private(set) var canClaimDraw = false
    /// Increments on every change: analysis results carry it to detect staleness.
    private(set) var revision = 0

    var selectedSquare: Int?
    var flipped = false
    var pendingPromotion: PromotionChoice?
    var errorMessage: String?
    var interactive = true
    /// Which colours the user may move (nil = both).
    var userColor: PieceColor?
    var arrows: [BoardArrow] = []
    var markedSquares: Set<Int> = []
    var onUserMove: (@MainActor (String) -> Void)?

    init(game: ChessGame? = nil) {
        self.game = game ?? (try! ChessGame())
        refresh()
    }

    func replace(with game: ChessGame) {
        self.game = game
        selectedSquare = nil
        arrows = []
        markedSquares = []
        refresh()
    }

    func newGame() {
        replace(with: try! ChessGame())
    }

    /// Accepts a FEN or PGN text.
    @discardableResult
    func load(_ text: String) -> Bool {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else {
            errorMessage = "Paste a FEN or PGN first."
            return false
        }
        do {
            let looksLikePgn = trimmed.hasPrefix("[") || trimmed.hasPrefix("1.") || trimmed.hasPrefix("1 .")
            replace(with: looksLikePgn ? try ChessGame(pgn: trimmed) : try ChessGame(fen: trimmed))
            errorMessage = nil
            return true
        } catch {
            errorMessage = "\(error)"
            return false
        }
    }

    // MARK: Interaction

    func targets(from square: Int) -> Set<Int> {
        let prefix = Square.name(square)
        var result = Set<Int>()
        for uci in legalMoves where uci.hasPrefix(prefix) {
            if let index = Square.index(uci.dropFirst(2).prefix(2)) { result.insert(index) }
        }
        return result
    }

    private func mayMove(_ color: PieceColor) -> Bool {
        interactive && status == .ongoing && (userColor == nil || userColor == color)
    }

    func tap(_ square: Int) {
        guard mayMove(sideToMove) else {
            selectedSquare = nil
            return
        }
        if let from = selectedSquare {
            let prefix = Square.name(from) + Square.name(square)
            let candidates = legalMoves.filter { $0.hasPrefix(prefix) }
            if candidates.count == 1 {
                userPlay(candidates[0])
                return
            }
            if candidates.count > 1 {
                pendingPromotion = PromotionChoice(from: from, to: square)
                return
            }
        }
        if let piece = pieces[square], piece.color == sideToMove, !targets(from: square).isEmpty {
            selectedSquare = (selectedSquare == square) ? nil : square
        } else {
            selectedSquare = nil
        }
    }

    func promote(to kind: PieceKind) {
        guard let choice = pendingPromotion else { return }
        pendingPromotion = nil
        userPlay(Square.name(choice.from) + Square.name(choice.to) + String(kind.rawValue))
    }

    private func userPlay(_ uci: String) {
        selectedSquare = nil
        if play(uci) { onUserMove?(uci) }
    }

    /// Plays a move after independent legality validation by the rules engine.
    @discardableResult
    func play(_ uci: String) -> Bool {
        do {
            try game.play(uci: uci)
            errorMessage = nil
            refresh()
            return true
        } catch {
            errorMessage = "\(error)"
            return false
        }
    }

    func undo() {
        game.undo()
        selectedSquare = nil
        refresh()
    }

    func redo() {
        game.redo()
        selectedSquare = nil
        refresh()
    }

    func resign(_ color: PieceColor) { game.resign(color); refresh() }
    func agreeDraw() { game.agreeDraw(); refresh() }
    func claimDraw() { game.claimDraw(); refresh() }
    func timeout(_ color: PieceColor) { game.timeout(color); refresh() }
    func setTag(_ name: String, _ value: String) { game.setTag(name, value); refresh() }

    func refresh() {
        pieces = (0..<64).map { game.piece(at: $0) }
        legalMoves = game.legalMovesUCI
        sanHistory = game.sanHistory
        uciHistory = game.uciHistory
        sideToMove = game.sideToMove
        isInCheck = game.isInCheck
        status = game.status
        result = game.result
        fen = game.fen
        startFen = game.startFen
        pgn = game.pgn
        canClaimDraw = game.canClaimDraw
        if let last = uciHistory.last, let from = Square.index(last.prefix(2)), let to = Square.index(last.dropFirst(2).prefix(2)) {
            lastMove = (from, to)
        } else {
            lastMove = nil
        }
        revision += 1
    }

    var statusText: String {
        let mover = sideToMove == .white ? "White" : "Black"
        switch status {
        case .ongoing: return isInCheck ? "\(mover) to move — check" : "\(mover) to move"
        case .checkmate: return "Checkmate — \(result)"
        case .stalemate: return "Stalemate — draw"
        case .insufficientMaterial: return "Draw — insufficient material"
        case .fivefoldRepetition: return "Draw — fivefold repetition"
        case .seventyFiveMoveRule: return "Draw — 75-move rule"
        case .resignation: return "Resignation — \(result)"
        case .timeout: return "Time out — \(result)"
        case .drawClaimed: return "Draw claimed"
        case .drawAgreed: return "Draw agreed"
        case .resultFromRecord: return "Result from record — \(result)"
        }
    }

    /// Move list with correct numbering, also when the game started with Black to move.
    var numberedMoves: String {
        guard let first = try? ChessGame(fen: startFen) else { return sanHistory.joined(separator: " ") }
        var number = Int(startFen.split(separator: " ").last ?? "1") ?? 1
        var whiteToMove = first.sideToMove == .white
        var parts: [String] = []
        for (index, san) in sanHistory.enumerated() {
            if whiteToMove { parts.append("\(number). \(san)") } else { parts.append(index == 0 ? "\(number)... \(san)" : san) }
            if !whiteToMove { number += 1 }
            whiteToMove.toggle()
        }
        return parts.joined(separator: " ")
    }
}
