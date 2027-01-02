<p align="center"><img src="docs/logo.svg" width="112" alt=""></p>

<h1 align="center">BloodRawr</h1>

<p align="center"><a href="README.md">English</a> · <b>简体中文</b> · <a href="README.ru.md">Русский</a></p>

<p align="center"><b>会自我修复的压缩包。</b><br>
能打开 RAR、7z、ZIP 等格式，还能制作 <code>.rawr</code>：文件损坏后可以自己修好。免费，而且长着牙。<br>
现在你可以删掉 WinRAR 了。</p>

<p align="center">
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr.exe"><img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD_Windows_%E7%89%88-C4162A?style=for-the-badge" alt="下载 Windows 版"></a>
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-linux.tar.xz"><img src="https://img.shields.io/badge/Linux-30363D?style=for-the-badge" alt="Linux"></a>
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-MCP.mcpb"><img src="https://img.shields.io/badge/AI-30363D?style=for-the-badge" alt="AI"></a>
</p>

> 软件界面目前只有英文，中文界面正在计划中。

![压缩包被崩掉一块，然后自己修好](docs/heal.gif)

<p align="center"><a href="https://ennyw.github.io/bloodrawr/"><b>去网站亲自咬一口（英文）</b></a></p>

## 认识一下 .rawr

RAR 格式归 WinRAR 所有，别人不许制作。所以我们做了一个新的。

- **会自我修复。** 每个 `.rawr` 都多带 5% 的修复数据。如果有一部分损坏了，BloodRawr 会发现它，把缺失的内容重新算出来，另存为一个修好的新文件。原来的文件不会被改动。
- **比 RAR 压得更快，也更小。** 数据见下表。
- **加了密码，连文件名都看不到。**
- **不会把你锁死。** 它的内部就是 7z。把后缀改成 `.7z`，7-Zip 就能打开。
- **格式是公开的。** [一页文档](rawr/FORMAT.md)（英文）讲清楚了全部细节，任何人都可以支持它，不需要许可。

**不信？点一下 Take a bite（咬一口）。** 它会把你的 `.rawr` 复制一份，在副本上咬出一个洞，当着你的面修好，再和原文件逐字节比对。原文件只会被读取。

![副本被咬掉了大约 4%，碎屑四处飞溅](docs/bite.png)

| 同一个 400 MB 的文件夹，5,600 个文件 | 用时 | 大小 |
| --- | --- | --- |
| **`.rawr`，含 5% 修复数据** | **23 秒** | **143 MB** |
| RAR，含 5% 修复数据 | 41 秒 | 161 MB |
| RAR，不含修复数据 | 37 秒 | 153 MB |
| 7z 快速模式，无法修复 | 31 秒 | 140 MB |
| 7z 标准模式，无法修复 | 90 秒 | 127 MB |

测试用的是双核机器，内容包括程序、文档、代码和一些照片。如果你只在乎体积，7-Zip 的标准模式仍然更小。电影这类已经压缩过的文件，用哪种格式都压不了多少。[用你自己的文件来比一比](bench)（英文）。

**适合做什么：** 很大的下载文件，坏了一小块也不必从头再来；存在 U 盘里、十年后才会再看的照片；光看文件名就会泄密的文件夹。

## 还能做什么

- **打开** RAR、7z、ZIP、TAR、ISO、CAB、DEB、LHA、CPIO，以及分卷压缩包。
- **不解压就能看。** 双击里面的文件即可打开，压缩包里的压缩包也一样。
- **右键菜单。** 在软件里点 **Add to Windows** 即可开启，再点一次就关闭。
- **制作 ZIP 和 `.rawr`**，可以加 AES-256 密码。
- **让 AI 帮你干活。** 对 AI 说“把我的游戏文件夹打包成 .rawr”，它就会去做。它不会修改、覆盖或删除你的文件。[设置方法](mcp/README.md)（英文）。

## 下载

| | |
| --- | --- |
| **Windows 10 和 11** | 运行 [`BloodRawr.exe`](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr.exe)，无需安装。 |
| **Linux**（64 位，2022 年或更新的系统） | 解压 [`BloodRawr-linux.tar.xz`](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-linux.tar.xz)，运行 `BloodRawr`。需要 Vulkan 驱动。 |

软件还没有数字签名。Windows 可能会提示“已保护你的电脑”：如果你愿意，请点 **更多信息**，再点 **仍要运行**。

BloodRawr 不会上传任何关于你或你的文件的信息。在你按下更新箭头之前，它不会联网。

## 翻译有问题？

这一页的翻译还没有经过母语者校对。如果有读起来别扭的地方，欢迎[告诉我](https://github.com/Ennyw/bloodrawr/issues/new)。更详细的说明请看[英文版](README.md)。

## 许可

[MIT](LICENSE)。这是一个恰好能用的独立玩笑，与 win.rar GmbH 没有任何关系。
