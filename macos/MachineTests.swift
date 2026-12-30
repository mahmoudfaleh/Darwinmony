import Foundation
@main struct MachineTests {
    static func main() throws {
        let path = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at:path,withIntermediateDirectories:false)
        defer { try? FileManager.default.removeItem(at:path) }
        let store = MachineStore(path.path)
        precondition(store.load().isEmpty)
        precondition((try? store.create("Unusable",pc:true,ram:0)) == nil)
        precondition((try? store.create("Too small",pc:false,storage:3)) == nil)
        let a = try store.create("Office",pc:true,ram:6,storage:80)
        precondition(a.bootArguments(full:true).contains("6G"))
        let args=a.bootArguments(full:false,headless:true)
        precondition(args.contains("virtio-net-device,netdev=wifi"))
        precondition(args.contains("user,id=wifi,ipv6=off"))
        precondition(args.contains(String(min(6,max(2,ProcessInfo.processInfo.activeProcessorCount-2)))))
        let header = try Data(contentsOf:path.appendingPathComponent(a.location+"/System.qcow2"))
        precondition(header[24..<32].reduce(UInt64(0)) { ($0 << 8) | UInt64($1) } == 80 << 30)
        let b = try store.create("Desktop 2",pc:true)
        let c = try store.create("Phone 2",pc:false)
        precondition(a.bootArguments(full:false,headless:true,performance:true).contains("virtio-gpu-device,xres=896,yres=560"))
        precondition(c.bootArguments(full:false,headless:true,performance:true).contains("virtio-gpu-device,xres=384,yres=768"))
        precondition(c.bootArguments(full:false,performance:true).contains("virtio-gpu-device,xres=720,yres=1440"))
        let saved = MachineStore(path.path).load()
        precondition(saved.count == 3 && saved.contains(a) && saved.contains(b) && saved.contains(c))
        precondition(Set(saved.map(\.folder)).count == 3)
        precondition((try? store.create(" office ",pc:false)) == nil)
        precondition((try? store.create("   ",pc:false)) == nil)
        print("Empty library, three restored machines, 6 GiB RAM and 80 GiB disk verified")
    }
}
