import Charts
import ChessCore
import EngineKit
import SwiftData
import SwiftUI

struct GameHistoryView: View {
    @Query(sort: \GameRecord.date, order: .reverse) private var games: [GameRecord]
    @Environment(\.modelContext) private var context

    var body: some View {
        List {
            if games.isEmpty {
                Text("Finished games, recorded sessions and imports appear here.").foregroundStyle(.secondary)
            }
            ForEach(games) { game in
                NavigationLink {
                    ReviewView(record: game)
                } label: {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("\(game.white) – \(game.black)  \(game.result)").font(.subheadline.weight(.semibold))
                        Text("\(game.date.formatted(date: .abbreviated, time: .shortened)) · \(game.source) · \(game.plyCount) plies"
                             + (game.openingName.isEmpty ? "" : " · \(game.eco) \(game.openingName)"))
                            .font(.caption).foregroundStyle(.secondary)
                        if game.reviewedAt != nil { StatusBadge(text: "Reviewed", color: Theme.primary) }
                    }
                }
            }
            .onDelete { offsets in
                for i in offsets { context.delete(games[i]) }
                try? context.save()
            }
        }
        .navigationTitle("Game history")
    }
}

struct ReviewView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Bindable var record: GameRecord
    @State private var controller: ReviewController?
    @State private var board = BoardModel()
    @State private var selectedPly: Int?

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                Card {
                    Text("\(record.white) – \(record.black)  \(record.result)").font(.headline)
                    if !record.openingName.isEmpty { Text("\(record.eco) \(record.openingName)").font(.caption) }
                    Picker("You played", selection: $record.userIsWhite) {
                        Text("Not me").tag(Bool?.none)
                        Text("White").tag(Bool?.some(true))
                        Text("Black").tag(Bool?.some(false))
                    }
                    .pickerStyle(.segmented)
                }
                if let controller { reviewControls(controller) }
                BoardView(model: board)
                GameControlsRow(board: board)
                if let result = controller?.result {
                    summary(result)
                    graph(result)
                    moveList(result)
                }
            }
            .padding()
        }
        .navigationTitle("Review")
        .onAppear {
            if controller == nil {
                let c = ReviewController(services: services)
                c.load(record)
                controller = c
            }
            if let game = try? ChessGame(pgn: record.pgn) {
                board.replace(with: game)
            }
        }
    }

    @ViewBuilder
    private func reviewControls(_ controller: ReviewController) -> some View {
        Card {
            HStack {
                Picker("Engine", selection: Binding(get: { controller.engine }, set: { controller.engine = $0 })) {
                    ForEach(services.engines.availableEngines) { Text($0.displayName).tag($0) }
                }
                Stepper("Depth \(controller.depth)", value: Binding(get: { controller.depth }, set: { controller.depth = $0 }), in: 8...30)
            }
            if controller.running {
                ProgressView(value: controller.progress)
                Button("Cancel") { controller.cancel() }
            } else {
                Button(controller.result == nil ? "Run game review" : "Run again") { controller.review(record, context: context) }
                    .buttonStyle(.borderedProminent)
                    .disabled(services.engines.availableEngines.isEmpty)
                    .accessibilityIdentifier("runReview")
            }
            if let error = controller.error { Text(error).foregroundStyle(Theme.error).font(.footnote) }
            Text("Classifications use win-probability loss from engine analysis. Definitions: More › About review.")
                .font(.caption2).foregroundStyle(.secondary)
        }
    }

    private func summary(_ result: ReviewResult) -> some View {
        Card {
            Text("Summary").font(.headline)
            HStack(alignment: .top) {
                sideSummary("White", result.white)
                Divider()
                sideSummary("Black", result.black)
            }
        }
    }

    private func sideSummary(_ title: String, _ side: ReviewResult.Side) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.subheadline.weight(.semibold))
            Text(String(format: "Accuracy %.1f%%", side.accuracy))
            Text(String(format: "Avg. centipawn loss %.0f", side.averageCpLoss)).font(.caption)
            ForEach(["Book", "Best", "Excellent", "Good", "Inaccuracy", "Mistake", "Blunder", "Missed opportunity"], id: \.self) { name in
                if let count = side.counts[name], count > 0 {
                    HStack { Text(name).font(.caption); Spacer(); Text("\(count)").font(.caption.monospacedDigit()) }
                }
            }
            let names = ["Opening", "Middlegame", "Endgame"]
            ForEach(0..<min(3, side.phases.count), id: \.self) { i in
                if side.phases[i].accuracy >= 0 {
                    Text(String(format: "%@ %.0f%% (%d)", names[i], side.phases[i].accuracy, side.phases[i].moves)).font(.caption2)
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    private func graph(_ result: ReviewResult) -> some View {
        Card {
            Text("Evaluation (White's winning chances)").font(.headline)
            Chart {
                ForEach(Array(result.graph.enumerated()), id: \.offset) { item in
                    if let value = item.element {
                        LineMark(x: .value("Ply", item.offset), y: .value("White %", value))
                    }
                }
                ForEach(result.critical.prefix(5), id: \.self) { ply in
                    RuleMark(x: .value("Critical", ply + 1)).foregroundStyle(Theme.error.opacity(0.5))
                }
            }
            .chartYScale(domain: 0...100)
            .frame(height: 160)
        }
    }

    private func moveList(_ result: ReviewResult) -> some View {
        Card {
            Text("Moves").font(.headline)
            ForEach(result.moves) { move in
                Button {
                    selectedPly = move.ply
                    show(ply: move.ply + 1)
                } label: {
                    VStack(alignment: .leading, spacing: 2) {
                        HStack {
                            Text("\(move.ply / 2 + 1)\(move.white ? "." : "...") \(move.san)")
                                .font(.system(.body, design: .monospaced))
                            Spacer()
                            StatusBadge(text: move.class, color: color(for: move.class))
                        }
                        if selectedPly == move.ply, !move.explanation.isEmpty {
                            Text(move.explanation).font(.caption).foregroundStyle(.secondary).multilineTextAlignment(.leading)
                        }
                    }
                }
                .buttonStyle(.plain)
            }
        }
    }

    private func show(ply: Int) {
        guard let game = try? ChessGame(pgn: record.pgn) else { return }
        while game.plyCount > ply { game.undo() }
        board.replace(with: game)
    }

    private func color(for moveClass: String) -> Color {
        switch moveClass {
        case "Best", "Excellent": return Theme.primary
        case "Good", "Book": return Theme.secondary
        case "Inaccuracy": return Theme.warning
        case "Mistake", "Blunder", "Missed opportunity": return Theme.error
        default: return .gray
        }
    }
}
