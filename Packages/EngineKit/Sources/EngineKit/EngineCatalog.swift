import ChessCore
import Foundation

/// Every engine the app knows about, with its real availability in this build.
public struct EngineDescriptor: Identifiable, Sendable {
    public enum Kind: String, Sendable {
        case neuralHuman = "Human-like neural network"
        case uci = "UCI search engine"
    }
    public enum Availability: Sendable, Equatable {
        case available
        case missingData(String)   // compiled in, but required files are not bundled
        case unavailable(String)   // not part of this build
    }

    public let id: String
    public let name: String
    public let version: String
    public let kind: Kind
    public let license: String
    public let availability: Availability
    public let engineID: EngineID?
    public let notes: String
}

public enum EngineCatalog {
    /// Builds the list for the given resource locations.
    public static func descriptors(netsDirectory: URL?, rodentDirectory: URL?, maiaDirectory: URL?) -> [EngineDescriptor] {
        let fm = FileManager.default
        func netsPresent(_ names: [String]) -> Bool {
            guard let dir = netsDirectory else { return false }
            return names.allSatisfy { fm.fileExists(atPath: dir.appendingPathComponent($0).path) }
        }
        let maiaCount = maiaDirectory.map { dir in
            HumanEngine.validatedRatings.filter { fm.fileExists(atPath: dir.appendingPathComponent("maia-\($0).pb.gz").path) }.count
        } ?? 0

        var list: [EngineDescriptor] = []
        list.append(EngineDescriptor(
            id: "human", name: "Chess Assist Human AI", version: "Maia 1 (1100-1900)", kind: .neuralHuman, license: "GPL-3.0 (Maia weights)",
            availability: maiaCount == 9 ? .available : .missingData("\(maiaCount) of 9 Maia models found"),
            engineID: nil,
            notes: "Predicts the moves of Lichess players rated 1100-1900. Other ratings have no validated model."))
        list.append(EngineDescriptor(
            id: "sf18", name: "Stockfish 18", version: "sf_18", kind: .uci, license: "GPL-3.0",
            availability: !EngineID.stockfish18.isCompiledIn ? .unavailable("Not compiled into this build")
                : netsPresent(SupportedNets.stockfish18) ? .available
                : .missingData("NNUE files missing: \(SupportedNets.stockfish18.joined(separator: ", "))"),
            engineID: .stockfish18, notes: "NNUE, MultiPV, depth/node/time limits, threads, hash."))
        list.append(EngineDescriptor(
            id: "sf19", name: "Stockfish 19", version: "sf_19", kind: .uci, license: "GPL-3.0",
            availability: !EngineID.stockfish19.isCompiledIn ? .unavailable("Not compiled into this build")
                : netsPresent(SupportedNets.stockfish19) ? .available
                : .missingData("NNUE file missing: \(SupportedNets.stockfish19.joined(separator: ", "))"),
            engineID: .stockfish19, notes: "Runs alongside Stockfish 18 for comparisons."))
        let rodentOK = rodentDirectory.map { fm.fileExists(atPath: $0.appendingPathComponent("personalities/basic.ini").path) } ?? false
        list.append(EngineDescriptor(
            id: "rodent", name: "Rodent IV", version: "0.33 (nescitus/rodent-iv)", kind: .uci, license: "GPL-3.0",
            availability: !EngineID.rodent4.isCompiledIn ? .unavailable("Not compiled into this build")
                : rodentOK ? .available : .missingData("personalities folder missing"),
            engineID: .rodent4, notes: "Personality files change piece values, king safety, pawn structure and style."))
        list.append(EngineDescriptor(
            id: "komodo", name: "Komodo Dragon 3.3", version: "—", kind: .uci, license: "Proprietary",
            availability: .unavailable("Proprietary engine: no license to distribute it in an iOS app, and no iOS build exists."),
            engineID: nil, notes: "The adapter is not active. A licensed build would plug into the same UCI session."))
        return list
    }
}

/// NNUE file names each Stockfish version loads by default (from evaluate.h of the tag).
public enum SupportedNets {
    public static let stockfish18 = ["nn-c288c895ea92.nnue", "nn-37f18f62d772.nnue"]
    public static let stockfish19 = ["nn-1a298aa575a0.nnue"]
}
