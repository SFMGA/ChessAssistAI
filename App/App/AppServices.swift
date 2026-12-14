import ChessCore
import EngineKit
import Foundation
import Observation

/// Locations of bundled and generated data.
struct ResourceLocations {
    let netsDirectory: URL?
    let maiaDirectory: URL?
    let rodentDirectory: URL?   // writable copy in Application Support
    let ecoFile: URL?
    let booksDirectory: URL

    static func make() -> ResourceLocations {
        let fm = FileManager.default
        let support = (try? fm.url(for: .applicationSupportDirectory, in: .userDomainMask, appropriateFor: nil, create: true))
            ?? fm.temporaryDirectory
        let books = support.appendingPathComponent("Books", isDirectory: true)
        try? fm.createDirectory(at: books, withIntermediateDirectories: true)

        // Rodent may write to its personality folder, so it runs from a writable copy.
        var rodent: URL?
        if let bundled = Bundle.main.url(forResource: "Rodent", withExtension: nil) {
            let copy = support.appendingPathComponent("Rodent", isDirectory: true)
            if !fm.fileExists(atPath: copy.appendingPathComponent("personalities/basic.ini").path) {
                try? fm.removeItem(at: copy)
                try? fm.copyItem(at: bundled, to: copy)
            }
            rodent = fm.fileExists(atPath: copy.path) ? copy : nil
        }
        return ResourceLocations(
            netsDirectory: Bundle.main.url(forResource: "Nets", withExtension: nil),
            maiaDirectory: Bundle.main.url(forResource: "Maia", withExtension: nil),
            rodentDirectory: rodent,
            ecoFile: Bundle.main.url(forResource: "eco", withExtension: "tsv", subdirectory: "Openings")
                ?? Bundle.main.url(forResource: "eco", withExtension: "tsv"),
            booksDirectory: books)
    }
}

/// Shared services for the whole app.
@MainActor
@Observable
final class AppServices {
    let resources: ResourceLocations
    let settings: AppSettings
    let performance: PerformanceMonitor
    let engines: EngineManager
    private(set) var openings: OpeningClassifier?
    private(set) var openingsError: String?
    private var maiaCache: [Int: MaiaNetwork] = [:]
    private(set) var maiaErrors: [Int: String] = [:]
    private var bookCache: [String: OpeningBook] = [:]

    init() {
        let resources = ResourceLocations.make()
        let settings = AppSettings()
        let performance = PerformanceMonitor()
        self.resources = resources
        self.settings = settings
        self.performance = performance
        engines = EngineManager(resources: resources, settings: settings, performance: performance)
        if let url = resources.ecoFile, let text = try? String(contentsOf: url, encoding: .utf8) {
            do { openings = try OpeningClassifier(tsv: text) } catch { openingsError = "\(error)" }
        } else {
            openingsError = "eco.tsv is missing from the app bundle"
        }
    }

    /// Loads (once) the Maia model for a validated rating band.
    func maia(_ rating: Int) -> MaiaNetwork? {
        if let net = maiaCache[rating] { return net }
        guard HumanEngine.validatedRatings.contains(rating), let dir = resources.maiaDirectory else { return nil }
        do {
            let net = try MaiaNetwork(url: dir.appendingPathComponent("maia-\(rating).pb.gz"), rating: rating)
            maiaCache[rating] = net
            return net
        } catch {
            maiaErrors[rating] = "\(error)"
            return nil
        }
    }

    func book(_ record: BookRecord) -> OpeningBook? {
        if let b = bookCache[record.fileName] { return b }
        let url = resources.booksDirectory.appendingPathComponent(record.fileName)
        guard let b = try? OpeningBook(url: url) else { return nil }
        bookCache[record.fileName] = b
        return b
    }

    func forgetBook(_ fileName: String) {
        bookCache[fileName] = nil
    }

    var limits: ResourceLimits { performance.limits(for: settings.performanceProfile, settings: settings) }
}
