import PhotosUI
import SwiftUI

struct BadgeEditorView: View {
    @AppStorage("badge.name") private var name = ""
    @AppStorage("badge.company") private var company = ""
    @AppStorage("badge.department") private var department = ""
    @AppStorage("badge.role") private var role = ""
    @AppStorage("badge.mode") private var mode: BadgeMode = .graphic
    @AppStorage("badge.avatar") private var avatar = Data()
    @State private var photoSelection: PhotosPickerItem?
    @State private var cropSource: CropSource?
    @State private var loadingPhoto = false
    @State private var photoError: String?
    @StateObject private var writer = BadgeNFCWriter()
    @FocusState private var editingField: Field?

    private enum Field { case name, company, department, role }
    private struct CropSource: Identifiable {
        let id = UUID()
        let image: UIImage
    }
    private let accent = Color(red: 0.13, green: 0.40, blue: 0.36)
    private let canvas = Color(red: 0.95, green: 0.96, blue: 0.95)
    private let ink = Color(red: 0.10, green: 0.16, blue: 0.14)

    private var fields: BadgeFields {
        BadgeFields(name: name, company: company, department: department, role: role)
    }

    private var validation: String? {
        mode == .text ? BadgePayload.validateText(fields.plainText) : nil
    }

    private var portrait: Data? {
        mode == .graphic && avatar.count == BadgePayload.avatarBytes ? avatar : nil
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 24) {
                header
                preview
                if mode == .graphic {
                    avatarControls
                }
                VStack(alignment: .leading, spacing: 10) {
                    Text("工牌信息").font(.headline)
                    VStack(spacing: 0) {
                        field("姓名", prompt: "必填", text: $name, item: .name, purpose: .name)
                        Divider()
                        field("公司", prompt: "选填", text: $company, item: .company, purpose: .organizationName)
                        Divider()
                        field("部门", prompt: "选填", text: $department, item: .department)
                        Divider()
                        field("职位", prompt: "选填", text: $role, item: .role, purpose: .jobTitle)
                    }
                    .padding(.horizontal, 16)
                    .background(.white, in: RoundedRectangle(cornerRadius: 17))
                }
                VStack(alignment: .leading, spacing: 10) {
                    Text("写入模式").font(.headline)
                    Picker("写入模式", selection: $mode) {
                        ForEach(BadgeMode.allCases) { Text($0.title).tag($0) }
                    }
                    .pickerStyle(.segmented)
                    Text(validation ?? modeHint)
                        .font(.footnote)
                        .foregroundStyle(validation == nil ? ink.opacity(0.68) : .red)
                }
                if let message = writer.status.message {
                    Label(message, systemImage: statusIcon)
                        .font(.subheadline)
                        .foregroundStyle(statusColor)
                        .accessibilityIdentifier("nfcStatus")
                        .accessibilityAddTraits(.updatesFrequently)
                }
            }
            .frame(maxWidth: 520)
            .padding(.horizontal, 22)
            .padding(.top, 18)
            .padding(.bottom, 24)
        }
        .scrollDismissesKeyboard(.interactively)
        .frame(maxWidth: .infinity)
        .foregroundStyle(ink)
        .background(canvas.ignoresSafeArea())
        .safeAreaInset(edge: .bottom) {
            writeBar
        }
        .tint(accent)
        .preferredColorScheme(.light)
        .onChange(of: photoSelection) { _, selection in
            if let selection { loadPhoto(selection) }
        }
        .sheet(item: $cropSource) { source in
            AvatarCropView(image: source.image) { avatar = $0 }
        }
    }

    private var modeHint: String {
        if mode == .text { return "兼容只显示英文和数字的旧固件。" }
        if portrait != nil { return "头像需搭配支持头像的新版固件。" }
        return "支持中文，需工牌已安装图形固件。"
    }

    private var header: some View {
        ViewThatFits(in: .horizontal) {
            HStack(alignment: .center, spacing: 10) {
                Text("电子工牌")
                    .font(.largeTitle.bold())
                Spacer()
                Image(systemName: "person.text.rectangle")
                    .font(.system(size: 25, weight: .medium))
                    .foregroundStyle(accent)
                    .accessibilityHidden(true)
            }
            Text("电子工牌").font(.largeTitle.bold())
        }
    }

    private var preview: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("屏幕预览").font(.headline)
                Spacer()
                Text("296 × 128")
                    .font(.caption.monospacedDigit())
                    .foregroundStyle(ink.opacity(0.68))
            }
            ZStack(alignment: .topLeading) {
                Color.white
                if mode == .graphic,
                   let pixels = BadgeArtwork.pixels(for: fields.preview, hasAvatar: portrait != nil),
                   let image = BadgeArtwork.preview(pixels: pixels, avatar: portrait) {
                    Image(uiImage: image)
                        .resizable()
                        .interpolation(.none)
                        .scaledToFit()
                } else if mode == .text {
                    Text(fields.preview.plainText)
                        .font(.system(.caption, design: .monospaced))
                        .foregroundStyle(.black)
                        .lineLimit(6)
                        .padding(12)
                } else {
                    Text("暂时无法生成预览。")
                        .font(.footnote)
                        .padding(12)
                }
            }
            .aspectRatio(CGFloat(BadgeArtwork.panelWidth) / CGFloat(BadgeArtwork.panelHeight), contentMode: .fit)
            .clipShape(RoundedRectangle(cornerRadius: 12))
            .padding(8)
            .background(ink, in: RoundedRectangle(cornerRadius: 20))
            .accessibilityLabel("工牌预览")
            .accessibilityValue(fields.preview.plainText + (portrait == nil ? "" : "，右侧有黑白头像"))
        }
    }

    private var avatarControls: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("头像").font(.headline)
                Spacer()
                Text("128 × 128")
                    .font(.caption.monospacedDigit())
                    .foregroundStyle(ink.opacity(0.68))
            }
            HStack(spacing: 14) {
                PhotosPicker(selection: $photoSelection, matching: .images) {
                    Label(portrait == nil ? "从照片导入" : "更换照片", systemImage: "photo")
                }
                .buttonStyle(.bordered)
                .disabled(loadingPhoto || writer.busy)
                if loadingPhoto {
                    ProgressView().accessibilityLabel("正在载入照片")
                } else if portrait != nil {
                    Button("移除头像") {
                        avatar = Data()
                        photoError = nil
                    }
                    .disabled(writer.busy)
                }
            }
            if let photoError {
                Text(photoError).font(.footnote).foregroundStyle(.red)
            }
        }
    }

    private func loadPhoto(_ selection: PhotosPickerItem) {
        editingField = nil
        loadingPhoto = true
        photoError = nil
        Task {
            defer {
                loadingPhoto = false
                photoSelection = nil
            }
            do {
                guard let data = try await selection.loadTransferable(type: Data.self),
                      let image = AvatarArtwork.source(from: data) else {
                    photoError = "无法读取这张照片，请选择另一张。"
                    return
                }
                cropSource = CropSource(image: image)
            } catch {
                photoError = "照片载入失败，请重试。"
            }
        }
    }

    private func field(_ label: String, prompt: String, text: Binding<String>,
                       item: Field, purpose: UITextContentType? = nil) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(label).font(.subheadline.weight(.medium))
                .frame(minWidth: 46, alignment: .leading)
                .accessibilityHidden(true)
            TextField(prompt, text: text)
                .accessibilityLabel(label)
                .textContentType(purpose)
                .textInputAutocapitalization(.never)
                .autocorrectionDisabled()
                .focused($editingField, equals: item)
                .submitLabel(item == .role ? .done : .next)
                .onSubmit {
                    switch item {
                    case .name: editingField = .company
                    case .company: editingField = .department
                    case .department: editingField = .role
                    case .role: editingField = nil
                    }
                }
        }
        .padding(.vertical, 13)
    }

    private var writeBar: some View {
        VStack(spacing: 7) {
            Button {
                editingField = nil
                writer.write(fields: fields, mode: mode, avatar: portrait)
            } label: {
                HStack(spacing: 9) {
                    if writer.busy {
                        ProgressView().tint(.white)
                    } else {
                        Image(systemName: "wave.3.right")
                    }
                    Text(writer.busy ? "正在处理 NFC" : "靠近写入")
                        .font(.headline)
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 15)
            }
            .buttonStyle(.borderedProminent)
            .buttonBorderShape(.roundedRectangle(radius: 15))
            .disabled(fields.name.isEmpty || validation != nil || writer.busy || loadingPhoto || !writer.nfcAvailable)

            if let reason = writer.nfcUnavailableReason {
                Text(reason).font(.caption)
            }
        }
        .frame(maxWidth: 520)
        .padding(.horizontal, 22)
        .padding(.top, 10)
        .padding(.bottom, 8)
        .frame(maxWidth: .infinity)
        .background(canvas)
    }

    private var statusIcon: String {
        switch writer.status {
        case .verified: "checkmark.circle.fill"
        case .failed: "exclamationmark.circle"
        default: "info.circle"
        }
    }

    private var statusColor: Color {
        if case .failed = writer.status { return .red }
        return ink
    }
}
