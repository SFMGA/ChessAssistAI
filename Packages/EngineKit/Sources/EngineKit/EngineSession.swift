import ChessCore
import ChessEngines
import Foundation

/// Engines compiled into ChessEngines.xcframework. Raw values match chess_engines.h.
public enum EngineID: Int32, CaseIterable, Codable, Sendable, Identifiable {
    case stockfish18 = 0
    case stockfish19 = 1
    case rodent4 = 2

    public var id: Int32 { rawValue }

    public var displayName: String {
        switch self {
        case .stockfish18: return "Stockfish 18"
        case .stockfish19: return "Stockfish 19"
        case .rodent4: return "Rodent IV"
        }
    }

    public var license: String { "GPL-3.0" }

    public var isCompiledIn: Bool { ca_engine_compiled(rawValue) == 1 }
}

public enum SearchLimit: Sendable, Equatable {
    case depth(Int)
    case nodes(Int)
    case moveTime(milliseconds: Int)
    case clock(whiteMs: Int, blackMs: Int, whiteIncrementMs: Int, blackIncrementMs: Int)
    case infinite

    var goCommand: String {
        switch self {
        case .depth(let d): return "go depth \(max(1, d))"
        case .nodes(let n): return "go nodes \(max(1, n))"
        case .moveTime(let ms): return "go movetime \(max(1, ms))"
        case .clock(let w, let b, let wi, let bi): return "go wtime \(max(0, w)) btime \(max(0, b)) winc \(max(0, wi)) binc \(max(0, bi))"
        case .infinite: return "go infinite"
        }
    }
}

public struct PVLine: Sendable, Identifiable, Equatable {
    public let multipv: Int
    public let depth: Int
    public let score: UCIScore      // side to move's point of view
    public let wdl: [Int]?
    public let pv: [String]
    public var id: Int { multipv }
}

/// The state of one search, always tied to the exact position it was started on.
public struct AnalysisSnapshot: Sendable, Equatable {
    public let searchID: Int
    public let fen: String          // position the search runs on
    public var lines: [PVLine] = []
    public var nodes: Double = 0
    public var nps: Double = 0
    public var timeMs: Double = 0
    public var hashfull: Int = 0
    public var bestMove: String?    // set when the search finished
    public var finished = false
}

public enum EngineError: Error, CustomStringConvertible {
    case notCompiled(EngineID)
    case alreadyRunning(EngineID)
    case startFailed(String)
    case handshakeTimeout(String)
    case engineExited(Int32)

    public var description: String {
        switch self {
        case .notCompiled(let e): return "\(e.displayName) is not included in this build."
        case .alreadyRunning(let e): return "\(e.displayName) is already running."
        case .startFailed(let m): return "Engine failed to start: \(m)"
        case .handshakeTimeout(let s): return "Engine did not answer \(s) in time."
        case .engineExited(let code): return "Engine stopped (exit code \(code))."
        }
    }
}

/// A running in-process UCI engine. All UCI traffic goes through this actor.
public actor EngineSession {
    public let engine: EngineID
    public private(set) var options: [UCIOption] = []
    public private(set) var engineName = ""
    public private(set) var infoStrings: [String] = []

    private var lineContinuation: AsyncStream<String>.Continuation?
    private var consumer: Task<Void, Never>?
    private var reader: Thread?
    private var waiters: [(id: Int, prefix: String, continuation: CheckedContinuation<String?, Never>)] = []
    private var nextWaiterID = 0

    private var nextSearchID = 0
    private var current: (id: Int, fen: String, continuation: AsyncStream<AnalysisSnapshot>.Continuation, snapshot: AnalysisSnapshot)?
    private var bestMovesToSkip = 0
    private var running = false

    public init(engine: EngineID) {
        self.engine = engine
    }

    /// Starts the engine. dataPath: Stockfish net directory, or Rodent's data directory.
    public func start(dataPath: String) async throws {
        guard engine.isCompiledIn else { throw EngineError.notCompiled(engine) }
        guard !running else { throw EngineError.alreadyRunning(engine) }
        let argument = engine == .rodent4 ? dataPath : (dataPath as NSString).appendingPathComponent("stockfish")
        guard ca_engine_start(engine.rawValue, argument) == 1 else {
            throw EngineError.startFailed(ca_engine_is_running(engine.rawValue) == 1 ? "already running" : "could not start thread")
        }
        running = true

        let (stream, continuation) = AsyncStream<String>.makeStream(bufferingPolicy: .unbounded)
        lineContinuation = continuation
        let id = engine.rawValue
        // Dedicated thread for the blocking read; AsyncStream keeps the line order.
        let thread = Thread {
            var buffer = [CChar](repeating: 0, count: 16384)
            while true {
                let n = buffer.withUnsafeMutableBufferPointer { ca_engine_read_line(id, $0.baseAddress, Int32($0.count), 200) }
                if n == -1 { continue }
                if n < 0 { break }
                continuation.yield(buffer.withUnsafeBufferPointer { String(cString: $0.baseAddress!) })
            }
            continuation.finish()
        }
        thread.name = "engine-\(engine.displayName)"
        thread.stackSize = 1 << 20
        reader = thread
        thread.start()
        consumer = Task { [weak self] in
            for await line in stream {
                await self?.handle(line)
            }
            await self?.engineFinished()
        }

        send("uci")
        guard await waitFor("uciok", timeout: 10) != nil else { throw EngineError.handshakeTimeout("uci") }
        if engine != .rodent4 { configureNets(directory: dataPath) }
        try await synchronize()
    }

    public var isRunning: Bool { running }

    public func send(_ line: String) {
        ca_engine_send(engine.rawValue, line)
    }

    public func setOption(_ name: String, value: String) {
        guard options.contains(where: { $0.name == name }) else { return }
        send("setoption name \(name) value \(value)")
    }

    public func option(named name: String) -> UCIOption? { options.first { $0.name == name } }

    /// Waits until the engine has processed everything sent so far.
    public func synchronize() async throws {
        send("isready")
        guard await waitFor("readyok", timeout: 60) != nil else { throw EngineError.handshakeTimeout("isready") }
    }

    public func newGame() async throws {
        await stopSearch()
        send("ucinewgame")
        try await synchronize()
    }

    /// Starts a search. A running search is stopped first; its remaining output is dropped.
    /// The stream ends when the engine reports its best move (or the search is replaced).
    public func analyze(game: ChessGame, limit: SearchLimit, multiPV: Int = 1) -> AsyncStream<AnalysisSnapshot> {
        cancelCurrent()
        nextSearchID += 1
        let id = nextSearchID
        let fen = game.fen
        let (stream, continuation) = AsyncStream<AnalysisSnapshot>.makeStream(bufferingPolicy: .bufferingNewest(1))
        current = (id, fen, continuation, AnalysisSnapshot(searchID: id, fen: fen))
        if option(named: "MultiPV") != nil { send("setoption name MultiPV value \(max(1, multiPV))") }
        let moves = game.uciHistory
        let start = game.startFen
        var position = start == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1" ? "position startpos" : "position fen \(start)"
        if !moves.isEmpty { position += " moves " + moves.joined(separator: " ") }
        send(position)
        send(limit.goCommand)
        return stream
    }

    /// Runs a search to completion and returns the final snapshot (bestMove set).
    public func search(game: ChessGame, limit: SearchLimit, multiPV: Int = 1) async -> AnalysisSnapshot? {
        var last: AnalysisSnapshot?
        for await snapshot in analyze(game: game, limit: limit, multiPV: multiPV) { last = snapshot }
        return last?.finished == true ? last : nil
    }

    public func stopSearch() async {
        guard current != nil else { return }
        cancelCurrent()
        try? await synchronize()
    }

    public func shutdown() {
        cancelCurrent()
        ca_engine_stop(engine.rawValue)  // sends quit and joins the engine thread
        running = false
    }

    // MARK: - Internals

    private func configureNets(directory: String) {
        // Point every EvalFile option at the bundled file of the same default name.
        for option in options where option.name.hasPrefix("EvalFile") && !option.default.isEmpty {
            let path = (directory as NSString).appendingPathComponent(option.default)
            if FileManager.default.fileExists(atPath: path) { send("setoption name \(option.name) value \(path)") }
        }
    }

    /// Stops the running search, if any; its remaining output (up to its bestmove) is ignored.
    private func cancelCurrent() {
        if let c = current {
            send("stop")
            bestMovesToSkip += 1
            c.continuation.finish()
            current = nil
        }
    }

    private func engineFinished() {
        running = false
        current?.continuation.finish()
        current = nil
        for w in waiters { w.continuation.resume(returning: nil) }
        waiters.removeAll()
    }

    private func waitFor(_ prefix: String, timeout: Double) async -> String? {
        nextWaiterID += 1
        let id = nextWaiterID
        return await withCheckedContinuation { (cont: CheckedContinuation<String?, Never>) in
            waiters.append((id, prefix, cont))
            Task { [weak self] in
                try? await Task.sleep(nanoseconds: UInt64(timeout * 1_000_000_000))
                await self?.expire(id: id)
            }
        }
    }

    private func expire(id: Int) {
        if let i = waiters.firstIndex(where: { $0.id == id }) {
            waiters.remove(at: i).continuation.resume(returning: nil)
        }
    }

    private func handle(_ line: String) {
        if let i = waiters.firstIndex(where: { line.hasPrefix($0.prefix) }) {
            waiters.remove(at: i).continuation.resume(returning: line)
        }
        if line.hasPrefix("option") {
            if let o = UCIOption.parse(line) { options.append(o) }
            return
        }
        if line.hasPrefix("id name ") {
            engineName = String(line.dropFirst(8))
            return
        }
        if line.hasPrefix("bestmove") {
            if bestMovesToSkip > 0 {
                bestMovesToSkip -= 1
                return
            }
            guard var c = current else { return }
            c.snapshot.bestMove = UCIBestMove.parse(line)?.move
            c.snapshot.finished = true
            c.continuation.yield(c.snapshot)
            c.continuation.finish()
            current = nil
            return
        }
        guard line.hasPrefix("info"), let info = UCIInfo.parse(line) else { return }
        if let text = info.string {
            infoStrings.append(text)
            if infoStrings.count > 50 { infoStrings.removeFirst() }
            return
        }
        guard bestMovesToSkip == 0, var c = current, let depth = info.depth, let score = info.score,
              let pv = info.pv, !pv.isEmpty, info.lowerbound != true, info.upperbound != true else { return }
        let multipv = info.multipv ?? 1
        let pvLine = PVLine(multipv: multipv, depth: depth, score: score, wdl: info.wdl, pv: pv)
        // Each MultiPV slot keeps its most recent line (lines may come from different depths).
        c.snapshot.lines.removeAll { $0.multipv == multipv }
        c.snapshot.lines.append(pvLine)
        c.snapshot.lines.sort { $0.multipv < $1.multipv }
        c.snapshot.nodes = info.nodes ?? c.snapshot.nodes
        c.snapshot.nps = info.nps ?? c.snapshot.nps
        c.snapshot.timeMs = info.time ?? c.snapshot.timeMs
        c.snapshot.hashfull = info.hashfull ?? c.snapshot.hashfull
        current = c
        c.continuation.yield(c.snapshot)
    }
}
