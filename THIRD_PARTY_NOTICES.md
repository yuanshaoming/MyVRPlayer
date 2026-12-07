# 第三方依赖

本项目动态链接以下组件，应用源代码不包含这些组件的修改版本：

- **Qt 5**：Core、Gui、Widgets、Network、Multimedia，以及发布包中的平台/音频插件。Qt 开源版本的许可及例外以使用版本和组件自带的条款为准；随包保留 Qt 安装提供的许可证。源码与许可：https://download.qt.io/archive/qt/ 、https://www.qt.io/licensing/open-source-lgpl-obligations 。
- **libsndfile 1.2.2**：采用 GNU Lesser General Public License 2.1 或更新版本，版权声明见源码 `COPYING` 与 `AUTHORS`，由依赖构建脚本复制至发布包 `licenses/libsndfile/`。对应源码：https://github.com/libsndfile/libsndfile/releases/tag/1.2.2 。

Qt Test 只用于测试，不随播放器发布。发布脚本保留动态库的独立替换方式。对外分发前，分发者应保留对应依赖许可证及获取相应源码的说明。
