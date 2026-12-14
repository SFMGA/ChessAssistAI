import SwiftUI

/// What is built and how it was verified, shown in the app. Keep in sync with
/// DEVELOPMENT_STATUS.md.
struct FeatureStatus: Identifiable {
    enum State: String {
        case verified = "Verified"     // automated tests ran and passed (C++ core, engines)
        case built = "Built"           // implemented; device/UI behaviour not yet verified
        case limited = "Limited"       // works with stated limits
        case unavailable = "Unavailable"

        var color: Color {
            switch self {
            case .verified: return Theme.primary
            case .built: return Theme.secondary
            case .limited: return Theme.warning
            case .unavailable: return Theme.error
            }
        }
    }

    let name: String
    let state: State
    let note: String
    var id: String { name }

    static let all: [FeatureStatus] = [
        .init(name: "Rules engine", state: .verified, note: "Perft matches reference counts on six standard positions; FEN, SAN, UCI, PGN, all draw rules."),
        .init(name: "Stockfish 18 and 19", state: .verified, note: "Official sources, run in-process; searches tested on x86-64 and on arm64 NEON (emulated). On-device speed not yet measured."),
        .init(name: "Rodent IV", state: .verified, note: "Runs in-process with its personality files; books not bundled."),
        .init(name: "Komodo Dragon 3.3", state: .unavailable, note: "Proprietary, no iOS build or distribution licence."),
        .init(name: "Human AI (Maia)", state: .verified, note: "C++ inference matches lc0 on 20 positions × 3 models. Ratings 1100–1900 (Lichess) only."),
        .init(name: "Personalities and style settings", state: .limited, note: "Change real move choices; hand-designed, not calibrated on human games."),
        .init(name: "Polyglot books", state: .verified, note: "Hashing matches the published test vectors; import, build from PGN, dynamic selection."),
        .init(name: "Game review and coaching", state: .verified, note: "Classification and exercises tested with synthetic analysis; explanations are grounded in engine lines."),
        .init(name: "Digital board recognition", state: .limited, note: "Needs a start-position screenshot of the same board style. Tested on synthetic boards only."),
        .init(name: "Physical board tracking", state: .limited, note: "Change detection from a known start position; tested on synthetic camera images only. Accuracy on real boards unmeasured."),
        .init(name: "13-class piece classifier for photos", state: .unavailable, note: "No trained model: needs a labelled photo dataset (training scripts included)."),
        .init(name: "Screen capture", state: .built, note: "Recording only, via ReplayKit broadcast extension. Needs App Group signing."),
        .init(name: "Session policy", state: .verified, note: "No live engine output for games that may involve another person."),
        .init(name: "Swift app and UI", state: .built, note: "Written without a Swift compiler; the CI workflow compiles it and runs the Swift and UI tests. Check the latest run."),
    ]
}
