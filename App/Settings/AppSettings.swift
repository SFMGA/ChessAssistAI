import ChessCore
import EngineKit
import Foundation
import Observation
import SwiftUI

/// User preferences stored in UserDefaults.
@MainActor
@Observable
final class AppSettings {
    private let defaults: UserDefaults

    var boardTheme: BoardTheme { didSet { defaults.set(boardTheme.rawValue, forKey: "boardTheme") } }
    var pieceStyle: PieceStyle { didSet { defaults.set(pieceStyle.rawValue, forKey: "pieceStyle") } }
    var arrowColorHex: Int { didSet { defaults.set(arrowColorHex, forKey: "arrowColor") } }
    var arrowThickness: Double { didSet { defaults.set(arrowThickness, forKey: "arrowThickness") } }
    var arrowOpacity: Double { didSet { defaults.set(arrowOpacity, forKey: "arrowOpacity") } }
    var arrowCount: Int { didSet { defaults.set(arrowCount, forKey: "arrowCount") } }
    var highlightLastMove: Bool { didSet { defaults.set(highlightLastMove, forKey: "highlightLastMove") } }
    var showEvaluationBar: Bool { didSet { defaults.set(showEvaluationBar, forKey: "showEvalBar") } }
    /// Play vs AI: show the analysis overlay (arrows, evaluation bar, human move percentages) from the first move.
    var playOverlayOn: Bool { didSet { defaults.set(playOverlayOn, forKey: "playOverlayOn") } }
    var performanceProfile: PerformanceProfile { didSet { defaults.set(performanceProfile.rawValue, forKey: "performanceProfile") } }
    var customThreads: Int { didSet { defaults.set(customThreads, forKey: "customThreads") } }
    var customHashMB: Int { didSet { defaults.set(customHashMB, forKey: "customHashMB") } }
    var customFramesPerSecond: Int { didSet { defaults.set(customFramesPerSecond, forKey: "customFPS") } }
    var defaultEngine: EngineID { didSet { defaults.set(Int(defaultEngine.rawValue), forKey: "defaultEngine") } }
    var trainingRating: Int { didSet { defaults.set(trainingRating, forKey: "trainingRating") } }
    var trainingPersonality: Personality { didSet { defaults.set(trainingPersonality.rawValue, forKey: "trainingPersonality") } }
    var playerName: String { didSet { defaults.set(playerName, forKey: "playerName") } }
    var useOpeningBook: Bool { didSet { defaults.set(useOpeningBook, forKey: "useOpeningBook") } }
    var bookMaxPly: Int { didSet { defaults.set(bookMaxPly, forKey: "bookMaxPly") } }
    var bookHumanBlend: Double { didSet { defaults.set(bookHumanBlend, forKey: "bookHumanBlend") } }
    var bookRecentPenalty: Double { didSet { defaults.set(bookRecentPenalty, forKey: "bookRecentPenalty") } }
    var bookMinWeight: Int { didSet { defaults.set(bookMinWeight, forKey: "bookMinWeight") } }
    var hasAcceptedFairPlayNotice: Bool { didSet { defaults.set(hasAcceptedFairPlayNotice, forKey: "fairPlayNotice") } }

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        boardTheme = BoardTheme(rawValue: defaults.string(forKey: "boardTheme") ?? "") ?? .green
        pieceStyle = PieceStyle(rawValue: defaults.string(forKey: "pieceStyle") ?? "") ?? .solid
        arrowColorHex = defaults.object(forKey: "arrowColor") as? Int ?? 0x22C55E
        arrowThickness = defaults.object(forKey: "arrowThickness") as? Double ?? 0.16
        arrowOpacity = defaults.object(forKey: "arrowOpacity") as? Double ?? 0.75
        arrowCount = defaults.object(forKey: "arrowCount") as? Int ?? 3
        highlightLastMove = defaults.object(forKey: "highlightLastMove") as? Bool ?? true
        showEvaluationBar = defaults.object(forKey: "showEvalBar") as? Bool ?? true
        playOverlayOn = defaults.object(forKey: "playOverlayOn") as? Bool ?? true
        performanceProfile = PerformanceProfile(rawValue: defaults.string(forKey: "performanceProfile") ?? "") ?? .balanced
        customThreads = defaults.object(forKey: "customThreads") as? Int ?? 2
        customHashMB = defaults.object(forKey: "customHashMB") as? Int ?? 64
        customFramesPerSecond = defaults.object(forKey: "customFPS") as? Int ?? 10
        defaultEngine = EngineID(rawValue: Int32(defaults.object(forKey: "defaultEngine") as? Int ?? 1)) ?? .stockfish19
        trainingRating = defaults.object(forKey: "trainingRating") as? Int ?? 1500
        trainingPersonality = Personality(rawValue: defaults.object(forKey: "trainingPersonality") as? Int ?? 0) ?? .balanced
        playerName = defaults.string(forKey: "playerName") ?? "Me"
        useOpeningBook = defaults.object(forKey: "useOpeningBook") as? Bool ?? true
        bookMaxPly = defaults.object(forKey: "bookMaxPly") as? Int ?? 16
        bookHumanBlend = defaults.object(forKey: "bookHumanBlend") as? Double ?? 0.5
        bookRecentPenalty = defaults.object(forKey: "bookRecentPenalty") as? Double ?? 0.5
        bookMinWeight = defaults.object(forKey: "bookMinWeight") as? Int ?? 1
        hasAcceptedFairPlayNotice = defaults.bool(forKey: "fairPlayNotice")
    }

    var arrowColor: Color { Color(hex: UInt32(truncatingIfNeeded: arrowColorHex)) }

    /// Everything stored here, for backup.
    func export() -> [String: String] {
        var out: [String: String] = [:]
        for key in ["boardTheme", "pieceStyle", "arrowColor", "arrowThickness", "arrowOpacity", "arrowCount", "highlightLastMove",
                    "showEvalBar", "playOverlayOn", "performanceProfile", "customThreads", "customHashMB", "customFPS", "defaultEngine",
                    "trainingRating", "trainingPersonality", "playerName", "useOpeningBook", "bookMaxPly", "bookHumanBlend",
                    "bookRecentPenalty", "bookMinWeight"] {
            if let value = defaults.object(forKey: key) { out[key] = "\(value)" }
        }
        return out
    }

    func restore(_ values: [String: String]) {
        if let v = values["boardTheme"], let t = BoardTheme(rawValue: v) { boardTheme = t }
        if let v = values["pieceStyle"], let s = PieceStyle(rawValue: v) { pieceStyle = s }
        if let v = values["arrowColor"].flatMap(Int.init) { arrowColorHex = v }
        if let v = values["arrowThickness"].flatMap(Double.init) { arrowThickness = min(0.4, max(0.05, v)) }
        if let v = values["arrowOpacity"].flatMap(Double.init) { arrowOpacity = min(1, max(0.1, v)) }
        if let v = values["arrowCount"].flatMap(Int.init) { arrowCount = min(5, max(0, v)) }
        if let v = values["playOverlayOn"].flatMap(Bool.init) { playOverlayOn = v }
        if let v = values["performanceProfile"], let p = PerformanceProfile(rawValue: v) { performanceProfile = p }
        if let v = values["customThreads"].flatMap(Int.init) { customThreads = min(8, max(1, v)) }
        if let v = values["customHashMB"].flatMap(Int.init) { customHashMB = min(1024, max(16, v)) }
        if let v = values["customFPS"].flatMap(Int.init) { customFramesPerSecond = min(30, max(1, v)) }
        if let v = values["trainingRating"].flatMap(Int.init) { trainingRating = v }
        if let v = values["playerName"] { playerName = v }
        if let v = values["bookMaxPly"].flatMap(Int.init) { bookMaxPly = min(60, max(0, v)) }
        if let v = values["bookHumanBlend"].flatMap(Double.init) { bookHumanBlend = min(1, max(0, v)) }
    }
}

enum PerformanceProfile: String, CaseIterable, Identifiable {
    case eco, balanced, performance, custom

    var id: String { rawValue }
    var name: String { rawValue.capitalized }

    var summary: String {
        switch self {
        case .eco: return "1 engine thread, 16 MB hash, 5 camera frames per second analysed."
        case .balanced: return "2 engine threads, 64 MB hash, 10 frames per second. Recommended."
        case .performance: return "All but one core, 256 MB hash, 15 frames per second. Reduced automatically when the device gets hot."
        case .custom: return "Your own thread, hash and frame-rate values."
        }
    }
}
