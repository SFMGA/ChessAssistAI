import ChessCore
import ReplayKit
import SwiftData
import SwiftUI

/// Recording a game shown by another app via a ReplayKit broadcast. The extension only
/// recognises and records moves; analysis unlocks after the session is ended.
struct ScreenCaptureView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Query(sort: \RecognitionProfile.created, order: .reverse) private var profiles: [RecognitionProfile]
    @State private var selectedProfileID: UUID?
    @State private var state: AppGroup.CaptureState?
    @State private var finished = false
    @State private var board = BoardModel()
    @State private var analysis: AnalysisController?
    @State private var savedID: UUID?
    @State private var startFEN = ""

    private var capabilities: SessionCapabilities {
        SessionCapabilities.of(.screenCaptureRecording, source: .screenCapture, gameFinished: finished)
    }

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                HStack {
                    Image(systemName: "record.circle")
                    Text(capabilities.assistanceLabel).font(.footnote.weight(.semibold))
                    Spacer()
                }
                .padding(10)
                .background(Theme.elevated, in: RoundedRectangle(cornerRadius: 10))
                Text(capabilities.reason).font(.caption).foregroundStyle(.secondary)

                if AppGroup.container == nil {
                    Card {
                        Text("Record with iOS Screen Recording instead").font(.headline)
                        Text("This copy of the app was signed without a shared App Group, so the live recorder cannot pass moves back to the app. The result is the same this way:")
                            .font(.footnote)
                        Text("1. Start iOS Screen Recording in Control Center before the first move.\n2. Play the game in the other app.\n3. Stop the recording and import the video here.")
                            .font(.footnote)
                        NavigationLink("Import a screen recording") { VideoImportView() }
                            .buttonStyle(.borderedProminent)
                            .accessibilityIdentifier("importScreenRecording")
                        Text("For the live recorder, sign the app and its extension with a profile that includes an App Group (looked for \(AppGroup.configuredIdentifier) and the groups in the profile).")
                            .font(.caption).foregroundStyle(.secondary)
                    }
                } else if !finished {
                    setupCard
                }

                if let state {
                    Card {
                        Text(state.status).font(.subheadline)
                        Text("Last update \(state.updated.formatted(date: .omitted, time: .standard)) · \(state.moves.count) moves")
                            .font(.caption).foregroundStyle(.secondary)
                    }
                }
                BoardView(model: board)
                Card {
                    Text("Moves").font(.headline)
                    Text(board.sanHistory.isEmpty ? "No moves yet" : board.numberedMoves)
                        .font(.system(.body, design: .monospaced)).textSelection(.enabled)
                }
                if finished, capabilities.postGameAnalysis, let analysis {
                    GameControlsRow(board: board)
                    AnalysisLinesView(analysis: analysis, board: board)
                } else {
                    Button("End session") { endSession() }
                        .buttonStyle(.borderedProminent)
                }
                if savedID != nil { Text("Saved to Game history.").font(.caption).foregroundStyle(Theme.primary) }
            }
            .padding()
        }
        .navigationTitle("Screen capture")
        .task { await poll() }
        .onAppear { if analysis == nil { analysis = AnalysisController(services: services) } }
        .onChange(of: board.revision) { _, _ in if finished { analysis?.positionChanged(board) } }
    }

    private var setupCard: some View {
        Card {
            Text("1. Board style").font(.headline)
            let digital = profiles.filter { $0.kind == "digital" }
            if digital.isEmpty {
                Text("Create a board profile first: Analyze › Import screenshot › learn from a start-position screenshot of the app you will capture.")
                    .font(.footnote)
            } else {
                Picker("Profile", selection: $selectedProfileID) {
                    ForEach(digital) { Text($0.name).tag(Optional($0.id)) }
                }
            }
            TextField("Start position FEN (empty = standard)", text: $startFEN)
                .font(.system(.footnote, design: .monospaced))
                .autocorrectionDisabled()
                .textInputAutocapitalization(.never)
            Button("Prepare capture") { prepare() }.buttonStyle(.bordered).disabled(digital.isEmpty)
            Text("2. Start the broadcast").font(.headline)
            Text("Tap the button below and choose “Chess Assist AI Capture”. Then switch to the other app at the start of the game. Stop the broadcast from Control Center when the game ends.")
                .font(.footnote)
            BroadcastPicker()
                .frame(width: 60, height: 60)
        }
    }

    private func prepare() {
        let profile = profiles.first { $0.id == selectedProfileID } ?? profiles.first { $0.kind == "digital" }
        let request = AppGroup.CaptureRequest(profileImage: profile?.calibrationImage,
                                              startFEN: startFEN.trimmingCharacters(in: .whitespacesAndNewlines),
                                              framesPerSecond: max(2, min(10, services.limits.framesPerSecond)))
        AppGroup.write(request, to: AppGroup.requestURL)
    }

    private func poll() async {
        while !Task.isCancelled && !finished {
            if let s = AppGroup.read(AppGroup.CaptureState.self, from: AppGroup.stateURL), s != state {
                state = s
                if !s.pgn.isEmpty, s.pgn != board.pgn, let game = try? ChessGame(pgn: s.pgn) {
                    board.replace(with: game)
                }
                if s.finished { endSession() }
            }
            try? await Task.sleep(nanoseconds: 500_000_000)
        }
    }

    private func endSession() {
        guard !finished else { return }
        finished = true
        board.interactive = true
        guard savedID == nil, !board.sanHistory.isEmpty else { return }
        let opening = services.openings?.classify(board.game)
        let record = GameRecord(white: "White", black: "Black", result: board.result, pgn: board.pgn,
                                sessionTypeRaw: SessionType.screenCaptureRecording.rawValue, source: "Screen capture",
                                eco: opening?.eco ?? "", openingName: opening?.name ?? "", plyCount: board.sanHistory.count,
                                userIsWhite: nil)
        context.insert(record)
        try? context.save()
        savedID = record.id
        analysis?.positionChanged(board)
    }
}

/// System broadcast picker limited to the app's own extension.
struct BroadcastPicker: UIViewRepresentable {
    func makeUIView(context: Context) -> RPSystemBroadcastPickerView {
        let picker = RPSystemBroadcastPickerView(frame: CGRect(x: 0, y: 0, width: 60, height: 60))
        picker.preferredExtension = (Bundle.main.bundleIdentifier ?? "") + ".BroadcastExtension"
        picker.showsMicrophoneButton = false
        return picker
    }

    func updateUIView(_ uiView: RPSystemBroadcastPickerView, context: Context) {}
}
