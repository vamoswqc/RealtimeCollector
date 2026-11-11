-- SQLite 用行注释记录字段含义和单位。
CREATE TABLE IF NOT EXISTS t_sample (
    id INTEGER PRIMARY KEY AUTOINCREMENT,                 -- 记录主键
    source TEXT NOT NULL,                                -- 数据接口地址
    city TEXT NOT NULL,                                  -- 城市名称
    city_code TEXT NOT NULL,                             -- 城市代码
    temp DECIMAL(5,2) NOT NULL,                          -- 温度，摄氏度
    humidity DECIMAL(5,2) NOT NULL CHECK (humidity BETWEEN 0 AND 100), -- 相对湿度，百分比
    wind_direction TEXT NOT NULL,                        -- 风向
    wind_force TEXT NOT NULL,                            -- 风力，保留接口的等级文本
    collected_at DATETIME NOT NULL,                      -- 本机采集时间
    status TEXT NOT NULL CHECK (status IN ('OK', 'PARSE_ERR', 'DB_ERR')) -- 采集状态
);

CREATE INDEX IF NOT EXISTS idx_sample_time_city ON t_sample (collected_at, city);
