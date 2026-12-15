import UIKit

enum BadgeArtwork {
    static let panelWidth = 296
    static let panelHeight = 128

    static func pixels(for fields: BadgeFields, hasAvatar: Bool) -> [UInt8]? {
        let width = hasAvatar ? BadgePayload.portraitTextWidth : BadgePayload.width
        let height = hasAvatar ? BadgePayload.portraitTextHeight : BadgePayload.height
        let image = renderer(CGSize(width: width, height: height)).image { context in
            UIColor.white.setFill()
            context.fill(CGRect(x: 0, y: 0, width: width, height: height))
            if hasAvatar {
                line(fields.company, at: CGRect(x: 0, y: 0, width: width, height: 7),
                     size: 7, minimum: 6, weight: .semibold)
                UIColor.black.setFill()
                context.fill(CGRect(x: 0, y: 7, width: width, height: 1))
                let nameRect = CGRect(x: 0, y: 8, width: width, height: 14)
                context.cgContext.saveGState()
                context.cgContext.clip(to: nameRect)
                line(fields.name, at: nameRect, size: 11, minimum: 8, weight: .bold)
                context.cgContext.restoreGState()
                line(fields.footer, at: CGRect(x: 0, y: 22, width: width, height: 8),
                     size: 7, minimum: 6, weight: .semibold)
            } else {
                line(fields.company, at: CGRect(x: 0, y: 0, width: width, height: 10),
                     size: 10, minimum: 7, weight: .semibold)
                UIColor.black.setFill()
                context.fill(CGRect(x: 0, y: 11, width: width, height: 1))
                line(fields.name, at: CGRect(x: 0, y: 13, width: width, height: 20),
                     size: 19, minimum: 10, weight: .bold)
                line(fields.footer, at: CGRect(x: 0, y: 34, width: width, height: 10),
                     size: 9, minimum: 7, weight: .semibold)
            }
        }

        guard let gray = grayscale(image, width: width, height: height) else { return nil }
        var packed = [UInt8](repeating: 0, count: width / 8 * height)
        for i in gray.indices where gray[i] < 190 {
            packed[i / 8] |= 0x80 >> (i % 8)
        }
        return packed
    }

    static func preview(pixels: [UInt8], avatar: Data?) -> UIImage? {
        let width = avatar == nil ? BadgePayload.width : BadgePayload.portraitTextWidth
        let height = avatar == nil ? BadgePayload.height : BadgePayload.portraitTextHeight
        guard pixels.count == width / 8 * height else { return nil }

        let avatarPixels = avatar.flatMap(BadgePayload.avatarBitmap)
        return renderer(CGSize(width: panelWidth, height: panelHeight)).image { context in
            UIColor.white.setFill()
            context.fill(CGRect(x: 0, y: 0, width: panelWidth, height: panelHeight))
            UIColor.black.setFill()
            let textLeft = avatar == nil ? (panelWidth - 2 * width) / 2 : 4
            draw(pixels, width: width, height: height, left: textLeft,
                 top: (panelHeight - 2 * height) / 2, scale: 2, context: context)
            if let avatarPixels {
                draw(avatarPixels, width: BadgePayload.avatarSide, height: BadgePayload.avatarSide,
                     left: panelWidth - BadgePayload.avatarSide, top: 0, scale: 1, context: context)
            }
        }
    }

    private static func draw(_ pixels: [UInt8], width: Int, height: Int, left: Int, top: Int,
                             scale: Int, context: UIGraphicsImageRendererContext) {
        for y in 0..<height {
            for x in 0..<width where pixels[y * (width / 8) + x / 8] & (0x80 >> (x % 8)) != 0 {
                context.fill(CGRect(x: left + scale * x, y: top + scale * y, width: scale, height: scale))
            }
        }
    }

    static func grayscale(_ image: UIImage, width: Int, height: Int) -> [UInt8]? {
        guard let cgImage = image.cgImage else { return nil }
        var gray = [UInt8](repeating: 0xff, count: width * height)
        let drewImage = gray.withUnsafeMutableBytes { bytes -> Bool in
            guard let context = CGContext(data: bytes.baseAddress, width: width, height: height,
                                          bitsPerComponent: 8, bytesPerRow: width,
                                          space: CGColorSpaceCreateDeviceGray(),
                                          bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return false }
            context.draw(cgImage, in: CGRect(x: 0, y: 0, width: width, height: height))
            return true
        }
        return drewImage ? gray : nil
    }

    static func renderer(_ size: CGSize) -> UIGraphicsImageRenderer {
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: size, format: format)
    }

    private static func line(_ text: String, at rect: CGRect, size: CGFloat,
                             minimum: CGFloat, weight: UIFont.Weight) {
        guard !text.isEmpty else { return }
        let paragraph = NSMutableParagraphStyle()
        paragraph.lineBreakMode = .byTruncatingTail
        let string = text as NSString
        var pointSize = size
        var font = UIFont.systemFont(ofSize: pointSize, weight: weight)
        while pointSize > minimum && string.size(withAttributes: [.font: font]).width > rect.width {
            pointSize -= 1
            font = .systemFont(ofSize: pointSize, weight: weight)
        }
        let lineRect = CGRect(x: rect.minX, y: rect.minY + max(0, floor((rect.height - font.lineHeight) / 2)),
                              width: rect.width, height: max(rect.height, ceil(font.lineHeight)))
        string.draw(with: lineRect, options: [.usesLineFragmentOrigin, .truncatesLastVisibleLine],
                    attributes: [.font: font, .foregroundColor: UIColor.black, .paragraphStyle: paragraph],
                    context: nil)
    }
}
