import SwiftUI

struct AvatarCropView: View {
    let image: UIImage
    let onSave: (Data) -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var crop: AvatarCrop
    @State private var conversionFailed = false
    @GestureState private var translation: CGSize = .zero

    init(image: UIImage, onSave: @escaping (Data) -> Void) {
        self.image = image
        self.onSave = onSave
        _crop = State(initialValue: AvatarCrop(sourceSize: image.size))
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 18) {
                    cropPreview
                    Text("拖动照片和调整缩放，保留头像需要的区域。")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Slider(value: $crop.zoom, in: 1...4) { Text("头像缩放") }
                        .onChange(of: crop.zoom) { _, _ in crop.constrainOffset() }
                    if conversionFailed {
                        Text("无法生成头像，请重新选择照片。")
                            .foregroundStyle(.red)
                    }
                }
                .frame(maxWidth: 460)
                .padding(20)
                .frame(maxWidth: .infinity)
            }
            .navigationTitle("裁剪头像")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("取消") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("应用") {
                        guard let avatar = AvatarArtwork.tiles(from: image, crop: crop) else {
                            conversionFailed = true
                            return
                        }
                        onSave(avatar)
                        dismiss()
                    }
                }
            }
        }
    }

    private var cropPreview: some View {
        GeometryReader { geometry in
            let side = geometry.size.width
            let rect = draggedCrop(by: translation, in: side).imageRect(in: side)
            ZStack(alignment: .topLeading) {
                Color.white
                Image(uiImage: image)
                    .resizable()
                    .frame(width: rect.width, height: rect.height)
                    .position(x: rect.midX, y: rect.midY)
                Path { path in
                    for line in [side / 3, side * 2 / 3] {
                        path.move(to: CGPoint(x: line, y: 0))
                        path.addLine(to: CGPoint(x: line, y: side))
                        path.move(to: CGPoint(x: 0, y: line))
                        path.addLine(to: CGPoint(x: side, y: line))
                    }
                }
                .stroke(.white.opacity(0.65), lineWidth: 1)
                .allowsHitTesting(false)
            }
            .clipped()
            .contentShape(Rectangle())
            .gesture(DragGesture()
                .updating($translation) { value, state, _ in state = value.translation }
                .onEnded { value in
                    crop = draggedCrop(by: value.translation, in: side)
                    crop.constrainOffset()
                })
        }
        .aspectRatio(1, contentMode: .fit)
        .accessibilityLabel("头像裁剪区域")
    }

    private func draggedCrop(by translation: CGSize, in side: CGFloat) -> AvatarCrop {
        var result = crop
        guard side > 0 else { return result }
        result.offset.width += translation.width / side
        result.offset.height += translation.height / side
        return result
    }
}
