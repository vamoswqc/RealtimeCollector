# RealtimeCollector · 天气数据采集程序

RealtimeCollector 是一个基于 Qt Widgets 和 SQLite 的 Windows 桌面程序。它定时从中国天气网读取天气数据，保存温度、湿度、风向和风力，并提供记录查询、统计和导出。

## 功能

- **定时采集**：异步请求天气接口，支持配置城市代码、接口地址和采集间隔。请求失败时按 1、2、4 秒退避重试。
- **记录管理**：将采集结果写入 SQLite，支持按城市、日期范围和状态组合查询，以及查看、修改、补录和删除记录。
- **统计与导出**：统计当前查询结果，导出带 UTF-8 BOM 的 CSV，并按采集时间绘制温度趋势图。
- **后台运行**：最小化到系统托盘后继续采集，支持单实例、参数持久化和按日保存日志。

## 构建与运行

验证环境为 Windows 64 位、Qt 5.14.2、Qt Creator 4.11.2 和 MinGW-w64 7.3.0。工程使用 qmake 和 C++17，依赖 Qt Widgets、Qt Network、Qt Sql 及 QSQLITE 驱动。

1. 用 Qt Creator 打开 [`src/RealtimeCollector.pro`](src/RealtimeCollector.pro)。如果 qmake 无法识别中文路径，把仓库放到英文路径下再打开工程。
2. 选择 **Desktop Qt 5.14.2 MinGW 64-bit** 套件，构建并运行。
3. 在「参数设置」中检查数据源、城市代码和采集间隔，再点击「启动采集」。默认采集北京，城市代码为 `101010100`，接口地址为 `https://www.weather.com.cn/data/sk/{city}.html`，无需 API 密钥。
4. 采集结果可在主界面查询和导出。需要结束进程时，从托盘菜单选择「退出程序」。

首次运行默认在程序目录创建 `weather.sqlite`，建表语句和索引定义见 [`sql/t_sample.sql`](sql/t_sample.sql)。运行日志按日期写入程序目录下的 `logs/collect-yyyyMMdd.log`。
