# RPCN 34 与 Protobuf Lite 接入计划

## 目标与当前状态

目标服务器已由维护者升级至 RPCN 34。优先让现有客户端恢复登录与联机，再逐模块改用服务端同源的 Protobuf 定义。阶段 01–03 已实现，阶段 04–07 待实施。下表记录迁移前基线。

| 核对对象 | 静态核对结果 |
| --- | --- |
| ACI-CN-Recomp `7d52c9a` | [gen/rpcn.c](../gen/rpcn.c) 在 TLS 建立后严格校验服务端公告的版本 32。收到 34 时会在登录前返回失败。[tests/test-p2p.py](../tests/test-p2p.py) 第 49 行也写死了 32。 |
| ACI-CN-RPCN `5a99b9e` | `src/server.rs` 公告 34。协议 32 的对照提交为 `696f692`，33 为 `253b3fe`，34 为 `3f39c4b`。目标服务器的具体构建提交待实测确认。 |
| 服务端消息定义 | `src/server/stream_extractor/np2_structs.proto` 使用 proto3、包名 `np2_structs`、`LITE_RUNTIME`，共 91 个消息。32、33、34 对应定义的 Git blob 均为 `fcb5c7304ea9693e5d911daf14cf0e8f3af81d06`。 |
| 工具链 | 本机 protoc 35.0 已在临时目录生成 C++ MessageLite 源码。配套 C++ 运行库的编译、链接及发布尚未验证。服务端继续使用 Rust prost。 |

消息定义一致不能证明整个协议兼容。从 32 到当前服务端，命令表在 DeleteTrophies 后新增 GetTss，管理命令仍从 0x0100 开始。房间密码槽位判断和服务器、世界列表的数据来源也有变化。GetTss、公共 HTTP API、排行榜和新的游戏功能不在本次范围内。

## 实施顺序

每阶段独立验证并创建本地提交，记录客户端和服务端提交、构建参数、测试结果与未验证项。不要提交账号、证书私钥、存档或实际登录报文。

### 01　先恢复协议 34 连接

- 核对服务端 `src/server/client.rs` 和 `src/server/client/cmd_*.rs` 的命令编号、通知编号、登录字段、返回码、长度及字节序。为当前客户端已用命令建立对照表，标出固定格式与 Protobuf 消息。
- 保留手写编解码器。修改 [rpcn.c](../gen/rpcn.c) 的服务端版本检查和登录日志，首轮以 34 为唯一验收目标。首次连接和断线重连共用检查。记录期望与实际版本，拒绝未知版本、错误包型、截断或长度异常的公告。不要跳过校验或把服务端公告改写成客户端版本。
- 更新 [双进程测试](../tests/test-p2p.py) 中的版本断言及测试准备逻辑。期望值由明确的测试用例指定，不能从收到的公告反推。使用隔离的 RPCN 34 实例、独立数据库和临时账号，确认默认测试端口 43133 未被占用。
- 验收：34 登录、时间同步、服务器列表、世界列表、进主菜单、重连后重新搜索均成功。区分 RPCN 登录和游戏 HTTP 登录，不能只凭进入主菜单判定成功。验证错误版本被明确拒绝。用旧编解码器保存脱敏的搜索、建房、信令及 TUS 测试样本。
- 如需同时支持 32 或 33，分别跑完整兼容测试后再加入显式允许列表。无需在 INI 中伪造版本号。

#### 阶段 01 实施记录

客户端仅接受协议 34。首次登录与重连都要求 TLS 后首包类型 3、命令 0、请求 ID 0、总长度 19，最后 4 字节为小端版本。错误版本和异常格式均在发送凭据前拒绝。保留手写编解码器、证书校验和离线模式。

| 命令 | 用途 | 负载要点 |
|---|---|---|
| 0、28、37 | 登录、票据、校时 | 保留专用格式。登录字段以零结尾 |
| 12、13、62 | 服务器、世界、外部成员列表 | 通信 ID，13 追加 16 位服务器 ID，62 追加 64 位房间 ID |
| 14–17 | 创建、加入、离开、搜索 | 通信 ID 加长度和消息。离开成功后返回 64 位房间 ID |
| 18–24 | 房间与成员属性、用户信息 | 带长度的消息。设置成功只返回状态码 |
| 27 | 信令 | 以零结尾的 NpId，成功返回带长度的地址消息 |
| 38、39、42、45、46 | TUS 变量与数据 | 通信 ID 加长度和消息。38、45 成功只返回状态码 |

房间通知 0–4 与信令辅助通知 12 使用独立编号空间。上表为源码核对结果，未逐一实测所有命令。

测试环境为 Windows x64、Clang 22、NPUB31347 02.11。隔离实例使用本机 Rust release 副本和独立数据库。两端实测协议 34，部署服务器的具体构建提交未核验。

- 两种 P2P 模式均通过登录、校时、服务器及世界列表、搜索、建房、入房、双向 UDP、流式通信和离房。无参数模式还在登录后重启隔离服务，确认自动重连与再次搜索。
- 模拟 TLS 服务的 6 个否定用例通过，覆盖 32、99、错误包型、错误长度、截断包头和截断版本。
- 目标服务器首次未建立 TLS，第二次成功登录、校时并收到 NP 票据。游戏 HTTP 返回 200，用户确认可进主菜单。未取得目标服务器搜房结果。
- Build/Temp/rpcn34-sample-<命令号>.bin 留存隔离实例的 14、17、27、46 样本。小端 32 位请求体长度后依次为请求体和含状态码的响应体。46 为合成空槽读取，未写入生产存档。临时采集代码不进入发布版。

在 Visual Studio 开发者终端从仓库根目录复测，使用一次性 RPCN 34 实例，配置 127.0.0.1:43133、临时证书及允许注册。测试会重启自行启动的服务进程。

~~~powershell
clang -std=c11 -march=x86-64-v3 -Igen gen/config.c gen/settings.c gen/rpcn_password.c gen/rpcn.c gen/rpcn_proto.c gen/game_matching.c gen/game_p2p.c tests/p2p-probe.c -o Build/Temp/probe34.exe -lws2_32 -lsecur32 -lcrypt32 -lbcrypt
python tests/test-rpcn-handshake.py Build/Temp/rpcn34-lab Build/Temp/probe34.exe
python tests/test-p2p.py Build/Temp/rpcn34-lab Build/Temp/probe34.exe
python tests/test-p2p.py Build/Temp/rpcn34-lab Build/Temp/probe34.exe default-mesh
~~~

### 02　在同一仓库内独立构建 Protobuf DLL

协议只供 ACI-CN-Recomp 使用。DLL 源码、协议、C 接口与游戏调用方在同一仓库中一起评审和发布，无需第二个仓库或 Git 子模块。保留现有工具和游戏的构建入口。新增的 C++ 编译、protoc 和 Protobuf 依赖仅由 DLL 子项目管理。

#### 02A　目录与协议来源

| 仓库内路径 | 职责 |
|---|---|
| `rpcn-protobuf/CMakeLists.txt` | 独立 CMake 入口，生成 x64 的 `rpcn-protobuf.dll` |
| `rpcn-protobuf/proto/np2_structs.proto` | 核对许可和署名要求后固定服务端定义，记录来源提交和 blob |
| `rpcn-protobuf/src/`、`rpcn-protobuf/tests/` | C++ 实现、导出入口和 DLL 单元测试 |
| `gen/rpcn_proto.h` | 双方共用的唯一纯 C ABI 定义，DLL 通过源码相对路径引用 |
| `gen/rpcn_proto.c` | 游戏侧模块加载、版本校验与接口选择 |
| `Build/Temp/rpcn-protobuf/` | 第三方依赖、生成的 .pb.cc 和 .pb.h、中间产物及测试版本 |
| `Build/Release/rpcn-protobuf.dll` | 验证后与 game.exe 一同发布，不提交二进制 |

#### 02B　隔离构建依赖

- 用 `cmake -S rpcn-protobuf -B Build/Temp/rpcn-protobuf` 单独配置。固定兼容的 protoc、Protobuf Lite 和传递依赖。用 CMake 自定义命令声明协议输入、生成输出及工具依赖。DLL 内部静态链接 Lite 和配套库，检查最终导入表。
- [gen/CMakeLists.txt](../gen/CMakeLists.txt) 只给 game 增加 C 加载器。[tools/generate.py](../tools/generate.py) 的 sync_runtime 同步 C 文件和共享头。游戏不链接 DLL 导入库，不包含生成的 C++ 头，也不查找 Protobuf。rsxreplay 不加载 DLL。
- 验收时分别测试 DLL 干净构建、增量构建和协议变更后重新生成。在未安装 Protobuf 的环境下验证游戏原地构建和 --out 构建，确认离线启动不依赖 DLL。

#### 02C　纯 C ABI

仅导出 `rpcn_proto_get_api`，按 ABI 版本返回包含结构大小和函数指针的接口表。ABI 版本与 RPCN 协议版本 34 分开管理。固定调用约定，字段使用定宽整数和带长度的缓冲区。优先使用调用方缓冲区，DLL 分配的内存由 DLL 释放。禁止 C++ 类型与异常跨越 ABI。异步事务必须明确持有返回数据，不能引用临时消息对象。

#### 02D　加载与回退

仅启用 RPCN 时，从 game.exe 所在目录构造绝对路径，通过 LoadLibraryExW 和 GetProcAddress 加载，校验入口、版本、表大小及必需函数。在线程启动前选定实现，模块保持加载至所有事务结束。迁移期间对尚未接入的模块或加载失败使用现有手写实现，并记录原因。解析失败沿原错误路径返回，不切换实现重发请求。

阶段 07 移除旧实现后，DLL 缺失或不兼容时明确提示联机不可用，保留离线启动。测试覆盖缺失、错误架构、缺少导出、ABI 不匹配和正常加载。

#### 02E　实施与验证记录

[独立构建与协议来源](../rpcn-protobuf/README.md)记录了依赖版本和安装命令。阶段 02 仅在启用 RPCN 时加载 DLL，保留全部现有 C 编解码路径。首个接口用 SignalingAddr 验证生成代码、字节序和调用方缓冲区，暂时只在测试中调用。

- Windows x64、MSVC、CMake 3.29、Ninja、protoc 35.0。使用已下载并校验哈希的源码干净构建，重复构建无工作。更新协议文件时间后重新生成两份文件、编译两个对象并链接 DLL。
- 导入表检查确认 DLL 仅依赖 KERNEL32.dll 和 dbghelp.dll，唯一导出为 rpcn_proto_get_api。game.exe 未链接该 DLL 或 Protobuf。游戏构建入口没有新增 C++ 源文件或工具要求。
- CTest 7 项通过，覆盖正常解码、截断输入、缺少 DLL、x86 DLL、缺失入口、ABI 错误、表过短和缺少必需函数。缺失测试从含有效 DLL 的工作目录启动，确保只从程序所在目录加载。
- Clang 22 编译游戏和探针。验证了原地及独立输出目录的 sync_runtime，使用已有独立生成目录增量构建游戏。未在卸载 protoc 的机器上重新全量生成游戏。NPUB31347 02.11 在无 DLL、无 RPCN 配置的隔离目录启动并正常渲染到第 90 次翻帧后自动退出。
- 6 项异常公告测试通过。本地隔离 RPCN 34 实例分别在有、无 DLL 时通过双客户端登录、重连、搜索、建房、加入与双向通信。没有连接部署服务器。复用阶段 01 的探针构建命令，以下命令仅用于测试脚本，游戏不读取这个环境变量。

~~~powershell
$env:RPCN_TEST_DLL = (Resolve-Path Build/Release/rpcn-protobuf.dll).Path
python tests/test-p2p.py Build/Temp/rpcn34-lab Build/Temp/probe34.exe
Remove-Item Env:RPCN_TEST_DLL
python tests/test-p2p.py Build/Temp/rpcn34-lab Build/Temp/probe34.exe
~~~

### 03　编解码一致性与 ABI 对照测试

- 使用纯 C 测试程序动态加载 DLL，验证接口表、跨线程调用、缓冲区不足、对象释放和重复初始化。用同一份头文件编译 C 与 C++ 测试，核对结构尺寸和字段偏移。
- C 层继续处理 PS3 大端内存、指针修正、回调和现有错误码。C++ 层负责消息构造、解析和字段校验。使用 ByteSizeLong 预检长度，在转换为 int 前检查上限。保留现有请求、回复、通知和数组容量约束。
- 以服务端 prost 生成的固定样本验证新旧实现。比较字段语义、重复项顺序、包装消息的缺失与显式零值，以及最终写入的 PS3 数据。覆盖空数据、内嵌零、未知字段、截断、超长和非法数值。相同语义的序列化字节顺序可以不同。
- 仅在测试中双路解码或离线对比编码结果。一次用户操作只提交一次网络请求，尤其是建房、入房和存档写入。

#### 03A　对照测试结果

在 Windows x64、Clang 22、MSVC、Protobuf Lite 35.0 下完成。使用与服务端 Cargo.lock 相同的 prost / prost-build 0.14.4 从已固定的协议生成 [测试样本](../rpcn-protobuf/tests/fixtures.h)，离线再次生成结果一致。构建命令见 [DLL 测试说明](../rpcn-protobuf/README.md#stage-03-differential-probe)。启用 RPCN_TEST_CLANG 后共 8 项 CTest，全部通过。

| 检查项目 | 实测结果 |
| --- | --- |
| 接口与生命周期 | C 和 C++ 均校验表长 16、地址结构长 6 和字段偏移。8 线程同时首次加载，累计 8,000 次解码。测试 DLL 加载与释放 3 轮。正式 DLL 按进程生命周期保留，接口不返回需要调用方释放的对象。 |
| SignalingAddr | 调用原 read_endpoint 和正式 DLL，对照全部 65,536 个端口值和逆序字段。端口 0、缺失、65536、非法 IPv4、截断均拒绝。正常未知字段不改变结果。net_info 生成的 24 和 28 字节 PS3 结构逐字节相同。 |
| SetUserInfo | 仅在测试 DLL 中解码并重建字段。比较重复 ID 顺序、缺失和显式零、空数据、内嵌零。使用原 attrs 对照大端事件缓冲区和待修正指针表，再用 write_attrs 编码。PS3 数值字段不存储包装消息是否存在，写回时缺失 ID 会变成显式 0。 |
| 容量 | 验证输出长度查询、所有不足容量和精确容量。失败不写入输出。验证 64/65 个属性、1024/1025 字节数据、超过 32768 字节请求及超范围 ID。 |
| 发布验证 | 关闭测试目标后干净构建，只安装正式 DLL 与许可证。隔离 RPCN 34 双客户端通过登录、断线重连、搜索、建房、加入和双向通信。联机仍走现有 C 编解码器，本阶段没有远端实测。 |

#### 03B　差异和后续约束

- Protobuf 的 uint32 读取会把 4294967297 截断成 1。正式 DLL 现在用 CodedInputStream 检查端口原始值，拒绝溢出和超过三字节的非规范端口编码。重复端口包装消息末项为空时，拒绝继承前一项。两种错误均有回归样本。后续迁移其他窄整数时也要检查原始范围。
- DLL 的 SignalingAddr 输入上限为 65536 字节。含超大未知字段的 65537 字节有效样本可被原 read_endpoint 单独接受，DLL 拒绝。阶段 04 接入前应核对命令 27 回复与通知各自的外层容量。解析失败不得回退重发。
- 测试只覆盖上述代表性消息。Matching2 和 TUS 正式迁移时仍需逐消息扩充样本，尤其是跨事务数据所有权、指针修正及错误映射。

### 04　迁移信令地址

替换 [game_p2p.c](../gen/game_p2p.c) 中 read_endpoint 和 signaling_helper 的字段解析。保留命令 27 的原请求格式、长度前缀、IPv4 长度和端口范围检查。保留 SIGN 时间戳确认、同机回环、NAT 穿透和 P2P 数据流。先验证正常、缺失和异常地址，再跑同机双端及远端房主测试。

### 05　迁移 Matching2

- 从 [game_matching.c](../gen/game_matching.c) 的 SearchRoomRequest / SearchRoomResponse 开始，再迁移创建、加入、离开、内外部房间数据、成员属性和通知。按服务端处理函数选择消息类型，区分创建和加入响应。
- 保留 15 字节 RPCN 包头。常见请求由 12 字节 Communication ID、4 字节小端长度及消息组成。服务器列表、世界列表、外部成员列表请求、仅返回状态码的响应和带房间 ID 前缀的通知分别处理。禁止统一套同一种封包。
- 保留 PS3 事件缓冲区、成员缓存、房主标志和回调顺序。88 字节搜索探测和 441 字节入房申请属于游戏自身的 P2P 交互，不进入 Protobuf。
- 验收：合作与团队死斗、公开与密码房、唯一世界 ID 回退、主客双方搜索和加入、成员变化、单人出击开关、开始任务、客机离开、房主解散、断线重连。覆盖重编译版互联和支持协议 34 的 RPCS3 客户端互联。检查双方成员表与服务器一致。

### 06　迁移 TUS 云存档

在 [game_tus.c](../gen/game_tus.c) 中依次替换数据读取、变量读取、数据写入和变量更新。先在隔离实例使用合成存档。GET_DATA 的 read_remaining 可跨多次读取，必须由事务持有解码数据或复制至事务内存，直至完成、取消或 release_reply。保留版本冲突、缺失数据、权限和网络错误的映射。

验收：空槽、分块读写、多个槽、负变量、时间戳和作者条件、写冲突、取消与重连。写入后重新登录，核对字节、元数据和变量值。不得在真实账号上重复写入或使用生产存档做破坏性测试。

### 07　移除旧实现并发布

- 确认所有调用点迁移完成，再移除 [matching_proto.h](../gen/matching_proto.h)、TUS 重复编解码逻辑及构建脚本中的旧引用。检查游戏、测试探针和独立输出目录的所有构建入口。
- 在隔离环境执行双进程测试的无参数模式与 default-mesh 模式、旧样本回放、ASan 生命周期测试及反复建房和离房测试。记录包大小、请求延迟、内存占用和可执行文件大小。
- 使用目标 RPCN 34 服务器做最终登录、联机及只读存档确认。完成验收后配套发布 game.exe 与 rpcn-protobuf.dll，保留原 config.ini 和可回退版本。

## 回退策略

阶段 01 验收通过后保留一份能连接 34 的手写编解码版本，作为后续迁移的回退基线。模块迁移失败时仅回退该模块，避免重新引入 32 的握手限制。若阶段 01 尚未通过，旧客户端只能与已验证的兼容服务器配合使用。回退程序不回滚服务器数据库或玩家存档。
