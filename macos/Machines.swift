import Foundation

let libraryRoot = "/Volumes/Files/Droidmony"
struct Machine: Codable, Identifiable, Equatable {
    let id: String
    let name: String
    let pc: Bool
    let memory: Int?
    let capacity: Int?
    var ram: Int { memory ?? 4 }
    var storage: Int { capacity ?? 32 }
    static var maxRAM: Int { max(2, Int(ProcessInfo.processInfo.physicalMemory >> 30) - 4) }
    var rawValue: String { pc ? "Desktop" : "Phone" }
    var location: String { "VMs/" + id }
    var folder: String { libraryRoot + "/" + location }
    var baseName: String { pc ? "MateBook-105" : "Pura-107" }
    var base: String { libraryRoot + "/Images/" + baseName + ".qcow2" }
    var volume: String { folder + "/System.qcow2" }
    var ready: Bool { FileManager.default.fileExists(atPath:base) && FileManager.default.fileExists(atPath:volume) }
    var resolution: String { pc ? "xres=1600,yres=1000" : "xres=720,yres=1440" }
    var performanceResolution:String { pc ? "xres=896,yres=560":"xres=384,yres=768" }
    var tabletResolution:String { pc ? "xres=1280,yres=800":"xres=800,yres=1280" }
    var hdResolution:String { pc ? "xres=1920,yres=1080":"xres=1080,yres=1920" }
    func bootArguments(full: Bool, headless: Bool = false, performance:Bool=false, hd:Bool=false, tablet:Bool=false) -> [String] {
        var args = ["-name",name.replacingOccurrences(of:",",with:" " ),
                    "-machine","virt","-accel","hvf","-cpu","host","-smp",String(min(6,max(2,ProcessInfo.processInfo.activeProcessorCount-2))),"-m","\(ram)G",
                    "-global","virtio-mmio.force-legacy=false","-device","virtio-gpu-device,"+(headless && tablet ? tabletResolution:headless && hd ? hdResolution:headless && performance ? performanceResolution:resolution),
                    "-device","virtio-keyboard-device","-device","virtio-mouse-device",
                    "-display",headless ? "none":"cocoa","-serial","stdio","-monitor","none","-no-reboot","-netdev","user,id=wifi,ipv6=off","-device","virtio-net-device,netdev=wifi",
                    "-drive","file="+volume+",format=qcow2,if=none,id=root","-device","virtio-blk-device,drive=root"]
        if full && !headless { args.append("-full-screen") }
        return args
    }
}

struct MachineStore {
    let root: URL
    init(_ path: String = libraryRoot) { root = URL(fileURLWithPath:path,isDirectory:true) }
    var directory: URL { root.appendingPathComponent("VMs") }
    func load() -> [Machine] {
        let urls = (try? FileManager.default.contentsOfDirectory(at:directory,includingPropertiesForKeys:nil)) ?? []
        let custom = urls.compactMap { url -> Machine? in
            guard UUID(uuidString:url.lastPathComponent) != nil,
                  let data = try? Data(contentsOf:url.appendingPathComponent("machine.json")),
                  let item = try? JSONDecoder().decode(Machine.self,from:data),
                  item.id == url.lastPathComponent else { return nil }
            return item
        }
        return custom.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }
    func create(_ input: String, pc: Bool, ram: Int = 4, storage: Int = 32) throws -> Machine {
        let name = input.trimmingCharacters(in:.whitespacesAndNewlines)
        guard !name.isEmpty, name.count <= 48, !load().contains(where: { $0.name.caseInsensitiveCompare(name) == .orderedSame }) else {
            throw NSError(domain:"Machines",code:1,userInfo:[NSLocalizedDescriptionKey:"Choose a unique name of 1 to 48 characters."])
        }
        guard FileManager.default.fileExists(atPath:root.path) else {
            throw NSError(domain:"Machines",code:2,userInfo:[NSLocalizedDescriptionKey:"Connect the Files drive first."])
        }
        guard (2...Machine.maxRAM).contains(ram), (24...512).contains(storage) else {
            throw NSError(domain:"Machines",code:3,userInfo:[NSLocalizedDescriptionKey:"Invalid memory or disk size."])
        }
        let item = Machine(id:UUID().uuidString,name:name,pc:pc,memory:ram,capacity:storage)
        let url = directory.appendingPathComponent(item.id)
        try FileManager.default.createDirectory(at:url,withIntermediateDirectories:true)
        let tool = Process()
        tool.executableURL = URL(fileURLWithPath:"/opt/homebrew/bin/qemu-img")
        tool.currentDirectoryURL = url
        tool.arguments = ["create","-q","-f","qcow2","-u","-F","qcow2","-b","../../Images/"+item.baseName+".qcow2","System.qcow2","\(storage)G"]
        try tool.run()
        tool.waitUntilExit()
        guard tool.terminationStatus == 0 else {
            throw NSError(domain:"Machines",code:4,userInfo:[NSLocalizedDescriptionKey:"Could not allocate the virtual disk on Files."])
        }
        try JSONEncoder().encode(item).write(to:url.appendingPathComponent("machine.json"),options:.atomic)
        return item
    }
}
