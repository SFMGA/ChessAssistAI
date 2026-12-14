import ChessCore
import SwiftData
import SwiftUI
import UniformTypeIdentifiers

struct BooksView: View {
    @Environment(AppServices.self) private var services
    @Environment(\.modelContext) private var context
    @Query(sort: \BookRecord.added) private var books: [BookRecord]
    @State private var importKind: ImportKind = .bin
    @State private var importing = false

    enum ImportKind { case bin, pgn }
    @State private var message = ""
    @State private var buildPly = 20
    @State private var buildMinScore = 2
    @State private var ecoQuery = ""
    @State private var ecoResults: [OpeningName] = []

    var body: some View {
        @Bindable var settings = services.settings
        Form {
            Section("Books") {
                if books.isEmpty { Text("No books yet. Import a Polyglot .bin file or build one from your PGN files.").font(.footnote) }
                ForEach(books) { book in
                    VStack(alignment: .leading) {
                        Toggle(book.name, isOn: Binding(get: { book.enabled }, set: { book.enabled = $0; try? context.save() }))
                        Text("\(book.entryCount) entries · \(book.origin)").font(.caption).foregroundStyle(.secondary)
                        StartPositionPreview(book: book)
                    }
                }
                .onDelete(perform: delete)
                Button("Import Polyglot book (.bin)") { importKind = .bin; importing = true }
                Stepper("Build: first \(buildPly) plies", value: $buildPly, in: 4...60, step: 2)
                Stepper("Build: minimum score \(buildMinScore)", value: $buildMinScore, in: 1...50)
                Button("Build book from PGN file") { importKind = .pgn; importing = true }
                if !message.isEmpty { Text(message).font(.footnote) }
            }
            Section("Selection") {
                Toggle("Human AI uses books", isOn: $settings.useOpeningBook)
                Stepper("Maximum book depth: \(settings.bookMaxPly) plies", value: $settings.bookMaxPly, in: 0...60)
                Stepper("Minimum move weight: \(settings.bookMinWeight)", value: $settings.bookMinWeight, in: 1...1000)
                VStack(alignment: .leading) {
                    Text("Blend with human move probabilities: \(Int(settings.bookHumanBlend * 100))%")
                    Slider(value: $settings.bookHumanBlend, in: 0...1)
                    Text("0% = book weights only; higher values prefer lines players of the chosen rating actually play.")
                        .font(.caption2).foregroundStyle(.secondary)
                }
                VStack(alignment: .leading) {
                    Text("Variety (penalty for recently played lines): \(String(format: "%.1f", settings.bookRecentPenalty))")
                    Slider(value: $settings.bookRecentPenalty, in: 0...3)
                }
            }
            Section("Opening names (ECO)") {
                TextField("Search, e.g. Caro-Kann or B12", text: $ecoQuery)
                    .onSubmit { ecoResults = services.openings?.search(ecoQuery, limit: 40) ?? [] }
                ForEach(ecoResults, id: \.self) { o in
                    VStack(alignment: .leading) {
                        Text("\(o.eco) \(o.name)").font(.subheadline)
                        Text(o.moves?.joined(separator: " ") ?? "").font(.caption2.monospaced()).foregroundStyle(.secondary)
                    }
                }
                Text("Names: lichess-org/chess-openings (CC0).").font(.caption2).foregroundStyle(.secondary)
                if let error = services.openingsError { Text(error).foregroundStyle(Theme.error) }
            }
        }
        .navigationTitle("Opening books")
        // One importer for both kinds: SwiftUI supports only one fileImporter per view.
        .fileImporter(isPresented: $importing,
                      allowedContentTypes: importKind == .bin ? [.data] : [.plainText, UTType(filenameExtension: "pgn") ?? .plainText]) { result in
            if importKind == .bin { importBin(result) } else { buildFromPGN(result) }
        }
    }

    private func importBin(_ result: Result<URL, Error>) {
        guard case .success(let url) = result else { return }
        let access = url.startAccessingSecurityScopedResource()
        defer { if access { url.stopAccessingSecurityScopedResource() } }
        let fileName = UUID().uuidString + ".bin"
        let target = services.resources.booksDirectory.appendingPathComponent(fileName)
        do {
            try FileManager.default.copyItem(at: url, to: target)
            // Validate before keeping it.
            let book = try OpeningBook(url: target)
            context.insert(BookRecord(name: url.deletingPathExtension().lastPathComponent, fileName: fileName,
                                      entryCount: book.entryCount, origin: "imported"))
            try? context.save()
            message = "Imported \(book.entryCount) entries."
        } catch {
            try? FileManager.default.removeItem(at: target)
            message = "Not a valid Polyglot book: \(error)"
        }
    }

    private func buildFromPGN(_ result: Result<URL, Error>) {
        guard case .success(let url) = result else { return }
        let access = url.startAccessingSecurityScopedResource()
        defer { if access { url.stopAccessingSecurityScopedResource() } }
        guard let text = try? String(contentsOf: url, encoding: .utf8) ?? String(contentsOf: url, encoding: .isoLatin1) else {
            message = "Could not read the file."
            return
        }
        do {
            let book = try OpeningBook(pgn: text, maxPly: buildPly, minScore: buildMinScore)
            let fileName = UUID().uuidString + ".bin"
            guard book.save(to: services.resources.booksDirectory.appendingPathComponent(fileName)) else {
                message = "Could not write the book file."
                return
            }
            context.insert(BookRecord(name: url.deletingPathExtension().lastPathComponent, fileName: fileName,
                                      entryCount: book.entryCount, origin: "built from PGN"))
            try? context.save()
            message = "Built a book with \(book.entryCount) entries."
        } catch {
            message = "\(error)"
        }
    }

    private func delete(_ offsets: IndexSet) {
        for i in offsets {
            let book = books[i]
            services.forgetBook(book.fileName)
            try? FileManager.default.removeItem(at: services.resources.booksDirectory.appendingPathComponent(book.fileName))
            context.delete(book)
        }
        try? context.save()
    }
}

private struct StartPositionPreview: View {
    @Environment(AppServices.self) private var services
    let book: BookRecord

    var body: some View {
        if let b = services.book(book), let game = try? ChessGame() {
            let moves = b.moves(for: game).prefix(5)
            if !moves.isEmpty {
                Text("From the start: " + moves.map { "\($0.san) (\($0.weight))" }.joined(separator: ", "))
                    .font(.caption2).foregroundStyle(.secondary)
            }
        }
    }
}
