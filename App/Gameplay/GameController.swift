import ChessCore
import EngineKit
import Foundation
import Observation
import SwiftData

/// Who plays a side.
enum PlayerKind: Hashable, Identifiable {
    case human
    case humanAI(rating: Int, personality: Personality)
    case engine(EngineID)

    var id: String { name }

    var name: String {
        switch self {
        case .human: return "Human"
        case .humanAI(let rating, let personality): return "Human AI \(rating) (\(personality.name))"
        case .engine(let id): return id.displayName
        }
    }

    var isComputer: Bool { if case .human = self { return false } else { return true } }
}

struct TimeControl: Hashable, Identifiable {
    let name: String
    let baseSeconds: Int
    let incrementSeconds: Int
    var id: String { name }
    var isUntimed: Bool { baseSeconds == 0 }

    static let presets: [TimeControl] = [
        TimeControl(name: "Untimed", baseSeconds: 0, incrementSeconds: 0),
        TimeControl(name: "Bullet 1+0", baseSeconds: 60, incrementSeconds: 0),
        TimeControl(name: "Blitz 3+2", baseSeconds: 180, incrementSeconds: 2),
        TimeControl(name: "Blitz 5+0", baseSeconds: 300, incrementSeconds: 0),
        TimeControl(name: "Rapid 10+5", baseSeconds: 600, incrementSeconds: 5),
        TimeControl(name: "Rapid 15+10", baseSeconds: 900, incrementSeconds: 10),
        TimeControl(name: "Classical 30+20", baseSeconds: 1800, incrementSeconds: 20),
    ]
}

/// Drives a game on the app's own board: human moves, computer moves, clocks, recording.
@MainActor
@Observable
final class GameController {
    enum RunState { case setup, running, paused, finished }

    let board = BoardModel()
    var white: PlayerKind = .human
    var black: PlayerKind = .humanAI(rating: 1500, personality: .balanced)
    var timeControl = TimeControl.presets[0]
    var customBaseMinutes = 5
    var customIncrementSeconds = 3
    var startFEN: String?
    var engineMoveTimeMs = 1000          // used when the game is untimed
    var simulationDelayMs = 400          // pause between automatic moves (speed control)
    var useBook = true

    private(set) var state: RunState = .setup
    private(set) var whiteMs = 0
    private(set) var blackMs = 0
    private(set) var thinking = false
    private(set) var lastDecision: HumanDecision?
    private(set) var lastEngineSnapshot: AnalysisSnapshot?
    private(set) var bookUsed = false
    private(set) var errorText: String?
    private(set) var moveTimesMs: [Int] = []
    private(set) var savedRecordID: UUID?

    private var clockTask: Task<Void, Never>?
    private var moveTask: Task<Void, Never>?
    private var turnStarted = Date()
    private var recentBookUse: [String: Int] = [:]
    private let services: AppServices
    private var context: ModelContext?

    init(services: AppServices) {
        self.services = services
        board.onUserMove = { [weak self] _ in self?.afterMove() }
    }

    var sessionType: SessionType {
        if white.isComputer && black.isComputer { return .engineVsEngine }
        if !white.isComputer && !black.isComputer { return .localHumanVsHuman }
        return .offlineVsAI
    }

    var capabilities: SessionCapabilities {
        SessionCapabilities.of(sessionType, source: .appBoard, gameFinished: state == .finished)
    }

    var timed: Bool { !timeControl.isUntimed }

    // MARK: Lifecycle

    func start(context: ModelContext) {
        self.context = context
        stopTasks()
        errorText = nil
        savedRecordID = nil
        moveTimesMs = []
        if let fen = startFEN, !fen.isEmpty {
            guard let game = try? ChessGame(fen: fen) else {
                errorText = "The start position is not valid."
                return
            }
            board.replace(with: game)
        } else {
            board.newGame()
        }
        board.setTag("Event", "Chess Assist AI game")
        board.setTag("Date", Self.pgnDate(.now))
        board.setTag("White", white == .human ? services.settings.playerName : white.name)
        board.setTag("Black", black == .human ? services.settings.playerName : black.name)
        if timed { board.setTag("TimeControl", "\(timeControl.baseSeconds)+\(timeControl.incrementSeconds)") }
        whiteMs = timeControl.baseSeconds * 1000
        blackMs = timeControl.baseSeconds * 1000
        board.userColor = humanColor
        board.flipped = humanColor == .black
        state = .running
        turnStarted = .now
        Task {
            for player in [white, black] {
                if case .engine(let id) = player, let session = try? await services.engines.session(id) {
                    try? await session.newGame()
                }
            }
        }
        startClock()
        scheduleComputerMove()
    }

    func setCustomTimeControl() {
        timeControl = TimeControl(name: "Custom \(customBaseMinutes)+\(customIncrementSeconds)", baseSeconds: customBaseMinutes * 60,
                                  incrementSeconds: customIncrementSeconds)
    }

    func pause() {
        guard state == .running else { return }
        state = .paused
        stopTasks()
        Task { await stopEngines() }
    }

    func resume() {
        guard state == .paused else { return }
        state = .running
        turnStarted = .now
        startClock()
        scheduleComputerMove()
    }

    func stop() {
        stopTasks()
        Task { await stopEngines() }
        if state == .running || state == .paused { finish(record: true) }
    }

    func restart() {
        guard let context else { return }
        start(context: context)
    }

    func resign() {
        guard state == .running, let color = humanColor ?? Optional(board.sideToMove) else { return }
        board.resign(color)
        finish(record: true)
    }

    func offerDrawAccepted() {
        board.agreeDraw()
        finish(record: true)
    }

    func undoMove() {
        guard state == .running || state == .paused else { return }
        moveTask?.cancel()
        board.undo()
        if humanColor != nil && board.sideToMove != humanColor { board.undo() }
        if !moveTimesMs.isEmpty { moveTimesMs.removeLast(min(moveTimesMs.count, 2)) }
        scheduleComputerMove()
    }

    private var humanColor: PieceColor? {
        switch (white.isComputer, black.isComputer) {
        case (false, true): return .white
        case (true, false): return .black
        default: return nil
        }
    }

    // MARK: Moves

    private func afterMove() {
        let elapsed = Int(Date().timeIntervalSince(turnStarted) * 1000)
        moveTimesMs.append(elapsed)
        if timed {
            // The side that just moved gets its increment.
            if board.sideToMove == .black { whiteMs += timeControl.incrementSeconds * 1000 } else { blackMs += timeControl.incrementSeconds * 1000 }
        }
        turnStarted = .now
        if board.status != .ongoing {
            finish(record: true)
            return
        }
        scheduleComputerMove()
    }

    private func player(for color: PieceColor) -> PlayerKind { color == .white ? white : black }

    private func scheduleComputerMove() {
        guard state == .running, board.status == .ongoing else { return }
        let mover = player(for: board.sideToMove)
        guard mover.isComputer else { return }
        moveTask?.cancel()
        let game = board.game.copy()
        let delay = (white.isComputer && black.isComputer) ? simulationDelayMs : 150
        thinking = true
        moveTask = Task { [weak self] in
            guard let self else { return }
            try? await Task.sleep(nanoseconds: UInt64(delay) * 1_000_000)
            if Task.isCancelled { return }
            let move = await self.computeMove(for: mover, game: game)
            if Task.isCancelled || self.state != .running || self.board.fen != game.fen { return }
            self.thinking = false
            guard let move else {
                self.errorText = "The computer player could not produce a move."
                self.pause()
                return
            }
            if self.board.play(move) {
                self.afterMove()
            } else {
                self.errorText = "Rejected an illegal computer move: \(move)"
                self.pause()
            }
        }
    }

    private func computeMove(for player: PlayerKind, game: ChessGame) async -> String? {
        bookUsed = false
        switch player {
        case .human:
            return nil
        case .humanAI(let rating, let personality):
            guard let target = services.maia(rating) else {
                errorText = services.maiaErrors[rating] ?? "Maia \(rating) is not available."
                return nil
            }
            let stronger = services.maia(1900), weaker = services.maia(1100)
            let style = personality.style
            let seed = UInt64.random(in: 1...UInt64.max)
            if useBook, let fromBook = await bookMove(game: game, target: target) { return fromBook }
            let decision = await Task.detached(priority: .userInitiated) {
                try? HumanEngine.choose(game: game, target: target, stronger: stronger, weaker: weaker, style: style, seed: seed,
                                        deterministic: false)
            }.value
            lastDecision = decision
            return decision?.move
        case .engine(let id):
            do {
                let session = try await services.engines.session(id)
                let limit: SearchLimit = timed
                    ? .clock(whiteMs: whiteMs, blackMs: blackMs, whiteIncrementMs: timeControl.incrementSeconds * 1000,
                             blackIncrementMs: timeControl.incrementSeconds * 1000)
                    : .moveTime(milliseconds: engineMoveTimeMs)
                let result = await session.search(game: game, limit: limit)
                lastEngineSnapshot = result
                return result?.bestMove
            } catch {
                errorText = "\(error)"
                return nil
            }
        }
    }

    /// Dynamic book: Polyglot weights blended with Maia's probabilities for the target rating,
    /// with recently played moves down-weighted so games differ.
    private func bookMove(game: ChessGame, target: MaiaNetwork) async -> String? {
        let settings = services.settings
        guard settings.useOpeningBook, let context else { return nil }
        let records = (try? context.fetch(FetchDescriptor<BookRecord>(predicate: #Predicate<BookRecord> { $0.enabled == true }))) ?? []
        guard !records.isEmpty else { return nil }
        let policy = try? target.policy(for: game)
        var options = BookSelectionOptions()
        options.maxBookPly = settings.bookMaxPly
        options.minWeight = settings.bookMinWeight
        options.humanBlend = policy == nil ? 0 : settings.bookHumanBlend
        options.human = Dictionary(uniqueKeysWithValues: (policy?.moves ?? []).map { ($0.uci, $0.probability) })
        options.recent = recentBookUse
        options.recentPenalty = settings.bookRecentPenalty
        for record in records {
            guard let book = services.book(record),
                  let choice = book.choose(for: game, options: options, seed: UInt64.random(in: 1...UInt64.max)),
                  choice.found, let move = choice.move else { continue }
            recentBookUse[move, default: 0] += 1
            bookUsed = true
            return move
        }
        return nil
    }

    // MARK: Clock

    private func startClock() {
        guard timed else { return }
        clockTask?.cancel()
        clockTask = Task { [weak self] in
            var last = Date()
            while !Task.isCancelled {
                try? await Task.sleep(nanoseconds: 100_000_000)
                guard let self, self.state == .running else { return }
                let now = Date()
                let delta = Int(now.timeIntervalSince(last) * 1000)
                last = now
                if self.board.sideToMove == .white { self.whiteMs -= delta } else { self.blackMs -= delta }
                if self.whiteMs <= 0 || self.blackMs <= 0 {
                    let loser: PieceColor = self.whiteMs <= 0 ? .white : .black
                    if loser == .white { self.whiteMs = 0 } else { self.blackMs = 0 }
                    self.board.timeout(loser)
                    self.finish(record: true)
                    return
                }
            }
        }
    }

    private func stopTasks() {
        clockTask?.cancel()
        moveTask?.cancel()
        thinking = false
    }

    private func stopEngines() async {
        for player in [white, black] {
            if case .engine(let id) = player { await services.engines.runningSession(id)?.stopSearch() }
        }
    }

    // MARK: Recording

    private func finish(record: Bool) {
        stopTasks()
        state = .finished
        board.interactive = false
        guard record, savedRecordID == nil, board.sanHistory.count > 0, let context else { return }
        let opening = services.openings?.classify(board.game)
        let userWhite: Bool? = humanColor.map { $0 == .white }
        let entry = GameRecord(white: board.game.pgn.tagValue("White") ?? white.name,
                               black: board.game.pgn.tagValue("Black") ?? black.name,
                               result: board.result, pgn: board.pgn, sessionTypeRaw: sessionType.rawValue, source: "App board",
                               eco: opening?.eco ?? "", openingName: opening?.name ?? "",
                               timeControl: timed ? timeControl.name : "Untimed", plyCount: board.sanHistory.count,
                               userIsWhite: userWhite, moveTimesMs: moveTimesMs)
        context.insert(entry)
        try? context.save()
        savedRecordID = entry.id
    }

    static func pgnDate(_ date: Date) -> String {
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyy.MM.dd"
        return f.string(from: date)
    }
}

extension String {
    /// Value of a PGN tag in this PGN text.
    func tagValue(_ name: String) -> String? {
        for line in split(separator: "\n") where line.hasPrefix("[\(name) \"") {
            let start = line.index(line.startIndex, offsetBy: name.count + 3)
            guard let end = line.lastIndex(of: "\""), end > start else { return nil }
            return String(line[start..<end])
        }
        return nil
    }
}

func formatClock(_ ms: Int) -> String {
    let total = max(0, ms) / 1000
    let tenths = (max(0, ms) % 1000) / 100
    if total < 20 { return String(format: "%d:%02d.%d", total / 60, total % 60, tenths) }
    return String(format: "%d:%02d", total / 60, total % 60)
}
