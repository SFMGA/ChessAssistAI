import XCTest
@testable import ChessCore

final class ModuleTests: XCTestCase {
    private func fixture(_ name: String) throws -> URL {
        let parts = name.split(separator: ".")
        return try XCTUnwrap(Bundle.module.url(forResource: String(parts[0]), withExtension: parts.dropFirst().joined(separator: "."),
                                               subdirectory: "Fixtures"))
    }

    func testMaiaPolicyAndHumanEngine() throws {
        let net = try MaiaNetwork(url: try fixture("maia-1100.pb.gz"), rating: 1100)
        let game = try ChessGame()
        let policy = try net.policy(for: game)
        XCTAssertEqual(policy.moves.count, 20)
        XCTAssertEqual(policy.moves.first?.uci, "e2e4")
        XCTAssertEqual(policy.moves.reduce(0) { $0 + $1.probability }, 1.0, accuracy: 1e-5)

        let a = try HumanEngine.choose(game: game, target: net, stronger: nil, weaker: nil, style: HumanStyle(), seed: 7,
                                       deterministic: false)
        let b = try HumanEngine.choose(game: game, target: net, stronger: nil, weaker: nil, style: HumanStyle(), seed: 7,
                                       deterministic: false)
        XCTAssertEqual(a.move, b.move)
        XCTAssertTrue(game.legalMovesUCI.contains(a.move))
        XCTAssertEqual(Personality.aggressiveAttacker.style.aggressiveness, 0.85, accuracy: 1e-9)
        XCTAssertNil(HumanEngine.validatedRating(for: 2600))
        XCTAssertEqual(HumanEngine.validatedRating(for: 1440), 1400)
    }

    func testBooksAndECO() throws {
        let pgn = """
        [Result "1-0"]

        1. e4 e5 2. Nf3 1-0

        [Result "1/2-1/2"]

        1. d4 d5 1/2-1/2
        """
        let book = try OpeningBook(pgn: pgn, maxPly: 10, minScore: 1)
        XCTAssertGreaterThan(book.entryCount, 0)
        let game = try ChessGame()
        XCTAssertEqual(book.moves(for: game).map(\.uci), ["e2e4", "d2d4"])
        XCTAssertEqual(OpeningBook.polyglotKey(game), 0x463b96181691fc9c)

        let eco = try OpeningClassifier(tsv: String(contentsOf: try fixture("eco.tsv"), encoding: .utf8))
        for san in ["e4", "c5", "Nf3", "d6", "d4", "cxd4", "Nxd4", "Nf6", "Nc3", "a6"] { try game.play(san: san) }
        XCTAssertEqual(eco.classify(game)?.eco, "B90")
        XCTAssertNil(eco.classify(try ChessGame(fen: "8/8/8/4k3/8/8/8/4K3 w - - 0 1")))
    }

    func testUCIParsing() {
        let info = UCIInfo.parse("info depth 20 seldepth 30 multipv 1 score mate 3 nodes 1000 nps 2000 time 5 pv e2e4 e7e5")
        XCTAssertEqual(info?.depth, 20)
        XCTAssertEqual(info?.score, UCIScore(mate: true, score: 3))
        XCTAssertEqual(info?.pv ?? [], ["e2e4", "e7e5"])
        XCTAssertNil(UCIInfo.parse("bestmove e2e4"))
        XCTAssertEqual(UCIBestMove.parse("bestmove e2e4 ponder e7e5")?.ponder, "e7e5")
        XCTAssertEqual(UCIOption.parse("option name Threads type spin default 1 min 1 max 1024")?.max, 1024)
    }

    func testReview() throws {
        let analysis: [PositionAnalysis] = [
            .init(score: UCIScore(mate: false, score: 30), best: "e2e4", pv: ["e2e4"], depth: 10),
            .init(score: UCIScore(mate: false, score: -30), best: "e7e5", pv: ["e7e5"], depth: 10),
            .init(score: UCIScore(mate: false, score: 30), best: "g1f3", pv: ["g1f3"], depth: 10),
            .init(score: UCIScore(mate: false, score: -20), best: "b8c6", pv: ["b8c6"], depth: 10),
            .init(score: UCIScore(mate: false, score: 10), best: "f1c4", pv: ["f1c4"], depth: 10),
            .init(score: UCIScore(mate: false, score: 0), best: "g7g6", pv: ["g7g6"], depth: 10),
            .init(score: UCIScore(mate: true, score: 1), best: "h5f7", pv: ["h5f7"], depth: 10),
            .missing,
        ]
        let input = ReviewInput(pgn: "1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6 4. Qxf7# 1-0", analysis: analysis)
        let result = try GameReviewer.review(input)
        XCTAssertEqual(result.moves[5].class, "Blunder")
        XCTAssertEqual(result.exercisesBlack.first?.solution, "g7g6")
        XCTAssertFalse(result.exercisesBlack.first?.hint(level: 1).isEmpty ?? true)
        let profile = try GameReviewer.addToProfile(profileJSON: "{}", input: input, playerIsWhite: false, opening: "Test",
                                                    result: "1-0")
        XCTAssertEqual(profile.games, 1)
        XCTAssertThrowsError(try GameReviewer.review(ReviewInput(pgn: "1. e4", analysis: [])))
    }

    func testSessionPolicy() {
        let capture = SessionCapabilities.of(.screenCaptureRecording, source: .screenCapture, gameFinished: false)
        XCTAssertFalse(capture.liveEngineAnalysis)
        XCTAssertTrue(capture.recording)
        XCTAssertTrue(SessionCapabilities.of(.screenCaptureRecording, source: .screenCapture, gameFinished: true).postGameAnalysis)
        XCTAssertTrue(SessionCapabilities.of(.offlineVsAI, source: .appBoard, gameFinished: false).automatedMoves)
        XCTAssertFalse(SessionCapabilities.of(.offlineVsAI, source: .camera, gameFinished: false).sourceAllowed)
    }

    func testVisionAndSync() throws {
        // Identity warp of a synthetic 8x8 board image.
        var pixels = [UInt8](repeating: 0, count: 256 * 256)
        for y in 0..<256 {
            for x in 0..<256 { pixels[y * 256 + x] = ((x / 32 + y / 32) % 2 == 0) ? 220 : 90 }
        }
        let image = GrayImage(width: 256, height: 256, pixels: pixels)
        let corners = BoardVision.corners(x: 0, y: 0, size: 256)
        let warped = try XCTUnwrap(BoardVision.warp(image, corners: corners))
        XCTAssertLessThan(BoardVision.meanAbsoluteDifference(image, warped), 2.0)
        XCTAssertGreaterThan(BoardVision.gridAlignment(warped), 2.0)
        let a = try XCTUnwrap(SquareSnapshot(warped)), b = try XCTUnwrap(SquareSnapshot(warped))
        XCTAssertLessThan(a.changes(to: b).max() ?? 1, 0.05)

        let sync = LiveSynchronizer(start: try ChessGame())
        var change = [Float](repeating: 0, count: 64)
        change[12] = 0.9
        change[28] = 0.9
        var last: SyncEvent?
        for _ in 0..<3 {
            last = sync.process(FrameObservation(stable: true, obstructed: false, aligned: true, change: change))
        }
        XCTAssertEqual(last?.type, .moveApplied)
        XCTAssertEqual(last?.uci, "e2e4")
        XCTAssertEqual(sync.game().sanHistory, ["e4"])
        XCTAssertEqual(sync.process(FrameObservation(stable: true, obstructed: true, aligned: true, change: change))?.type,
                       .obstructed)
    }
}
