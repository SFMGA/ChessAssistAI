import Foundation
import SwiftData

/// JSON backup of the stored records (books are referenced by name; their .bin files are
/// not included and must be imported again).
@MainActor
enum BackupService {
    struct Backup: Codable {
        var version = 1
        var created = Date()
        var settings: [String: String]
        var games: [Game]
        var profiles: [Profile]
        var exercises: [ExerciseItem]
        var recognition: [Recognition]
    }
    struct Game: Codable {
        var id: UUID, date: Date, white: String, black: String, result: String, pgn: String, sessionTypeRaw: Int, source: String
        var eco: String, openingName: String, timeControl: String, plyCount: Int, userIsWhite: Bool?, reviewJSON: String?
        var reviewInputJSON: String?, reviewedAt: Date?, moveTimesMs: [Int]
    }
    struct Profile: Codable {
        var json: String, gameIDs: [UUID], estimatedMaiaRating: Int?, maiaMatchRate: Double?, maiaPositions: Int?
    }
    struct ExerciseItem: Codable {
        var json: String, kind: String, sourceGameID: UUID?, attempts: Int, solved: Bool, difficulty: Double
    }
    struct Recognition: Codable {
        var name: String, kind: String, calibrationImage: Data, whiteAtBottom: Bool, cornersJSON: String
    }

    static func export(context: ModelContext, settings: AppSettings) throws -> Data {
        let games = try context.fetch(FetchDescriptor<GameRecord>()).map {
            Game(id: $0.id, date: $0.date, white: $0.white, black: $0.black, result: $0.result, pgn: $0.pgn, sessionTypeRaw: $0.sessionTypeRaw,
                 source: $0.source, eco: $0.eco, openingName: $0.openingName, timeControl: $0.timeControl, plyCount: $0.plyCount,
                 userIsWhite: $0.userIsWhite, reviewJSON: $0.reviewJSON, reviewInputJSON: $0.reviewInputJSON, reviewedAt: $0.reviewedAt,
                 moveTimesMs: $0.moveTimesMs)
        }
        let profiles = try context.fetch(FetchDescriptor<PlayerProfileRecord>()).map {
            Profile(json: $0.json, gameIDs: $0.gameIDs, estimatedMaiaRating: $0.estimatedMaiaRating, maiaMatchRate: $0.maiaMatchRate,
                    maiaPositions: $0.maiaPositions)
        }
        let exercises = try context.fetch(FetchDescriptor<ExerciseRecord>()).map {
            ExerciseItem(json: $0.json, kind: $0.kind, sourceGameID: $0.sourceGameID, attempts: $0.attempts, solved: $0.solved,
                         difficulty: $0.difficulty)
        }
        let recognition = try context.fetch(FetchDescriptor<RecognitionProfile>()).map {
            Recognition(name: $0.name, kind: $0.kind, calibrationImage: $0.calibrationImage, whiteAtBottom: $0.whiteAtBottom,
                        cornersJSON: $0.cornersJSON)
        }
        let backup = Backup(settings: settings.export(), games: games, profiles: profiles, exercises: exercises, recognition: recognition)
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        return try encoder.encode(backup)
    }

    /// Adds the backup's records (games already present by id are skipped). Returns the count added.
    static func restore(_ data: Data, context: ModelContext, settings: AppSettings) throws -> Int {
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        let backup = try decoder.decode(Backup.self, from: data)
        guard backup.version == 1 else { throw NSError(domain: "Backup", code: 1, userInfo: [NSLocalizedDescriptionKey: "Unknown backup version"]) }
        let existing = Set(try context.fetch(FetchDescriptor<GameRecord>()).map(\.id))
        var added = 0
        for g in backup.games where !existing.contains(g.id) {
            let r = GameRecord(date: g.date, white: g.white, black: g.black, result: g.result, pgn: g.pgn, sessionTypeRaw: g.sessionTypeRaw,
                               source: g.source, eco: g.eco, openingName: g.openingName, timeControl: g.timeControl, plyCount: g.plyCount,
                               userIsWhite: g.userIsWhite, moveTimesMs: g.moveTimesMs)
            r.id = g.id
            r.reviewJSON = g.reviewJSON
            r.reviewInputJSON = g.reviewInputJSON
            r.reviewedAt = g.reviewedAt
            context.insert(r)
            added += 1
        }
        if let p = backup.profiles.first, try context.fetch(FetchDescriptor<PlayerProfileRecord>()).isEmpty {
            let r = PlayerProfileRecord()
            r.json = p.json
            r.gameIDs = p.gameIDs
            r.estimatedMaiaRating = p.estimatedMaiaRating
            r.maiaMatchRate = p.maiaMatchRate
            r.maiaPositions = p.maiaPositions
            context.insert(r)
            added += 1
        }
        for e in backup.exercises {
            let r = ExerciseRecord(json: e.json, kind: e.kind, sourceGameID: e.sourceGameID, difficulty: e.difficulty)
            r.attempts = e.attempts
            r.solved = e.solved
            context.insert(r)
            added += 1
        }
        for p in backup.recognition {
            context.insert(RecognitionProfile(name: p.name, kind: p.kind, calibrationImage: p.calibrationImage, whiteAtBottom: p.whiteAtBottom,
                                              cornersJSON: p.cornersJSON))
            added += 1
        }
        settings.restore(backup.settings)
        try context.save()
        return added
    }

    static func deleteAll(context: ModelContext, booksDirectory: URL) {
        try? context.delete(model: GameRecord.self)
        try? context.delete(model: RecognitionProfile.self)
        try? context.delete(model: PlayerProfileRecord.self)
        try? context.delete(model: ExerciseRecord.self)
        try? context.delete(model: BookRecord.self)
        try? context.delete(model: BenchmarkRecord.self)
        try? context.save()
        if let files = try? FileManager.default.contentsOfDirectory(at: booksDirectory, includingPropertiesForKeys: nil) {
            for f in files { try? FileManager.default.removeItem(at: f) }
        }
        if let domain = Bundle.main.bundleIdentifier { UserDefaults.standard.removePersistentDomain(forName: domain) }
        if let state = AppGroup.stateURL { try? FileManager.default.removeItem(at: state) }
        if let request = AppGroup.requestURL { try? FileManager.default.removeItem(at: request) }
    }
}
