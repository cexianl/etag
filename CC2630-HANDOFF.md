# METRO 电子价签改造交接文档

## 给本地 Codex 的第一条任务

请在 Mac 的 `/Users/jeffrey/repo/cc2630` 继续开发，中文沟通。先检查现有文件、Git 状态、工具链和串口，不覆盖本地修改。用户指定 **Arm GCC + CMake + Ninja**，不用 Makefile。保留现有主控和 UART 引导方式。先复现构建，再新增独立的 `nfc_diag` 目标，第一版只读取 NFC。不要自动擦除、烧录、改写标签或改动锁定位。编译和串口实测分别报告。

**当前进度**　用户已在 Mac 通过 UART 读出原厂主控固件。云端已完成静态检查，搭建并编译了两个目标。尚未确认 Mac 已部署同一版工程，未验证自制固件在实板上运行，尚未实现 NFC 诊断目标。

**目标**　优先验证 iPhone → NFC → CC2630 → 墨水屏。先让主控读出手机可见的 METRO 网址，再排查手机写入失败。文字显示优先，图片分包和低功耗唤醒留到芯片能力验证后。用户有多块板、USB 转串口及 J-Link，不要求恢复旧网址。不同板子的 UID、固件和器件可能不同。

## 1. 本地工程与构建

交接附件为本文档和可另行下载的 `cc2630-mac.zip`。用户的原厂备份 `original.bin` 单独保管，不在工程压缩包内。云端路径不会同步到 Mac。若本地已经有工程，以本地状态为准，不要重复解压覆盖。

仅全新安装时，在已装 Homebrew 的 Mac 上执行以下命令。若浏览器已自动解压，直接进入含 install.command 的目录。安装脚本会检查目标目录同名项并停止，安装缺失依赖、创建 .venv、构建、枚举端口，不刷板。

```bash
cd ~/Downloads
unzip -n cc2630-mac.zip -d cc2630-setup
cd cc2630-setup
bash install.command /Users/jeffrey/repo/cc2630
```

已有工程时使用以下命令。需要 CMake 3.21+、Ninja、arm-none-eabi-gcc（含 newlib-nano）、Python 3、pyserial 3.5。

```bash
cd /Users/jeffrey/repo/cc2630
cmake --preset debug
cmake --build --preset debug
cmake --preset release
cmake --build --preset release
bash tools/serial.sh ports
```

- 云端 Linux 上 GCC 12.2.1 已通过两套预设的编译和镜像检查。release 对应 MinSizeRel。产物在 build/debug 或 build/release，含 ELF、BIN、HEX 和 MAP。
- `diag` 入口为 app/main.c，每两秒通过 UART 115200 输出电压和芯片温度。它不会读取 NFC 或刷新屏幕。
- `oepl` 为同款开源价签应用，需要兼容的 OpenEPaperLink AP。它使用 IEEE 802.15.4，不能直接按 Zigbee 设备配网。未确认 CC2630 能运行 BLE。CC2650F128RGZ 引脚相同，换芯未验证，当前不需要换芯。
- 重点文件为 CMakeLists.txt 的 firmware()、cmake/arm.cmake、vendor/source/periph.h、periph.c、epd.c、vendor/cc26xxware/startup_files/ccfg.c、tools/check.py、tools/serial.sh。上游 periphReInit() 默认禁用 NFC、WAKEUP、LED 引脚，开启看门狗。诊断初始化要放在其后，轮询需超时并按需调用 yield()。

## 2. 实物与接线

实测主控 CC2630 PG2.3，RGZ 7×7 mm，128 KiB 内部 Flash、20 KiB 主 SRAM，主 IEEE 地址 `00:12:4B:00:15:CB:BD:F9`。与 TG-GM29MT1C / ST-GM29MTF 同款 PCB 高度相符，精确商品型号未确认。

**焊盘方向**　将板子转到 CC2630 字样正向、七个焊盘在芯片右下方、上排三个靠右、下排四个。上游 PCB 图相对下图旋转 180°。不要套用早期对话中随照片旋转的芯片脚位草图。

```text
          [1 WAKE] [2 RST] [3 VCC]
[4 RX]    [5 TX]   [6 BL]  [7 GND]
```

|焊盘|物理脚 / 信号|用途|
|---|---|---|
|1|31 / DIO21|源码定义 WAKEUP，实际触发条件待查|
|2|35 / RESET_N|低电平复位，最初通断测量待复核，上游接线图一致|
|3|VDDS|电池供电时不接 USB 串口 VCC|
|4|7 / DIO2|接 USB 串口 TXD|
|5|8 / DIO3|接 USB 串口 RXD|
|6|17 / DIO11|低电平进入 ROM 引导，同时为外置 Flash 片选|
|7|GND|与串口共地|

用匹配实测 VDDS 的 TTL 电平，禁止 5V TTL 或 RS-232。进入 ROM 时先拉低复位，再拉低 BL，释放复位让芯片采样 BL，进入 ROM 后释放 BL。正常启动前确保 BL 已断开地。关闭占用串口的终端。用户已成功以 115200 波特率读取。

```bash
# 将端口替换为实际枚举出的 /dev/cu.* 路径
PORT=/dev/cu.usbserial-实际名称
bash tools/serial.sh probe "$PORT"
# 如需重新进入 ROM，重复上面的复位步骤
bash tools/serial.sh backup "$PORT"
# 监听应用时使用，退出按 Ctrl+]
bash tools/serial.sh monitor "$PORT"
```

probe 读 64 字节，backup 在 backups/ 独立子目录保存 128 KiB 的 read.bin。上游脚本要求文件名参数。工程的 flash 子命令会擦除内部 Flash，本文没有安排执行。此前只确认读出一份完整镜像，建议同板再读一份用 cmp 比对并保留两份。主控备份不含外置 SPI Flash 或 NFC EEPROM。

## 3. 原厂备份核查

文件 `original.bin`，131072 字节。云端复核 SHA-256 如下。

```text
1f1ba6eabccea4c61252351ea7cb5eab077e4c06eb228387178417a4982e46dc
```

在备份目录可用 `shasum -a 256 original.bin` 和 `cmp original.bin 第二份.bin`。文件大小、启动向量及配置合理，尚未做回刷验证。

|偏移|原厂值或观察|
|---|---|
|0x0000 / 0x0004|初始 SP 0x200043A8，复位向量 0x0000E035，Thumb 入口 0xE034|
|0x1FFA8|CCFG 开始，88 字节|
|0x1FFD8|BL_CONFIG 0xC5FE0BC5，小端 C5 0B FE C5。两项使能字段均 0xC5，DIO11 低有效。新镜像必须保留串口入口|
|0xDCEC|疑似 I²C 硬件配置，基址 0x40002000，0xDCF8、0xDCF9 分别为 0x18、0x19|
|0x42F4 / 0x431E|疑似写、读函数。前者发 17 字节，后者先发 1 字节再读指定长度，两者设 0x55 后调用 0x677A|
|0x45DD / 0x45F1|发现 E1 10 6D 00 与 E1 10 EA 00 两个 Type 2 CC 模板，分别声明 872 和 1872 字节数据区。不能凭模板确定本板实际容量或写权限|

0xE378–0x12FFF、0x18F62–0x1EFFF 有大段零填充，0x13000 和 0x1F000 附近仍有代码，不能直接视为可覆盖空间。未找到明文 METRO URL、明确固件版本或面板型号。

## 4. 板级信号与证据

下表编号全部为 **DIO**。用户实测 NFC 两条线连到物理脚 37、38，原厂镜像与上游源码互相印证。其余外设主要依据上游代码。

|外设|DIO 与说明|
|---|---|
|NFC|24 SDA（脚 37），25 SCL（脚 38）。7 位 I²C 地址优先用 0x55，不再左移给接受 7 位地址的 API|
|NFC 辅助|4 FD（脚 9），5 PWR（脚 10）。实际连线、供电方向、有效电平待查，不盲目驱动|
|墨水屏|9 MOSI，10 CLK，12 BS，13 BUSY，14 RST，15 DC，20 CS。上游支持 2.9 英寸 296×128，UC8151 或 SSD1680，具体待测|
|外置 Flash|8 MISO，9 MOSI，10 CLK，11 CS。与屏共用 SPI。上游标为 W25Q80 1 MiB，本板待 JEDEC ID 验证|
|其他|16、17 为 LED 控制候选，21 为 WAKEUP。不同版本装配不同|

## 5. NFC 实验记录与下一步

iPhone NFC Tools 在裸 PCB 无电池时仍读到原网址。标签为 ISO 14443-3A / MIFARE Ultralight 类，UID `04:8E:A7:32:36:57:80`，显示可写，原记录显示 59 字节。原网址为 `http://www.metrogroup.de/en/company/service-companies/systems`。59 字节不能当作 EEPROM 总容量。

带电写入几秒后失败，随后同一 UID 暂时不显示 URL 和大小。拆电池后原 URL 和大小恢复。无电池写入也失败。尚不能据此认定有写保护、固件恢复网址、I²C 占用或 iOS 不兼容。NTAG I²C 系列是强候选，具体型号、FD、直通模式与能量采集均未确认。

### 建议的首个开发任务

1. 在 CMakeLists.txt 复用 firmware() 新增 nfc_diag，保留 diag 和 oepl。先检查 NFC 供电与上拉，初始不驱动未确认的 PWR、FD。UART 115200，I²C 先用 100 kHz。限制等待时间，分别记录 NACK、总线忙和超时。
2. 先对 0x55 做只读数据访问。按实际型号手册确认块寻址和事务时序，只发送读操作所需的地址指针，不写 EEPROM、配置、锁位或密码。先取块 0 和起始用户区，打印原始十六进制、UID、CC；再按 CC 边界解析 NDEF TLV、URI 前缀和文本。没有响应时先查电源、地和 SDA/SCL 空闲电平。
3. 离线测试空记录、截断数据、长度越界和 URL 解析。构建两套预设，确认工具自动检查向量和引导配置。上板前说明刷写会替换原厂程序。
4. 首个实板验收目标为串口读出与手机相同的 UID 和完整网址。随后再对比手机靠近前后 FD 与数据变化，定位写入问题。不要把预期日志当作实测结果。

## 6. 参考

- [同款上游源码与许可证](https://github.com/tsl0922/Tag_FW_CC26xx) · [PCB 接线图](https://raw.githubusercontent.com/tsl0922/Tag_FW_CC26xx/HEAD/images/pcb.jpg) · [GPIO 定义](https://github.com/tsl0922/Tag_FW_CC26xx/blob/HEAD/source/periph.h)
- [TI CC2630 数据手册](https://www.ti.com/lit/ds/symlink/cc2630.pdf) · [串口引导 SWRA466](https://www.ti.com/lit/an/swra466/swra466.pdf) · [技术参考手册 SWCU117](https://www.ti.com/lit/ug/swcu117/swcu117.pdf)
- 上游工程采用 CC BY-NC-SA 4.0，第三方组件另看各自许可。本文含本板 UID、IEEE 地址和本地路径，对外发布前建议脱敏。
