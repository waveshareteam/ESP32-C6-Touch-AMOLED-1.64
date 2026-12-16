# 本地组件修复

以下组件保存在 `components/`，用于覆盖组件管理器下载的同名依赖。
它们属于项目源码，请随项目一起保存，不要当作构建缓存删除。

| 本地组件 | 基础版本 | 修改 |
| --- | --- | --- |
| `espressif__gmf_io` | 0.6.3 | 提前扫描依赖时跳过 `idf_build_set_property`，修复 CMake 配置失败。 |
| `espressif__esp_lvgl_adapter` | 0.3.2 | 触摸按住期间继续读取状态，避免松手没有中断时无法识别释放。 |
| `brookesia_core` | 0.6.0-beta2 | 适配 LVGL 9.6：对象有效性检查遍历存活控件树而不访问待检查指针；最近任务卡片和容器按子控件到父控件顺序释放，避免退出应用时访问已释放内存。 |

这两处补丁原先直接写在 `managed_components/`，该目录重新下载后补丁会丢失。
现在依赖解析应选择本地组件；原始许可证和依赖清单随组件保留。

日常清理构建产物使用 `idf.py fullclean`。保留 `dependencies.lock`，
以便依赖版本可重复解析；保留 `sdkconfig` 和 `sdkconfig.defaults` 中的配置。
即使重新下载 `managed_components/`，上述本地修复也不会被覆盖。

当前触摸兼容逻辑位于 `ESP32-C6-Touch-AMOLED-1.64` 板级组件中：
`0x15` 使用 CST820B/CST821B 兼容驱动，`0x38` 使用原 FT3168 驱动。
