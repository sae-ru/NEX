// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "NEXDesktop",
    platforms: [.macOS(.v11)],
    targets: [
        .executableTarget(
            name: "NEXDesktop",
            path: ".",
            exclude: ["Info.plist", "README.md", "build.sh"]
        )
    ]
)
