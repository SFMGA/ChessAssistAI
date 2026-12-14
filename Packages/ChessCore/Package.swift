// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "ChessCore",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "ChessCore", targets: ["ChessCore"]),
    ],
    targets: [
        // C++17 core: rules, Maia inference, human engine, books, ECO, review, vision,
        // live synchronisation. Public C headers live in include/.
        .target(
            name: "CChessCore",
            path: "Sources/CChessCore",
            publicHeadersPath: "include",
            linkerSettings: [.linkedLibrary("z")]
        ),
        .target(
            name: "ChessCore",
            dependencies: ["CChessCore"],
            path: "Sources/ChessCore",
            swiftSettings: [.swiftLanguageMode(.v5)]
        ),
        .testTarget(
            name: "ChessCoreTests",
            dependencies: ["ChessCore"],
            path: "Tests/ChessCoreTests",
            resources: [.copy("Fixtures")],
            swiftSettings: [.swiftLanguageMode(.v5)]
        ),
    ],
    cxxLanguageStandard: .cxx17
)
