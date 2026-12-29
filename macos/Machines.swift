import Foundation

let libraryRoot = "/Volumes/Files/Droidmony"
struct Machine: Codable, Identifiable, Equatable {
    let id: String
    let name: String
    let pc: Bool
    var rawValue: String { pc ? "Desktop" : "Phone" }
    var location: String { id == rawValue ? rawValue : "VMs/" + id }
    var folder: String { libraryRoot + "/" + location }
    static let phone = Machine(id:"Phone",name:"Phone",pc:false)
    static let desktop = Machine(id:"Desktop",name:"Desktop",pc:true)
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
        return [.phone,.desktop] + custom.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }
    func create(_ input: String, pc: Bool) throws -> Machine {
        let name = input.trimmingCharacters(in:.whitespacesAndNewlines)
        guard !name.isEmpty, name.count <= 48, !load().contains(where: { $0.name.caseInsensitiveCompare(name) == .orderedSame }) else {
            throw NSError(domain:"Machines",code:1,userInfo:[NSLocalizedDescriptionKey:"Choose a unique name of 1 to 48 characters."])
        }
        guard FileManager.default.fileExists(atPath:root.path) else {
            throw NSError(domain:"Machines",code:2,userInfo:[NSLocalizedDescriptionKey:"Connect the Files drive first."])
        }
        let item = Machine(id:UUID().uuidString,name:name,pc:pc)
        let url = directory.appendingPathComponent(item.id)
        try FileManager.default.createDirectory(at:url,withIntermediateDirectories:true)
        try JSONEncoder().encode(item).write(to:url.appendingPathComponent("machine.json"),options:.atomic)
        return item
    }
}
