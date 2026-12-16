# QuickDiagram

在 64 位 Windows 10（1703 或更新版本）或 Windows 11 上从 [Releases](https://github.com/ChnWeiyu/QuickDiagram/releases/latest) 下载并双击 `QuickDiagram.exe` 即可运行。无需安装、联网或另装 VC++ 运行库。

## 操作

| 操作 | 效果 |
| --- | --- |
| 在空白处按住左键拖动 | 画矩形。松开后直接输入文字，Enter 换行，点击编辑框外完成 |
| 左拖矩形内部或边缘 | 分别移动或调整大小。重叠处优先操作上层矩形 |
| 按住右键拖动 | 画直线，终点默认带箭头。起点、终点靠近矩形边缘时自动吸附，随矩形移动和缩放 |
| 右键单击一个端点 | 只切换该端的箭头 |
| 双击矩形 | 编辑框内文字 |
| 双击直线或标注 | 在连线中点编辑文字，点击编辑框外完成。文字与线条平行，居中显示在线条上方（竖线右侧），随连线移动和旋转 |
| 左键单击元素 | 选中。选中直线时按 Tab 切换虚实线 |
| Delete / Backspace（退格） | 删除选中元素。删除矩形也会删除绑定的线。编辑文字时只删除文字 |
| Ctrl+Z / Ctrl+Y | 撤销 / 重做。一次拖动或一次文字编辑各算一步，最多保留 100 步 |
| 按住中键拖动 / 滚轮 | 平移 / 以鼠标位置为中心缩放 |

首次点「保存」选择 JSON 路径，之后保存到同一文件。点击「打开」恢复工程并让内容适合窗口。「新建」、打开其他工程或关闭窗口前，若有未保存的更改会询问是否保存。

「导出 PNG」和「复制图片」均输出整张图，白底、四周留白 24 像素，隐藏网格和选中标记。常规图按 1∶1 输出。超过单边 16,384 像素或总计 6,710 万像素时等比缩小。复制后在接收图片的软件中按 Ctrl+V。

## 从源码构建

在装有 MSVC、Windows SDK、CMake 和 Ninja 的 x64 开发人员终端中运行以下命令。源码已附 nlohmann/json 3.12.0 及其 MIT 许可证，无需在线获取依赖。

```powershell
cmake -S . -B out -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out
```

单独分发 `out/QuickDiagram.exe` 即可。

## 许可证

QuickDiagram 采用 [MIT 许可证](LICENSE)。随源码提供的 nlohmann/json 3.12.0 保留其[原始 MIT 许可证](third_party/LICENSE.MIT)。编译后的 EXE 内嵌这两份许可声明。
