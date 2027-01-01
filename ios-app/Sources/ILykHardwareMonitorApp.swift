import SwiftUI

@main
struct ILykHardwareMonitorApp: App {
    @StateObject private var monitor = HardwareMonitor()
    @StateObject private var pip = PiPMonitorController()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(monitor)
                .environmentObject(pip)
                .preferredColorScheme(.dark)
        }
    }
}
