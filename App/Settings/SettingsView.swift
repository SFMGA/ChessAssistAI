import ChessCore
import EngineKit
import SwiftData
import SwiftUI
import UniformTypeIdentifiers

struct SettingsView: View {
    @Environment(AppServices.self) private var services

    var body: some View {
        @Bindable var settings = services.settings
        let limits = services.limits
        Form {
            Section("Player") {
                TextField("Your name (used in PGN tags)", text: $settings.playerName)
                Picker("Training rating (Lichess)", selection: $settings.trainingRating) {
                    ForEach(HumanEngine.validatedRatings, id: \.self) { Text("\($0)").tag($0) }
                }
                Picker("Training personality", selection: $settings.trainingPersonality) {
                    ForEach(Personality.allCases) { Text($0.name).tag($0) }
                }
            }
            Section("Board") {
                Picker("Board theme", selection: $settings.boardTheme) { ForEach(BoardTheme.allCases) { Text($0.name).tag($0) } }
                Picker("Pieces", selection: $settings.pieceStyle) { ForEach(PieceStyle.allCases) { Text($0.name).tag($0) } }
                Toggle("Highlight last move", isOn: $settings.highlightLastMove)
                Toggle("Evaluation bar", isOn: $settings.showEvaluationBar)
                Toggle("Analysis overlay on in Play vs AI", isOn: $settings.playOverlayOn)
            }
            Section("Analysis arrows") {
                ColorPicker("Arrow colour", selection: Binding(
                    get: { settings.arrowColor },
                    set: { color in
                        let ui = UIColor(color)
                        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
                        ui.getRed(&r, green: &g, blue: &b, alpha: &a)
                        settings.arrowColorHex = (Int(r * 255) << 16) | (Int(g * 255) << 8) | Int(b * 255)
                    }), supportsOpacity: false)
                VStack(alignment: .leading) {
                    Text("Thickness")
                    Slider(value: $settings.arrowThickness, in: 0.05...0.35)
                }
                VStack(alignment: .leading) {
                    Text("Opacity")
                    Slider(value: $settings.arrowOpacity, in: 0.1...1)
                }
                Stepper("Arrows shown: \(settings.arrowCount)", value: $settings.arrowCount, in: 0...5)
            }
            Section("Engines") {
                Picker("Default engine", selection: $settings.defaultEngine) {
                    ForEach(EngineID.allCases) { Text($0.displayName).tag($0) }
                }
            }
            Section("Performance") {
                Picker("Profile", selection: $settings.performanceProfile) {
                    ForEach(PerformanceProfile.allCases) { Text($0.name).tag($0) }
                }
                .onChange(of: settings.performanceProfile) { _, _ in services.engines.refreshLimits() }
                Text(settings.performanceProfile.summary).font(.caption).foregroundStyle(.secondary)
                if settings.performanceProfile == .custom {
                    Stepper("Threads: \(settings.customThreads)", value: $settings.customThreads, in: 1...8)
                    Stepper("Hash: \(settings.customHashMB) MB", value: $settings.customHashMB, in: 16...1024, step: 16)
                    Stepper("Camera frames analysed per second: \(settings.customFramesPerSecond)", value: $settings.customFramesPerSecond, in: 1...30)
                }
                LabeledContent("Now in use", value: "\(limits.engineThreads) threads · \(limits.hashMB) MB · \(limits.framesPerSecond) fps")
                LabeledContent("Device temperature", value: services.performance.thermalDescription)
                if services.performance.batteryLevel >= 0 {
                    LabeledContent("Battery", value: "\(Int(services.performance.batteryLevel * 100))%")
                }
                if let reason = limits.throttledReason { Text(reason).font(.caption).foregroundStyle(Theme.warning) }
            }
            Section {
                NavigationLink("Data and privacy") { DataPrivacyView() }
            }
        }
        .navigationTitle("Settings")
    }
}

/// Backup / restore / deletion of everything the app stores.
struct DataPrivacyView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @State private var exporting = false
    @State private var importing = false
    @State private var backup: BackupDocument?
    @State private var confirmDelete = false
    @State private var message = ""

    var body: some View {
        Form {
            Section("Privacy") {
                Text("All processing runs on this device. The app sends nothing over the network: no accounts, no telemetry, no uploading of camera frames or screenshots. Camera frames are processed in memory and not stored. The app keeps no credentials, so it has nothing to put in the Keychain.")
                    .font(.footnote)
            }
            Section("Backup") {
                Button("Export backup (games, profiles, exercises, settings)") {
                    backup = BackupDocument(data: (try? BackupService.export(context: context, settings: services.settings)) ?? Data())
                    exporting = true
                }
                Button("Restore from backup") { importing = true }
                if !message.isEmpty { Text(message).font(.footnote) }
            }
            Section("Delete") {
                Button("Delete all data", role: .destructive) { confirmDelete = true }
            }
        }
        .navigationTitle("Data and privacy")
        .fileExporter(isPresented: $exporting, document: backup, contentType: .json, defaultFilename: "ChessAssistAI-backup") { result in
            if case .failure(let error) = result { message = "\(error)" } else { message = "Backup exported." }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.json]) { result in
            guard case .success(let url) = result else { return }
            let access = url.startAccessingSecurityScopedResource()
            defer { if access { url.stopAccessingSecurityScopedResource() } }
            do {
                let data = try Data(contentsOf: url)
                let count = try BackupService.restore(data, context: context, settings: services.settings)
                message = "Restored \(count) records."
            } catch {
                message = "Restore failed: \(error)"
            }
        }
        .confirmationDialog("Delete every game, profile, exercise, book and setting?", isPresented: $confirmDelete, titleVisibility: .visible) {
            Button("Delete everything", role: .destructive) {
                BackupService.deleteAll(context: context, booksDirectory: services.resources.booksDirectory)
                message = "All data deleted."
            }
        }
    }
}

struct BackupDocument: FileDocument {
    static var readableContentTypes: [UTType] { [.json] }
    var data: Data

    init(data: Data) {
        self.data = data
    }

    init(configuration: ReadConfiguration) throws {
        data = configuration.file.regularFileContents ?? Data()
    }

    func fileWrapper(configuration: WriteConfiguration) throws -> FileWrapper {
        FileWrapper(regularFileWithContents: data)
    }
}
