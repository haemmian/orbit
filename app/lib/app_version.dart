// The app's own version. The GitHub build sets it from CatFace/version.h, so
// the app, the firmware it carries and the GitHub release all share one number.
// A local `flutter run` shows "dev".
const appVersion = String.fromEnvironment('ORBIT_VERSION', defaultValue: 'dev');
const appBuild = int.fromEnvironment('ORBIT_BUILD', defaultValue: 0);

// The build number is internal (update check, store version code) and not shown.
const appVersionLabel = 'App $appVersion';

String versionsLine(String orbitVersion, int orbitBuild) {
  if (orbitVersion.isEmpty) return appVersionLabel;
  return '$appVersionLabel  ·  Orbit $orbitVersion';
}
