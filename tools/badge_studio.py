#!/usr/bin/env python3
"""CC2630 2.9寸墨水屏电子工牌图形上位机（PyQt6 + Pillow + pyserial）。

布局：296 x 128 横屏
  - 左侧 128 x 128：头像区（支持抖动/阈值、亮度/对比度、边框样式）
  - 右侧 168 x 128：个人信息区（可自定义字段名与内容，3套精致黑白排版风格）
通过串口 EPD1 协议发送到 uart_display 固件。
"""

import json
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

from PIL import Image, ImageDraw, ImageEnhance, ImageFont, ImageOps
from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtGui import QImage, QPixmap
from PyQt6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QFileDialog,
    QFormLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSlider,
    QSpinBox,
    QVBoxLayout,
    QWidget,
)
import serial
import serial.tools.list_ports

SCREEN_W = 296
SCREEN_H = 128
AVATAR_SIZE = 128
PANEL_W = 128
PANEL_H = 296
IMAGE_BYTES = PANEL_W * PANEL_H // 8

DEFAULT_FONT_CANDIDATES = [
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc",
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/wqy-zenhei/wqy-zenhei.ttc",
    "/System/Library/Fonts/PingFang.ttc",
    "C:/Windows/Fonts/msyh.ttc",
]


def find_default_font() -> str:
    for path in DEFAULT_FONT_CANDIDATES:
        if Path(path).is_file():
            return path
    return ""


def list_system_fonts() -> list[tuple[str, str]]:
    """枚举系统已安装字体，返回 [(显示名, 字体文件路径)]，中文字体优先排在前面。"""
    zh_fonts: dict[str, str] = {}
    other_fonts: dict[str, str] = {}

    def _query(args: list[str], bucket: dict[str, str]) -> None:
        try:
            out = subprocess.check_output(
                ["fc-list", *args, "--format=%{family[0]}|%{style[0]}|%{file}\n"],
                text=True,
                stderr=subprocess.DEVNULL,
                timeout=3,
            )
        except Exception:
            return
        for line in out.splitlines():
            parts = line.split("|", 2)
            if len(parts) != 3:
                continue
            family, style, fpath = parts[0].strip(), parts[1].strip(), parts[2].strip()
            if not family or not fpath or not Path(fpath).is_file():
                continue
            if not fpath.lower().endswith((".ttf", ".otf", ".ttc")):
                continue
            label = f"{family} ({style})" if style else family
            bucket.setdefault(label, fpath)

    _query([":lang=zh"], zh_fonts)
    _query([], other_fonts)

    result: list[tuple[str, str]] = []
    seen_labels: set[str] = set()
    for label in sorted(zh_fonts):
        result.append((f"[中文] {label}", zh_fonts[label]))
        seen_labels.add(label)
    for label in sorted(other_fonts):
        if label not in seen_labels:
            result.append((label, other_fonts[label]))

    if not result:
        default_path = find_default_font()
        if default_path:
            result.append((Path(default_path).name, default_path))
    return result


def load_font(font_path: str, size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    if font_path and Path(font_path).is_file():
        try:
            return ImageFont.truetype(font_path, size=size)
        except Exception:
            pass
    return ImageFont.load_default()


def _text_size(draw: ImageDraw.ImageDraw, text: str, font) -> tuple[int, int]:
    if not text:
        return 0, 0
    box = draw.textbbox((0, 0), text, font=font)
    return box[2] - box[0], box[3] - box[1]


def _draw_dotted_line(draw: ImageDraw.ImageDraw, x0: int, y: int, x1: int, step: int = 4) -> None:
    for x in range(x0, x1, step):
        draw.line((x, y, min(x + 1, x1), y), fill=0, width=1)


def _crop_image(
    av: Image.Image,
    target_w: int,
    target_h: int,
    zoom_pct: int,
    offset_x: int,
    offset_y: int,
    fit_mode: str = "cover",
) -> Image.Image:
    """按 fit_mode (cover/contain/stretch) + zoom + 偏移生成目标尺寸灰度图。"""
    w, h = av.size
    if w <= 0 or h <= 0:
        return Image.new("L", (target_w, target_h), 255)

    if fit_mode == "stretch":
        return av.resize((target_w, target_h), Image.Resampling.LANCZOS)

    if fit_mode == "contain":
        scale = min(target_w / w, target_h / h) * max(0.5, zoom_pct / 100.0)
        sw = max(1, int(round(w * scale)))
        sh = max(1, int(round(h * scale)))
        resized = av.resize((sw, sh), Image.Resampling.LANCZOS)
        bg = Image.new("L", (target_w, target_h), 255)
        paste_x = int(round((target_w - sw) / 2.0 + offset_x))
        paste_y = int(round((target_h - sh) / 2.0 + offset_y))
        bg.paste(resized, (paste_x, paste_y))
        return bg

    scale = max(target_w / w, target_h / h) * max(1.0, zoom_pct / 100.0)
    sw = max(target_w, int(round(w * scale)))
    sh = max(target_h, int(round(h * scale)))
    resized = av.resize((sw, sh), Image.Resampling.LANCZOS)

    max_dx = (sw - target_w) / 2.0
    max_dy = (sh - target_h) / 2.0
    dx = max(-max_dx, min(max_dx, float(offset_x)))
    dy = max(-max_dy, min(max_dy, float(offset_y)))

    left = int(round(max_dx - dx))
    top = int(round(max_dy - dy))
    return resized.crop((left, top, left + target_w, top + target_h))


def _crop_avatar(
    av: Image.Image, zoom_pct: int, offset_x: int, offset_y: int, fit_mode: str = "cover"
) -> Image.Image:
    """按 fit_mode + zoom + 偏移裁剪出 128x128 头像。"""
    return _crop_image(av, AVATAR_SIZE, AVATAR_SIZE, zoom_pct, offset_x, offset_y, fit_mode)


def _process_bw_image(av: Image.Image, cfg: dict) -> Image.Image:
    brightness = cfg.get("brightness", 100) / 100.0
    contrast = cfg.get("contrast", 105) / 100.0
    if brightness != 1.0:
        av = ImageEnhance.Brightness(av).enhance(brightness)
    if contrast != 1.0:
        av = ImageEnhance.Contrast(av).enhance(contrast)

    if cfg.get("dither", True):
        return av.convert("1", dither=Image.Dither.FLOYDSTEINBERG)
    th = cfg.get("threshold", 128)
    return av.point(lambda p: 255 if p >= th else 0, mode="1")


def render_badge_image(cfg: dict) -> Image.Image:
    """渲染 296x128 最终 1bpp 黑白图像（mode='1'）。"""
    canvas = Image.new("1", (SCREEN_W, SCREEN_H), 1)  # 1=白, 0=黑
    avatar_path = cfg.get("avatar_path", "")
    border_style = cfg.get("border_style", "rounded")

    # 全屏横图模式（296x128）
    if cfg.get("display_mode", "badge") == "fullscreen":
        if avatar_path and Path(avatar_path).is_file():
            try:
                av = Image.open(avatar_path).convert("L")
                av = _crop_image(
                    av,
                    SCREEN_W,
                    SCREEN_H,
                    zoom_pct=cfg.get("avatar_zoom", 100),
                    offset_x=cfg.get("avatar_offset_x", 0),
                    offset_y=cfg.get("avatar_offset_y", 0),
                    fit_mode=cfg.get("fit_mode", "cover"),
                )
                av_bw = _process_bw_image(av, cfg)
                if border_style == "rounded":
                    mask = Image.new("1", (SCREEN_W, SCREEN_H), 0)
                    ImageDraw.Draw(mask).rounded_rectangle(
                        (2, 2, SCREEN_W - 3, SCREEN_H - 3), radius=10, fill=1
                    )
                    canvas.paste(av_bw, (0, 0), mask)
                    ImageDraw.Draw(canvas).rounded_rectangle(
                        (2, 2, SCREEN_W - 3, SCREEN_H - 3), radius=10, outline=0, width=2
                    )
                else:
                    canvas.paste(av_bw, (0, 0))
                    if border_style == "square":
                        ImageDraw.Draw(canvas).rectangle(
                            (0, 0, SCREEN_W - 1, SCREEN_H - 1), outline=0, width=2
                        )
            except Exception:
                pass
        else:
            draw = ImageDraw.Draw(canvas)
            draw.rounded_rectangle(
                (4, 4, SCREEN_W - 5, SCREEN_H - 5), radius=10, outline=0, width=1
            )
            f_hint = load_font(cfg.get("font_path", ""), 16)
            draw.text(
                (SCREEN_W // 2, SCREEN_H // 2),
                "全屏横图模式 (296×128)\n请拖入或选择图片",
                fill=0,
                font=f_hint,
                anchor="mm",
                align="center",
            )
        return canvas

    # 1. 左侧 128x128 头像区
    if avatar_path and Path(avatar_path).is_file():
        try:
            av = Image.open(avatar_path).convert("L")
            av = _crop_avatar(
                av,
                zoom_pct=cfg.get("avatar_zoom", 100),
                offset_x=cfg.get("avatar_offset_x", 0),
                offset_y=cfg.get("avatar_offset_y", 0),
                fit_mode=cfg.get("fit_mode", "cover"),
            )
            av_bw = _process_bw_image(av, cfg)

            if border_style == "rounded":
                mask = Image.new("1", (AVATAR_SIZE, AVATAR_SIZE), 0)
                mdraw = ImageDraw.Draw(mask)
                mdraw.rounded_rectangle(
                    (3, 3, AVATAR_SIZE - 4, AVATAR_SIZE - 4), radius=12, fill=1
                )
                canvas.paste(av_bw, (0, 0), mask)
                draw = ImageDraw.Draw(canvas)
                draw.rounded_rectangle(
                    (3, 3, AVATAR_SIZE - 4, AVATAR_SIZE - 4), radius=12, outline=0, width=2
                )
            else:
                canvas.paste(av_bw, (0, 0))
                if border_style == "square":
                    draw = ImageDraw.Draw(canvas)
                    draw.rectangle((0, 0, AVATAR_SIZE - 1, AVATAR_SIZE - 1), outline=0, width=2)
        except Exception:
            pass
    else:
        draw = ImageDraw.Draw(canvas)
        draw.rounded_rectangle((4, 4, AVATAR_SIZE - 5, AVATAR_SIZE - 5), radius=10, outline=0, width=1)
        f_hint = load_font(cfg.get("font_path", ""), 14)
        draw.text(
            (AVATAR_SIZE // 2, AVATAR_SIZE // 2),
            "头像区\n128x128",
            fill=0,
            font=f_hint,
            anchor="mm",
            align="center",
        )

    # 2. 右侧 168x128 信息区（纯黑白锐利渲染，不做抖动）
    draw = ImageDraw.Draw(canvas)
    rx = AVATAR_SIZE + 8
    right_edge = SCREEN_W - 6
    rw = right_edge - rx
    style = cfg.get("layout_style", "card")
    font_path = cfg.get("font_path", "")
    name_size = cfg.get("name_size", 24)
    info_size = cfg.get("info_size", 14)
    name_font = load_font(font_path, name_size)
    info_font = load_font(font_path, info_size)
    tag_font = load_font(font_path, max(10, info_size - 2))

    name = cfg.get("name", "").strip()
    subtitle = cfg.get("subtitle", "").strip()

    raw_fields = cfg.get("fields", [])
    fields: list[tuple[str, str]] = []
    for item in raw_fields:
        k = str(item.get("label", "")).strip()
        v = str(item.get("value", "")).strip()
        if k or v:
            fields.append((k, v))

    if style == "banner":
        # 风格2：顶部圆角黑底白字标题条 + 下方表格虚线分隔
        banner_h = min(40, max(30, name_size + 10))
        draw.rounded_rectangle((rx - 2, 5, right_edge, 5 + banner_h), radius=6, fill=0)
        if name:
            if subtitle:
                draw.text((rx + 6, 5 + banner_h // 2), name, fill=1, font=name_font, anchor="lm")
                draw.text((right_edge - 6, 5 + banner_h // 2 + 1), subtitle, fill=1, font=tag_font, anchor="rm")
            else:
                draw.text(
                    (rx - 2 + (rw + 2) // 2, 5 + banner_h // 2),
                    name,
                    fill=1,
                    font=name_font,
                    anchor="mm",
                )
        area_top = 5 + banner_h + 7
        area_bottom = SCREEN_H - 6
        if fields:
            row_h = (area_bottom - area_top) // len(fields)
            for idx, (k, v) in enumerate(fields):
                cy = area_top + idx * row_h + row_h // 2
                if k:
                    kw, _ = _text_size(draw, k, tag_font)
                    draw.text((rx + 2, cy), k, fill=0, font=tag_font, anchor="lm")
                    draw.text((rx + kw + 8, cy), v, fill=0, font=info_font, anchor="lm")
                else:
                    draw.text((rx + 2, cy), v, fill=0, font=info_font, anchor="lm")
                if idx < len(fields) - 1:
                    _draw_dotted_line(draw, rx, area_top + (idx + 1) * row_h, right_edge)

    elif style == "minimal":
        # 风格3：极简留白 + 竖线强调
        draw.line((AVATAR_SIZE + 3, 8, AVATAR_SIZE + 3, SCREEN_H - 9), fill=0, width=1)
        y = 8
        if name:
            draw.text((rx + 2, y), name, fill=0, font=name_font)
            if subtitle:
                sw, sh = _text_size(draw, subtitle, tag_font)
                draw.rounded_rectangle(
                    (right_edge - sw - 8, y + 3, right_edge, y + sh + 9),
                    radius=4,
                    outline=0,
                    width=1,
                )
                draw.text((right_edge - sw // 2 - 4, y + sh // 2 + 6), subtitle, fill=0, font=tag_font, anchor="mm")
            y += name_size + 10
        area_bottom = SCREEN_H - 6
        if fields:
            row_h = max(info_size + 4, (area_bottom - y) // len(fields))
            for idx, (k, v) in enumerate(fields):
                cy = y + idx * row_h + row_h // 2
                draw.rectangle((rx + 2, cy - 5, rx + 4, cy + 5), fill=0)
                text = f"{k}: {v}" if (k and v) else (k or v)
                draw.text((rx + 10, cy), text, fill=0, font=info_font, anchor="lm")

    else:
        # 风格1（默认）：现代名片（大号姓名 + 右上黑底徽章 + 粗细装饰线 + 胶囊标签字段）
        top_y = 8
        if name:
            draw.text((rx, top_y), name, fill=0, font=name_font)
        if subtitle:
            sw, sh = _text_size(draw, subtitle, tag_font)
            pill_w = sw + 10
            pill_h = sh + 6
            px0 = right_edge - pill_w
            py0 = top_y + max(0, (name_size - pill_h) // 2) + 2
            draw.rounded_rectangle((px0, py0, right_edge, py0 + pill_h), radius=pill_h // 2, fill=0)
            draw.text(
                (px0 + pill_w // 2, py0 + pill_h // 2),
                subtitle,
                fill=1,
                font=tag_font,
                anchor="mm",
            )

        sep_y = top_y + name_size + 8
        # 3px 等粗分割线
        draw.rectangle((rx, sep_y, right_edge, sep_y + 2), fill=0)

        area_top = sep_y + 8
        area_bottom = SCREEN_H - 6
        if fields:
            row_h = max(info_size + 6, (area_bottom - area_top) // len(fields))
            for idx, (k, v) in enumerate(fields):
                cy = area_top + idx * row_h + row_h // 2
                if cy + info_size // 2 > SCREEN_H - 2:
                    break
                if k:
                    kw, kh = _text_size(draw, k, tag_font)
                    bw = kw + 8
                    bh = max(kh + 4, info_size + 2)
                    by0 = cy - bh // 2
                    draw.rounded_rectangle((rx, by0, rx + bw, by0 + bh), radius=3, fill=0)
                    draw.text((rx + bw // 2, cy), k, fill=1, font=tag_font, anchor="mm")
                    draw.text((rx + bw + 6, cy), v, fill=0, font=info_font, anchor="lm")
                else:
                    draw.text((rx, cy), v, fill=0, font=info_font, anchor="lm")

    return canvas


def pack_to_epd_bytes(img_296x128: Image.Image, rotate: int, invert: bool) -> bytes:
    """将 296x128 mode='1' 图像旋转为 128x296 并打包为 4736 字节（1=黑, 0=白）。"""
    img = img_296x128
    if rotate:
        img = img.rotate(rotate, expand=True)
    if img.size != (PANEL_W, PANEL_H):
        img = ImageOps.fit(img, (PANEL_W, PANEL_H), method=Image.Resampling.NEAREST)

    pixels = img.load()
    out = bytearray(IMAGE_BYTES)
    for y in range(PANEL_H):
        row_off = y * (PANEL_W // 8)
        for x in range(PANEL_W):
            is_black = pixels[x, y] == 0
            if invert:
                is_black = not is_black
            if is_black:
                out[row_off + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


class SendWorker(QThread):
    status = pyqtSignal(str)
    finished_ok = pyqtSignal(bool, str)

    def __init__(self, port: str, baud: int, payload: bytes, timeout: float = 20.0):
        super().__init__()
        self.port = port
        self.baud = baud
        self.payload = payload
        self.timeout = timeout

    def run(self) -> None:
        crc = zlib.crc32(self.payload) & 0xFFFFFFFF
        frame = (
            b"EPD1"
            + struct.pack("<H", len(self.payload))
            + self.payload
            + struct.pack("<I", crc)
        )
        ser = serial.Serial()
        ser.port = self.port
        ser.baudrate = self.baud
        ser.timeout = 0.2
        ser.dtr = False
        ser.rts = False
        try:
            self.status.emit(f"正在打开 {self.port}...")
            ser.open()
            time.sleep(0.35)
            ser.reset_input_buffer()
            self.status.emit(f"发送 {len(frame)} 字节 (CRC=0x{crc:08x})...")
            ser.write(frame)
            ser.flush()

            deadline = time.monotonic() + self.timeout
            while time.monotonic() < deadline:
                line = ser.readline()
                if not line:
                    continue
                text = line.decode("utf-8", errors="replace").strip()
                if text:
                    self.status.emit(f"设备: {text}")
                if text == "OK":
                    self.finished_ok.emit(True, "刷屏完成 (OK)")
                    return
                if text.startswith("ERR"):
                    self.finished_ok.emit(False, f"设备返回错误: {text}")
                    return
            self.finished_ok.emit(False, "等待设备刷屏超时")
        except Exception as e:
            self.finished_ok.emit(False, f"串口异常: {e}")
        finally:
            if ser.is_open:
                ser.close()


class PreviewLabel(QLabel):
    file_dropped = pyqtSignal(str)
    avatar_dragged = pyqtSignal(int, int)
    avatar_wheeled = pyqtSignal(int)

    def __init__(self) -> None:
        super().__init__()
        self.setAcceptDrops(True)
        self.setMouseTracking(True)
        self.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.setFixedSize(SCREEN_W * 2 + 8, SCREEN_H * 2 + 8)
        self.setStyleSheet("background: #e5e7eb; border: 1px solid #9ca3af;")
        self._dragging = False
        self._last_pos = None
        self.full_drag_area = False

    def _in_avatar_area(self, pos) -> bool:
        if self.full_drag_area:
            return 4 <= pos.x() <= 4 + SCREEN_W * 2 and 4 <= pos.y() <= 4 + SCREEN_H * 2
        # 预览图居中显示，2倍放大，左侧 128*2=256 像素为头像区
        return 4 <= pos.x() <= 4 + AVATAR_SIZE * 2 and 4 <= pos.y() <= 4 + AVATAR_SIZE * 2

    def dragEnterEvent(self, event) -> None:
        if event.mimeData().hasUrls():
            event.acceptProposedAction()

    def dropEvent(self, event) -> None:
        urls = event.mimeData().urls()
        if urls:
            path = urls[0].toLocalFile()
            if path:
                self.file_dropped.emit(path)

    def mousePressEvent(self, event) -> None:
        if event.button() == Qt.MouseButton.LeftButton and self._in_avatar_area(event.position()):
            self._dragging = True
            self._last_pos = event.position()
            self.setCursor(Qt.CursorShape.ClosedHandCursor)
            event.accept()
            return
        super().mousePressEvent(event)

    def mouseMoveEvent(self, event) -> None:
        pos = event.position()
        if self._dragging and self._last_pos is not None:
            dx = int(round((pos.x() - self._last_pos.x()) / 2.0))
            dy = int(round((pos.y() - self._last_pos.y()) / 2.0))
            if dx != 0 or dy != 0:
                self._last_pos = pos
                self.avatar_dragged.emit(dx, dy)
            event.accept()
            return
        if self._in_avatar_area(pos):
            self.setCursor(Qt.CursorShape.OpenHandCursor)
        else:
            self.unsetCursor()
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event) -> None:
        if self._dragging and event.button() == Qt.MouseButton.LeftButton:
            self._dragging = False
            self._last_pos = None
            if self._in_avatar_area(event.position()):
                self.setCursor(Qt.CursorShape.OpenHandCursor)
            else:
                self.unsetCursor()
            event.accept()
            return
        super().mouseReleaseEvent(event)

    def wheelEvent(self, event) -> None:
        if self._in_avatar_area(event.position()):
            delta = event.angleDelta().y()
            if delta != 0:
                self.avatar_wheeled.emit(10 if delta > 0 else -10)
                event.accept()
                return
        super().wheelEvent(event)


class BadgeStudio(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("CC2630 电子工牌上位机 (296×128)")
        self.avatar_path = ""
        self.avatar_offset_x = 0
        self.avatar_offset_y = 0
        self.font_path = find_default_font()
        self.current_img: Image.Image | None = None
        self.worker: SendWorker | None = None
        self.field_editors: list[tuple[QLineEdit, QLineEdit]] = []

        self._build_ui()
        self._refresh_ports()
        self._update_preview()

    def _build_ui(self) -> None:
        root = QWidget()
        self.setCentralWidget(root)
        main_layout = QVBoxLayout(root)
        main_layout.setSpacing(10)

        # 1. 顶部实时预览 + 显示模式切换
        mode_row = QHBoxLayout()
        mode_row.addWidget(QLabel("显示模式:"))
        self.cmb_mode = QComboBox()
        self.cmb_mode.addItem("工牌模式（左头像 + 右信息）", "badge")
        self.cmb_mode.addItem("全屏横图模式（296×128 整屏图片）", "fullscreen")
        self.cmb_mode.currentIndexChanged.connect(self._on_mode_changed)
        mode_row.addWidget(self.cmb_mode)
        mode_row.addStretch()
        main_layout.addLayout(mode_row)

        self.preview_box = QGroupBox(
            "实时墨水屏效果预览（296×128，2倍放大：左侧头像支持拖入图片、左键拖动位置、滚轮缩放）"
        )
        pv_layout = QVBoxLayout(self.preview_box)
        self.preview_label = PreviewLabel()
        self.preview_label.file_dropped.connect(self._set_avatar_path)
        self.preview_label.avatar_dragged.connect(self._on_avatar_dragged)
        self.preview_label.avatar_wheeled.connect(self._on_avatar_wheeled)
        pv_layout.addWidget(self.preview_label, alignment=Qt.AlignmentFlag.AlignCenter)
        main_layout.addWidget(self.preview_box)

        # 2. 中部编辑区
        mid_layout = QHBoxLayout()

        # 左：图像设置
        self.av_group = QGroupBox("左侧头像 (128×128)")
        av_layout = QVBoxLayout(self.av_group)

        av_btn_row = QHBoxLayout()
        btn_pick = QPushButton("选择头像...")
        btn_pick.clicked.connect(self._pick_avatar)
        btn_clear = QPushButton("清除")
        btn_clear.clicked.connect(lambda: self._set_avatar_path(""))
        btn_reset_pos = QPushButton("重置位置")
        btn_reset_pos.clicked.connect(self._reset_avatar_pos)
        av_btn_row.addWidget(btn_pick)
        av_btn_row.addWidget(btn_reset_pos)
        av_btn_row.addWidget(btn_clear)
        av_layout.addLayout(av_btn_row)

        self.lbl_avatar = QLabel("未选择图片")
        self.lbl_avatar.setWordWrap(True)
        av_layout.addWidget(self.lbl_avatar)

        av_form = QFormLayout()
        self.chk_dither = QCheckBox("Floyd-Steinberg 抖动（推荐人像）")
        self.chk_dither.setChecked(True)
        self.chk_dither.stateChanged.connect(self._update_preview)
        av_form.addRow(self.chk_dither)

        self.cmb_fit = QComboBox()
        self.cmb_fit.addItem("铺满裁剪（推荐，不留白）", "cover")
        self.cmb_fit.addItem("完整居中（保留全图，自动留白）", "contain")
        self.cmb_fit.addItem("拉伸填满（保留全图，轻微变形）", "stretch")
        self.cmb_fit.currentIndexChanged.connect(self._update_preview)
        av_form.addRow("缩放方式:", self.cmb_fit)

        self.sld_zoom = self._make_slider(100, 300, 100)
        av_form.addRow("缩放(%):", self.sld_zoom)

        self.sld_threshold = self._make_slider(0, 255, 128)
        av_form.addRow("二值阈值:", self.sld_threshold)

        self.sld_brightness = self._make_slider(50, 180, 100)
        av_form.addRow("亮度(%):", self.sld_brightness)

        self.sld_contrast = self._make_slider(50, 200, 105)
        av_form.addRow("对比度(%):", self.sld_contrast)

        self.cmb_border = QComboBox()
        self.cmb_border.addItem("圆角框", "rounded")
        self.cmb_border.addItem("方框", "square")
        self.cmb_border.addItem("无边框", "none")
        self.cmb_border.currentIndexChanged.connect(self._update_preview)
        av_form.addRow("头像边框:", self.cmb_border)

        av_layout.addLayout(av_form)
        mid_layout.addWidget(self.av_group, 1)

        # 右：个人信息（字段名与内容均可编辑）
        self.info_group = QGroupBox("右侧个人信息 (168×128，字段名和内容均可修改)")
        info_form = QFormLayout(self.info_group)

        name_row = QHBoxLayout()
        self.ed_name = QLineEdit("张三")
        self.ed_name.setPlaceholderText("姓名 / 主标题")
        self.ed_subtitle = QLineEdit("学生")
        self.ed_subtitle.setPlaceholderText("右上徽章(可选)")
        self.ed_subtitle.setMaximumWidth(90)
        self.ed_name.textChanged.connect(self._update_preview)
        self.ed_subtitle.textChanged.connect(self._update_preview)
        name_row.addWidget(self.ed_name, 2)
        name_row.addWidget(self.ed_subtitle, 1)
        info_form.addRow("主标题 / 徽章:", name_row)

        defaults = [
            ("班级", "计科 2401"),
            ("电话", "138-0013-8000"),
            ("备注", ""),
        ]
        for idx, (def_k, def_v) in enumerate(defaults, start=1):
            row = QHBoxLayout()
            ed_k = QLineEdit(def_k)
            ed_k.setMaximumWidth(64)
            ed_k.setPlaceholderText("字段名")
            ed_v = QLineEdit(def_v)
            ed_v.setPlaceholderText("留空则不显示此行")
            ed_k.textChanged.connect(self._update_preview)
            ed_v.textChanged.connect(self._update_preview)
            row.addWidget(ed_k)
            row.addWidget(ed_v, 1)
            self.field_editors.append((ed_k, ed_v))
            info_form.addRow(f"字段 {idx}:", row)

        self.cmb_style = QComboBox()
        self.cmb_style.addItem("现代名片（胶囊标签）", "card")
        self.cmb_style.addItem("顶部反白标题条", "banner")
        self.cmb_style.addItem("极简留白风", "minimal")
        self.cmb_style.currentIndexChanged.connect(self._update_preview)
        info_form.addRow("排版风格:", self.cmb_style)

        size_row = QHBoxLayout()
        self.spn_name_size = QSpinBox()
        self.spn_name_size.setRange(14, 38)
        self.spn_name_size.setValue(24)
        self.spn_name_size.valueChanged.connect(self._update_preview)

        self.spn_info_size = QSpinBox()
        self.spn_info_size.setRange(10, 22)
        self.spn_info_size.setValue(14)
        self.spn_info_size.valueChanged.connect(self._update_preview)

        size_row.addWidget(QLabel("主标题"))
        size_row.addWidget(self.spn_name_size)
        size_row.addWidget(QLabel("正文"))
        size_row.addWidget(self.spn_info_size)
        info_form.addRow("字号:", size_row)

        font_row = QHBoxLayout()
        self.cmb_font = QComboBox()
        self.cmb_font.setEditable(True)
        self.cmb_font.setInsertPolicy(QComboBox.InsertPolicy.NoInsert)
        for label, fpath in list_system_fonts():
            self.cmb_font.addItem(label, fpath)
        self._select_font_path(self.font_path)
        self.cmb_font.currentIndexChanged.connect(self._update_preview)
        btn_font = QPushButton("浏览...")
        btn_font.clicked.connect(self._pick_font)
        font_row.addWidget(self.cmb_font, 1)
        font_row.addWidget(btn_font)
        info_form.addRow("字体:", font_row)

        mid_layout.addWidget(self.info_group, 1)
        main_layout.addLayout(mid_layout)

        # 3. 底部串口与操作栏
        serial_group = QGroupBox("串口发送与配置")
        s_layout = QHBoxLayout(serial_group)

        self.cmb_port = QComboBox()
        self.cmb_port.setMinimumWidth(180)
        btn_refresh = QPushButton("刷新串口")
        btn_refresh.clicked.connect(self._refresh_ports)

        self.cmb_rotate = QComboBox()
        for deg in (90, 270, 0, 180):
            self.cmb_rotate.addItem(f"旋转 {deg}°", deg)

        self.chk_invert = QCheckBox("反色")

        btn_save_cfg = QPushButton("保存配置")
        btn_save_cfg.clicked.connect(self._save_config)
        btn_load_cfg = QPushButton("加载配置")
        btn_load_cfg.clicked.connect(self._load_config)
        btn_export = QPushButton("导出PNG")
        btn_export.clicked.connect(self._export_png)

        self.btn_send = QPushButton("发送到墨水屏")
        self.btn_send.setStyleSheet(
            "QPushButton { background: #2563eb; color: white; font-weight: bold; padding: 6px 14px; }"
            "QPushButton:disabled { background: #93c5fd; }"
        )
        self.btn_send.clicked.connect(self._send_to_epd)

        s_layout.addWidget(QLabel("串口:"))
        s_layout.addWidget(self.cmb_port)
        s_layout.addWidget(btn_refresh)
        s_layout.addWidget(self.cmb_rotate)
        s_layout.addWidget(self.chk_invert)
        s_layout.addStretch()
        s_layout.addWidget(btn_save_cfg)
        s_layout.addWidget(btn_load_cfg)
        s_layout.addWidget(btn_export)
        s_layout.addWidget(self.btn_send)
        main_layout.addWidget(serial_group)

        self.statusBar().showMessage("就绪")

    def _make_slider(self, lo: int, hi: int, val: int) -> QSlider:
        s = QSlider(Qt.Orientation.Horizontal)
        s.setRange(lo, hi)
        s.setValue(val)
        s.valueChanged.connect(self._update_preview)
        return s

    def _current_font_path(self) -> str:
        data = self.cmb_font.currentData()
        if isinstance(data, str) and data:
            return data
        text = self.cmb_font.currentText().strip()
        return text if Path(text).is_file() else self.font_path

    def _select_font_path(self, path: str) -> None:
        if not path:
            return
        idx = self.cmb_font.findData(path)
        if idx >= 0:
            self.cmb_font.setCurrentIndex(idx)
        elif Path(path).is_file():
            self.cmb_font.addItem(Path(path).name, path)
            self.cmb_font.setCurrentIndex(self.cmb_font.count() - 1)

    def _on_mode_changed(self) -> None:
        is_full = self.cmb_mode.currentData() == "fullscreen"
        self.preview_label.full_drag_area = is_full
        self.info_group.setEnabled(not is_full)
        if is_full:
            self.preview_box.setTitle(
                "实时墨水屏效果预览（296×128 全屏横图：支持拖入图片、左键拖动位置、滚轮缩放）"
            )
            self.av_group.setTitle("全屏横图设置 (296×128)")
        else:
            self.preview_box.setTitle(
                "实时墨水屏效果预览（296×128，2倍放大：左侧头像支持拖入图片、左键拖动位置、滚轮缩放）"
            )
            self.av_group.setTitle("左侧头像 (128×128)")
        self._update_preview()

    def _collect_cfg(self) -> dict:
        return {
            "display_mode": self.cmb_mode.currentData(),
            "fit_mode": self.cmb_fit.currentData(),
            "avatar_path": self.avatar_path,
            "avatar_zoom": self.sld_zoom.value(),
            "avatar_offset_x": self.avatar_offset_x,
            "avatar_offset_y": self.avatar_offset_y,
            "dither": self.chk_dither.isChecked(),
            "threshold": self.sld_threshold.value(),
            "brightness": self.sld_brightness.value(),
            "contrast": self.sld_contrast.value(),
            "border_style": self.cmb_border.currentData(),
            "name": self.ed_name.text(),
            "subtitle": self.ed_subtitle.text(),
            "fields": [
                {"label": ed_k.text(), "value": ed_v.text()}
                for ed_k, ed_v in self.field_editors
            ],
            "layout_style": self.cmb_style.currentData(),
            "name_size": self.spn_name_size.value(),
            "info_size": self.spn_info_size.value(),
            "font_path": self._current_font_path(),
            "rotate": self.cmb_rotate.currentData(),
            "invert": self.chk_invert.isChecked(),
        }

    def _apply_cfg(self, cfg: dict) -> None:
        idx_mode = self.cmb_mode.findData(cfg.get("display_mode", "badge"))
        if idx_mode >= 0:
            self.cmb_mode.setCurrentIndex(idx_mode)
        idx_fit = self.cmb_fit.findData(cfg.get("fit_mode", "cover"))
        if idx_fit >= 0:
            self.cmb_fit.setCurrentIndex(idx_fit)
        self._set_avatar_path(cfg.get("avatar_path", ""), update=False)
        self.sld_zoom.setValue(cfg.get("avatar_zoom", 100))
        self.avatar_offset_x = int(cfg.get("avatar_offset_x", 0))
        self.avatar_offset_y = int(cfg.get("avatar_offset_y", 0))
        self.chk_dither.setChecked(cfg.get("dither", True))
        self.sld_threshold.setValue(cfg.get("threshold", 128))
        self.sld_brightness.setValue(cfg.get("brightness", 100))
        self.sld_contrast.setValue(cfg.get("contrast", 105))
        idx = self.cmb_border.findData(cfg.get("border_style", "rounded"))
        if idx >= 0:
            self.cmb_border.setCurrentIndex(idx)
        self.ed_name.setText(cfg.get("name", ""))
        self.ed_subtitle.setText(cfg.get("subtitle", ""))

        fields = cfg.get("fields")
        if isinstance(fields, list):
            for i, (ed_k, ed_v) in enumerate(self.field_editors):
                if i < len(fields):
                    ed_k.setText(str(fields[i].get("label", "")))
                    ed_v.setText(str(fields[i].get("value", "")))
                else:
                    ed_k.setText("")
                    ed_v.setText("")

        idx = self.cmb_style.findData(cfg.get("layout_style", "card"))
        if idx >= 0:
            self.cmb_style.setCurrentIndex(idx)
        self.spn_name_size.setValue(cfg.get("name_size", 24))
        self.spn_info_size.setValue(cfg.get("info_size", 14))
        if cfg.get("font_path"):
            self._select_font_path(cfg["font_path"])
        idx = self.cmb_rotate.findData(cfg.get("rotate", 90))
        if idx >= 0:
            self.cmb_rotate.setCurrentIndex(idx)
        self.chk_invert.setChecked(cfg.get("invert", False))
        self._update_preview()

    def _set_avatar_path(self, path: str, update: bool = True) -> None:
        self.avatar_path = path
        self.avatar_offset_x = 0
        self.avatar_offset_y = 0
        if hasattr(self, "sld_zoom"):
            self.sld_zoom.setValue(100)
        self.lbl_avatar.setText(Path(path).name if path else "未选择图片")
        if update:
            self._update_preview()

    def _reset_avatar_pos(self) -> None:
        self.avatar_offset_x = 0
        self.avatar_offset_y = 0
        self.sld_zoom.setValue(100)
        self._update_preview()

    def _on_avatar_dragged(self, dx: int, dy: int) -> None:
        if not self.avatar_path:
            return
        self.avatar_offset_x += dx
        self.avatar_offset_y += dy
        self._update_preview()

    def _on_avatar_wheeled(self, delta: int) -> None:
        if not self.avatar_path:
            return
        val = max(100, min(300, self.sld_zoom.value() + delta))
        self.sld_zoom.setValue(val)

    def _pick_avatar(self) -> None:
        path, _ = QFileDialog.getOpenFileName(
            self, "选择头像图片", "", "Images (*.png *.jpg *.jpeg *.bmp *.webp)"
        )
        if path:
            self._set_avatar_path(path)

    def _pick_font(self) -> None:
        path, _ = QFileDialog.getOpenFileName(
            self, "选择字体文件", "/usr/share/fonts", "Fonts (*.ttf *.otf *.ttc)"
        )
        if path:
            self._select_font_path(path)
            self._update_preview()

    def _refresh_ports(self) -> None:
        prev = self.cmb_port.currentData()
        self.cmb_port.clear()
        ports = list(serial.tools.list_ports.comports())
        for p in ports:
            label = f"{p.device} ({p.description})" if p.description else p.device
            self.cmb_port.addItem(label, p.device)
        if prev:
            idx = self.cmb_port.findData(prev)
            if idx >= 0:
                self.cmb_port.setCurrentIndex(idx)

    def _update_preview(self) -> None:
        cfg = self._collect_cfg()
        img = render_badge_image(cfg)
        self.current_img = img
        rgb = img.convert("RGB")
        qimg = QImage(
            rgb.tobytes("raw", "RGB"),
            SCREEN_W,
            SCREEN_H,
            SCREEN_W * 3,
            QImage.Format.Format_RGB888,
        )
        pix = QPixmap.fromImage(qimg).scaled(
            SCREEN_W * 2,
            SCREEN_H * 2,
            Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.FastTransformation,
        )
        self.preview_label.setPixmap(pix)

    def _save_config(self) -> None:
        path, _ = QFileDialog.getSaveFileName(self, "保存工牌配置", "badge.json", "JSON (*.json)")
        if path:
            Path(path).write_text(
                json.dumps(self._collect_cfg(), ensure_ascii=False, indent=2), encoding="utf-8"
            )
            self.statusBar().showMessage(f"已保存配置: {path}")

    def _load_config(self) -> None:
        path, _ = QFileDialog.getOpenFileName(self, "加载工牌配置", "", "JSON (*.json)")
        if path:
            try:
                cfg = json.loads(Path(path).read_text(encoding="utf-8"))
                self._apply_cfg(cfg)
                self.statusBar().showMessage(f"已加载配置: {path}")
            except Exception as e:
                QMessageBox.warning(self, "加载失败", str(e))

    def _export_png(self) -> None:
        if self.current_img is None:
            return
        path, _ = QFileDialog.getSaveFileName(self, "导出 296x128 预览图", "badge.png", "PNG (*.png)")
        if path:
            self.current_img.save(path)
            self.statusBar().showMessage(f"已导出: {path}")

    def _send_to_epd(self) -> None:
        if self.current_img is None:
            return
        port = self.cmb_port.currentData()
        if not port:
            QMessageBox.warning(self, "无可用串口", "请先连接串口设备并点击刷新串口。")
            return

        payload = pack_to_epd_bytes(
            self.current_img,
            rotate=self.cmb_rotate.currentData(),
            invert=self.chk_invert.isChecked(),
        )
        self.btn_send.setEnabled(False)
        self.worker = SendWorker(port, 115200, payload)
        self.worker.status.connect(self.statusBar().showMessage)
        self.worker.finished_ok.connect(self._on_send_done)
        self.worker.start()

    def _on_send_done(self, ok: bool, msg: str) -> None:
        self.btn_send.setEnabled(True)
        self.statusBar().showMessage(msg)
        if not ok:
            QMessageBox.warning(self, "发送失败", msg)


def main() -> int:
    app = QApplication(sys.argv)
    win = BadgeStudio()
    win.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
