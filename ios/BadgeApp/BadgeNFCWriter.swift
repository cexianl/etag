import CoreNFC
import SwiftUI

final class BadgeNFCWriter: NSObject, ObservableObject, NFCTagReaderSessionDelegate {
    enum Status: Equatable {
        case idle, scanning, writing, verified, canceled
        case failed(String)

        var message: String? {
            switch self {
            case .idle: nil
            case .scanning: "将 iPhone 顶部靠近工牌背面的 NFC 线圈。"
            case .writing: "正在写入并读回校验，请保持手机贴近。"
            case .verified: "写入并读回成功。移开手机，等待工牌刷新。"
            case .canceled: "已取消本次 NFC 操作。"
            case .failed(let reason): reason
            }
        }
    }

    @Published private(set) var status: Status = .idle
    private var session: NFCTagReaderSession?
    private var message: NFCNDEFMessage?

    var busy: Bool { status == .scanning || status == .writing }
    var nfcAvailable: Bool { nfcUnavailableReason == nil }

    var nfcUnavailableReason: String? {
#if BADGE_PREVIEW
        return "真机预览版仅支持编辑、裁剪和预览。"
#else
        return NFCTagReaderSession.readingAvailable ? nil : "请在支持 NFC 的 iPhone 上写入。"
#endif
    }

    func write(fields: BadgeFields, mode: BadgeMode, avatar: Data?) {
        guard session == nil, !fields.name.isEmpty else { return }
        if let reason = nfcUnavailableReason {
            status = .failed(reason)
            return
        }

        let record: NFCNDEFPayload
        switch mode {
        case .graphic:
            guard let pixels = BadgeArtwork.pixels(for: fields, hasAvatar: avatar != nil) else {
                status = .failed("工牌图像生成失败。")
                return
            }
            let data = if let avatar {
                BadgePayload.portrait(text: pixels, avatar: avatar)
            } else {
                BadgePayload.image(pixels)
            }
            guard let payload = data else {
                status = .failed("工牌图像编码失败。")
                return
            }
            record = NFCNDEFPayload(format: .media, type: BadgePayload.mimeType,
                                    identifier: Data(), payload: payload)
        case .text:
            if let error = BadgePayload.validateText(fields.plainText) {
                status = .failed(error)
                return
            }
            guard let payload = NFCNDEFPayload.wellKnownTypeTextPayload(
                string: fields.plainText, locale: Locale(identifier: "en")
            ) else {
                status = .failed("文本记录生成失败。")
                return
            }
            record = payload
        }

        guard let reader = NFCTagReaderSession(pollingOption: .iso14443, delegate: self, queue: .main) else {
            status = .failed("无法启动 NFC 会话。")
            return
        }
        message = NFCNDEFMessage(records: [record])
        session = reader
        status = .scanning
        reader.alertMessage = "将 iPhone 顶部靠近电子工牌。"
        reader.begin()
    }

    func tagReaderSessionDidBecomeActive(_ session: NFCTagReaderSession) {}

    func tagReaderSession(_ session: NFCTagReaderSession, didInvalidateWithError error: Error) {
        guard self.session === session else { return }
        self.session = nil
        message = nil
        guard busy else { return }
        if (error as? NFCReaderError)?.code == .readerSessionInvalidationErrorUserCanceled {
            status = .canceled
        } else {
            status = .failed("NFC 会话结束。请重新靠近工牌。")
        }
    }

    func tagReaderSession(_ session: NFCTagReaderSession, didDetect tags: [NFCTag]) {
        guard self.session === session, status == .scanning, let message else { return }
        guard tags.count == 1, let tag = tags.first else {
            fail("一次只能写入一块工牌，请移开其他标签后重试。", in: session)
            return
        }
        guard case .miFare(let ndefTag) = tag, ndefTag.mifareFamily == .ultralight else {
            fail("请靠近兼容的 NTAG 工牌。", in: session)
            return
        }

        status = .writing
        session.alertMessage = "正在写入并校验，请保持贴近。"
        session.connect(to: tag) { [weak self] error in
            guard let self, self.session === session else { return }
            if error != nil {
                self.fail("连接工牌失败，请保持贴近后重试。", in: session)
                return
            }
            self.checkAndWrite(message, to: ndefTag, in: session)
        }
    }

    private func checkAndWrite(_ message: NFCNDEFMessage, to tag: NFCMiFareTag,
                               in session: NFCTagReaderSession) {
        tag.queryNDEFStatus { [weak self] state, capacity, error in
            guard let self, self.session === session else { return }
            if error != nil {
                self.fail("无法读取标签状态，请移开手机后重试。", in: session)
                return
            }
            switch state {
            case .readWrite: break
            case .readOnly:
                self.fail("标签报告为只读。", in: session)
                return
            default:
                self.fail("标签不支持 NDEF 写入，请检查工牌的 NFC 配置。", in: session)
                return
            }
            guard message.length <= capacity else {
                self.fail("标签容量不足。可切换纯文本模式，或检查工牌的 NDEF 容量。", in: session)
                return
            }
            tag.writeNDEF(message) { [weak self] error in
                guard let self, self.session === session else { return }
                if error != nil {
                    self.fail("写入失败。请贴稳手机后重试；如果只有图形写不进去，请检查标签后续页的写入权限。", in: session)
                    return
                }
                self.verify(message, on: tag, in: session)
            }
        }
    }

    private func verify(_ message: NFCNDEFMessage, on tag: NFCMiFareTag,
                        in session: NFCTagReaderSession) {
        tag.readNDEF { [weak self] readback, error in
            guard let self, self.session === session else { return }
            guard error == nil, let actual = readback?.records,
                  actual.count == message.records.count,
                  zip(actual, message.records).allSatisfy({ lhs, rhs in
                      lhs.typeNameFormat == rhs.typeNameFormat && lhs.type == rhs.type &&
                      lhs.identifier == rhs.identifier && lhs.payload == rhs.payload
                  }) else {
                self.fail("标签已应答写入，但未通过读回校验。请重新靠近工牌再试。", in: session)
                return
            }
            self.status = .verified
            session.alertMessage = "写入并校验成功。移开手机，等待工牌刷新。"
            session.invalidate()
        }
    }

    private func fail(_ reason: String, in session: NFCTagReaderSession) {
        status = .failed(reason)
        session.invalidate(errorMessage: reason)
    }
}
