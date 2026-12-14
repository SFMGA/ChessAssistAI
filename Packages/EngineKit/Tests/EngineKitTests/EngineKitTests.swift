import ChessCore
import XCTest
@testable import EngineKit

/// Runs the real engines. Needs CHESS_NETS_DIR (directory with the .nnue files) and
/// RODENT_HOME (directory with personalities/); tests are skipped when they are not set.
final class EngineKitTests: XCTestCase {
    private func environment(_ key: String) throws -> String {
        guard let value = ProcessInfo.processInfo.environment[key], !value.isEmpty else {
            throw XCTSkip("\(key) not set")
        }
        return value
    }

    func testAllEnginesCompiledIn() {
        for engine in EngineID.allCases { XCTAssertTrue(engine.isCompiledIn, engine.displayName) }
    }

    func testStockfishAnalysisAndStaleResults() async throws {
        let nets = try environment("CHESS_NETS_DIR")
        for engine in [EngineID.stockfish18, .stockfish19] {
            let session = EngineSession(engine: engine)
            try await session.start(dataPath: nets)
            let name = await session.engineName
            XCTAssertTrue(name.contains("Stockfish"), name)

            let game = try ChessGame(fen: "r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4")
            let result = await session.search(game: game, limit: .depth(8), multiPV: 2)
            XCTAssertEqual(result?.bestMove, "h5f7")
            XCTAssertEqual(result?.fen, game.fen)
            XCTAssertEqual(result?.lines.first?.score, UCIScore(mate: true, score: 1))

            // Replacing a search: the first stream ends without a best move; the second completes.
            let start = try ChessGame()
            let first = await session.analyze(game: start, limit: .infinite)
            let second = await session.search(game: game, limit: .depth(6))
            var lastFirst: AnalysisSnapshot?
            for await s in first { lastFirst = s }
            XCTAssertNotEqual(lastFirst?.finished, true)
            XCTAssertEqual(second?.bestMove, "h5f7")
            await session.shutdown()
            let running = await session.isRunning
            XCTAssertFalse(running)
        }
    }

    func testRodentPersonalityOption() async throws {
        let home = try environment("RODENT_HOME")
        let session = EngineSession(engine: .rodent4)
        try await session.start(dataPath: home)
        let personality = await session.option(named: "Personality")
        XCTAssertNotNil(personality)
        XCTAssertFalse(personality?.vars.isEmpty ?? true)
        await session.setOption("UseBook", value: "false")
        let result = await session.search(game: try ChessGame(), limit: .depth(6))
        XCTAssertNotNil(result?.bestMove)
        await session.shutdown()
    }
}
