import ChessCore
import EngineKit
import SwiftData
import SwiftUI

struct EngineManagerView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Query(sort: \BenchmarkRecord.date, order: .reverse) private var benchmarks: [BenchmarkRecord]
    @State private var benchmarking = false
    @State private var benchmarkStatus = ""

    var body: some View {
        List {
            ForEach(services.engines.descriptors) { d in
                Section(d.name) {
                    LabeledContent("Version", value: d.version)
                    LabeledContent("Type", value: d.kind.rawValue)
                    LabeledContent("License", value: d.license)
                    availabilityRow(d.availability)
                    Text(d.notes).font(.caption).foregroundStyle(.secondary)
                    if let id = d.engineID, d.availability == .available {
                        EngineConfigEditor(engine: id)
                        if let error = services.engines.startErrors[id] { Text(error).foregroundStyle(Theme.error).font(.caption) }
                    }
                    if d.id == "human" {
                        let limits = services.limits
                        Text("Runs on the CPU (C++ inference, verified against lc0). Engine threads now: \(limits.engineThreads).")
                            .font(.caption2).foregroundStyle(.secondary)
                    }
                }
            }
            Section("Benchmarks on this device") {
                Button(benchmarking ? "Running…" : "Run benchmarks") { Task { await runBenchmarks() } }
                    .disabled(benchmarking)
                if !benchmarkStatus.isEmpty { Text(benchmarkStatus).font(.caption) }
                if benchmarks.isEmpty {
                    Text("No measurements yet. Results are recorded on this device only.").font(.footnote).foregroundStyle(.secondary)
                }
                ForEach(benchmarks.prefix(30)) { b in
                    VStack(alignment: .leading) {
                        Text("\(b.name): \(String(format: "%.1f", b.value)) \(b.unit)").font(.subheadline)
                        Text("\(b.detail) · \(b.device) · \(b.date.formatted(date: .abbreviated, time: .shortened))")
                            .font(.caption2).foregroundStyle(.secondary)
                    }
                }
            }
        }
        .navigationTitle("Engines")
    }

    @ViewBuilder
    private func availabilityRow(_ a: EngineDescriptor.Availability) -> some View {
        switch a {
        case .available: StatusBadge(text: "Available", color: Theme.primary)
        case .missingData(let why): VStack(alignment: .leading) {
            StatusBadge(text: "Missing data", color: Theme.warning)
            Text(why).font(.caption)
        }
        case .unavailable(let why): VStack(alignment: .leading) {
            StatusBadge(text: "Unavailable", color: Theme.error)
            Text(why).font(.caption)
        }
        }
    }

    /// Measures, on this device: engine search speed, Maia inference time, move generation
    /// speed (perft) and board warping time. Nothing is estimated.
    private func runBenchmarks() async {
        benchmarking = true
        defer { benchmarking = false }
        let device = deviceName()
        let limits = services.limits
        for id in services.engines.availableEngines {
            benchmarkStatus = "\(id.displayName)…"
            guard let session = try? await services.engines.session(id), let game = try? ChessGame() else { continue }
            let started = Date()
            if let result = await session.search(game: game, limit: .depth(16)) {
                let seconds = Date().timeIntervalSince(started)
                context.insert(BenchmarkRecord(device: device, name: "\(id.displayName) depth 16", value: result.nps / 1000, unit: "knps",
                                               detail: String(format: "%.2f s, %d threads, %d MB hash", seconds, limits.engineThreads, limits.hashMB)))
            }
        }
        benchmarkStatus = "Maia…"
        if let net = services.maia(1500), let game = try? ChessGame() {
            let ms = await Task.detached { () -> Double in
                let start = Date()
                for _ in 0..<20 { _ = try? net.policy(for: game) }
                return Date().timeIntervalSince(start) * 1000 / 20
            }.value
            context.insert(BenchmarkRecord(device: device, name: "Maia 1500 inference", value: ms, unit: "ms/position", detail: "CPU, 20 runs"))
        }
        benchmarkStatus = "Move generation…"
        let perft = await Task.detached { () -> (Double, UInt64) in
            let start = Date()
            let nodes = (try? ChessGame.perft(depth: 5)) ?? 0
            return (Date().timeIntervalSince(start), nodes)
        }.value
        context.insert(BenchmarkRecord(device: device, name: "Perft 5 (start)", value: Double(perft.1) / max(perft.0, 1e-6) / 1e6,
                                       unit: "M nodes/s", detail: "\(perft.1) nodes (expected 4865609)"))
        benchmarkStatus = "Vision…"
        let warpMs = await Task.detached { () -> Double in
            var pixels = [UInt8](repeating: 128, count: 1280 * 720)
            for i in pixels.indices { pixels[i] = UInt8(truncatingIfNeeded: i &* 31) }
            let image = GrayImage(width: 1280, height: 720, pixels: pixels)
            let corners = BoardCorners(a8: .init(x: 300, y: 60), h8: .init(x: 980, y: 80), h1: .init(x: 1100, y: 690), a1: .init(x: 180, y: 680))
            let start = Date()
            for _ in 0..<20 {
                if let r = BoardVision.warp(image, corners: corners) { _ = SquareSnapshot(r) }
            }
            return Date().timeIntervalSince(start) * 1000 / 20
        }.value
        context.insert(BenchmarkRecord(device: device, name: "Board warp + descriptors", value: warpMs, unit: "ms/frame",
                                       detail: "1280x720 frame, 256 px board"))
        try? context.save()
        benchmarkStatus = "Done."
    }

    private func deviceName() -> String {
        var info = utsname()
        uname(&info)
        let machine = withUnsafeBytes(of: &info.machine) { raw in
            String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
        }
        return "\(machine), iOS \(UIDevice.current.systemVersion)"
    }
}

struct EngineConfigEditor: View {
    @Environment(AppServices.self) private var services
    let engine: EngineID

    var body: some View {
        let config = services.engines.config(engine)
        let binding = Binding(get: { services.engines.config(engine) }, set: { services.engines.update(engine, $0) })
        if engine == .rodent4 {
            Picker("Personality", selection: binding.rodentPersonality) {
                Text("Default").tag("---")
                ForEach(services.engines.rodentPersonalities, id: \.self) { Text($0).tag($0) }
            }
            if services.engines.rodentPersonalities.isEmpty {
                Text("Start Rodent once (e.g. in Analyze) to load its personality list.").font(.caption2).foregroundStyle(.secondary)
            }
        } else {
            Stepper("Skill level: \(config.skillLevel)", value: binding.skillLevel, in: 0...20)
        }
        Toggle("Limit strength (UCI_Elo)", isOn: binding.limitStrength)
        if config.limitStrength {
            Stepper("UCI_Elo: \(config.elo)", value: binding.elo, in: engine == .rodent4 ? 800...2800 : 1320...3190, step: 50)
            Text("The engine's own Elo scale, not a Chess.com, Lichess or FIDE rating.").font(.caption2).foregroundStyle(.secondary)
        }
        Stepper("Threads: \(config.threadsOverride.map(String.init) ?? "auto")",
                onIncrement: { var c = config; c.threadsOverride = min(16, (c.threadsOverride ?? services.limits.engineThreads) + 1); services.engines.update(engine, c) },
                onDecrement: {
                    var c = config
                    let next = (c.threadsOverride ?? services.limits.engineThreads) - 1
                    c.threadsOverride = next < 1 ? nil : next
                    services.engines.update(engine, c)
                })
        Stepper("Hash: \(config.hashOverrideMB.map { "\($0) MB" } ?? "auto")",
                onIncrement: { var c = config; c.hashOverrideMB = min(1024, (c.hashOverrideMB ?? services.limits.hashMB) * 2); services.engines.update(engine, c) },
                onDecrement: {
                    var c = config
                    let next = (c.hashOverrideMB ?? services.limits.hashMB) / 2
                    c.hashOverrideMB = next < 16 ? nil : next
                    services.engines.update(engine, c)
                })
    }
}
