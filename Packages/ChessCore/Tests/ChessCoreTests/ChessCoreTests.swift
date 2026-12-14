import XCTest
@testable import ChessCore

final class ChessCoreTests: XCTestCase {
    func testStartPosition() throws {
        let game = try ChessGame()
        XCTAssertEqual(game.fen, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1")
        XCTAssertEqual(game.legalMovesUCI.count, 20)
        XCTAssertEqual(game.sideToMove, .white)
        XCTAssertEqual(game.piece(at: 4), Piece(color: .white, kind: .king))
        XCTAssertNil(game.piece(at: 27))
    }

    func testPerftStartPosition() throws {
        XCTAssertEqual(try ChessGame.perft(depth: 1), 20)
        XCTAssertEqual(try ChessGame.perft(depth: 3), 8_902)
        XCTAssertEqual(try ChessGame.perft(depth: 4), 197_281)
    }

    func testPerftKiwipete() throws {
        let fen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
        XCTAssertEqual(try ChessGame.perft(fen: fen, depth: 3), 97_862)
    }

    func testFoolsMate() throws {
        let game = try ChessGame()
        for san in ["f3", "e5", "g4", "Qh4#"] { try game.play(san: san) }
        XCTAssertEqual(game.status, .checkmate)
        XCTAssertEqual(game.result, "0-1")
        XCTAssertTrue(game.legalMovesUCI.isEmpty)
        XCTAssertThrowsError(try game.play(san: "e4"))
    }

    func testIllegalMoveThrowsWithMessage() throws {
        let game = try ChessGame()
        XCTAssertThrowsError(try game.play(uci: "e2e5")) { error in
            XCTAssertFalse((error as? ChessError)?.message.isEmpty ?? true)
        }
    }

    func testInvalidFenThrows() {
        XCTAssertThrowsError(try ChessGame(fen: "not a fen"))
    }

    func testUndoRedoAndHistory() throws {
        let game = try ChessGame()
        try game.play(uci: "e2e4")
        try game.play(uci: "e7e5")
        XCTAssertEqual(game.sanHistory, ["e4", "e5"])
        XCTAssertTrue(game.undo())
        XCTAssertTrue(game.redo())
        XCTAssertEqual(game.uciHistory, ["e2e4", "e7e5"])
    }

    func testPgnRoundTrip() throws {
        let game = try ChessGame()
        game.setTag("White", "Alice")
        for san in ["e4", "e5", "Nf3", "Nc6"] { try game.play(san: san) }
        let reloaded = try ChessGame(pgn: game.pgn)
        XCTAssertEqual(reloaded.fen, game.fen)
    }

    func testSquareNames() {
        XCTAssertEqual(Square.name(0), "a1")
        XCTAssertEqual(Square.name(63), "h8")
        XCTAssertEqual(Square.index("e4"), 28)
        XCTAssertNil(Square.index("i9"))
    }
}
