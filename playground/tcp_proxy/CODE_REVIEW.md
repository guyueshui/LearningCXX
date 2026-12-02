# tcp_proxy 代码审查报告

| 项目 | 内容 |
|---|---|
| 审查对象 | `tcp_proxy/`（`main.cpp` / `config_read.{h,cpp}` / `route.{h,cpp}` / `sniff_session.{h,cpp}`） |
| 审查日期 | 2026-09-30 |
| 审查性质 | **只读代码审查**（未修改任何被审查源文件；本报告为新增文件） |
| 结论 | 核心转发/并发模型正确；有 **1 个必崩缺陷（P0）** + 配置校验/资源生命周期/安全/工程化四类欠账 |

## 0. 如何复现本报告的证据

环境：Linux + clang + C++17，asio / yaml-cpp 为**系统**头文件（`/usr/include`）。

```bash
# 1) 全量告警语法检查（单 TU 快速）
clang++ -std=c++17 -fsyntax-only -Wall -Wextra -DASIO_STANDALONE \
    -Iscratch/include -Ithird_party/include tcp_proxy/main.cpp

# 2) 构建目标
cmake --build build --target tcproxy

# 3) 运行（各 P0 场景的临时配置见下文 §2）
timeout -s INT 2 ./build/tcproxy -c /tmp/tcpprobe/<case>.yml
```

> ⚠️ 关键前提：`build/CMakeCache.txt` 中 `CMAKE_BUILD_TYPE=Release` ⇒ **`NDEBUG` 已定义，所有 `assert` 被编译掉**。这直接影响 P2-4 的定性。

---

## 1. 总体评价

### 做得好的地方

| 设计点 | 评价 |
|---|---|
| ASIO `io_context` + 每会话 `strand` | 并发模型正确，同一会话的 handler 串行化，**未发现数据竞争** |
| `enable_shared_from_this` + 每步 `bind_executor` | 异步生命周期管理规范，回调期间对象不会悬空 |
| 首包嗅探 + 定时器兜底 + 半关闭转发 | 路由思路合理；EOF 带数据的边界（`ec == eof && bytes > 0`）也处理了，比多数玩具代理细致 |
| `SessionManager` 用 `weak_ptr` + `mutex`，`ready_` 防关闭后新增 | 方向正确（但见 P1-1，闭环没做完） |

### 运行时链路

```
client ──connect──> acceptor(strand)
                      └─> TcpMuxSession(strand)
                            ├─ 首包嗅探（<=4KB / 3s）──> Sniff() ──> 选定 upstream
                            └─ 双向转发（16KB / 16KB 缓冲）
                                  ...结束后 ──> ✗ 从不从 SessionManager 移除（P1-1）
```

---

## 2. 验证证据

### 2.1 编译器证据

```text
$ clang++ -std=c++17 -fsyntax-only -Wall -Wextra -DASIO_STANDALONE \
    -Iscratch/include -Ithird_party/include tcp_proxy/{main,config_read,route,sniff_session}.cpp

tcp_proxy/main.cpp:85:26: warning: lambda capture 'io' is not used [-Wunused-lambda-capture]   ← 本项目自身告警
tcp_proxy/sniff_session.h:98:21: warning: private field 'io_' is not used [-Wunused-private-field]  ← 本项目自身告警
（其余为 scratch/include 既有告警）

$ cmake --build build --target tcproxy
[100%] Built target tcproxy          # exit 0
```

### 2.2 运行时证据（真实进程驱动）

| # | 输入配置 | 实测输出 / 退出码 | 对应问题 |
|---|---|---|---|
| 1 | `listen_addr: []` | `timeout: the monitored command dumped core`，**exit=139 (SIGSEGV)** | P0-1 |
| 2 | `listen_addr: [127.0.0.1:15567, 127.0.0.1:15568]` | 仅 `server listening on 127.0.0.1:15567`，**15568 静默忽略** | P0-2 |
| 3 | `listen_addr: [0.0.0.0:99999]` | `server listening on 0.0.0.0:34463`（99999 − 65536） | P0-3 |
| 4 | `listen_addr: ["[::1]:15573"]` | `invalid address: [::1]:15573`，exit=1 | P0-3 |
| 5 | 重复 `path: /immich` 两条 | 正常启动，**无任何告警**（`assert` 被 NDEBUG 抹掉） | P2-4 |
| 6 | 客户端连上后不发数据 | `[1]reject: sniff timeout` 紧跟 `[ERROR] [1]sniff read: Operation aborted.` | P1-2 |
| 7 | Ctrl+C（SIGINT） | `received signal 2, shutting down...` → `server stopped`，干净退出 ✅ | — |

场景 1–4 的临时配置（写入 `/tmp`，未污染仓库）：

```yaml
# empty.yml —— 触发 SIGSEGV
listen_addr: []
# two.yml —— 第二地址被忽略
listen_addr:
  - 127.0.0.1:15567
  - 127.0.0.1:15568
# badport.yml —— 端口静默回绕
listen_addr:
  - 0.0.0.0:99999
# ipv6.yml —— IPv6 字面量被拒
listen_addr:
  - "[::1]:15573"
```

---

## 3. 问题清单

### 🔴 P0 — 阻断级（必须修）

#### P0-1 空 `listen_addr` 直接段错误

`main.cpp:73`

```cpp
Address& hp = g_config.cli_local.host.empty() ? g_config.listen_addrs.front() : g_config.cli_local;
```

`LoadConfig` 只校验 `IsSequence()`，不校验非空。空序列时 `front()` 作用于空 vector ⇒ UB。**实测 exit=139 core dumped**。

**修复**：`LoadConfig` 末尾校验 `listen_addrs.empty()` → 报错 `return false`；`main.cpp` 取用前再校验一次。配置错误必须是「可读错误信息 + 非 0 退出」，不能是崩溃。

#### P0-2 多监听地址只生效第一个（注释误导）

`config.yml` 注释写 `# maybe both ipv4/v6 are listened`，但 `main.cpp:73` 只取 `front()`，且只创建单个 acceptor，其余地址**静默丢弃**。运维按注释配置多地址会得到静默故障。

**修复**：二选一 —— ① 为每个地址创建 acceptor（`TcpProxyServer` 持有 `std::vector<tcp::acceptor>`，共用同一 strand）；② 放弃列表语义，`size() > 1` 时直接报错拒绝。同时订正注释。

#### P0-3 端口越界静默回绕，且不支持 IPv6 字面量

`config_read.cpp:14`

```cpp
auto v = utils::Split(hp, ":");
if (v.size() != 2) return false;      // 仅判分段数，不校验内容
host = v[0]; port = v[1];
```

- `0.0.0.0:99999` → 实际监听 `34463`（**实测**）；
- `[::1]:15573` → 被 Split 切成 3 段判为非法（**实测**），与 `config.yml` 的 ipv6 注释自相矛盾；
- 空 host（`:80`）、非数字端口均无校验。

**修复**：用 `std::charconv::from_chars` 解析端口并校验 `1..65535`；显式支持 `[v6]:port` 形式；任何非法输入在配置阶段返回可读错误。

---

### 🟠 P1 — 高危（尽快修）

#### P1-1 会话表无界增长（内存泄漏）

`sniff_session.cpp:366` 定义了 `SessionManager::Remove`，但**全仓 grep 确认无任何调用点**（只有 `Add`(:339) 与 `StopAll`(:330) 被调用）。会话结束后 `weak_ptr` 条目永不擦除，`sess_` 随连接数单调增长 —— 长期运行的代理必然内存膨胀。

**修复**：给 `TcpMuxSession` 注入关闭回调，在 `stopImpl()` / `fail()` / `rejectAndClose()` 的统一出口调用一次 `sess_mgr_.Remove(id_)`（用 `stopped_` 做幂等保护）。

#### P1-2 嗅探超时后产生虚假 ERROR 日志

`rejectAndClose`(`sniff_session.cpp:223`) 直接 `client_.close()`，而 `tryRoute`(:230) 的 `async_read_some` 仍挂起 ⇒ 以 `operation_aborted` 回调 ⇒ `fail("sniff read")`(:209) 记 ERROR。**实测日志**：

```text
15:24:36.422 [INFO]  sniff_session.cpp:224 - [1]reject: sniff timeout          <- 正常业务判定
15:24:36.423 [ERROR] sniff_session.cpp:209 - [1]sniff read: Operation aborted. <- 虚假错误
```

后果：日志可信度被污染，排障时误判。

**修复**：`fail()` 首行加 `if (ec == asio::error::operation_aborted || stopped_) return;`；`rejectAndClose` / `stopImpl` 先置 `stopped_` 再关 socket。

#### P1-3 无连接数上限、无空闲超时 ⇒ 易被 DoS

每会话常驻缓冲 `16KB + 16KB + 4KB ≈ 36KB`（`sniff_session.h:63-65`），且：

- 无 `max_connections` / 无全局限流 / 无按 IP 限制；
- 建连后无空闲超时；半关闭后只要对端不关，连接一直挂着。

叠加 P1-1 的泄漏，几百个慢连接即可打满内存。

**修复**：新增配置 `max_connections`、`idle_timeout`（双向无流量 N 秒后关闭）、可选 `max_conn_per_ip`。

#### P1-4 安全：无鉴权的开放中继

默认 `config.yml` 绑 `0.0.0.0:5566`，嗅探出 SSH/RDP 即可直连内网 `127.0.0.1:3222 / 3389`。当前**没有**任何 ACL / 白名单 / 认证 / 速率限制，等于把内网 SSH 端口暴露给整个网段。另外 `route.cpp` 的 DEBUG 日志会打印 `User-Agent`、`Host`、`path`，属隐私面。

**建议**：
1. 默认监听地址改为 `127.0.0.1`，暴露公网必须显式配置；
2. 增加 `allow_cidr` 白名单 + `max_conn_per_ip`；
3. 日志脱敏（Host/UA 只留长度或哈希），生产默认 `info` 级；
4. 文档明确「本代理不提供认证，禁止直接暴露公网」，限定内网/VPN 场景。

> 破坏性变更提示：第 1 条会改变默认部署行为，落地前需确认「是否仍需在 `0.0.0.0` 对外暴露」。

#### P1-5 格式串注入 + 类型可移植性

```cpp
main.cpp:113           LOG_FATAL(e.what());                       // 异常消息被当作 fmt
sniff_session.cpp:209  LOG_ERROR("[%lu]%s: %s", id_, where.data(), ec.message().c_str());
```

- `LOG_FATAL` 是 printf 语义（`simple_log.h:255` → `Log(..., const char* fmt, ...)`），异常消息含 `%` 即 UB（崩溃 / 信息泄露）；
- `where.data()` 来自 `string_view`，**不保证 NUL 结尾**却用 `%s`；
- `%lu` 配 `uint64_t` 在 LP64 侥幸正确，Windows 上是 32 位。

**修复**：`LOG_FATAL("%s", e.what())`；`%.*s` + `(int)where.size()`；`%lu` → `%" PRIu64 "`。另：`sniff_session.cpp` 有 `"...%zubyte(s)..."` 之类缺空格的格式串（显示瑕疵）。

---

### 🟡 P2 — 中危（工程质量）

| # | 问题 | 位置 | 说明 |
|---|---|---|---|
| P2-1 | **死代码 + 分叉实现** | `session.cpp`（整文件） | 不在 `CMakeLists.txt` 中（grep 确认），是 `TcpMuxSession` 旧版本的完整拷贝；且 `session.cpp:112` 在 `writeClient` 内复制粘贴写成 `fail("write server", ec)`，日志误导。违反「架构一致性铁律（半迁移=0）」，**建议删除** |
| P2-2 | 全局可变状态 | `route.cpp:63` `extern Config g_config` | `Sniff()` 直读全局 ⇒ 核心路由逻辑不可单测、不支持配置热重载。建议把路由表注入 `TcpMuxSession` |
| P2-3 | `Config` 成员无默认初始化 | `config_read.h:24-38` | 现依赖 `g_config` 是全局（零初始化）才不崩；**实测缺 `log:` 段时静默变为 `TRACE`**，且 `max_size`(1024) / `max_keep`(10) 的文档默认值因整段 `if (log)` 被跳过而**完全不生效**。应加默认成员初始化器 |
| P2-4 | 用 `assert` 做配置校验 | `config_read.cpp:55` | Release 下被 NDEBUG 抹掉 ⇒ 重复 `path` 静默忽略（**实测无告警**）。配置错误必须 `fprintf(stderr, ...) + return false` |
| P2-5 | 头文件非自包含 | `config_read.h`(缺 `<vector>`)、`route.h`(缺 `<cstdint>`)、`sniff_session.cpp`(缺 `<array>`/`<string_view>`) | 依赖传递包含，重构即碎 |
| P2-6 | 硬编码参数 | `sniff_session.cpp:43`(3s)、`sniff_.size()`(4KB) | 首包 >4KB 的 HTTP（大 Cookie/Header）会被判 `first packet too large` 拒绝。应配置化并文档化 |
| P2-7 | 路由能力局限 | `route.cpp:47-105` | 无 `Host` 路由、无 TLS SNI 嗅探、HTTP/2 preface（`PRI * HTTP/2.0`）落到 `NeedMoreData` 超时。建议在 README 写明支持/不支持范围 |
| P2-8 | CMake 过于单薄 | `tcp_proxy/CMakeLists.txt`（仅 4 行） | 无 `-Wall -Wextra`、无 `target_include_directories`（依赖顶层全局 `include_directories`）、无 `install`、无测试目标 |
| P2-9 | **零测试** | 全目录 | `Sniff` / `FirstPathSegment` / `MatchRdp` / `FromHostPort` 均为纯函数，极易单测；顶层已有 Catch2（`unitest/`）却零覆盖。**这是最大的一笔工程债** |
| P2-10 | AI 署名启发式进入生产 | `route.cpp:12` `// Provided by perplexity.ai` | 协议识别启发式（`MatchRdp`）无出处 / 许可 / 测试说明，属 AI 编码治理红线。应补测试与出处，或明确标注「启发式、待验证」 |
| P2-11 | 析构函数里 `printf` | `sniff_session.h:24` | 每连接析构都打印，绕过日志系统、无法关闭级别，生产噪声 |
| P2-12 | 二次 Ctrl+C 被吞 | `main.cpp:85-95` | `signal_set` 只 `async_wait` 一次，之后信号被 asio 处理器吞掉，无强制退出兜底；`Stop()` 也未 `io_.stop()`。建议 handler 内重新 `async_wait` + 「首次优雅、二次强退」 |
| P2-13 | 其他小项 | `main.cpp:33` `clara::Help(...)("...").required()` | `Help` 构造函数已 `.optional()`，再 `.required()` 是死代码/误导（Clara `clara.hpp:1224` 自注 `// !TBD Check missing required options`，该 API 未实现） |
| P2-14 | 其他小项 | `main.cpp:85` `&io` 捕获未使用；`main.cpp:104` `while(n_threads--)` 循环后 `n_threads == UINT_MAX`；`sniff_session.h:98` 私有字段 `io_` 未使用 | 编译告警已确认（见 §2.1） |

---

## 4. 改进路线图

### Wave 1 · 止血（约 1–2 小时，风险最低、收益最高）

1. **配置校验硬化**：`FromHostPort` 用 `from_chars` 校验端口范围、支持 `[v6]:port`；`listen_addrs` 非空校验；重复 `path` 改为 stderr 报错。（P0-1 / P0-2 / P0-3 / P2-4）
2. **日志与格式串**：`LOG_FATAL("%s", e.what())`、`%.*s`、`PRIu64`、`fail()` 忽略 `operation_aborted`。（P1-2 / P1-5）
3. **删除 `session.cpp`**，消除分叉实现。（P2-1）

### Wave 2 · 稳定性（约半天）

4. 会话生命周期闭环：接入 `Remove` + `idle_timeout` + `max_connections`。（P1-1 / P1-3）
5. 安全姿态：默认绑 `127.0.0.1`、CIDR 白名单、按 IP 限流、日志脱敏。（P1-4，**需确认部署前提**）
6. `Config` 默认成员初始化；3s / 4KB / 线程数等参数配置化。（P2-3 / P2-6）

### Wave 3 · 工程化（约 1–2 天）

7. **补测试**：Catch2 单测覆盖 4 个纯函数（边界表：`/immich/x?y=1`、`*`、`""`、`99999`、`[::1]:80`）+ 一个「起真实代理 → 客户端连接 → 断言上游收到字节」的集成测试。这同时是 Wave 1 的回归护栏。（P2-9）
8. 依赖注入替换全局 `g_config`；CMake 加 `-Wall -Wextra -Werror` 与 `target_include_directories`。（P2-2 / P2-8）
9. 补 README：支持协议矩阵 / 安全边界 / 已知限制。（P2-7 / P2-10）

---

## 5. 已知限制与未验证项（强制披露）

- **未修改任何被审查源文件**；本报告为唯一新增文件。上表所有修复建议均为「建议」，需确认后方可实施。
- **未做压测 / 长跑**：P1-1 的内存增长是**代码级结论**（`Remove` 无调用点，已 grep 全仓确认），**未做小时级实测曲线**。
- **未验证多线程路径**：所有实测均为默认单线程；`-j > 1` 下的 strand 正确性仅做静态审查，**未运行时验证**。
- **未做渗透测试**：P1-4 的安全结论来自静态代码分析，非漏洞扫描 / 实攻结果。
- **未覆盖分支**：上游连接失败、半关闭后对端不关、首包 > 4KB、IPv6 监听、`SIGTERM` 路径均**未实测**。
- 未安装 / 未引入任何新依赖；未改动 `CMakeLists.txt`。
- 实测临时配置与输出位于 `/tmp/tcpprobe/`（系统临时目录，未进仓库）。

---

## 6. 收尾报告

- **完成度**：100%（审查 + 改进意见 + 归档交付完毕）。
- **产出**：本报告 = 3 个 P0（含 1 个必崩，附 exit=139 证据）+ 5 个 P1 高危 + 14 项 P2 中危，按 3 个 Wave 排序，全部附验证证据与未验证项披露。
- **待决策**：
  1. 是否按 **Wave 1 + 补测试** 动手修复（低风险、可立即验证）；
  2. P1-4 涉及默认监听地址的行为变更，需先确认「是否仍需在 `0.0.0.0` 对外暴露」这一部署前提。
