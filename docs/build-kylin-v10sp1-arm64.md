# 麒麟 V10SP1 ARM64 构建

目标系统：Kylin Linux Advanced Server V10 (Tercel)，V10SP1，aarch64。

## 交付内容

交付目录为 `build/linux-arm64-kylin-v10sp1/`：

- `lib/libaudiomix.so`：ARM64 共享库，无版本后缀。
- `include/audiomix/audiomix.h`：C 接口头文件。
- `lib/cmake/audiomix/`：供 CMake `find_package` 使用的安装配置。
- `examples/mix_minus_example.c`：C 调用示例。
- `bin/mix_minus_example`：ARM64 示例程序。
- `share/audiomix/`：WebRTC 许可及来源说明。
- `SHA256SUMS`：交付文件校验值。

WebRTC 限幅器以源码编入库；GCC 的 `libstdc++` 和 `libgcc` 以静态方式链接。
部署时只需目标系统自带的 `libc.so.6`、`libm.so.6`、`libpthread.so.0`
和动态加载器，无需额外部署第三方动态库、`libstdc++.so.6` 或 `libgcc_s.so.1`。
系统 glibc 仍采用动态链接。

## 构建方法

构建机使用 x86_64 Linux、CMake 和 Bootlin
`aarch64--glibc--stable-2018.11-1` 工具链（GCC 7.3.0、glibc 2.27）。
工具链来源：
<https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/aarch64--glibc--stable-2018.11-1.tar.bz2>

使用 ARMv8-A 基线指令，未使用 `-march=native` 或特定处理器扩展。
实际产物最高 GLIBC 符号版本为 `GLIBC_2.27`，低于
[麒麟 V10SP1 官方 ARM64 软件仓库](https://update.cs2c.com.cn/NS/V10/V10SP1/os/adv/lic/base/aarch64/Packages/)
提供的 glibc 2.28。

在仓库根目录执行（按实际位置修改工具链路径）：

编译输出目录统一为 `build-linux-arm64/`，共享库位于
`build-linux-arm64/libaudiomix.so`。

```sh
export AUDIOMIX_ARM64_TOOLCHAIN_ROOT=/path/to/aarch64--glibc--stable-2018.11-1
cmake -S . -B build-linux-arm64 \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/linux-aarch64.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_LIBDIR=lib \
  -DAUDIOMIX_STATIC_CXX_RUNTIME=ON
cmake --build build-linux-arm64 --parallel
cmake --install build-linux-arm64 \
  --prefix "$PWD/build/linux-arm64-kylin-v10sp1"
```

`AUDIOMIX_STATIC_CXX_RUNTIME` 默认关闭；开启时要求 Linux GCC。
交付库中的静态运行库符号通过 `--exclude-libs,ALL` 隐藏。

## 验证结果

本次产物基于源码提交 `9abe07d`，另包含上述构建配置变更。

- 七项现有测试通过 QEMU AArch64 8.2.2 和工具链 glibc 2.27 全部通过：
  C 头文件、ABI、源队列、混音 API、并发、WebRTC 增益曲线、限幅器。
- 独立 CMake 消费项目使用交付目录中的安装配置和头文件编译成功。
- 使用官方 `glibc-2.28-36.1.p03.01.ky10.aarch64.rpm` 解压得到的加载器和
  运行库，通过 QEMU 成功运行安装后的 C 消费程序及混音示例。
- 麒麟加载器解析依赖时仅加载交付的 `libaudiomix.so` 和麒麟 glibc 系统库。
- ELF 检查确认架构为 AArch64，SONAME 为 `libaudiomix.so`，
  无 `GLIBCXX_*`、`CXXABI_*` 动态版本要求。

交叉运行七项测试时可在首次配置时额外传入：

```sh
  -DCMAKE_CROSSCOMPILING_EMULATOR="/path/to/qemu-aarch64-static;-L;$AUDIOMIX_ARM64_TOOLCHAIN_ROOT/aarch64-buildroot-linux-gnu/sysroot"
```

然后执行：

```sh
ctest --test-dir build-linux-arm64 --output-on-failure -E '^install_smoke$'
```

现有 `install_smoke` 脚本面向本机编译，未透传交叉工具链与模拟器；本次改用
`tests/install_consumer` 独立交叉编译并手动通过麒麟加载器运行，验证安装包。
以上为模拟器和麒麟运行库验证，尚未在麒麟 ARM64 实机上执行测试。

## 目标机器使用

将交付包解压后，在麒麟 ARM64 上运行示例：

```sh
cd linux-arm64-kylin-v10sp1
LD_LIBRARY_PATH="$PWD/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ./bin/mix_minus_example
```

应输出：

```text
target=A status=ok first_sample=500
target=B status=ok first_sample=400
```

编译 C 程序时使用 `-I/path/to/package/include -L/path/to/package/lib -laudiomix`，
运行时确保动态加载器能找到包内 `libaudiomix.so`。
