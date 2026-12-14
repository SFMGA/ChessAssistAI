import ChessCore
import EngineKit
import Foundation
import Observation

/// Per-engine options the user can change.
struct EngineConfig: Codable, Equatable {
    var skillLevel: Int = 20             // Stockfish "Skill Level" 0...20
    var limitStrength = false            // UCI_LimitStrength
    var elo = 1800                       // UCI_Elo (the engine's own scale)
    var rodentPersonality = "---"        // Rodent "Personality" combo value
    var threadsOverride: Int?            // nil = from the performance profile
    var hashOverrideMB: Int?
}

/// Owns the running engine sessions and applies configuration.
@MainActor
@Observable
final class EngineManager {
    private let resources: ResourceLocations
    private let settings: AppSettings
    private let performance: PerformanceMonitor
    private var sessions: [EngineID: EngineSession] = [:]
    private(set) var startErrors: [EngineID: String] = [:]
    private(set) var configs: [EngineID: EngineConfig] = [:]
    private(set) var rodentPersonalities: [String] = []

    init(resources: ResourceLocations, settings: AppSettings, performance: PerformanceMonitor) {
        self.resources = resources
        self.settings = settings
        self.performance = performance
        for id in EngineID.allCases {
            if let data = UserDefaults.standard.data(forKey: "engineConfig.\(id.rawValue)"),
               let config = try? JSONDecoder().decode(EngineConfig.self, from: data) {
                configs[id] = config
            } else {
                configs[id] = EngineConfig()
            }
        }
    }

    var descriptors: [EngineDescriptor] {
        EngineCatalog.descriptors(netsDirectory: resources.netsDirectory, rodentDirectory: resources.rodentDirectory,
                                  maiaDirectory: resources.maiaDirectory)
    }

    func descriptor(for id: EngineID) -> EngineDescriptor? { descriptors.first { $0.engineID == id } }

    func isAvailable(_ id: EngineID) -> Bool { descriptor(for: id)?.availability == .available }

    var availableEngines: [EngineID] { EngineID.allCases.filter(isAvailable) }

    func config(_ id: EngineID) -> EngineConfig { configs[id] ?? EngineConfig() }

    func update(_ id: EngineID, _ config: EngineConfig) {
        configs[id] = config
        if let data = try? JSONEncoder().encode(config) { UserDefaults.standard.set(data, forKey: "engineConfig.\(id.rawValue)") }
        if let session = sessions[id] {
            Task { await apply(config, to: session, id: id) }
        }
    }

    /// Returns a started session, starting the engine if needed.
    func session(_ id: EngineID) async throws -> EngineSession {
        if let s = sessions[id], await s.isRunning { return s }
        guard isAvailable(id) else {
            throw EngineError.startFailed(descriptor(for: id).map { "\($0.name): \($0.availability)" } ?? "unknown engine")
        }
        let dataPath: String
        switch id {
        case .rodent4: dataPath = resources.rodentDirectory?.path ?? ""
        default: dataPath = resources.netsDirectory?.path ?? ""
        }
        let session = EngineSession(engine: id)
        do {
            try await session.start(dataPath: dataPath)
        } catch {
            startErrors[id] = "\(error)"
            throw error
        }
        startErrors[id] = nil
        sessions[id] = session
        if id == .rodent4, let option = await session.option(named: "Personality") {
            rodentPersonalities = option.vars.filter { $0 != "---" }
        }
        await apply(config(id), to: session, id: id)
        return session
    }

    func runningSession(_ id: EngineID) -> EngineSession? { sessions[id] }

    private func apply(_ config: EngineConfig, to session: EngineSession, id: EngineID) async {
        let limits = performance.limits(for: settings.performanceProfile, settings: settings)
        await session.setOption("Threads", value: "\(config.threadsOverride ?? limits.engineThreads)")
        await session.setOption("Hash", value: "\(config.hashOverrideMB ?? limits.hashMB)")
        switch id {
        case .stockfish18, .stockfish19:
            await session.setOption("Skill Level", value: "\(max(0, min(20, config.skillLevel)))")
            await session.setOption("UCI_LimitStrength", value: config.limitStrength ? "true" : "false")
            if config.limitStrength, let option = await session.option(named: "UCI_Elo") {
                let low = Int(option.min ?? 0), high = Int(option.max ?? 4000)
                await session.setOption("UCI_Elo", value: "\(max(low, min(high, config.elo)))")
            }
        case .rodent4:
            await session.setOption("UseBook", value: "false")
            await session.setOption("Personality", value: config.rodentPersonality)
            await session.setOption("UCI_LimitStrength", value: config.limitStrength ? "true" : "false")
            if config.limitStrength { await session.setOption("UCI_Elo", value: "\(max(800, min(2800, config.elo)))") }
        }
        try? await session.synchronize()
    }

    /// Re-applies thread and hash limits (after a profile or thermal change).
    func refreshLimits() {
        for (id, session) in sessions {
            Task { await apply(config(id), to: session, id: id) }
        }
    }

    func shutdown(_ id: EngineID) async {
        guard let s = sessions[id] else { return }
        await s.shutdown()
        sessions[id] = nil
    }

    func shutdownAll() async {
        for id in Array(sessions.keys) { await shutdown(id) }
    }
}
