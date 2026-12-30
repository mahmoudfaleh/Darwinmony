import SwiftUI
import AppKit

extension Machine {
    var model: String { pc ? "MateBook Pro" : "Pura 70 Pro+" }
    var symbol: String { pc ? "desktopcomputer" : "iphone" }
    var version: String { pc ? "7.0.0.105 SP10" : "7.0.0.107 SP8" }
    var disk: String { folder + "/root.ext4" }
    var available: Bool { FileManager.default.fileExists(atPath: folder) }
}
func size(_ path: String) -> Int64 {
    (try? FileManager.default.attributesOfItem(atPath: path)[.size] as? NSNumber)?.int64Value ?? 0
}
let apk = "/Volumes/Files/Droidmony/Software/droidmony-0.2.0.apk"
let bin = "/opt/homebrew/bin/"
let bundle = Bundle.main.bundlePath + "/Contents/"
let package = "moe.n4tsu.ash"

@MainActor final class Manager: ObservableObject {
    let edition: Machine
    @Published var setup = false
    @Published var fullRequested = false
    static var reserved = Set<String>()
    init(_ item: Machine) {
        edition = item
        _sound = AppStorage(wrappedValue:true,item.id+".playback")
        _smooth = AppStorage(wrappedValue:false,item.id+".smooth")
        let defaults=UserDefaults.standard
        displayPreset=defaults.string(forKey:item.id+".displayPreset") ??
            ((defaults.object(forKey:item.id+".performance") as? Bool)==false ? "native":"fast")
        _capture = AppStorage(wrappedValue:true,item.id+".capture")
        _audio = AppStorage(wrappedValue:true,item.id+".audio")
        _fps = AppStorage(wrappedValue:60,item.id+".fps")
        _virtual = AppStorage(wrappedValue:false,item.id+".virtual")
        serial = UserDefaults.standard.string(forKey:item.id+".serial") ?? ""
    }
    var screen:MetalScreen?
    var local:Bool {busy=="Local VM" && screen != nil}
    func releaseMouse(){ if local {screen?.releaseMouse()} else {command("r")} }
    func start(_ full: Bool = false) {
        if local {screen?.show(full);return}
        if viewer { command(full ? "f" : "w"); return }
        guard idle else { return }
        guard edition.ready else {
            log = "Local system image unavailable. Check Files/Droidmony/Images/" + edition.baseName + ".qcow2 and the VM disk."
            return
        }
        let display=MetalScreen(desktop:edition.pc,performance:performance,smooth:smooth,hd:hd,tablet:tablet)
        display?.audioEnabled=sound
        screen=display
        var setupOption = ""
        if !UserDefaults.standard.bool(forKey:"UseFirmwareWizard") {
            setupOption = " local_setup=1"
            if Locale.preferredLanguages.first?.hasPrefix("en-") == true { setupOption += " local_english=1" }
        }
        let args = edition.bootArguments(full:full,headless:display != nil,performance:performance,hd:hd,tablet:tablet) + (display?.args ?? []) + [
            "-kernel",bundle+"Resources/linux","-initrd",bundle+"Resources/initrd",
            "-append","console=ttyAMA0 quiet panic=1 container=1 grow=1 wifi=1"+setupOption+" profile="+edition.rawValue.lowercased()+(display?.tablet==true ? " tablet=1":display?.hd==true ? " display1080=1":display?.fast==true ? " fastdisplay=1":"")]
        run("Local VM",bin+"qemu-system-aarch64",args)
        if task != nil {
            display?.onClose={ [weak self] in self?.stop() }
            display?.launch(edition.name,full:full)
        } else {display?.finish();screen=nil}
    }
    @Published var devices = [String]()
    @Published var serial = ""
    @Published var busy = ""
    @Published var viewer = false
    @Published var log = ""
    @Published var settings = false
    @AppStorage("smooth") var smooth = false
    @Published var displayPreset:String {
        didSet {UserDefaults.standard.set(displayPreset,forKey:edition.id+".displayPreset")}
    }
    var performance:Bool {displayPreset=="fast"}
    var tablet:Bool {displayPreset=="tablet"}
    @AppStorage("playback") var sound=true
    var hd:Bool {displayPreset=="hd"}
    @AppStorage("capture") var capture = true
    @AppStorage("audio") var audio = true
    @AppStorage("fps") var fps = 60
    @AppStorage("virtual") var virtual = false
    var task: Process?
    var input: Pipe?
    var stopped = false
    var idle: Bool { task == nil }
    var connected: Bool { devices.contains(serial) }
    var target: [String] { ["-s",serial] }

    func run(_ name: String, _ path: String, _ args: [String], view: Bool = false,
             done: @escaping (String)->Void = { _ in }) {
        guard idle else { return }
        let process = Process(), out = Pipe(), commands = Pipe()
        process.executableURL = URL(fileURLWithPath:path)
        process.arguments = args
        process.environment = ProcessInfo.processInfo.environment.merging([
            "PATH":bin+":/usr/bin:/bin:/usr/sbin:/sbin", "ADB":bin+"adb",
            "SCRCPY_SERVER_PATH":bundle+"MacOS/scrcpy-server"
        ]) { _, new in new }
        process.standardOutput = out
        process.standardError = out
        process.standardInput = commands
        stopped = false
        log = ""
        do { try process.run() } catch {
            if view || name == "Checking Droidmony" { Self.reserved.remove(serial) }
            log = error.localizedDescription
            return
        }
        if name == "Finding devices" {
            DispatchQueue.main.asyncAfter(deadline:.now()+8) {
                if process.isRunning { process.terminate() }
            }
        }
        task = process
        busy = name
        input = commands
        viewer = view
        DispatchQueue.global().async {
            let handle = out.fileHandleForReading
            while true {
                let data = handle.availableData
                if data.isEmpty { break }
                let line = String(decoding:data, as:UTF8.self)
                DispatchQueue.main.async {
                    self.log = String((self.log + line).suffix(12000))
                    self.screen?.bootProgress(self.log)
                }
            }
            process.waitUntilExit()
            DispatchQueue.main.async {
                if view || name == "Checking Droidmony" { Self.reserved.remove(self.serial) }
                self.screen?.finish()
                self.screen=nil
                self.task = nil
                self.input = nil
                self.busy = ""
                self.viewer = false
                if self.stopped { self.log = "Session closed." }
                else if name == "Finding devices" && process.terminationStatus != 0 { self.devices = []; self.serial = ""; self.log = "Device scan failed. Check the USB connection and refresh." }
                else if process.terminationStatus == 0 { done(self.log) }
                else { self.log = name + " failed.\n" + self.log }
            }
        }
    }
    func scan() {
        run("Finding devices",bin+"adb",["devices"]) { output in
            self.devices = output.split(separator:"\n").compactMap {
                let parts = $0.split(separator:"\t")
                return parts.count == 2 && parts[1] == "device" ? String(parts[0]) : nil
            }
            if !self.connected { self.serial = self.devices.first ?? "" }
            self.log = output.contains("unauthorized") ? "Allow USB debugging on the Android device, then refresh." : ""
        }
    }
    func command(_ key: String) {
        guard viewer else { return }
        try? input?.fileHandleForWriting.write(contentsOf:Data(key.utf8))
    }
    func stop() {
        guard let p = task else { return }
        stopped = true
        if busy == "Local VM" {
            try? input?.fileHandleForWriting.write(contentsOf:Data("shutdown\n".utf8))
            DispatchQueue.main.asyncAfter(deadline:.now()+10) { if p.isRunning { p.terminate() } }
        } else if viewer {
            command("q")
            DispatchQueue.main.asyncAfter(deadline:.now()+1) { if p.isRunning { p.terminate() } }
        } else if p.isRunning { p.terminate() }
    }
    func launch(_ full: Bool) {
        guard connected, idle else { return }
        guard !Self.reserved.contains(serial) else {
            log = "Another VM is using this Android device. Select a different device or close its viewer."
            setup = true
            return
        }
        UserDefaults.standard.set(serial,forKey:edition.id+".serial")
        Self.reserved.insert(serial)
        let e = edition
        run("Checking Droidmony",bin+"adb",target+["shell","pm","path",package]) { result in
            guard result.contains("package:") else { self.log = "Install Droidmony on Android first."; return }
            Self.reserved.insert(self.serial)
            var args = ["--serial="+self.serial,"--window-title=Darwinmony · "+e.name,
                        "--start-app="+package,"--max-fps=\(self.fps)","--keyboard=uhid"]
            if e.pc && self.capture { args.append("--mouse=uhid") }
            if self.virtual { args.append(e.pc ? "--new-display=1920x1080/160" : "--new-display=1080x2220/400") }
            if !self.audio { args.append("--no-audio") }
            if full { args.append("--fullscreen") }
            self.run("Viewing "+e.name,bundle+"MacOS/Viewer",args,view:true)
        }
    }
    func check(_ image: Bool) {
        let e = edition
        var args = ["-machine","virt","-accel","hvf","-cpu","host","-smp","2","-m",image ? "4096":"512",
                    "-kernel",bundle+"Resources/linux","-initrd",bundle+"Resources/initrd",
                    "-append","console=ttyAMA0 quiet panic=1 profile="+e.rawValue.lowercased()+(image ? " container=1":""),
                    "-display","none","-serial","stdio","-monitor","none","-no-reboot","-nic","none"]
        if image {
            args += ["-drive","file="+e.disk+",format=raw,if=none,id=root,snapshot=on","-device","virtio-blk-device,drive=root"]
        }
        run(image ? "Guest console" : "Testing runtime",bin+"qemu-system-aarch64",args)
    }

}

@MainActor final class Machines: ObservableObject {
    let store = MachineStore()
    @Published var sessions: [Manager]
    @Published var selected: Manager?
    @Published var creating = false
    @Published var loading=false
    init() {
        sessions=[]
        reload()
    }
    func reload() {
        guard !loading else {return}
        loading=true
        let source=store
        Task {
            let items=await Task.detached(priority:.userInitiated) {source.load()}.value
            for item in items where !sessions.contains(where: { $0.edition.id == item.id }) {
                sessions.append(Manager(item))
            }
            if selected==nil {selected=sessions.first}
            loading=false
        }
    }
    func add(_ name: String, pc: Bool, ram: Int, storage: Int) throws {
        let item = try store.create(name,pc:pc,ram:ram,storage:storage)
        let next = Manager(item)
        sessions.append(next)
        creating = false
        selected = next
    }
    func stopAll() { sessions.forEach { $0.stop() } }
}

struct NewMachine: View {
    @ObservedObject var machines: Machines
    @State var name = ""
    @State var pc = true
    @State var errorText = ""
    @State var ram = min(6,Machine.maxRAM)
    @State var storage = 48
    var body: some View {
        VStack(alignment:.leading,spacing:16) {
            Text("New Virtual Machine").font(.title2.bold())
            TextField("Name",text:$name)
            Picker("System",selection:$pc) {
                Text("Phone").tag(false)
                Text("Desktop").tag(true)
            }.pickerStyle(.segmented)
            Text(pc ? "MateBook Pro · HarmonyOS 7.0.0.105" : "Pura 70 Pro+ · HarmonyOS 7.0.0.107")
            Divider()
            HStack {
                Label("Memory",systemImage:"memorychip")
                Spacer()
                Stepper("\(ram) GiB",value:$ram,in:2...Machine.maxRAM)
            }
            Slider(value:Binding(get:{ Double(ram) },set:{ ram = Int($0) }),in:2...Double(max(3,Machine.maxRAM)),step:1)
            HStack {
                Label("Storage",systemImage:"internaldrive")
                Spacer()
                Stepper("\(storage) GiB",value:$storage,in:24...512,step:8)
            }
            Slider(value:Binding(get:{ Double(storage) },set:{ storage = Int($0) }),in:24...512,step:8)
            Text("The disk grows as you use it. Each VM stores its own changes on Files.").foregroundStyle(.secondary)
            Text("Local HarmonyOS boot is experimental.").font(.callout)
            if !errorText.isEmpty { Text(errorText).foregroundStyle(.red) }
            HStack {
                Spacer()
                Button("Cancel") { machines.creating = false }.keyboardShortcut(.cancelAction)
                Button("Create") {
                    do { try machines.add(name,pc:pc,ram:ram,storage:storage) }
                    catch { errorText = error.localizedDescription }
                }.keyboardShortcut(.defaultAction).disabled(name.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty)
            }
        }.frame(width:390).padding(24)
    }
}

struct MachineRow: View {
    @ObservedObject var session: Manager
    let selected: Bool
    let select: () -> Void
    var item: Machine { session.edition }
    var body: some View {
        HStack(spacing:9) {
            Button(action:select) {
                HStack(spacing:10) {
                    Image(systemName:item.symbol).font(.system(size:23)).frame(width:30)
                        .foregroundStyle(selected ? Color.white : Color.blue)
                    VStack(alignment:.leading,spacing:2) {
                        Text(item.name).fontWeight(.bold)
                        Text(session.idle ? item.model : session.busy).font(.caption)
                    }.lineLimit(1)
                    Spacer(minLength:0)
                }.contentShape(Rectangle())
            }.help(item.name)
            Button {
                select()
                if session.idle || session.viewer { session.start() } else { session.stop() }
            } label: {
                Image(systemName:session.idle ? "play.circle" : (session.viewer ? "macwindow" : "stop.circle")).font(.system(size:24))
            }.help(session.idle ? "Open "+item.name : (session.viewer ? "Show viewer" : "Stop"))
        }.padding(.horizontal,9).frame(height:56)
        .foregroundStyle(selected ? Color.white : Color.primary)
        .background(selected ? Color.blue.opacity(0.85) : Color.clear,in:RoundedRectangle(cornerRadius:8))
        .listRowInsets(EdgeInsets(top:2,leading:0,bottom:2,trailing:0))
    }
}

struct Library: View {
    @ObservedObject var machines: Machines
    @ObservedObject var m: Manager
    @State var confirm = false
    @State var expanded = false
    var e: Machine { m.edition }
    var remote: Bool { m.connected && m.idle }
    func action(_ title: String,_ symbol: String,_ enabled: Bool, _ body: @escaping () -> Void) -> some View {
        Button(action:body) { Label(title,systemImage:symbol).frame(maxWidth:.infinity,alignment:.leading).contentShape(Rectangle()) }
            .disabled(!enabled)
    }
    func start(_ full: Bool = false) { m.start(full) }
    func row(_ title: String,_ icon: String,_ value: String) -> some View {
        HStack(spacing:13) {
            Image(systemName:icon).frame(width:20)
            Text(title).fontWeight(.semibold)
            Spacer()
            Text(value).foregroundStyle(.secondary).lineLimit(1)
        }.frame(height:38)
    }
    var sidebar: some View {
        List {
            ForEach(machines.sessions,id:\.edition.id) { session in
                MachineRow(session:session,selected:session === m) { machines.selected = session }
            }
            Section("Actions") {
                action("New VM…","plus",true) { machines.creating = true }.keyboardShortcut("n")
                action("Android Device…","cable.connector",m.idle) { m.fullRequested = false; m.setup = true; m.scan() }
                action("Full Screen","arrow.up.left.and.arrow.down.right",m.idle || m.viewer || m.local) { start(true) }
                    .keyboardShortcut("f",modifiers:[.command,.control])
                action("Release Mouse","cursorarrow.motionlines",m.local || (m.viewer && e.pc && m.capture)) { m.releaseMouse() }
                action(m.viewer ? "Close Viewer" : "Stop","stop.fill",!m.idle) { m.stop() }
            }
            Section("Manage") {
                action("Show in Finder","folder",e.available) { NSWorkspace.shared.open(URL(fileURLWithPath:e.folder)) }
                action("Settings…","slider.horizontal.3",m.idle) { m.settings = true }.keyboardShortcut(",")
            }
        }.listStyle(.sidebar).buttonStyle(.plain).navigationSplitViewColumnWidth(min:236,ideal:260,max:310)
    }
    var preview: some View {
        ZStack {
            Color(red:0.78,green:0.78,blue:0.83).aspectRatio(16/9,contentMode:.fit)
            if m.idle || m.viewer {
                Button { start() } label: {
                    Image(systemName:m.viewer ? "macwindow.on.rectangle" : "play.circle.fill")
                        .font(.system(size:89)).foregroundStyle(.black)
                }.buttonStyle(.plain).help(m.viewer ? "Show guest" : "Open "+e.model)
            } else {
                VStack(spacing:12) {
                    ProgressView().controlSize(.large)
                    Text(m.busy).font(.headline)
                    if m.busy == "Local VM" {
                        Text(m.local ? (e.pc ? "Click to capture · ⌃⌥G to release · ⌃⌘F for full screen":"Click or drag to touch · ⌃⌘F for full screen") : "Release Mouse  ⌃⌥G     Full Screen  ⌘F").foregroundStyle(.secondary)
                        Button("Show Guest") {
                            if m.local {m.start()} else if let pid = m.task?.processIdentifier {
                                NSRunningApplication(processIdentifier:pid)?.activate()
                            }
                        }
                    }
                    Button("Stop") { m.stop() }
                }.environment(\.colorScheme,.light)
            }
        }
    }
    var details: some View {
        VStack(spacing:0) {
            row("Status","info.circle",m.idle ? (e.ready ? "Stopped" : "Waiting for system image") : m.busy)
            row("Architecture","cpu","ARM64 · Apple Hypervisor")
            HStack(spacing:13) {
                Image(systemName:"display").frame(width:20)
                Text("Display").fontWeight(.semibold)
                Picker("Display",selection:$m.displayPreset) {
                    Text(e.pc ? "Performance · 896 × 560" : "Performance · 384 × 768").tag("fast")
                    Text(e.pc ? "Standard · 1600 × 1000" : "Standard · 720 × 1440").tag("native")
                    Text(e.pc ? "Tablet · 1280 × 800" : "Tablet · 800 × 1280").tag("tablet")
                    Text(e.pc ? "1080p · 1920 × 1080" : "1080p · 1080 × 1920").tag("hd")
                }.labelsHidden().fixedSize()
                Spacer()
                Toggle("Sound",isOn:$m.sound).help("Play guest audio on the Mac")
                Toggle("Smooth motion",isOn:$m.smooth)
                    .help("Metal estimates intermediate frames between updates. Adds 25 ms of delay and may introduce artifacts.")
            }
                .toggleStyle(.switch).disabled(!m.idle)

            row("Machine",e.symbol,e.model)
            row("HarmonyOS","square.stack.3d.up",e.version)
            row("Memory","memorychip","\(e.ram) GiB")
            row("Storage","externaldrive",e.available ? "\(e.storage) GiB · Files" : "Files drive disconnected")
            if !e.ready {
                Label("The local system image is still required. Connect Files and check the Images folder.",systemImage:"exclamationmark.triangle")
                    .foregroundStyle(.secondary).padding(.top,6)
            }
            Divider().padding(.vertical,9)
            DisclosureGroup("Diagnostics",isExpanded:$expanded) {
                HStack {
                    Button("Test Runtime") { m.check(false) }.disabled(!m.idle)
                    Button("Test Raw Image") { m.check(true) }.disabled(!m.idle || size(e.disk) == 0)
                    Spacer()
                }.padding(.top,8)
            }
                    if !m.log.isEmpty {
                        Text(m.log).font(.system(.callout,design:.monospaced)).textSelection(.enabled).frame(maxWidth:.infinity,alignment:.leading).padding().background(.quaternary,in:RoundedRectangle(cornerRadius:10))
                    }
        }.padding(.horizontal,22).padding(.vertical,12)
    }
    var body: some View {
        NavigationSplitView {
            sidebar
        } detail: {
            ScrollView {
                VStack(spacing:0) { preview; details }
            }
            .navigationTitle(e.name)
            .toolbar {
                ToolbarItem(placement:.navigation) {
                    Button { machines.creating = true } label: { Label("New VM",systemImage:"plus") }
                }
                ToolbarItemGroup {
                    Button { m.fullRequested = false; m.setup = true; m.scan() } label: { Label("Android Device",systemImage:"cable.connector") }.disabled(!m.idle)
                    Button { m.scan() } label: { Label("Refresh",systemImage:"arrow.clockwise") }.disabled(!m.idle)
                    Button { m.releaseMouse() } label: { Label("Release Mouse",systemImage:"cursorarrow.motionlines") }.disabled(!m.local && (!m.viewer || !e.pc || !m.capture))
                    Button { start(true) } label: { Label("Full Screen",systemImage:"arrow.up.left.and.arrow.down.right") }.disabled(!m.idle && !m.viewer && !m.local)
                    Button { start() } label: { Label("Open Guest",systemImage:"play.fill") }.disabled(!m.idle && !m.viewer && !m.local)
                    Button { m.settings = true } label: { Label("Settings",systemImage:"slider.horizontal.3") }.disabled(!m.idle)
                }
            }
        }
        .frame(minWidth:810,minHeight:580)
        .sheet(isPresented:$m.setup) {
            VStack(alignment:.leading,spacing:15) {
                Text("Connect an Android device").font(.title2.bold())
                Text("Connect a supported Android phone by USB, enable USB debugging and approve this Mac. Refresh to find the device.")
                HStack {
                    if m.devices.isEmpty { Text(m.idle ? "No devices found" : m.busy).foregroundStyle(.secondary) }
                    else { Picker("Device",selection:$m.serial) { ForEach(m.devices,id:\.self) { Text($0) } }.disabled(!m.idle) }
                    Spacer()
                    Button("Refresh") { m.scan() }.disabled(!m.idle)
                }
                Divider()
                Text("In Droidmony, create or select the \(e.model) container. Allow \(e.pc ? 22 : 13) GB on Android plus space for any ZIP you transfer.")
                if !m.log.isEmpty { Text(String(m.log.suffix(360))).font(.callout).textSelection(.enabled) }
                HStack {
                    Button("Install Android App…") { confirm = true }.disabled(!remote || size(apk) == 0)
                    Spacer()
                    Button("Done") { m.setup = false }.keyboardShortcut(.cancelAction)
                    Button("Open Guest") { m.setup = false; m.launch(m.fullRequested) }.disabled(!remote).keyboardShortcut(.defaultAction)
                }
            }.frame(width:450).padding(24)
            .confirmationDialog("Install Droidmony 0.2.0 on \(m.serial)?",isPresented:$confirm) {
                Button("Install") { m.run("Installing",bin+"adb",m.target+["install","-r",apk]) }
            }
        }


        .onReceive(Timer.publish(every:1,on:.main,in:.common).autoconnect()) { _ in
            if m.idle { m.objectWillChange.send() }
        }
        .sheet(isPresented:$m.settings) {
            VStack(alignment:.leading,spacing:15) {
                Text("Machine Settings").font(.title2.bold())
                LabeledContent("Memory",value:"\(e.ram) GiB")
                LabeledContent("Virtual disk",value:"\(e.storage) GiB")
                Divider()
                Text("Optional Android viewer").font(.headline)
                Toggle("Capture the mouse on Desktop",isOn:$m.capture)
                Toggle("Forward Android audio",isOn:$m.audio)
                Toggle("Use a separate Android display",isOn:$m.virtual)
                Text("A separate display requests 1920 × 1080 for Desktop and 1080 × 2220 for Phone. Some devices open apps on their main screen.").font(.callout).foregroundStyle(.secondary)
                Picker("Frame rate",selection:$m.fps) { ForEach([30,60,90,120],id:\.self) { Text("\($0) fps") } }.pickerStyle(.segmented)
                HStack { Spacer(); Button("Done") { m.settings = false }.keyboardShortcut(.defaultAction) }
            }.frame(width:410).padding(24)
        }
    }
}

@main struct Darwinmony: App {
    @StateObject var machines = Machines()
    var body: some Scene {
        Window("Darwinmony",id:"library") {
            Group {
                if machines.loading && machines.sessions.isEmpty {
                    VStack(spacing:14) {
                        ProgressView()
                        Text("Opening the VM library").font(.headline)
                        Text("Allow access to the Files drive if macOS asks.").foregroundStyle(.secondary)
                    }.frame(minWidth:810,minHeight:580)
                } else if let selected = machines.selected {
                    Library(machines:machines,m:selected)
                } else {
                    NavigationSplitView {
                        List {
                            Button { machines.creating = true } label: { Label("New VM…",systemImage:"plus") }
                                .keyboardShortcut("n")
                        }.listStyle(.sidebar).buttonStyle(.plain)
                    } detail: {
                        VStack(spacing:14) {
                            Image(nsImage:NSApplication.shared.applicationIconImage).resizable().frame(width:96,height:96)
                            Text("Darwinmony").font(.title.bold())
                            Text("No virtual machines").font(.headline)
                            Text("Choose Phone or Desktop, then set memory and disk size.").foregroundStyle(.secondary)
                            Button("Create Virtual Machine…") { machines.creating = true }
                                .buttonStyle(.borderedProminent).controlSize(.large)
                        }.navigationTitle("Darwinmony")
                        .toolbar { Button { machines.creating = true } label: { Label("New VM",systemImage:"plus") } }
                    }.frame(minWidth:810,minHeight:580)
                }
            }
            .sheet(isPresented:$machines.creating) { NewMachine(machines:machines) }
            .onReceive(NotificationCenter.default.publisher(for:NSApplication.didBecomeActiveNotification)) { _ in
                machines.reload()
                if machines.selected == nil { machines.selected = machines.sessions.first }
            }
            .onDisappear { machines.stopAll() }
            .onReceive(NotificationCenter.default.publisher(for:NSApplication.willTerminateNotification)) { _ in machines.stopAll() }
        }.defaultSize(width:948,height:780)
    }
}
