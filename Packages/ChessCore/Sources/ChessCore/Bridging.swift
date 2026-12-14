import CChessCore
import Foundation

/// Takes a malloc'd C string from the C API, converts it and frees it.
func takeCString(_ pointer: UnsafeMutablePointer<CChar>?) -> String {
    guard let pointer else { return "" }
    defer { ca_free_string(pointer) }
    return String(cString: pointer)
}

/// Decodes a JSON result from the C API. Results of the form {"error": "..."} throw.
func decodeResult<T: Decodable>(_ type: T.Type, from pointer: UnsafeMutablePointer<CChar>?) throws -> T {
    let text = takeCString(pointer)
    let data = Data(text.utf8)
    if let failure = try? JSONDecoder().decode(CErrorResult.self, from: data), let message = failure.error {
        throw ChessError(message: message)
    }
    do {
        return try JSONDecoder().decode(T.self, from: data)
    } catch {
        throw ChessError(message: "Could not read result from the core: \(error)")
    }
}

private struct CErrorResult: Decodable {
    let error: String?
}

func encodeJSON<T: Encodable>(_ value: T) -> String {
    let encoder = JSONEncoder()
    encoder.outputFormatting = [.sortedKeys]
    guard let data = try? encoder.encode(value), let text = String(data: data, encoding: .utf8) else { return "{}" }
    return text
}

/// Calls a C function that writes an error message into a buffer and returns a handle.
func withCreateError<T>(_ body: (UnsafeMutablePointer<CChar>, Int32) -> T?) throws -> T {
    var buffer = [CChar](repeating: 0, count: 512)
    let result = buffer.withUnsafeMutableBufferPointer { pointer in
        body(pointer.baseAddress!, Int32(pointer.count))
    }
    if let result { return result }
    let message = buffer.withUnsafeBufferPointer { String(cString: $0.baseAddress!) }
    throw ChessError(message: message.isEmpty ? "Unknown error" : message)
}
