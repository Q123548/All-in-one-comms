




## 构建

`drone` 和 `gs` 各有 `pc` 和 `rockchip` 两个 CMake target。
PC 构建需要本机的 `libsodium-dev` 和 `libpcap-dev`。

```bash
cmake -S drone -B drone/build
cmake -S gs -B gs/build

cmake --build drone/build --target pc rockchip
cmake --build gs/build --target pc rockchip
```

每个 target 单独构建时，把最后的目标名换成 `pc` 或 `rockchip`。
产物分别位于 `drone/build/{pc,rockchip}/drone` 和 `gs/build/{pc,rockchip}/gs`。

`rockchip` 使用 RK3566 Buildroot SDK，默认读取 `~/rk3566`。
SDK 在其他目录时，构建前设置 `RK_SDK` 为 SDK 根目录。
