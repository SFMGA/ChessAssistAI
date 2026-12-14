import SwiftUI
import UIKit

/// Spec palette for dark mode; light-mode counterparts keep the same hues with enough contrast.
enum Theme {
    static let background = adaptive(light: 0xF4F6F8, dark: 0x080B10)
    static let surface = adaptive(light: 0xFFFFFF, dark: 0x121820)
    static let elevated = adaptive(light: 0xE9EDF2, dark: 0x1B2430)
    static let primary = adaptive(light: 0x16A34A, dark: 0x22C55E)
    static let secondary = adaptive(light: 0x0284C7, dark: 0x38BDF8)
    static let warning = adaptive(light: 0xD97706, dark: 0xF59E0B)
    static let error = adaptive(light: 0xDC2626, dark: 0xEF4444)
    static let text = adaptive(light: 0x0B1220, dark: 0xF8FAFC)

    private static func adaptive(light: UInt32, dark: UInt32) -> Color {
        Color(UIColor { traits in
            traits.userInterfaceStyle == .dark ? UIColor(hex: dark) : UIColor(hex: light)
        })
    }
}

/// Board colour themes the user can choose in Settings.
enum BoardTheme: String, CaseIterable, Identifiable {
    case green, brown, blue, graphite

    var id: String { rawValue }
    var name: String { rawValue.capitalized }

    var light: Color {
        switch self {
        case .green: return Color(hex: 0xEEEED2)
        case .brown: return Color(hex: 0xF0D9B5)
        case .blue: return Color(hex: 0xDEE3E6)
        case .graphite: return Color(hex: 0xC8CDD3)
        }
    }

    var dark: Color {
        switch self {
        case .green: return Color(hex: 0x769656)
        case .brown: return Color(hex: 0xB58863)
        case .blue: return Color(hex: 0x8CA2AD)
        case .graphite: return Color(hex: 0x5B6573)
        }
    }
}

/// Piece drawing styles. All are drawn from system font glyphs; no third-party artwork.
enum PieceStyle: String, CaseIterable, Identifiable {
    case solid, outline, letters

    var id: String { rawValue }
    var name: String { rawValue.capitalized }
}

extension UIColor {
    convenience init(hex: UInt32) {
        self.init(red: CGFloat((hex >> 16) & 0xFF) / 255, green: CGFloat((hex >> 8) & 0xFF) / 255,
                  blue: CGFloat(hex & 0xFF) / 255, alpha: 1)
    }
}

extension Color {
    init(hex: UInt32) {
        self.init(uiColor: UIColor(hex: hex))
    }
}

/// Rounded card used across screens.
struct Card<Content: View>: View {
    let content: Content

    init(@ViewBuilder content: () -> Content) {
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) { content }
            .padding(16)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Theme.surface, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
    }
}

struct PillButtonStyle: ButtonStyle {
    var tint: Color = Theme.elevated

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.subheadline.weight(.semibold))
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .foregroundStyle(Theme.text)
            .background(tint.opacity(configuration.isPressed ? 0.6 : 1), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
    }
}

/// Small coloured status capsule.
struct StatusBadge: View {
    let text: String
    let color: Color

    var body: some View {
        Text(text)
            .font(.caption.weight(.semibold))
            .padding(.horizontal, 8)
            .padding(.vertical, 3)
            .background(color.opacity(0.18), in: Capsule())
            .foregroundStyle(color)
    }
}
