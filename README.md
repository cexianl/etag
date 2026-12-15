# CC2630F128RGZ 电子价签

电子工牌 App 使用 SwiftUI 和 Core NFC。工程位于 [ios/BadgeApp.xcodeproj](ios/BadgeApp.xcodeproj)，安装、协议和联调说明见 [ios/README.md](ios/README.md)。

在 cc2630-mac 目录执行 bash install.command，默认在本目录安装，也可传入其他绝对路径。若本目录有 .toolchain，将优先使用其中的 Arm GNU Toolchain。已有同名文件时停止。若安装依赖中断，进入目标目录执行 bash install.command 重试。依赖 Homebrew、CMake 3.21+、Ninja、Python 3、含 newlib-nano 的 Arm GNU Toolchain。无需 Make。安装只构建并枚举端口。

## 开发

    cmake --preset debug
    cmake --build --preset debug --target diag
    cmake --preset release
    cmake --build --preset release --target oepl

省略 --target 可构建全部。build/debug 或 build/release 内有 ELF、BIN、HEX、MAP 和 compile_commands.json。VS Code 安装推荐扩展，选择对应预设。diag 入口 app/main.c 每两秒输出电压与芯片温度，保持运行，仅供短时调试，无 NFC、无线或屏幕刷新。oepl 是同款开源价签固件，依赖兼容 AP。板级定义见 vendor/source/periph.h。未做实板验证。

## NFC 只读诊断

`nfc_diag` 是独立目标，在 UART 115200 输出一次 I²C 0x55 的块 0–7 原始数据、UID 候选值、CC 和 NDEF URI。它按 NTAG I²C 系列的 16 字节块读流程探测，实际芯片型号和供电尚未确认；NACK 或总线超时会停止读取。FD 保持输入，DIO5 按原厂固件的顺序初始化 NFC。不写 EEPROM、配置或锁位。可先运行 `bash tools/test_ndef.sh` 离线检查解析器，再运行 `cmake --build --preset debug --target nfc_diag` 编译。上板需要另行确认备份和刷写风险。

## 串口

使用与板上 VDDS 匹配的 TTL，禁止 5V。原电池供电，不接串口 VCC。按之前上三下四编号，4 接 TXD，5 接 RXD，7 共地。先按住复位（2 接地），6 接地后释放 2，待 ROM 进入后释放 6。6 也连接外置 Flash CS，正常启动前务必断开。若失败检查引导配置，不要擦除试错。

    bash tools/serial.sh ports
    PORT=/dev/cu.usbserial-实际名称
    bash tools/serial.sh probe "$PORT"
    bash tools/serial.sh backup "$PORT"

每次连接前重新进 ROM。probe 读取 64 字节，backup 读取 128 KiB 内部 Flash 到独立 backups 子目录。读取权限取决于原厂配置。建议读两次比对 SHA256，检查向量和内容有效性。备份不包含外置 Flash 和 NFC。

第一条命令会检查镜像，然后直接擦除内部 Flash、写入并校验。运行前先确认备份可靠。成功后释放 BL，复位后再监听。退出监听按 Ctrl+]。

    bash tools/serial.sh flash "$PORT" build/debug/diag.bin
    bash tools/serial.sh monitor "$PORT"

## 来源与许可

基于 [tsl0922/Tag_FW_CC26xx](https://github.com/tsl0922/Tag_FW_CC26xx)，保留上游代码及许可，改用 CMake，增加诊断程序、安装、串口与镜像检查脚本。衍生工程按 CC BY-NC-SA 4.0 发布，见 vendor/LICENSE。TI CC26xxWare、driverlib、bb_epaper、cc2538-bsl.py 等第三方组件按各自许可使用。


## NFC 更新屏幕实验固件

`nfc_display` 每 3 秒经 I²C 0x55 读取 NTAG I²C 系列候选标签的用户块 1–7，两次读数相同后解析 NDEF Text，内容变化时刷新 2.9 英寸墨水屏。Text 使用 UTF-8 编码，但首版仅显示 ASCII、换行和 CRLF（最多 80 字符）；无 Text 时也可显示 NDEF URI。使用内置 8x8 字体，写入手机 NFC 标签时选择标准文本记录。NFC 芯片型号、I²C 接线、屏幕型号和手机可写性仍需实板确认。固件启动时按原厂序列初始化 DIO5。串口记录复位来源、失败的块和阶段及 DIO5、SDA、SCL 电平。DIO5 高只表示主控引脚电平，排查持续 NACK 时还要测 NFC 芯片自身的 VCC。固件不会写 NFC EEPROM、配置或锁位。轮询处于运行态，耗电量尚未测量，不适合直接作为长期电池版本。

    bash tools/test_ndef.sh
    cmake --build --preset debug --target nfc_display

排查手机写入失败时，在 115200 波特率的串口终端按小写 `p`。看到 `I2C paused for 45 s` 后用手机写入短文本并读回。暂停期间标签仍供电，45 秒后自动恢复轮询。启动日志的 `NFC static lock` 和 `CC` 是标签块 0 中读到的原始值。

产物为 `build/debug/nfc_display.bin`。烧录会替换主控内部原厂固件；先核对 `tools/original.bin` 备份，再单独进行上板测试。`nfc_diag` 仍可用于只读诊断。硬件 I²C 无应答时，诊断版会用 GPIO 发地址探测。解锁版遇到第一次地址 NACK 时也会运行一次。探测只发送地址、取 ACK 并发 STOP，不发送存储地址或数据。

`nfc_full_scan` 是独立的只读地址扫描固件，用于这个仅接板载 NFC 芯片的 I²C 总线。它遍历全部 128 个 7 位地址，包括通常跳过的保留地址，启动后在 UART 115200 打印响应地址，完成后停止发起总线传输。`0x00` 应答本身需要再读 UID 以确认设备。

    cmake --build --preset debug --target nfc_full_scan

如果在只有板载 NFC 标签的总线上从 `0x00` 获得应答，可用 `nfc_display_addr00` 验证。它先从该地址读块 0 并打印 UID 和 CC，再从同一地址读取并显示 NDEF。不改动 EEPROM 中的地址。

    cmake --build --preset debug --target nfc_display_addr00

## NFC 锁位维护固件

`nfc_lock_setup` 是带启动解锁功能的显示固件，根据块 0 和动态锁块核对 NTAG I²C 1 KiB 内存布局。启动后等 I²C 连续读到一致的内容，再清除块 `00` 的静态锁和块 `38` 的动态锁，输出原始块并回读验证。读失败时随轮询重试，写入未通过回读时停止写入。锁字节已经为零时跳过 EEPROM 写入，之后直接进入 NFC 显示模式。测试时请先移开手机，等串口输出 `NFC locks verified` 后再写 NDEF 文本。

    cmake --build --preset debug --target nfc_lock_setup
