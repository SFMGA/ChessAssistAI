import Foundation
import SwiftData

/// A finished or recorded game.
@Model
final class GameRecord {
    var id: UUID
    var date: Date
    var white: String
    var black: String
    var result: String
    var pgn: String
    var sessionTypeRaw: Int
    var source: String
    var eco: String
    var openingName: String
    var timeControl: String
    var plyCount: Int
    var userIsWhite: Bool?
    var reviewJSON: String?
    var reviewInputJSON: String?
    var reviewedAt: Date?
    var moveTimesMs: [Int]

    init(date: Date = .now, white: String, black: String, result: String, pgn: String, sessionTypeRaw: Int, source: String,
         eco: String = "", openingName: String = "", timeControl: String = "", plyCount: Int, userIsWhite: Bool?,
         moveTimesMs: [Int] = []) {
        id = UUID()
        self.date = date
        self.white = white
        self.black = black
        self.result = result
        self.pgn = pgn
        self.sessionTypeRaw = sessionTypeRaw
        self.source = source
        self.eco = eco
        self.openingName = openingName
        self.timeControl = timeControl
        self.plyCount = plyCount
        self.userIsWhite = userIsWhite
        self.moveTimesMs = moveTimesMs
    }
}

/// Saved appearance of a digital board (from a start-position screenshot) or the corner
/// layout of a physical board set-up.
@Model
final class RecognitionProfile {
    var id: UUID
    var name: String
    var kind: String            // "digital" or "physical"
    var calibrationImage: Data  // rectified 256x256 grayscale, start position
    var whiteAtBottom: Bool
    var cornersJSON: String     // physical boards: BoardCorners as JSON
    var created: Date

    init(name: String, kind: String, calibrationImage: Data, whiteAtBottom: Bool, cornersJSON: String = "") {
        id = UUID()
        self.name = name
        self.kind = kind
        self.calibrationImage = calibrationImage
        self.whiteAtBottom = whiteAtBottom
        self.cornersJSON = cornersJSON
        created = .now
    }
}

/// Accumulated player profile (JSON owned by the C++ review module).
@Model
final class PlayerProfileRecord {
    var json: String
    var gameIDs: [UUID]
    var updated: Date
    var estimatedMaiaRating: Int?
    var maiaMatchRate: Double?
    var maiaPositions: Int?

    init() {
        json = "{}"
        gameIDs = []
        updated = .now
    }
}

/// A training exercise generated from one of the user's games.
@Model
final class ExerciseRecord {
    var id: UUID
    var json: String       // ChessCore.Exercise
    var kind: String       // tactic, guess, evaluation
    var sourceGameID: UUID?
    var created: Date
    var attempts: Int
    var solved: Bool
    var lastAttempt: Date?
    var difficulty: Double // win % lost in the game move (higher = bigger mistake = usually easier to see)

    init(json: String, kind: String, sourceGameID: UUID?, difficulty: Double) {
        id = UUID()
        self.json = json
        self.kind = kind
        self.sourceGameID = sourceGameID
        self.difficulty = difficulty
        created = .now
        attempts = 0
        solved = false
    }
}

/// An imported or generated Polyglot book stored in Application Support/Books.
@Model
final class BookRecord {
    var id: UUID
    var name: String
    var fileName: String
    var entryCount: Int
    var enabled: Bool
    var origin: String     // "imported" or "built from PGN"
    var added: Date

    init(name: String, fileName: String, entryCount: Int, origin: String) {
        id = UUID()
        self.name = name
        self.fileName = fileName
        self.entryCount = entryCount
        self.origin = origin
        enabled = true
        added = .now
    }
}

/// One measured benchmark run on this device.
@Model
final class BenchmarkRecord {
    var date: Date
    var device: String
    var name: String
    var value: Double
    var unit: String
    var detail: String

    init(device: String, name: String, value: Double, unit: String, detail: String) {
        date = .now
        self.device = device
        self.name = name
        self.value = value
        self.unit = unit
        self.detail = detail
    }
}

enum PersistenceSchema {
    static let models: [any PersistentModel.Type] = [GameRecord.self, RecognitionProfile.self, PlayerProfileRecord.self,
                                                     ExerciseRecord.self, BookRecord.self, BenchmarkRecord.self]
}
