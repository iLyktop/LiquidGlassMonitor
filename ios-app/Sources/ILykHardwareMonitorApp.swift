import SwiftUI

@main
struct ILykHardwareMonitorApp: App {
    @StateObject private var monitor = HardwareMonitor()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(monitor)
                .preferredColorScheme(.dark)
        }
    }
}
