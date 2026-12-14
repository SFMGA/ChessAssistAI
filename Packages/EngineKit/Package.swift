// swift-tools-version: 6.0
import PackageDescription

// ChessEngines.xcframework is produced by Scripts/build_engines.sh (Stockfish 18,
// Stockfish 19 and Rodent IV compiled for iOS, the iOS Simulator and macOS).
let package = Package(
    name: "EngineKit",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "EngineKit", targets: ["EngineKit"]),
    ],
    dependencies: [
        .package(path: "../ChessCore"),
    ],
    targets: [
        .binaryTarget(name: "ChessEngines", path: "Frameworks/ChessEngines.xcframework"),
        .target(
            name: "EngineKit",
            dependencies: ["ChessEngines", .product(name: "ChessCore", package: "ChessCore")],
            path: "Sources/EngineKit",
            swiftSettings: [.swiftLanguageMode(.v5)],
            linkerSettings: [.linkedLibrary("c++")]
        ),
        .testTarget(
            name: "EngineKitTests",
            dependencies: ["EngineKit"],
            path: "Tests/EngineKitTests",
            swiftSettings: [.swiftLanguageMode(.v5)]
        ),
    ]
)
