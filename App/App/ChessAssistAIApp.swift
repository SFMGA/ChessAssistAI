import ChessCore
import EngineKit
import SwiftData
import SwiftUI

@main
struct ChessAssistAIApp: App {
    @State private var services = AppServices()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            RootView()
                .environment(services)
        }
        .modelContainer(for: PersistenceSchema.models)
        .onChange(of: scenePhase) { _, phase in
            // Free engine memory and CPU when the app leaves the foreground.
            if phase == .background { Task { await services.engines.shutdownAll() } }
        }
    }
}

enum AppTab: Hashable {
    case home, live, play, analyze, more
}

struct RootView: View {
    @Environment(AppServices.self) private var services
    @State private var selectedTab: AppTab = .home

    var body: some View {
        TabView(selection: $selectedTab) {
            HomeView(selectedTab: $selectedTab)
                .tabItem { Label("Home", systemImage: "house") }
                .tag(AppTab.home)
            LiveHomeView()
                .tabItem { Label("Live", systemImage: "camera.viewfinder") }
                .tag(AppTab.live)
            PlayView()
                .tabItem { Label("Play", systemImage: "checkerboard.rectangle") }
                .tag(AppTab.play)
            AnalyzeView()
                .tabItem { Label("Analyze", systemImage: "magnifyingglass") }
                .tag(AppTab.analyze)
            MoreView()
                .tabItem { Label("More", systemImage: "ellipsis.circle") }
                .tag(AppTab.more)
        }
        .tint(Theme.primary)
        .onChange(of: services.performance.thermalState) { _, _ in services.engines.refreshLimits() }
    }
}

struct HomeView: View {
    @Environment(AppServices.self) private var services
    @Binding var selectedTab: AppTab
    @Query(sort: \GameRecord.date, order: .reverse) private var games: [GameRecord]
    @Query private var exercises: [ExerciseRecord]

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 16) {
                    Card {
                        Text("Chess Assist AI").font(.title2.bold())
                        Text("Built to think like a real human, not just calculate like a machine.").foregroundStyle(.secondary)
                        LabeledContent("Default engine", value: services.settings.defaultEngine.displayName)
                        LabeledContent("Training opponent", value: "Human AI \(services.settings.trainingRating) · \(services.settings.trainingPersonality.name)")
                    }
                    HStack(spacing: 12) {
                        quickButton("Offline game", "play.fill") { selectedTab = .play }
                        quickButton("Live camera", "camera.viewfinder") { selectedTab = .live }
                    }
                    HStack(spacing: 12) {
                        quickButton("Analyze", "magnifyingglass") { selectedTab = .analyze }
                        quickButton("Import board", "photo") { selectedTab = .analyze }
                    }
                    Card {
                        Text("Statistics").font(.headline)
                        let reviewed = games.filter { $0.reviewedAt != nil }.count
                        LabeledContent("Games stored", value: "\(games.count)")
                        LabeledContent("Games reviewed", value: "\(reviewed)")
                        LabeledContent("Exercises solved", value: "\(exercises.filter(\.solved).count) of \(exercises.count)")
                    }
                    Card {
                        Text("Recent games").font(.headline)
                        if games.isEmpty { Text("No games yet.").foregroundStyle(.secondary) }
                        ForEach(games.prefix(5)) { g in
                            Text("\(g.white) – \(g.black)  \(g.result)  ·  \(g.date.formatted(date: .abbreviated, time: .omitted))")
                                .font(.footnote)
                        }
                    }
                }
                .padding()
            }
            .background(Theme.background)
            .navigationTitle("Home")
        }
    }

    private func quickButton(_ title: String, _ icon: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Label(title, systemImage: icon)
                .font(.headline)
                .frame(maxWidth: .infinity)
                .padding(.vertical, 18)
        }
        .buttonStyle(.plain)
        .foregroundStyle(Theme.text)
        .background(Theme.surface, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
        .accessibilityIdentifier("home-\(title)")
    }
}
