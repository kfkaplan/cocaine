// swiftc -parse-as-library gui/Sources/Shell.swift gui/Sources/Model.swift tests/gui-architectures.swift -o /tmp/gui-architectures && /tmp/gui-architectures [cocaine-path [game-path]]
import Foundation

@main
struct ArchitectureTests {
  @MainActor
  static func main() async throws {
    let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
    defer { try! FileManager.default.removeItem(at: dir) }

    func check(_ name: String, _ bytes: [UInt8], _ expected: Architectures) throws {
      let file = dir.appendingPathComponent(name)
      try Data(bytes).write(to: file)
      precondition(Architectures.of(file) == expected, "wrong architecture for \(name)")
    }

    var pef = Array("Joy!peffpwpc".utf8) + [0, 0, 0, 1] + Array(repeating: UInt8(0), count: 24)
    pef[33] = 3
    try check("pef", pef, [.powerpc, .classicPEF])
    let ppcMachO: [UInt8] = [0xfe, 0xed, 0xfa, 0xce, 0, 0, 0, 18]
    let intelMachO: [UInt8] = [0xce, 0xfa, 0xed, 0xfe, 7, 0, 0, 0]
    let universal: [UInt8] = [0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 2] +
      [0, 0, 0, 18] + Array(repeating: 0, count: 16) +
      [0, 0, 0, 7] + Array(repeating: 0, count: 16)
    for name in ["Halo Demo", "Halo"] {
      let halo = dir.appendingPathComponent(name)
      for header in [pef, ppcMachO, intelMachO, universal] {
        try Data(header).write(to: halo)
        precondition(AppModel.legacyTextureFilterForRun(halo, inherited: [:]) == "1",
                     "missing Halo preset for \(name)")
        for override in ["0", "1"] {
          precondition(AppModel.legacyTextureFilterForRun(halo, inherited: ["COCAINE_GL_LEGACY_TEXTURE_FILTER": override]) == nil)
        }
      }
      try Data([0xcf, 0xfa, 0xed, 0xfe, 7, 0, 0, 1]).write(to: halo)
      precondition(AppModel.legacyTextureFilterForRun(halo, inherited: [:]) == nil)
    }
    precondition(AppModel.legacyTextureFilterForRun(dir.appendingPathComponent("pef"), inherited: [:]) == nil)
    let haloBundle = dir.appendingPathComponent("Halo.app")
    let haloContents = haloBundle.appendingPathComponent("Contents")
    let haloMacOS = haloContents.appendingPathComponent("MacOS")
    try FileManager.default.createDirectory(at: haloMacOS, withIntermediateDirectories: true)
    let haloPlist = ["CFBundleExecutable": "Halo", "CFBundlePackageType": "APPL",
                     "CFBundleIdentifier": "test.cocaine.halo"]
    try PropertyListSerialization.data(fromPropertyList: haloPlist, format: .xml, options: 0)
      .write(to: haloContents.appendingPathComponent("Info.plist"))
    let haloExecutable = haloMacOS.appendingPathComponent("Halo")
    try Data(universal).write(to: haloExecutable)
    precondition(AppModel.legacyTextureFilterForRun(haloBundle, inherited: [:]) == "1")
    precondition(AppModel.legacyTextureFilterForRun(haloExecutable, inherited: [:]) == "1")
    let bundle = dir.appendingPathComponent("Extensionless Application")
    let contents = bundle.appendingPathComponent("Contents")
    let macOS = contents.appendingPathComponent("MacOS")
    try FileManager.default.createDirectory(at: macOS, withIntermediateDirectories: true)
    let plist: [String: String] = ["CFBundleExecutable": "Game", "CFBundlePackageType": "APPL",
                                   "CFBundleIdentifier": "test.cocaine.extensionless"]
    let data = try PropertyListSerialization.data(fromPropertyList: plist, format: .xml, options: 0)
    try data.write(to: contents.appendingPathComponent("Info.plist"))
    try Data(pef).write(to: macOS.appendingPathComponent("Game"))
    precondition(Architectures.of(bundle) == [.powerpc, .classicPEF],
                 "extensionless app bundle not recognized")
    let demo = dir.appendingPathComponent("Ghost Recon Demo")
    let demoContents = demo.appendingPathComponent("Contents")
    let demoMacOS = demoContents.appendingPathComponent("MacOS")
    try FileManager.default.createDirectory(at: demoMacOS, withIntermediateDirectories: true)
    let demoPlist: [String: String] = ["CFBundleExecutable": "Ghost Recon Demo",
                                       "CFBundlePackageType": "APPL",
                                       "CFBundleIdentifier": "com.aspyr.ghostrecon",
                                       "CFBundleName": "Ghost Recon Demo"]
    let demoData = try PropertyListSerialization.data(fromPropertyList: demoPlist, format: .xml, options: 0)
    try demoData.write(to: demoContents.appendingPathComponent("Info.plist"))
    let demoExecutable = demoMacOS.appendingPathComponent("Ghost Recon Demo")
    try Data(pef).write(to: demoExecutable)
    precondition(AppModel.displayForRun(demo, inherited: [:]) == "800x600")
    precondition(AppModel.displayForRun(demoExecutable, inherited: [:]) == "800x600")
    precondition(AppModel.displayForRun(demo, inherited: ["COCAINE_DISPLAY": "1024x768"]) == nil)
    precondition(AppModel.displayForRun(bundle, inherited: [:]) == nil)
    precondition(AppModel.displayForRun(demoMacOS.appendingPathComponent("Other"), inherited: [:]) == nil)
    precondition(AppModel.viewerDoubleForRun(demo, inherited: [:]) == "1")
    precondition(AppModel.viewerDoubleForRun(demoExecutable, inherited: [:]) == "1")
    precondition(AppModel.viewerDoubleForRun(demo, inherited: ["COCAINE_VIEWER_DOUBLE": "0"]) == nil)
    precondition(AppModel.viewerDoubleForRun(demo, inherited: ["COCAINE_DISPLAY": "1024x768"]) == "1")
    precondition(AppModel.viewerDoubleForRun(bundle, inherited: [:]) == nil)
    precondition(AppModel.viewerDoubleForRun(demoMacOS.appendingPathComponent("Other"), inherited: [:]) == nil)
    let full = dir.appendingPathComponent("Ghost Recon")
    let fullContents = full.appendingPathComponent("Contents")
    let fullMacOS = fullContents.appendingPathComponent("MacOS")
    try FileManager.default.createDirectory(at: fullMacOS, withIntermediateDirectories: true)
    var fullPlist = demoPlist
    fullPlist["CFBundleName"] = "Ghost Recon"
    try PropertyListSerialization.data(fromPropertyList: fullPlist, format: .xml, options: 0)
      .write(to: fullContents.appendingPathComponent("Info.plist"))
    try Data(pef).write(to: fullMacOS.appendingPathComponent("Ghost Recon Demo"))
    precondition(AppModel.displayForRun(full, inherited: [:]) == nil)
    precondition(AppModel.viewerDoubleForRun(full, inherited: [:]) == nil)
    try check("truncated", Array(pef.prefix(16)), [])
    var wrongCPU = pef
    wrongCPU.replaceSubrange(8..<12, with: Array("m68k".utf8))
    try check("wrong-cpu", wrongCPU, [])
    var badVersion = pef
    badVersion[15] = 2
    try check("bad-version", badVersion, [])
    var noSections = pef
    noSections[33] = 0
    try check("no-sections", noSections, [])
    try check("ppc-mach-o", [0xfe, 0xed, 0xfa, 0xce, 0, 0, 0, 18], [.powerpc])
    try check("intel-mach-o", [0xce, 0xfa, 0xed, 0xfe, 7, 0, 0, 0], [.intel])
    let defaults = UserDefaults.standard
    let preferenceKeys = ["checkoutPath", "sysrootPath", "recents", "integratedClassic68k",
                          "traceClassixDrawing"]
    let savedPreferences = preferenceKeys.map { defaults.object(forKey: $0) }
    defer {
      for (key, value) in zip(preferenceKeys, savedPreferences) {
        if let value { defaults.set(value, forKey: key) }
        else { defaults.removeObject(forKey: key) }
      }
    }
    let checkout = dir.appendingPathComponent("checkout")
    for folder in [".git", "build/classix", "sysroots/10.5/usr/lib"] {
      try FileManager.default.createDirectory(at: checkout.appendingPathComponent(folder),
                                               withIntermediateDirectories: true)
    }
    for file in ["CMakeLists.txt", "sysroots/10.5/usr/lib/dyld"] {
      try Data().write(to: checkout.appendingPathComponent(file))
    }
    let launcherStub = """
    #!/bin/sh
    if [ "$1" = "--info" ]; then
      echo 'kind:         Classic CODE resources'
      exit 0
    fi
    echo "presentation=${COCAINE_CLASSIC_INTEGRATED-unset}" > "$(dirname "$0")/presentation"
    echo "drawing=${COCAINE_CLASSIX_TRACE_DRAWING-unset}" > "$(dirname "$0")/drawing"
    """
    for binary in ["build/cocaine", "build/classix/cocaine"] {
      let path = checkout.appendingPathComponent(binary)
      try Data(launcherStub.utf8).write(to: path)
      try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: path.path)
    }
    defaults.set(checkout.path, forKey: "checkoutPath")
    defaults.set("", forKey: "sysrootPath")
    defaults.set([], forKey: "recents")
    defaults.removeObject(forKey: "integratedClassic68k")
    defaults.removeObject(forKey: "traceClassixDrawing")
    let launchModel = AppModel()
    let classicTarget = dir.appendingPathComponent("classic-launch-stub")
    try Data().write(to: classicTarget)
    launchModel.target = classicTarget
    await launchModel.run()
    let classicPresentation = checkout.appendingPathComponent("build/classix/presentation")
    let desktopResult = try String(contentsOf: classicPresentation, encoding: .utf8)
    precondition(desktopResult == "presentation=0\n",
                 "68k integration must be opt-in")
    launchModel.integratedClassic68k = true
    await launchModel.run()
    let integratedResult = try String(contentsOf: classicPresentation, encoding: .utf8)
    precondition(integratedResult == "presentation=1\n",
                 "68k integration setting did not reach the runtime")
    launchModel.target = dir.appendingPathComponent("pef")
    await launchModel.run()
    let drawing = try String(contentsOf: checkout.appendingPathComponent("build/classix/drawing"),
                             encoding: .utf8)
    precondition(drawing == "drawing=\(Shell.environment["COCAINE_CLASSIX_TRACE_DRAWING"] ?? "unset")\n",
                 "PEF launch unexpectedly enabled or overwrote QuickDraw tracing")
    launchModel.traceClassixDrawing = true
    await launchModel.run()
    let tracedDrawing = try String(contentsOf: checkout.appendingPathComponent("build/classix/drawing"),
                                   encoding: .utf8)
    precondition(tracedDrawing == "drawing=1\n",
                 "QuickDraw trace setting did not reach the PEF runtime")
    launchModel.traceClassixDrawing = false
    launchModel.target = dir.appendingPathComponent("intel-mach-o")
    await launchModel.run()
    let leopardResult = try String(contentsOf: checkout.appendingPathComponent("build/presentation"),
                                   encoding: .utf8)
    precondition(leopardResult ==
                   "presentation=\(Shell.environment["COCAINE_CLASSIC_INTEGRATED"] ?? "unset")\n",
                 "68k integration changed the Leopard launch environment")
    for (key, value) in zip(preferenceKeys, savedPreferences) {
      if let value { defaults.set(value, forKey: key) }
      else { defaults.removeObject(forKey: key) }
    }
    if CommandLine.arguments.count > 1 {
      let classic = dir.appendingPathComponent("classic")
      try Data().write(to: classic)
      var map = Array(repeating: UInt8(0), count: 62)
      func put16(_ value: UInt16, at offset: Int) {
        map[offset] = UInt8(value >> 8)
        map[offset + 1] = UInt8(value & 0xff)
      }
      put16(28, at: 24)
      put16(62, at: 26)
      map.replaceSubrange(30..<34, with: Array("CODE".utf8))
      put16(1, at: 34)
      put16(10, at: 36)
      put16(0xffff, at: 40)
      put16(1, at: 50)
      put16(0xffff, at: 52)
      map[57] = 28
      let header: [UInt8] = [0, 0, 1, 0, 0, 0, 1, 36, 0, 0, 0, 36, 0, 0, 0, 62]
      map.replaceSubrange(0..<16, with: header)
      let fork = header + Array(repeating: UInt8(0), count: 240) +
        [0, 0, 0, 24] + Array(repeating: UInt8(0), count: 24) +
        [0, 0, 0, 4, 0, 0, 0, 0] + map
      try Data(fork).write(to: URL(fileURLWithPath: classic.path + "/..namedfork/rsrc"))
      precondition(Architectures.of(classic, classicInspector: CommandLine.arguments[1]) == .classic68k,
                   "68k resource fork not recognized")
      precondition(RunMode.auto.supports(.classic68k) && RunMode.powerpc.supports(.classic68k))
      precondition(!RunMode.intel.supports(.classic68k))
      precondition(!RunMode.auto.supports([]) && !RunMode.auto.supports(.modern))
      let empty = dir.appendingPathComponent("empty")
      try Data().write(to: empty)
      precondition(Architectures.of(empty, classicInspector: CommandLine.arguments[1]).isEmpty,
                   "empty file recognized as a 68k application")
      func checkCLI(_ name: String, _ arch: String, _ message: String, _ status: Int32 = 126) throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: CommandLine.arguments[1])
        process.arguments = ["--info", "--arch", arch, dir.appendingPathComponent(name).path]
        let output = Pipe()
        process.standardError = output
        process.standardOutput = output
        try process.run()
        let error = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        precondition(process.terminationStatus == status && error.contains(message), "wrong CLI result: \(error)")
      }
      try checkCLI("pef", "ppc", "PowerPC PEF/CFM", 0)
      try checkCLI("Extensionless Application", "ppc", "PowerPC PEF/CFM", 0)
      try checkCLI("pef", "i386", "is a PowerPC PEF/CFM file, not i386")
      try checkCLI("no-sections", "ppc", "not a Mach-O file")
    }
    if CommandLine.arguments.count > 3 && CommandLine.arguments[2] == "--68k" {
      let program = URL(fileURLWithPath: CommandLine.arguments[3])
      precondition(Architectures.of(program,
                                    classicInspector: CommandLine.arguments[1]) == .classic68k)
      let model = AppModel()
      model.target = program
      model.mode = .auto
      precondition(model.canRunTarget, "68k program is not ready to run")
      model.mode = .intel
      precondition(!model.canRunTarget, "68k program enabled for Intel mode")
    } else if CommandLine.arguments.count > 2 {
      precondition(Architectures.of(URL(fileURLWithPath: CommandLine.arguments[2])) == [.powerpc, .classicPEF])
      if CommandLine.arguments.count > 3 {
        precondition(Architectures.of(URL(fileURLWithPath: CommandLine.arguments[3])) == [.powerpc, .classicPEF])
      }
    }
    print("GUI architecture tests passed")
  }
}
