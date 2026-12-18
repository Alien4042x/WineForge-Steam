// Platform check for Hedera, adapted from NotProton v1.3.1 helpers/appinfo.swift.
// Copyright NotProton contributors. GPL-3.0, see LICENSE and src/NOTICE.
// Read only the requested app. Missing or ambiguous platforms are inconclusive.
import Foundation

func cacheFiles(_ path: String) -> [String]? {
    var isDir: ObjCBool = false
    guard FileManager.default.fileExists(atPath: path, isDirectory: &isDir) else { return nil }
    guard isDir.boolValue else { return [path] }
    guard let names = try? FileManager.default.contentsOfDirectory(atPath: path) else { return nil }
    let shards = names.filter { $0.hasPrefix("appinfo_") && $0.hasSuffix(".vdf") }.sorted()
    return shards.isEmpty ? nil : shards.map { (path as NSString).appendingPathComponent($0) }
}

enum VDFError: Error {
    case truncated
    case unknownType(UInt8)
    case unknownMagic(UInt32)
    case badStringIndex(UInt32)
    case excessiveNesting
}

indirect enum Value {
    case string(String)
    case number(Int64)
    case section([String: Value])
}

struct Cursor {
    let b: [UInt8]
    var p: Int
    let end: Int

    init(b: [UInt8], p: Int, end: Int? = nil) {
        self.b = b
        self.p = p
        self.end = end ?? b.count
    }

    mutating func u8() throws -> UInt8 {
        guard p < end else { throw VDFError.truncated }
        defer { p += 1 }
        return b[p]
    }

    mutating func u32() throws -> UInt32 {
        guard p + 4 <= end else { throw VDFError.truncated }
        defer { p += 4 }
        return UInt32(b[p]) | UInt32(b[p + 1]) << 8
            | UInt32(b[p + 2]) << 16 | UInt32(b[p + 3]) << 24
    }

    mutating func u64() throws -> UInt64 {
        var v: UInt64 = 0
        for i in 0..<8 {
            guard p + i < end else { throw VDFError.truncated }
            v |= UInt64(b[p + i]) << (8 * UInt64(i))
        }
        p += 8
        return v
    }

    // Values and, before the string table existed, keys are NUL terminated.
    mutating func cstring() throws -> String {
        var end = p
        while end < self.end && b[end] != 0 { end += 1 }
        guard end < self.end else { throw VDFError.truncated }
        let s = String(decoding: b[p..<end], as: UTF8.self)
        p = end + 1
        return s
    }

    // A wide string ends at a NUL pair, not a single NUL.
    mutating func wcstring() throws -> String {
        var end = p
        while end + 1 < self.end && !(b[end] == 0 && b[end + 1] == 0) { end += 2 }
        guard end + 1 < self.end else { throw VDFError.truncated }
        var units: [UInt16] = []
        var i = p
        while i < end {
            units.append(UInt16(b[i]) | UInt16(b[i + 1]) << 8)
            i += 2
        }
        p = end + 2
        return String(decoding: units, as: UTF16.self)
    }

    mutating func skip(_ n: Int) throws {
        guard p + n <= end else { throw VDFError.truncated }
        p += n
    }
}

// v29 moved every key into one table at the end of the file and left an index
// in its place, so the table has to be read before any app can be parsed.
func readStringTable(_ b: [UInt8], at offset: Int) throws -> [String] {
    var c = Cursor(b: b, p: offset)
    let count = try c.u32()
    var out: [String] = []
    guard count <= b.count - c.p else { throw VDFError.truncated }
    for _ in 0..<count { out.append(try c.cstring()) }
    return out
}

func readSection(_ c: inout Cursor, _ table: [String]?, depth: Int = 0) throws -> [String: Value] {
    guard depth < 64 else { throw VDFError.excessiveNesting }
    var out: [String: Value] = [:]
    while true {
        let type = try c.u8()
        // 0x0b is the alternate section terminator the format also allows.
        if type == 0x08 || type == 0x0b { return out }
        let key: String
        if let table = table {
            let i = try c.u32()
            guard Int(i) < table.count else { throw VDFError.badStringIndex(i) }
            key = table[Int(i)]
        } else {
            key = try c.cstring()
        }
        switch type {
        // Handles every type the format defines. An unused-but-legal type inside
        // an app entry would otherwise drop the whole entry and its name.
        case 0x00: out[key] = .section(try readSection(&c, table, depth: depth + 1))
        case 0x01: out[key] = .string(try c.cstring())
        case 0x02: out[key] = .number(Int64(Int32(bitPattern: try c.u32())))
        case 0x03: try c.skip(4)
        case 0x04: try c.skip(4)
        case 0x05: out[key] = .string(try c.wcstring())
        case 0x06: try c.skip(4)
        case 0x07: out[key] = .number(Int64(bitPattern: try c.u64()))
        case 0x0a: out[key] = .number(Int64(bitPattern: try c.u64()))
        default: throw VDFError.unknownType(type)
        }
    }
}

func forEachShardApp(_ b: [UInt8], _ visit: (UInt32, () throws -> [String: Value]) throws -> Bool) throws -> Bool {
    var head = Cursor(b: b, p: 4)
    _ = try head.u32()
    _ = try head.u32()
    _ = try head.u32()
    let count = Int(try head.u32())
    let indexSize = Int(try head.u32())
    let stringCount = Int(try head.u32())
    let stringsSize = Int(try head.u32())
    let dataSize = Int(try head.u32())
    let indexStart = 0x2c
    guard indexStart + indexSize + stringsSize + dataSize == b.count else { throw VDFError.truncated }
    var strings = Cursor(b: b, p: indexStart + indexSize, end: indexStart + indexSize + stringsSize)
    var table: [String] = []
    guard stringCount <= stringsSize else { throw VDFError.truncated }
    for _ in 0..<stringCount { table.append(try strings.cstring()) }
    let dataStart = indexStart + indexSize + stringsSize

    var record = Cursor(b: b, p: indexStart, end: indexStart + indexSize)
    for _ in 0..<count {
        let id = try record.u32()
        let offset = Int(try record.u32())
        let size = Int(try record.u32())
        try record.skip(Int(try record.u32()))
        guard size >= 20, offset <= dataSize, size <= dataSize - offset else { throw VDFError.truncated }
        let start = dataStart + offset + 20
        let end = dataStart + offset + size
        let keys = { () throws -> [String: Value] in
            var kv = Cursor(b: b, p: start, end: end)
            let root = try readSection(&kv, table)
            if case .section(let inner)? = root["appinfo"] { return inner }
            return root
        }
        if try !visit(id, keys) { return true }
    }
    guard record.p == indexStart + indexSize else { throw VDFError.truncated }
    return true
}

// Returns false when the list runs out before the zero appid that ends it.
func forEachApp(_ b: [UInt8], _ visit: (UInt32, () throws -> [String: Value]) throws -> Bool) throws -> Bool {
    var head = Cursor(b: b, p: 0)
    let magic = try head.u32()
    if magic == 0x0756_442A { return try forEachShardApp(b, visit) }
    _ = try head.u32()

    var table: [String]? = nil
    var pos: Int
    var entriesEnd = b.count
    // The sha1 of the entry's own binary vdf arrived in v28, which moves the
    // start of the key data 20 bytes further into every app entry.
    var entryHeader = 60
    switch magic {
    case 0x0756_4429:
        let offset = try head.u64()
        guard offset >= 16, offset < UInt64(b.count) else { throw VDFError.truncated }
        table = try readStringTable(b, at: Int(offset))
        entriesEnd = Int(offset)
        pos = 16
    case 0x0756_4428:
        pos = 8
    case 0x0756_4427:
        pos = 8
        entryHeader = 40
    default:
        throw VDFError.unknownMagic(magic)
    }

    while pos + 4 <= entriesEnd {
        var e = Cursor(b: b, p: pos, end: entriesEnd)
        let id = try e.u32()
        if id == 0 { return true }
        let size = Int(try e.u32())
        guard size >= entryHeader, size <= entriesEnd - pos - 8 else { throw VDFError.truncated }
        let entryEnd = pos + 8 + size
        let start = pos + 8 + entryHeader
        let keys = { () throws -> [String: Value] in
            var kv = Cursor(b: b, p: start, end: entryEnd)
            let root = try readSection(&kv, table)
            // Each entry wraps its keys in one "appinfo" section.
            if case .section(let inner)? = root["appinfo"] { return inner }
            return root
        }
        if try !visit(id, keys) { return true }
        pos = entryEnd
    }
    return false
}


guard CommandLine.arguments.count == 3,
      let id = UInt32(CommandLine.arguments[2]), id > 0, id < 2147483648,
      let files = cacheFiles(CommandLine.arguments[1]) else { exit(2) }
var answer: String?
do {
    for file in files {
        let attr = try FileManager.default.attributesOfItem(atPath: file)
        guard attr[.type] as? FileAttributeType == .typeRegular,
              let n = attr[.size] as? NSNumber, n.intValue > 0, n.intValue <= 134217728,
              let bytes = FileManager.default.contents(atPath: file), bytes.count == n.intValue
        else { exit(2) }
        let isComplete = try forEachApp([UInt8](bytes)) { key, load in
            guard key == id else { return true }
            guard answer == nil, case .section(let common)? = try load()["common"],
                  case .string(let list)? = common["oslist"] else { exit(3) }
            let systems = Set(list.split(separator: ","))
            guard !systems.isEmpty else { exit(3) }
            answer = systems.contains("macos") || systems.contains("osx") ? "macOS" :
                     systems.contains("windows") ? "Windows" : "other"
            return true
        }
        guard isComplete else { exit(2) }
    }
} catch { exit(2) }
guard let answer else { exit(3) }
print("AppID \(id) platform=\(answer)")
