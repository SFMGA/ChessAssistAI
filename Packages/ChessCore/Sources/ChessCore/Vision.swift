import CChessCore
import Foundation

/// 8-bit grayscale image in memory.
public struct GrayImage: Sendable {
    public let width: Int
    public let height: Int
    public var pixels: [UInt8]

    public init(width: Int, height: Int, pixels: [UInt8]) {
        precondition(pixels.count == width * height, "pixel count must be width * height")
        self.width = width
        self.height = height
        self.pixels = pixels
    }
}

/// Board corners in image coordinates, in the order a8, h8, h1, a1.
public struct BoardCorners: Codable, Equatable, Sendable {
    public var points: [CGPointCodable]

    public init(a8: CGPointCodable, h8: CGPointCodable, h1: CGPointCodable, a1: CGPointCodable) {
        points = [a8, h8, h1, a1]
    }

    /// The same quadrilateral seen from the other side of the board (Black at the bottom).
    public var rotated180: BoardCorners {
        BoardCorners(a8: points[2], h8: points[3], h1: points[0], a1: points[1])
    }

    var flat: [Double] { points.flatMap { [$0.x, $0.y] } }
}

public struct CGPointCodable: Codable, Equatable, Sendable {
    public var x: Double
    public var y: Double
    public init(x: Double, y: Double) {
        self.x = x
        self.y = y
    }
}

public enum BoardVision {
    /// Rectified size used everywhere (pixels per side).
    public static let rectifiedSize = 256

    /// Warps a grayscale buffer (rows `stride` bytes apart) to a top-down board.
    public static func warp(base: UnsafePointer<UInt8>, width: Int, height: Int, stride: Int,
                            corners: BoardCorners, size: Int = rectifiedSize) -> GrayImage? {
        var out = [UInt8](repeating: 0, count: size * size)
        let ok = corners.flat.withUnsafeBufferPointer { c in
            out.withUnsafeMutableBufferPointer { o in
                ca_vision_warp(base, Int32(width), Int32(height), Int32(stride), c.baseAddress, Int32(size), o.baseAddress)
            }
        }
        return ok == 1 ? GrayImage(width: size, height: size, pixels: out) : nil
    }

    public static func warp(_ image: GrayImage, corners: BoardCorners, size: Int = rectifiedSize) -> GrayImage? {
        image.pixels.withUnsafeBufferPointer { p in
            warp(base: p.baseAddress!, width: image.width, height: image.height, stride: image.width, corners: corners, size: size)
        }
    }

    public static func isPlausible(_ corners: BoardCorners, width: Int, height: Int) -> Bool {
        corners.flat.withUnsafeBufferPointer { ca_vision_quad_plausible($0.baseAddress, Int32(width), Int32(height)) == 1 }
    }

    public static func gridAlignment(_ rectified: GrayImage) -> Double {
        rectified.pixels.withUnsafeBufferPointer { ca_vision_grid_alignment($0.baseAddress, Int32(rectified.width)) }
    }

    public static func meanAbsoluteDifference(_ a: GrayImage, _ b: GrayImage) -> Double {
        guard a.pixels.count == b.pixels.count else { return 255 }
        return a.pixels.withUnsafeBufferPointer { pa in
            b.pixels.withUnsafeBufferPointer { pb in
                ca_vision_mean_abs_diff(pa.baseAddress, pb.baseAddress, Int32(pa.count))
            }
        }
    }

    /// Finds an axis-aligned digital board in a screenshot; returns its square region.
    public static func locateDigitalBoard(_ image: GrayImage, minimumSize: Int = 160) -> (x: Int, y: Int, size: Int)? {
        var x: Int32 = 0, y: Int32 = 0, size: Int32 = 0
        let found = image.pixels.withUnsafeBufferPointer {
            ca_vision_locate_digital($0.baseAddress, Int32(image.width), Int32(image.height), Int32(image.width),
                                     Int32(minimumSize), &x, &y, &size)
        }
        return found == 1 ? (Int(x), Int(y), Int(size)) : nil
    }

    public static func corners(x: Int, y: Int, size: Int) -> BoardCorners {
        let x0 = Double(x), y0 = Double(y), s = Double(size)
        return BoardCorners(a8: .init(x: x0, y: y0), h8: .init(x: x0 + s, y: y0), h1: .init(x: x0 + s, y: y0 + s),
                            a1: .init(x: x0, y: y0 + s))
    }

    public static func whiteAtBottom(_ rectifiedStartPosition: GrayImage) -> Bool {
        rectifiedStartPosition.pixels.withUnsafeBufferPointer {
            ca_vision_white_at_bottom($0.baseAddress, Int32(rectifiedStartPosition.width)) == 1
        }
    }
}

/// Per-square appearance of a rectified board, used for change detection.
public final class SquareSnapshot: @unchecked Sendable {
    let handle: OpaquePointer

    public init?(_ rectified: GrayImage) {
        guard let h = rectified.pixels.withUnsafeBufferPointer({ ca_vision_describe($0.baseAddress, Int32(rectified.width)) })
        else { return nil }
        handle = h
    }

    deinit {
        ca_vision_squares_free(handle)
    }

    /// Change per square (index = square, a1 = 0), 0 = same ... 1 = very different.
    public func changes(to current: SquareSnapshot) -> [Float] {
        var out = [Float](repeating: 0, count: 64)
        out.withUnsafeMutableBufferPointer { ca_vision_change_scores(handle, current.handle, $0.baseAddress) }
        return out
    }
}

/// Template piece classifier for digital boards, calibrated from a known position.
public final class DigitalPieceClassifier: @unchecked Sendable {
    let handle: OpaquePointer

    /// placement: 64 characters, index = square (a1 = 0); nil = standard start position.
    public init(calibration rectified: GrayImage, placement: String? = nil) throws {
        handle = try rectified.pixels.withUnsafeBufferPointer { pixels in
            try withCreateError { buffer, size -> OpaquePointer? in
                if let placement {
                    return placement.withCString { p in
                        ca_classifier_calibrate(pixels.baseAddress, Int32(rectified.width), p, buffer, size)
                    }
                }
                return ca_classifier_calibrate(pixels.baseAddress, Int32(rectified.width), nil, buffer, size)
            }
        }
    }

    deinit {
        ca_classifier_free(handle)
    }

    /// Learns from a board whose placement is confirmed (64 characters, a1 = 0).
    public func learn(_ rectified: GrayImage, placement: String) {
        guard placement.utf8.count == 64 else { return }
        rectified.pixels.withUnsafeBufferPointer { p in
            placement.withCString { ca_classifier_learn(handle, p.baseAddress, Int32(rectified.width), $0) }
        }
    }

    public func classify(_ rectified: GrayImage) -> (labels: [CChar], confidence: [Float]) {
        var labels = [CChar](repeating: 63, count: 64)  // '?'
        var confidence = [Float](repeating: 0, count: 64)
        rectified.pixels.withUnsafeBufferPointer { p in
            labels.withUnsafeMutableBufferPointer { l in
                confidence.withUnsafeMutableBufferPointer { c in
                    ca_classifier_classify(handle, p.baseAddress, Int32(rectified.width), l.baseAddress, c.baseAddress)
                }
            }
        }
        return (labels, confidence)
    }
}
