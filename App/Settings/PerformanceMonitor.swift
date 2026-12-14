import Foundation
import Observation
import UIKit

/// Effective resource limits after applying the profile and the device's thermal and
/// battery state. Values are measured inputs, not benchmarks.
struct ResourceLimits: Equatable {
    var engineThreads: Int
    var hashMB: Int
    var framesPerSecond: Int
    var throttledReason: String?
}

@MainActor
@Observable
final class PerformanceMonitor {
    private(set) var thermalState: ProcessInfo.ThermalState = ProcessInfo.processInfo.thermalState
    private(set) var lowPowerMode = ProcessInfo.processInfo.isLowPowerModeEnabled
    private(set) var batteryLevel: Float = -1
    private var observers: [NSObjectProtocol] = []

    init() {
        UIDevice.current.isBatteryMonitoringEnabled = true
        batteryLevel = UIDevice.current.batteryLevel
        let center = NotificationCenter.default
        observers.append(center.addObserver(forName: ProcessInfo.thermalStateDidChangeNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.thermalState = ProcessInfo.processInfo.thermalState }
        })
        observers.append(center.addObserver(forName: .NSProcessInfoPowerStateDidChange, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.lowPowerMode = ProcessInfo.processInfo.isLowPowerModeEnabled }
        })
        observers.append(center.addObserver(forName: UIDevice.batteryLevelDidChangeNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.batteryLevel = UIDevice.current.batteryLevel }
        })
    }

    var thermalDescription: String {
        switch thermalState {
        case .nominal: return "Normal"
        case .fair: return "Warm"
        case .serious: return "Hot"
        case .critical: return "Critical"
        @unknown default: return "Unknown"
        }
    }

    func limits(for profile: PerformanceProfile, settings: AppSettings) -> ResourceLimits {
        let cores = max(1, ProcessInfo.processInfo.activeProcessorCount)
        var limits: ResourceLimits
        switch profile {
        case .eco: limits = ResourceLimits(engineThreads: 1, hashMB: 16, framesPerSecond: 5)
        case .balanced: limits = ResourceLimits(engineThreads: min(2, cores), hashMB: 64, framesPerSecond: 10)
        case .performance: limits = ResourceLimits(engineThreads: max(1, cores - 1), hashMB: 256, framesPerSecond: 15)
        case .custom:
            limits = ResourceLimits(engineThreads: min(max(1, settings.customThreads), cores), hashMB: settings.customHashMB,
                                    framesPerSecond: settings.customFramesPerSecond)
        }
        // Memory: keep the hash well below what the device has.
        let physicalMB = Int(ProcessInfo.processInfo.physicalMemory / (1024 * 1024))
        limits.hashMB = min(limits.hashMB, max(16, physicalMB / 16))
        if thermalState == .serious || thermalState == .critical {
            limits.engineThreads = 1
            limits.framesPerSecond = min(limits.framesPerSecond, 5)
            limits.throttledReason = "Device is \(thermalDescription.lowercased()): engine and camera work reduced."
        } else if lowPowerMode {
            limits.engineThreads = min(limits.engineThreads, 2)
            limits.framesPerSecond = min(limits.framesPerSecond, 8)
            limits.throttledReason = "Low Power Mode is on: engine and camera work reduced."
        }
        return limits
    }
}
