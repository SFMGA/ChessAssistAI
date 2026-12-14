import Foundation

/// Data shared between the app and the broadcast upload extension through the App Group
/// container. Requires the App Group entitlement on both targets (needs a signing team).
enum AppGroup {
    /// The group set in project.yml. Re-signing tools may replace it with a group of their
    /// own, so the one actually granted is looked up in the embedded provisioning profile.
    static let configuredIdentifier = "group.com.example.chessassist"

    static let identifier: String = {
        let candidates = [configuredIdentifier] + provisionedGroups().sorted {
            // Prefer a group derived from ours when the profile lists several.
            $0.contains("chessassist") && !$1.contains("chessassist")
        }
        return candidates.first { FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: $0) != nil }
            ?? configuredIdentifier
    }()

    static var container: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: identifier)
    }

    /// App Groups listed in this bundle's embedded.mobileprovision (a signed property list).
    static func provisionedGroups() -> [String] {
        guard let url = Bundle.main.url(forResource: "embedded", withExtension: "mobileprovision"),
              let data = try? Data(contentsOf: url),
              let start = data.range(of: Data("<?xml".utf8)),
              let end = data.range(of: Data("</plist>".utf8), in: start.lowerBound..<data.endIndex),
              let plist = try? PropertyListSerialization.propertyList(from: data.subdata(in: start.lowerBound..<end.upperBound),
                                                                      format: nil) as? [String: Any],
              let entitlements = plist["Entitlements"] as? [String: Any]
        else { return [] }
        return entitlements["com.apple.security.application-groups"] as? [String] ?? []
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
