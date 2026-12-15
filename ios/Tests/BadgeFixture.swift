import Foundation

@main
struct BadgeFixture {
    static func main() throws {
        let directory = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
        var sparse = [UInt8](repeating: 0, count: BadgePayload.imageBytes)
        sparse.replaceSubrange(25..<49, with: [UInt8](repeating: 0xff, count: 24))
        let dense = (0..<BadgePayload.imageBytes).map { UInt8(truncatingIfNeeded: $0 * 101 + 37) }
        for (name, fixture) in [("sparse", sparse), ("dense", dense)] {
            guard let payload = BadgePayload.image(fixture) else { preconditionFailure() }
            precondition(payload.count <= 796)
            precondition(payload[1] == (name == "sparse" ? 1 : 0))
            try writeFixture(payload: payload, pixels: fixture, name: name, in: directory)
        }

        let text = Array(dense.prefix(BadgePayload.portraitTextBytes))
        let tiles = Data((0..<BadgePayload.avatarBytes).map { UInt8(truncatingIfNeeded: $0) })
        guard let portrait = BadgePayload.portrait(text: text, avatar: tiles),
              let bitmap = BadgePayload.avatarBitmap(tiles) else { preconditionFailure() }
        precondition(portrait.count == 816)
        precondition(bitmap.count == 2048 && bitmap[1] == 0x08 && bitmap[17] == 0x00 &&
                     bitmap[33] == 0x02 && bitmap[49] == 0x00)
        precondition(BadgePayload.portrait(text: text, avatar: tiles.dropLast()) == nil)
        try writeFixture(payload: portrait, pixels: text + bitmap, name: "portrait", in: directory)

        precondition(BadgePayload.validateText("HELLO\nDESIGN") == nil)
        precondition(BadgePayload.validateText("你好") != nil)
        precondition(BadgePayload.validateText(String(repeating: "x", count: 81)) != nil)
    }

    private static func writeFixture(payload: Data, pixels: [UInt8], name: String, in directory: URL) throws {
        let header = payload.count <= 255
            ? [UInt8(0xd2), UInt8(BadgePayload.mimeType.count), UInt8(payload.count)]
            : [UInt8(0xc2), UInt8(BadgePayload.mimeType.count), 0, 0,
               UInt8(payload.count >> 8), UInt8(truncatingIfNeeded: payload.count)]
        let record = Data(header) + BadgePayload.mimeType + payload
        let tlvHeader = record.count < 255
            ? [UInt8(3), UInt8(record.count)]
            : [UInt8(3), 0xff, UInt8(record.count >> 8), UInt8(truncatingIfNeeded: record.count)]
        let tlv = Data(tlvHeader) + record + Data([0xfe])
        precondition(tlv.count <= 872)
        try tlv.write(to: directory.appendingPathComponent(name + ".tlv"))
        try Data(pixels).write(to: directory.appendingPathComponent(name + ".pixels"))
    }
}
