import Foundation
@main struct MachineTests {
    static func main() throws {
        let path = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at:path,withIntermediateDirectories:false)
        defer { try? FileManager.default.removeItem(at:path) }
        let store = MachineStore(path.path)
        let a = try store.create("Office",pc:true)
        let b = try store.create("Desktop 2",pc:true)
        let c = try store.create("Phone 2",pc:false)
        let saved = MachineStore(path.path).load()
        precondition(saved.count == 5 && saved.contains(a) && saved.contains(b) && saved.contains(c))
        precondition(Set(saved.map(\.folder)).count == 5)
        precondition((try? store.create(" office ",pc:false)) == nil)
        precondition((try? store.create("   ",pc:false)) == nil)
        print("Five machines restored with independent folders")
    }
}
