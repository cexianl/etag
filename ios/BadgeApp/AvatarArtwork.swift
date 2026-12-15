import ImageIO
import UIKit

enum AvatarArtwork {
    private static let quadrantMasks: [UInt16] = [0xCC00, 0x3300, 0x00CC, 0x0033]
    private static let shades = BadgePayload.avatarMasks.map { mask in
        quadrantMasks.map { 4 * 255 - (mask & $0).nonzeroBitCount * 255 }
    }

    static func source(from data: Data) -> UIImage? {
        guard let source = CGImageSourceCreateWithData(data as CFData, nil),
              let image = CGImageSourceCreateThumbnailAtIndex(source, 0, [
                kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceCreateThumbnailWithTransform: true,
                kCGImageSourceThumbnailMaxPixelSize: 2048
              ] as CFDictionary) else { return nil }
        return UIImage(cgImage: image)
    }

    static func tiles(from image: UIImage, crop: AvatarCrop) -> Data? {
        let side = BadgePayload.avatarSide
        let size = CGSize(width: side, height: side)
        let square = BadgeArtwork.renderer(size).image { context in
            UIColor.white.setFill()
            context.fill(CGRect(origin: .zero, size: size))
            context.cgContext.interpolationQuality = .high
            image.draw(in: crop.imageRect(in: CGFloat(side)))
        }
        guard let gray = BadgeArtwork.grayscale(square, width: side, height: side) else { return nil }

        let tileSide = BadgePayload.avatarTileSide
        let tileCount = BadgePayload.avatarTilesPerRow * BadgePayload.avatarTilesPerRow
        var packed = [UInt8](repeating: 0, count: BadgePayload.avatarBytes)
        for tile in 0..<tileCount {
            let row = tile / BadgePayload.avatarTilesPerRow * tileSide
            let col = tile % BadgePayload.avatarTilesPerRow * tileSide
            var luminance = [0, 0, 0, 0]
            for y in 0..<tileSide {
                for x in 0..<tileSide {
                    luminance[y / 2 * 2 + x / 2] += Int(gray[(row + y) * side + col + x])
                }
            }

            // Match local brightness in four quadrants so the tiles can preserve edges.
            var best = 0
            var bestError = Int.max
            for candidate in shades.indices {
                var error = 0
                for quadrant in luminance.indices {
                    let difference = luminance[quadrant] - shades[candidate][quadrant]
                    error += difference * difference
                }
                if error < bestError {
                    best = candidate
                    bestError = error
                }
            }
            packed[tile / 2] |= UInt8(best) << (tile.isMultiple(of: 2) ? 4 : 0)
        }
        return Data(packed)
    }
}

struct AvatarCrop {
    let sourceSize: CGSize
    var zoom: CGFloat = 1
    // Offset in units of the visible square, so the preview and bitmap share the crop.
    var offset: CGSize = .zero

    func imageRect(in side: CGFloat) -> CGRect {
        let scale = side / min(sourceSize.width, sourceSize.height) * zoom
        let size = CGSize(width: sourceSize.width * scale, height: sourceSize.height * scale)
        let xLimit = max(0, (size.width - side) / 2)
        let yLimit = max(0, (size.height - side) / 2)
        let x = min(xLimit, max(-xLimit, offset.width * side))
        let y = min(yLimit, max(-yLimit, offset.height * side))
        return CGRect(x: -xLimit + x, y: -yLimit + y, width: size.width, height: size.height)
    }

    mutating func constrainOffset() {
        let rect = imageRect(in: 1)
        offset = CGSize(width: rect.midX - 0.5, height: rect.midY - 0.5)
    }
}
