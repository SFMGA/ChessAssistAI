import ChessCore
import SwiftUI

/// Live tab: choose a session type; each type shows exactly what assistance it allows.
struct LiveHomeView: View {
    @Environment(AppServices.self) private var services

    private let liveTypes: [(SessionType, InputSource, String)] = [
        (.physicalBoardRecording, .camera, "camera.viewfinder"),
        (.physicalBoardTraining, .camera, "graduationcap"),
        (.screenCaptureRecording, .screenCapture, "rectangle.dashed.badge.record"),
        (.importedMediaReview, .importedVideo, "film"),
    ]

    var body: some View {
        NavigationStack {
            List {
                Section {
                    Text("Fair play: engine help during a game against another person breaks the rules of chess sites and over-the-board events. Recording sessions never show engine output while the game runs; assisted training needs both players' agreement.")
                        .font(.footnote)
                }
                Section("Sessions") {
                    ForEach(liveTypes, id: \.0) { type, source, icon in
                        let caps = SessionCapabilities.of(type, source: source, gameFinished: false)
                        NavigationLink {
                            destination(for: type)
                        } label: {
                            VStack(alignment: .leading, spacing: 4) {
                                Label(type.title, systemImage: icon).font(.headline)
                                Text(caps.assistanceLabel).font(.caption).foregroundStyle(caps.liveEngineAnalysis ? Theme.warning : .secondary)
                                if !caps.reason.isEmpty { Text(caps.reason).font(.caption2).foregroundStyle(.secondary) }
                            }
                        }
                        .accessibilityIdentifier("live-\(type.rawValue)")
                    }
                }
            }
            .navigationTitle("Live")
        }
    }

    @ViewBuilder
    private func destination(for type: SessionType) -> some View {
        switch type {
        case .physicalBoardRecording, .physicalBoardTraining:
            if type == .physicalBoardTraining {
                TrainingConsentGate { CameraLiveView(sessionType: type) }
            } else {
                CameraLiveView(sessionType: type)
            }
        case .screenCaptureRecording:
            ScreenCaptureView()
        default:
            VideoImportView()
        }
    }
}

/// Assisted training on a physical board requires an explicit statement that the game is
/// a training game agreed by both players.
struct TrainingConsentGate<Content: View>: View {
    @State private var confirmed = false
    @ViewBuilder let content: () -> Content

    var body: some View {
        if confirmed {
            content()
        } else {
            VStack(spacing: 16) {
                Image(systemName: "person.2.badge.gearshape").font(.largeTitle)
                Text("Assisted training game").font(.title3.weight(.semibold))
                Text("Engine analysis will be visible during this game. Use this only for training games where both players know and agree. For competitive games, use “Physical board — recording only”.")
                    .multilineTextAlignment(.center)
                Button("Both players agree — continue") { confirmed = true }
                    .buttonStyle(.borderedProminent)
            }
            .padding()
        }
    }
}
