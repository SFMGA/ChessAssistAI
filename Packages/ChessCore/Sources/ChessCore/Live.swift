import CChessCore
import Foundation

/// Values match SessionType in live.h.
public enum SessionType: Int, CaseIterable, Codable, Identifiable, Sendable {
    case offlineVsAI = 0, engineVsEngine, localHumanVsHuman, analysisBoard, trainingPractice, physicalBoardTraining,
         physicalBoardRecording, screenCaptureRecording, importedMediaReview

    public var id: Int { rawValue }

    public var title: String {
        switch self {
        case .offlineVsAI: return "Offline game vs AI"
        case .engineVsEngine: return "Engine vs engine"
        case .localHumanVsHuman: return "Two players, one device"
        case .analysisBoard: return "Analysis board"
        case .trainingPractice: return "Training"
        case .physicalBoardTraining: return "Physical board — assisted training"
        case .physicalBoardRecording: return "Physical board — recording only"
        case .screenCaptureRecording: return "Screen capture — recording only"
        case .importedMediaReview: return "Imported screenshot or video"
        }
    }
}

/// Values match InputSource in live.h.
public enum InputSource: Int, Codable, Sendable {
    case appBoard = 0, camera, screenCapture, importedImage, importedVideo, manual
}

public struct SessionCapabilities: Decodable, Sendable, Equatable {
    public let sourceAllowed: Bool
    public let liveEngineAnalysis: Bool
    public let liveHumanProbabilities: Bool
    public let hints: Bool
    public let automatedMoves: Bool
    public let recording: Bool
    public let postGameAnalysis: Bool
    public let assistanceLabel: String
    public let reason: String

    public static func of(_ type: SessionType, source: InputSource, gameFinished: Bool) -> SessionCapabilities {
        (try? decodeResult(SessionCapabilities.self,
                           from: ca_session_capabilities_json(Int32(type.rawValue), Int32(source.rawValue), gameFinished ? 1 : 0)))
            ?? SessionCapabilities(sourceAllowed: false, liveEngineAnalysis: false, liveHumanProbabilities: false, hints: false,
                                   automatedMoves: false, recording: false, postGameAnalysis: false,
                                   assistanceLabel: "Unavailable", reason: "Unknown session")
    }
}

public struct SyncEvent: Decodable, Sendable, Equatable {
    public enum Kind: String, Decodable, Sendable {
        case none = "None", waitingForStability = "WaitingForStability", obstructed = "Obstructed",
             misalignedBoard = "MisalignedBoard", moveApplied = "MoveApplied", takebackApplied = "TakebackApplied",
             ambiguousMove = "AmbiguousMove", unexplainedChange = "UnexplainedChange", promotionAssumed = "PromotionAssumed"
    }
    public let type: Kind
    public let uci: String?
    public let san: String?
    public let candidates: [String]
    public let squares: [Int]
    public let generation: Double
}

/// One frame's evidence for the synchroniser.
public struct FrameObservation: Sendable {
    public var stable: Bool
    public var obstructed: Bool
    public var aligned: Bool
    public var change: [Float]?
    public var changeVsPrevious: [Float]?
    public var labels: [CChar]?
    public var confidence: [Float]?

    public init(stable: Bool, obstructed: Bool, aligned: Bool, change: [Float]? = nil, changeVsPrevious: [Float]? = nil,
                labels: [CChar]? = nil, confidence: [Float]? = nil) {
        self.stable = stable
        self.obstructed = obstructed
        self.aligned = aligned
        self.change = change
        self.changeVsPrevious = changeVsPrevious
        self.labels = labels
        self.confidence = confidence
    }
}

/// Turns per-frame observations into confirmed moves (see live.h). Use from one thread.
public final class LiveSynchronizer: @unchecked Sendable {
    let handle: OpaquePointer

    public init(start: ChessGame, changeThreshold: Float = 0.3, stableFrames: Int = 3) {
        handle = ca_sync_create(start.handle, changeThreshold, Int32(stableFrames))!
    }

    deinit {
        ca_sync_free(handle)
    }

    public func process(_ f: FrameObservation) -> SyncEvent? {
        func withOptional<T, R>(_ array: [T]?, _ body: (UnsafePointer<T>?) -> R) -> R {
            guard let array else { return body(nil) }
            return array.withUnsafeBufferPointer { body($0.baseAddress) }
        }
        let pointer: UnsafeMutablePointer<CChar>? = withOptional(f.change) { change in
            withOptional(f.changeVsPrevious) { previous in
                withOptional(f.labels) { labels in
                    withOptional(f.confidence) { confidence in
                        ca_sync_process(handle, f.stable ? 1 : 0, f.obstructed ? 1 : 0, f.aligned ? 1 : 0, change, previous,
                                        labels, confidence)
                    }
                }
            }
        }
        return try? decodeResult(SyncEvent.self, from: pointer)
    }

    public func applyUserMove(_ uci: String) throws {
        let error = ChessGame.withErrorBuffer { buffer, size in ca_sync_apply_user_move(handle, uci, buffer, size) == 1 }
        if let error { throw error }
    }

    @discardableResult public func undo() -> Bool { ca_sync_undo(handle) == 1 }
    public var generation: UInt64 { ca_sync_generation(handle) }
    public var needsReference: Bool { ca_sync_needs_reference(handle) == 1 }
    public func referenceTaken() { ca_sync_reference_taken(handle) }

    /// Snapshot of the confirmed game.
    public func game() -> ChessGame {
        ChessGame(takingOwnershipOf: ca_sync_copy_game(handle)!)
    }
}
