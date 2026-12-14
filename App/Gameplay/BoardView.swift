import ChessCore
import SwiftUI

/// 8x8 board with legal-move targets, last-move highlight, check marker and arrows.
struct BoardView: View {
    @Bindable var model: BoardModel
    @Environment(AppServices.self) private var services
    var showCoordinates = true
    var uncertainSquares: Set<Int> = []

    private func squareDescription(_ square: Int) -> String {
        let name = Square.name(square)
        guard let piece = model.pieces[square] else { return "\(name), empty" }
        return "\(name), \(piece.color == .white ? "white" : "black") \(String(describing: piece.kind))"
    }

    var body: some View {
        let settings = services.settings
        GeometryReader { geometry in
            let side = min(geometry.size.width, geometry.size.height)
            let cell = side / 8
            let targets = model.selectedSquare.map { model.targets(from: $0) } ?? []

            ZStack(alignment: .topLeading) {
                VStack(spacing: 0) {
                    ForEach(0..<8, id: \.self) { row in
                        HStack(spacing: 0) {
                            ForEach(0..<8, id: \.self) { column in
                                let square = squareIndex(row: row, column: column)
                                SquareView(
                                    square: square,
                                    piece: model.pieces[square],
                                    theme: settings.boardTheme,
                                    pieceStyle: settings.pieceStyle,
                                    isSelected: model.selectedSquare == square,
                                    isTarget: targets.contains(square),
                                    isLastMove: settings.highlightLastMove && (model.lastMove.map { $0.from == square || $0.to == square } ?? false),
                                    isCheckedKing: isCheckedKing(square),
                                    isMarked: model.markedSquares.contains(square),
                                    isUncertain: uncertainSquares.contains(square),
                                    showFile: showCoordinates && row == 7,
                                    showRank: showCoordinates && column == 0
                                )
                                .frame(width: cell, height: cell)
                                .contentShape(Rectangle())
                                .onTapGesture { model.tap(square) }
                                // One accessible button per square (VoiceOver and UI tests).
                                .accessibilityElement(children: .ignore)
                                .accessibilityLabel(squareDescription(square))
                                .accessibilityAddTraits(.isButton)
                                .accessibilityAction { model.tap(square) }
                                .accessibilityIdentifier("square-\(Square.name(square))")
                            }
                        }
                    }
                }
                ArrowLayer(arrows: model.arrows, cell: cell, flipped: model.flipped, color: settings.arrowColor,
                           thickness: settings.arrowThickness, opacity: settings.arrowOpacity)
                    .allowsHitTesting(false)
            }
            .frame(width: side, height: side)
            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .aspectRatio(1, contentMode: .fit)
        .sensoryFeedback(.selection, trigger: model.sanHistory.count)
        .confirmationDialog("Promote to", isPresented: promotionBinding, titleVisibility: .visible) {
            Button("Queen") { model.promote(to: .queen) }
            Button("Rook") { model.promote(to: .rook) }
            Button("Bishop") { model.promote(to: .bishop) }
            Button("Knight") { model.promote(to: .knight) }
            Button("Cancel", role: .cancel) { model.pendingPromotion = nil }
        }
    }

    private var promotionBinding: Binding<Bool> {
        Binding(get: { model.pendingPromotion != nil }, set: { if !$0 { model.pendingPromotion = nil } })
    }

    private func squareIndex(row: Int, column: Int) -> Int {
        model.flipped ? row * 8 + (7 - column) : (7 - row) * 8 + column
    }

    private func isCheckedKing(_ square: Int) -> Bool {
        guard model.isInCheck, let piece = model.pieces[square] else { return false }
        return piece.kind == .king && piece.color == model.sideToMove
    }
}

/// Centre of a square in board view coordinates.
func squareCenter(_ square: Int, cell: CGFloat, flipped: Bool) -> CGPoint {
    let file = square % 8, rank = square / 8
    let column = flipped ? 7 - file : file
    let row = flipped ? rank : 7 - rank
    return CGPoint(x: (CGFloat(column) + 0.5) * cell, y: (CGFloat(row) + 0.5) * cell)
}

struct ArrowLayer: View {
    let arrows: [BoardArrow]
    let cell: CGFloat
    let flipped: Bool
    let color: Color
    let thickness: Double
    let opacity: Double

    var body: some View {
        Canvas { context, _ in
            for arrow in arrows {
                let start = squareCenter(arrow.from, cell: cell, flipped: flipped)
                let end = squareCenter(arrow.to, cell: cell, flipped: flipped)
                let dx = end.x - start.x, dy = end.y - start.y
                let length = max(1, sqrt(dx * dx + dy * dy))
                let ux = dx / length, uy = dy / length
                let width = cell * thickness * (0.6 + 0.4 * arrow.weight)
                let head = width * 2.6
                let shaftEnd = CGPoint(x: end.x - ux * head, y: end.y - uy * head)
                var shaft = Path()
                shaft.move(to: start)
                shaft.addLine(to: shaftEnd)
                let shading = GraphicsContext.Shading.color(color.opacity(opacity * (0.5 + 0.5 * arrow.weight)))
                context.stroke(shaft, with: shading, style: StrokeStyle(lineWidth: width, lineCap: .round))
                var tip = Path()
                tip.move(to: end)
                tip.addLine(to: CGPoint(x: shaftEnd.x - uy * head * 0.6, y: shaftEnd.y + ux * head * 0.6))
                tip.addLine(to: CGPoint(x: shaftEnd.x + uy * head * 0.6, y: shaftEnd.y - ux * head * 0.6))
                tip.closeSubpath()
                context.fill(tip, with: shading)
            }
        }
    }
}

private struct SquareView: View {
    let square: Int
    let piece: Piece?
    let theme: BoardTheme
    let pieceStyle: PieceStyle
    let isSelected: Bool
    let isTarget: Bool
    let isLastMove: Bool
    let isCheckedKing: Bool
    let isMarked: Bool
    let isUncertain: Bool
    let showFile: Bool
    let showRank: Bool

    private var isLight: Bool { (square % 8 + square / 8) % 2 == 1 }

    var body: some View {
        GeometryReader { geometry in
            let size = geometry.size.width
            ZStack {
                Rectangle().fill(isLight ? theme.light : theme.dark)
                if isLastMove { Rectangle().fill(Color.yellow.opacity(0.35)) }
                if isMarked { Rectangle().fill(Theme.secondary.opacity(0.35)) }
                if isSelected { Rectangle().fill(Theme.primary.opacity(0.45)) }
                if isCheckedKing { Rectangle().fill(Theme.error.opacity(0.55)) }
                if isUncertain { Rectangle().stroke(Theme.warning, lineWidth: size * 0.08) }

                if let piece {
                    PieceGlyph(piece: piece, style: pieceStyle, size: size)
                        .accessibilityLabel("\(piece.color == .white ? "White" : "Black") \(String(describing: piece.kind)) on \(Square.name(square))")
                }
                if isTarget {
                    if piece == nil {
                        Circle().fill(Color.black.opacity(0.22)).frame(width: size * 0.3, height: size * 0.3)
                    } else {
                        Circle().stroke(Color.black.opacity(0.3), lineWidth: size * 0.08).padding(size * 0.04)
                    }
                }
                coordinateLabels(size: size)
            }
        }
    }

    @ViewBuilder
    private func coordinateLabels(size: CGFloat) -> some View {
        let labelColor = isLight ? theme.dark : theme.light
        if showRank {
            Text("\(square / 8 + 1)")
                .font(.system(size: size * 0.18, weight: .semibold))
                .foregroundStyle(labelColor)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                .padding(2)
        }
        if showFile {
            Text(String(Array("abcdefgh")[square % 8]))
                .font(.system(size: size * 0.18, weight: .semibold))
                .foregroundStyle(labelColor)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing)
                .padding(2)
        }
    }
}

struct PieceGlyph: View {
    let piece: Piece
    let style: PieceStyle
    let size: CGFloat

    var body: some View {
        switch style {
        case .letters:
            Text(String(piece.kind.rawValue).uppercased())
                .font(.system(size: size * 0.55, weight: .bold, design: .rounded))
                .foregroundStyle(piece.color == .white ? Color.white : Color.black)
                .shadow(color: piece.color == .white ? .black.opacity(0.9) : .white.opacity(0.6), radius: 1)
        case .solid, .outline:
            Text(glyph)
                .font(.system(size: size * 0.78))
                .foregroundStyle(piece.color == .white ? Color.white : Color.black)
                .shadow(color: piece.color == .white ? .black.opacity(0.9) : .white.opacity(0.35), radius: 0.8)
        }
    }

    /// U+FE0E asks for the text presentation so the pawn is not drawn as an emoji.
    private var glyph: String {
        let filled: [PieceKind: String] = [.king: "\u{265A}", .queen: "\u{265B}", .rook: "\u{265C}", .bishop: "\u{265D}",
                                            .knight: "\u{265E}", .pawn: "\u{265F}"]
        let hollow: [PieceKind: String] = [.king: "\u{2654}", .queen: "\u{2655}", .rook: "\u{2656}", .bishop: "\u{2657}",
                                            .knight: "\u{2658}", .pawn: "\u{2659}"]
        let base = (style == .outline && piece.color == .white) ? hollow[piece.kind]! : filled[piece.kind]!
        return base + "\u{FE0E}"
    }
}

/// Vertical evaluation bar; `whiteShare` is White's expected score 0...1.
struct EvaluationBar: View {
    let whiteShare: Double?
    let label: String
    var flipped = false

    var body: some View {
        GeometryReader { geometry in
            let share = min(1, max(0, whiteShare ?? 0.5))
            ZStack(alignment: flipped ? .top : .bottom) {
                Rectangle().fill(Color.black.opacity(0.85))
                Rectangle().fill(Color.white).frame(height: geometry.size.height * share)
                Text(label)
                    .font(.system(size: 9, weight: .bold, design: .monospaced))
                    .foregroundStyle(share > 0.5 ? Color.black : Color.white)
                    .rotationEffect(.degrees(-90))
                    .fixedSize()
                    .frame(maxHeight: .infinity, alignment: .center)
            }
            .clipShape(RoundedRectangle(cornerRadius: 4))
            .animation(.easeInOut(duration: 0.3), value: share)
        }
        .frame(width: 18)
        .opacity(whiteShare == nil ? 0.35 : 1)
    }
}
