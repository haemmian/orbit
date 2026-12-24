import Flutter
import UIKit

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  override func application(
    _ application: UIApplication,
    didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?
  ) -> Bool {
    return super.application(application, didFinishLaunchingWithOptions: launchOptions)
  }

  func didInitializeImplicitFlutterEngine(_ engineBridge: FlutterImplicitEngineBridge) {
    GeneratedPluginRegistrant.register(with: engineBridge.pluginRegistry)
    // "orbit/background": a little more time in the background (up to ~30 s),
    // so a song cover found while the app sleeps still gets sent to Orbit.
    if let registrar = engineBridge.pluginRegistry.registrar(forPlugin: "OrbitBackground") {
      let channel = FlutterMethodChannel(name: "orbit/background", binaryMessenger: registrar.messenger())
      channel.setMethodCallHandler { call, result in
        switch call.method {
        case "begin":
          var id = UIBackgroundTaskIdentifier.invalid
          id = UIApplication.shared.beginBackgroundTask(withName: call.arguments as? String ?? "orbit") {
            UIApplication.shared.endBackgroundTask(id)   // time is up: let iOS suspend us
          }
          result(id == .invalid ? nil : id.rawValue)
        case "end":
          if let raw = call.arguments as? Int {
            UIApplication.shared.endBackgroundTask(UIBackgroundTaskIdentifier(rawValue: raw))
          }
          result(nil)
        default:
          result(FlutterMethodNotImplemented)
        }
      }
    }
  }
}
