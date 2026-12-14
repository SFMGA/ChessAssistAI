import ChessCore
import EngineKit
import SwiftData
import SwiftUI

struct MoreView: View {
    var body: some View {
        NavigationStack {
            List {
                Section("Improve") {
                    NavigationLink { CoachView() } label: { Label("Coach and training", systemImage: "graduationcap") }
                    NavigationLink { GameHistoryView() } label: { Label("Game history and review", systemImage: "list.bullet.rectangle") }
                        .accessibilityIdentifier("gameHistoryLink")
                }
                Section("Tools") {
                    NavigationLink { EngineManagerView() } label: { Label("Engines", systemImage: "cpu") }
                        .accessibilityIdentifier("enginesLink")
                    NavigationLink { BooksView() } label: { Label("Opening books", systemImage: "book") }
                    NavigationLink { SettingsView() } label: { Label("Settings", systemImage: "gear") }
                        .accessibilityIdentifier("settingsLink")
                }
                Section("About") {
                    NavigationLink { StatusView() } label: { Label("What this build contains", systemImage: "checklist") }
                    NavigationLink { ReviewDefinitionsView() } label: { Label("About game review", systemImage: "info.circle") }
                    NavigationLink { LicensesView() } label: { Label("Licenses", systemImage: "doc.plaintext") }
                }
            }
            .navigationTitle("More")
        }
    }
}

struct StatusView: View {
    var body: some View {
        List(FeatureStatus.all) { f in
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text(f.name).font(.subheadline.weight(.semibold))
                    Spacer()
                    StatusBadge(text: f.state.rawValue, color: f.state.color)
                }
                Text(f.note).font(.caption).foregroundStyle(.secondary)
            }
        }
        .navigationTitle("Build contents")
    }
}

struct ReviewDefinitionsView: View {
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("How moves are classified").font(.headline)
                Text("Each position is analysed by the engine you choose. The evaluation is converted to winning chances with win% = 50 + 50·(2/(1+e^(−0.00368208·cp)) − 1), mate = 100% or 0%. A move's loss is the win% of the engine's best move minus the win% after the move played.")
                Text("Best: the engine's move (or the only legal move). Excellent: loss under 2. Good: under 5. Inaccuracy: under 10. Mistake: under 20. Blunder: 20 or more. Book: the position after the move lies on a named opening line (by any move order) and every earlier move was book too. Missed opportunity: the opponent's previous move lost 10 or more and this move, which is not the engine's move, loses 5–20. In positions already decided (90%+ after the move, or 10% or less before it) mistakes and blunders count as inaccuracies.")
                Text("Move accuracy = 103.1668·e^(−0.04354·loss) − 3.1669, between 0 and 100. Game accuracy is the average. These formulas follow Lichess's published approach but the numbers are not interchangeable with any site's.")
                Text("Explanations only mention moves and lines that appear in the engine's analysis, replayed with the rules engine.")
            }
            .font(.footnote)
            .padding()
        }
        .navigationTitle("About game review")
    }
}

struct LicensesView: View {
    var body: some View {
        List {
            Section("This app") {
                Text("Chess Assist AI is distributed under the GNU General Public License v3 because it includes Stockfish, Rodent IV, Maia weights and lc0-derived tables, all GPLv3. The complete source is part of the distribution.")
                    .font(.footnote)
            }
            Section("Included components") {
                license("Stockfish 18 and 19", "GPL-3.0", "official-stockfish/Stockfish, tags sf_18 and sf_19, patched for in-process use (see Engines/scripts/fetch_engines.py).")
                license("Stockfish NNUE networks", "Distributed with Stockfish", "official-stockfish/networks: nn-c288c895ea92, nn-37f18f62d772, nn-1a298aa575a0.")
                license("Rodent IV 0.33", "GPL-3.0", "nescitus/rodent-iv, personalities included; opening books not included.")
                license("Maia 1100–1900 weights", "GPL-3.0", "CSSLab/maia-chess v1.0.")
                license("lc0 policy tables", "GPL-3.0", "LeelaChessZero/lc0 v0.32.1 (move index and convolution policy map).")
                license("Opening names", "CC0-1.0", "lichess-org/chess-openings.")
                license("Polyglot key table", "Public format data", "781 Zobrist keys of the Polyglot book format, as reproduced in python-chess.")
                license("Komodo Dragon", "Proprietary", "Not included.")
            }
        }
        .navigationTitle("Licenses")
    }

    private func license(_ name: String, _ kind: String, _ detail: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(name).font(.subheadline.weight(.semibold))
            Text(kind).font(.caption).foregroundStyle(Theme.secondary)
            Text(detail).font(.caption2).foregroundStyle(.secondary)
        }
    }
}
