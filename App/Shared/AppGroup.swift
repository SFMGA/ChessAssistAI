import Foundation

/// Data shared between the app and the broadcast upload extension through the App Group
/// container. Requires the App Group entitlement on both targets (needs a signing team).
enum AppGroup {
    static let identifier = "group.com.example.chessassist"

    static var container: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: identifier)
    }

    /// State written by the extension while it records a captured game.
    struct CaptureState: Codable, Equatable {
        var updated: Date
        var status: String          // human-readable status line
        var boardFound: Bool
        var pgn: String
        var fen: String
        var moves: [String]
        var uncertainSquares: [Int]
        var finished: Bool
    }

    /// Settings the app hands to the extension before a capture starts.
    struct CaptureRequest: Codable {
        var profileImage: Data?     // rectified 256x256 start-position image of the target app's board
        var startFEN: String
        var framesPerSecond: Int
    }

    static var stateURL: URL? { container?.appendingPathComponent("capture-state.json") }
    static var requestURL: URL? { container?.appendingPathComponent("capture-request.json") }

    static func write<T: Encodable>(_ value: T, to url: URL?) {
        guard let url, let data = try? JSONEncoder().encode(value) else { return }
        try? data.write(to: url, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
    }

    static func read<T: Decodable>(_ type: T.Type, from url: URL?) -> T? {
        guard let url, let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONDecoder().decode(type, from: data)
    }
}
