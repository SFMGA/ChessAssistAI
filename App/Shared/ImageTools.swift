import ChessCore
import CoreGraphics
import CoreVideo
import UIKit

enum ImageTools {
    /// 8-bit grayscale copy of an image, downscaled so the longer side is at most maxSide.
    static func grayscale(_ image: UIImage, maxSide: Int = 1600) -> GrayImage? {
        guard let cg = image.cgImage else { return nil }
        let scale = min(1.0, Double(maxSide) / Double(max(cg.width, cg.height)))
        let width = max(1, Int(Double(cg.width) * scale)), height = max(1, Int(Double(cg.height) * scale))
        var pixels = [UInt8](repeating: 0, count: width * height)
        let ok = pixels.withUnsafeMutableBytes { buffer -> Bool in
            guard let context = CGContext(data: buffer.baseAddress, width: width, height: height, bitsPerComponent: 8,
                                          bytesPerRow: width, space: CGColorSpaceCreateDeviceGray(),
                                          bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return false }
            context.interpolationQuality = .high
            context.draw(cg, in: CGRect(x: 0, y: 0, width: width, height: height))
            return true
        }
        return ok ? GrayImage(width: width, height: height, pixels: pixels) : nil
    }

    /// Luma plane of a 420 bi-planar pixel buffer, downscaled by an integer factor.
    static func luma(_ buffer: CVPixelBuffer, downscale: Int = 1) -> GrayImage? {
        CVPixelBufferLockBaseAddress(buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
        guard CVPixelBufferGetPlaneCount(buffer) >= 1, let base = CVPixelBufferGetBaseAddressOfPlane(buffer, 0) else { return nil }
        let width = CVPixelBufferGetWidthOfPlane(buffer, 0), height = CVPixelBufferGetHeightOfPlane(buffer, 0)
        let stride = CVPixelBufferGetBytesPerRowOfPlane(buffer, 0)
        let factor = max(1, downscale)
        let w = width / factor, h = height / factor
        guard w > 0, h > 0 else { return nil }
        let src = base.assumingMemoryBound(to: UInt8.self)
        var pixels = [UInt8](repeating: 0, count: w * h)
        for y in 0..<h {
            let row = src + (y * factor) * stride
            for x in 0..<w { pixels[y * w + x] = row[x * factor] }
        }
        return GrayImage(width: w, height: h, pixels: pixels)
    }

    /// UIImage for a grayscale image (for previews).
    static func uiImage(_ gray: GrayImage) -> UIImage? {
        var pixels = gray.pixels
        return pixels.withUnsafeMutableBytes { buffer -> UIImage? in
            guard let context = CGContext(data: buffer.baseAddress, width: gray.width, height: gray.height, bitsPerComponent: 8,
                                          bytesPerRow: gray.width, space: CGColorSpaceCreateDeviceGray(),
                                          bitmapInfo: CGImageAlphaInfo.none.rawValue),
                  let image = context.makeImage() else { return nil }
            return UIImage(cgImage: image)
        }
    }
}

/// Builds and validates FEN text from a recognised placement plus the user's answers
/// about the state a picture cannot show.
struct PositionDraft: Equatable {
    var placement: [Character] = Array(repeating: ".", count: 64)  // index = square, a1 = 0
    var whiteToMove = true
    var whiteKingside = false
    var whiteQueenside = false
    var blackKingside = false
    var blackQueenside = false
    var enPassant = "-"
    var halfmoveClock = 0
    var fullmoveNumber = 1

    var fen: String {
        var rows: [String] = []
        for rank in stride(from: 7, through: 0, by: -1) {
            var row = ""
            var empty = 0
            for file in 0..<8 {
                let c = placement[rank * 8 + file]
                if c == "." {
                    empty += 1
                } else {
                    if empty > 0 { row += String(empty) }
                    empty = 0
                    row.append(c)
                }
            }
            if empty > 0 { row += String(empty) }
            rows.append(row)
        }
        var castling = ""
        if whiteKingside { castling += "K" }
        if whiteQueenside { castling += "Q" }
        if blackKingside { castling += "k" }
        if blackQueenside { castling += "q" }
        return "\(rows.joined(separator: "/")) \(whiteToMove ? "w" : "b") \(castling.isEmpty ? "-" : castling) \(enPassant) \(halfmoveClock) \(fullmoveNumber)"
    }

    /// nil when valid, otherwise the rules engine's reason.
    var validationError: String? {
        do {
            _ = try ChessGame(fen: fen)
            return nil
        } catch {
            return "\(error)"
        }
    }

    /// Castling options that the piece placement allows (king and rook on their squares).
    var castlingPossible: (wk: Bool, wq: Bool, bk: Bool, bq: Bool) {
        (placement[4] == "K" && placement[7] == "R", placement[4] == "K" && placement[0] == "R",
         placement[60] == "k" && placement[63] == "r", placement[60] == "k" && placement[56] == "r")
    }

    /// En passant squares consistent with the placement and side to move.
    var enPassantCandidates: [String] {
        var result: [String] = []
        for file in 0..<8 {
            if whiteToMove {
                // Black just pushed: black pawn on rank 5, rank 6 and 7 empty on that file.
                if placement[32 + file] == "p" && placement[40 + file] == "." && placement[48 + file] == "." {
                    result.append(Square.name(40 + file))
                }
            } else if placement[24 + file] == "P" && placement[16 + file] == "." && placement[8 + file] == "." {
                result.append(Square.name(16 + file))
            }
        }
        return result
    }
}
