import Foundation

enum BadgeMode: String, CaseIterable, Identifiable {
    case graphic
    case text

    var id: Self { self }

    var title: String {
        switch self {
        case .graphic: "图形工牌"
        case .text: "纯文本"
        }
    }
}

struct BadgeFields: Equatable {
    let name: String
    let company: String
    let department: String
    let role: String

    init(name: String, company: String, department: String, role: String) {
        self.name = Self.singleLine(name)
        self.company = Self.singleLine(company)
        self.department = Self.singleLine(department)
        self.role = Self.singleLine(role)
    }

    private static func singleLine(_ value: String) -> String {
        value.split(whereSeparator: \.isWhitespace).joined(separator: " ")
    }

    var footer: String {
        [department, role].filter { !$0.isEmpty }.joined(separator: " / ")
    }

    var plainText: String {
        [name, company, department, role].filter { !$0.isEmpty }.joined(separator: "\n")
    }

    var preview: Self {
        name.isEmpty && company.isEmpty && department.isEmpty && role.isEmpty
            ? Self(name: "林一帆", company: "示例公司", department: "产品设计", role: "设计师")
            : Self(name: name.isEmpty ? "姓名" : name, company: company, department: department, role: role)
    }
}

enum BadgePayload {
    static let width = 144
    static let height = 44
    static let imageBytes = width / 8 * height
    static let portraitTextWidth = 80
    static let portraitTextHeight = 30
    static let portraitTextBytes = portraitTextWidth / 8 * portraitTextHeight
    static let avatarSide = 128
    static let avatarTileSide = 4
    static let avatarTilesPerRow = avatarSide / avatarTileSide
    static let avatarBytes = avatarTilesPerRow * avatarTilesPerRow / 2

    // Each mask is a 4×4 tile, high bit first. Firmware uses the same palette.
    static let avatarMasks: [UInt16] = [
        0x0000, 0x8020, 0xA0A0, 0xA5A5, 0xAFAF, 0xFDF7, 0xFFFF, 0x3333,
        0xCCCC, 0x00FF, 0xFF00, 0x137F, 0x8CEF, 0xFEC8, 0xF731, 0xAAFF
    ]

    static let mimeType = Data("application/vnd.cc2630.badge".utf8)
    static let textLimit = 80

    static func validateText(_ text: String) -> String? {
        if !text.utf8.allSatisfy({ $0 == 0x0a || (0x20...0x7e).contains($0) }) {
            return "纯文本模式仅支持英文、数字和 ASCII 符号。"
        }
        if text.utf8.count > textLimit {
            return "纯文本最多 \(textLimit) 字符，含换行。"
        }
        return nil
    }

    static func image(_ pixels: [UInt8]) -> Data? {
        guard pixels.count == imageBytes else { return nil }
        let compressed = encodeRuns(pixels)
        let checksum = crc16(pixels)
        let useRuns = compressed.count < pixels.count
        var bytes = Data([1, useRuns ? 1 : 0, UInt8(checksum >> 8), UInt8(truncatingIfNeeded: checksum)])
        bytes.append(contentsOf: useRuns ? compressed : pixels)
        return bytes
    }

    static func portrait(text: [UInt8], avatar: Data) -> Data? {
        guard text.count == portraitTextBytes, avatar.count == avatarBytes else { return nil }
        let body = text + Array(avatar)
        let checksum = crc16(body)
        return Data([2, 0, UInt8(checksum >> 8), UInt8(truncatingIfNeeded: checksum)] + body)
    }

    static func avatarBitmap(_ data: Data) -> [UInt8]? {
        guard data.count == avatarBytes else { return nil }
        let side = avatarSide
        let tileSide = avatarTileSide
        let tilesPerRow = avatarTilesPerRow
        var bitmap = [UInt8](repeating: 0, count: side * side / 8)
        for (i, byte) in data.enumerated() {
            let leftTile = i * 2
            let row = leftTile / tilesPerRow * tileSide
            let column = leftTile % tilesPerRow * tileSide / 8
            let left = avatarMasks[Int(byte >> 4)]
            let right = avatarMasks[Int(byte & 0x0f)]
            for y in 0..<tileSide {
                let shift = 12 - 4 * y
                let leftRow = UInt8((left >> shift) & 0x0f)
                let rightRow = UInt8((right >> shift) & 0x0f)
                bitmap[(row + y) * (side / 8) + column] = (leftRow << 4) | rightRow
            }
        }
        return bitmap
    }

    // Literal token 00–7F carries the next 1–128 bytes; 80–FF repeats one byte 3–130 times.
    private static func encodeRuns(_ bytes: [UInt8]) -> [UInt8] {
        func runLength(at start: Int) -> Int {
            var end = start + 1
            let limit = min(start + 130, bytes.count)
            while end < limit && bytes[end] == bytes[start] { end += 1 }
            return end - start
        }

        var coded: [UInt8] = []
        var offset = 0
        while offset < bytes.count {
            let run = runLength(at: offset)
            if run >= 3 {
                coded += [0x80 | UInt8(run - 3), bytes[offset]]
                offset += run
            } else {
                let start = offset
                repeat {
                    offset += 1
                } while offset < bytes.count && offset - start < 128 && runLength(at: offset) < 3
                coded.append(UInt8(offset - start - 1))
                coded.append(contentsOf: bytes[start..<offset])
            }
        }
        return coded
    }

    private static func crc16(_ bytes: [UInt8]) -> UInt16 {
        var crc: UInt16 = 0xffff
        for byte in bytes {
            crc ^= UInt16(byte) << 8
            for _ in 0..<8 {
                let highBit = crc & 0x8000 != 0
                crc <<= 1
                if highBit { crc ^= 0x1021 }
            }
        }
        return crc
    }
}
