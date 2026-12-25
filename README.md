# 录音时间线播放器（MyVRPlayer）

使用 Qt 5 Widgets、Qt Multimedia 与 libsndfile 的本地 WAV 播放器。可按文件名恢复录音时间，通过鼠标点击或跳转至下一非静音段定位，显示完整概览与可缩放的幅度包络。

## 使用

- 点击“打开 WAV”，或把文件路径作为命令行参数传入。
- “打开 WAV”会记住上次成功打开文件所在的文件夹，重启软件后仍然有效；取消选择或打开失败不会改变记录。记录的文件夹不存在时，使用系统默认位置。
- 文件名采用 `RECyyyyMMddHHmmss.wav`，例如 `REC20261207235959.wav`（不区分大小写）。这是录音设备当地的起始时间，不进行电脑时区换算。
- “跳转”定位到下一非静音段开头；当前位置已在一段声音中时跳过该段。日期时间输入定位功能已移除，录音实际时间仍在时间线和当前位置显示。
- 非静音阈值默认 −40 dBFS（数字满幅的 1%），可在 −80～0 dBFS 之间调整，音量不影响检测。按 20 毫秒窗口检测峰值，保留短促声音；连续静音至少 1 秒才分段，不足 1 秒的间隔属于同一段。
- 波形和声音段索引生成完成后启用“跳转”；调整阈值会分批重建内存索引，不重新解码或更改波形缓存。阈值在本次运行期间保留，切换文件时沿用。没有后续声音段时保持当前位置，不循环回开头。
- 左键点击概览或局部时间线定位；滚轮缩放，中键拖动局部视图，水平滚动条平移。
- 跳转保持播放/暂停状态；停止回到文件起点。文件名无效时仍可播放、点击定位及跳转至下一非静音段，只显示相对时间。
- 音量旁的“降噪”提供关闭、轻度、标准三档，启动时默认关闭，切换文件沿用当前档位。轻度优先保留细节，标准加强稳定宽带底噪抑制；人声、提示音和其他声音均按通用音频处理，部分底噪仍可能保留，微弱持续声音也可能被削弱。
- 降噪仅影响播放输出，不修改 WAV、原始波形或声音段跳转依据。播放或暂停时均可切档，保持当前位置和状态；清空旧音频缓存并重新预热会造成一次短暂声音间隙。可随时切回关闭，与原声对比。
- 波形后台生成；斜线区域表示尚未分析，并非静音。幅度相对数字满幅固定显示，音量不影响波形。

必须使用连续录音且保留静音。文件名时间与外部记录需使用同一时钟基准。设备时钟偏差、声控删除静音、文件中断或录音设备时钟漂移，无法单靠文件名纠正。

## 构建

要求：Qt **5.9.2 或更新的 Qt 5**（Core/Gui/Widgets/Multimedia，测试另需 Test）、匹配的 C++11 编译器、CMake、Python **3.12+**。不支持 Qt 6。动态链接 libsndfile 1.2.2；自动构建关闭外部压缩库，支持 PCM、浮点及内置 WAV ADPCM 解码。原始 C2 文件仍需样本实测，不根据型号推断编码。

降噪使用随源码提供的 Kiss FFT 131.1.0 核心，通过 qmake 一同编译，无需额外安装运行时库。

```sh
python3 scripts/bootstrap_sndfile.py
python3 scripts/build.py
python3 scripts/build.py --run-tests
```

`--qmake /path/to/Qt/bin/qmake` 选择 Qt 版本；`--sndfile-root /path/to/install` 指定依赖。macOS 默认将 libsndfile 构建为 x86_64，以匹配旧版 Qt；原生 arm64 Qt 可传 `bootstrap_sndfile.py --arch arm64`。不要将不同架构的 Qt 和 libsndfile 混用。

在当前 Apple Silicon + 旧版 Intel Qt 环境下，构建脚本会为 qmake 提供原生编译器和 SDK 路径，并避开新 SDK 已移除的 AGL 链接项，不修改系统或 Qt 安装。部署目标值不是已经验证的最低系统版本。

Windows 请在 Qt 对应的编译器命令行中运行（例如 Qt 5.15 MSVC x64 的开发者终端）：

```powershell
py scripts/bootstrap_sndfile.py --generator "Visual Studio 17 2022"
py scripts/build.py --qmake C:/Qt/5.15.2/msvc2019_64/bin/qmake.exe
py scripts/build.py --qmake C:/Qt/5.15.2/msvc2019_64/bin/qmake.exe --run-tests
```

选择与 Qt ABI 兼容的编译器/toolset；Qt 5.9.2 需要相应旧工具链。MinGW Qt 则使用 `--generator "MinGW Makefiles"`，不要混用 MSVC 库。手工 qmake 构建亦可：

```sh
mkdir build-manual
cd build-manual
qmake ../MyVRPlayer.pro SNDFILE_ROOT=/absolute/path/to/libsndfile
make
```

## 验证长录音

```sh
python3 scripts/generate_fixture.py tests/fixtures/REC20261207080000.wav
python3 scripts/generate_fixture.py tests/fixtures/rf64/REC20261207080000.wav --rf64 --rate 48000
```

两者均为 20 小时单声道 PCM，逻辑大小分别约 2.30 GB、6.91 GB；使用稀疏文件，文件系统或复制方式不保留稀疏属性时可能占用完整空间。已知提示脉冲位于 `00:00:00.500`、`10:00:00.500`、`19:59:59.500`，测试将直接定位并读取这些采样。

```sh
MYVR_LONG_AUDIO="$PWD/tests/fixtures/REC20261207080000.wav" QT_QPA_PLATFORM=offscreen ./build-tests/player_tests longRecording
MYVR_AUDIO_TEST=1 ./build-tests/player_tests audioDevicePlayback
```

长录音测试输出分析时间及 Unix 上的峰值常驻内存。声卡测试静音运行，检查播放/暂停、暂停后定位、播放中定位和尾部缓冲排空；需要真实可访问的音频输出设备。Windows 在运行测试前将 `.deps/install/bin` 加入 `PATH`，测试程序位于 `build-tests/release/player_tests.exe`（MSVC）或 `build-tests/player_tests.exe`（其他工具链）。

`python3 scripts/generate_fixture.py tests/fixtures/demo/REC20261207080000.wav --demo` 可生成 3 分钟演示录音。

## 打包

```sh
python3 scripts/bootstrap_sndfile.py
python3 scripts/package.py
```

产物位于 `dist/MyVRPlayer-macos.zip` 或 `dist/MyVRPlayer-windows.zip`。为防止旧产物混入，目标目录已存在时脚本停止；重新打包前将旧目录移走。macOS 打包脚本收集 Qt frameworks、Cocoa/CoreAudio 插件与 libsndfile，删除开发机绝对库搜索路径，并进行本地 ad-hoc 签名；未进行开发者签名及 Apple 公证。Windows 脚本调用对应 Qt 的 `windeployqt` 并收集 libsndfile DLL，需要在 Windows 上实际执行。

缓存位于 Qt `QStandardPaths::CacheLocation`，根据文件路径、大小、修改时间及缓存版本识别，包含校验摘要；不匹配或损坏时重建。缓存不可写不影响当次播放与分析。可关闭应用后删除缓存目录以释放空间。

本项目当前实测环境、结果及尚未完成的验证见 [测试记录](docs/VALIDATION.md)。
