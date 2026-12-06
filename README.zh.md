![Static Badge](https://img.shields.io/badge/Godot-4.x-blue?logo=godotengine&labelColor=white)
![Static Badge](https://img.shields.io/badge/Epic_Online_Services-1.17.0-8A2BE2?logo=epic-games&labelColor=303030)

# GD-EOS

[Click here to refer English Readme](README.md).

![image](demo/addons/gd-eos/doc/logo.png)

适用于Godot的**Epic Online Services**。可作为**C++ SDK**或者编译后作为**GDScript SDK**。

## 特性

1. Godot风格的面向对象,所有的接口均尽可能的类型化。
2. 几乎所有的接口都是从 EOS 的 C SDK 生成，你可以直接查看 Epic Online Services 的文档。
3. 用于Godot多人网络的`EOSMultiplayerPeer`。
4. 支持 Windows, Linux, macOS, Android, iOS。

## 赞助

这个项目花费了我大量时间和经历，如果该项目对你有用的话，请考虑为我[充电](https://afdian.com/a/Daylily-Zeleen)。

## 测试过的 EOS SDK 版本

- EOS-SDK-60063259-v1.20.0.3
- EOS-SDK-36651368-v1.19.0.7
- EOS-SDK-36651368-v1.16.4
- EOS-SDK-Android-32303053-v1.16.3
- EOS-SDK-32303053-v1.16.3

> 过时的
>
> - EOS-SDK-32273396-v1.16.2
> - EOS-SDK-27379709-v1.16.1
> - EOS-SDK-Android-27379709-v1.16.1

## 如何开始

**视频教程: <https://www.bilibili.com/video/BV1Dz421k7P6/>** (仓库拉取，EOS SDK 获取，编译，示例项目的运行)

1. 获取`GD-EOS`插件:
   - 在Release页面下载预编译的插件。
   - 克隆该仓库自行编译。
2. 像通常的Godot插件一样安装即可。
3. 对EOS进行正确的初始化，只有正确的初始化之后EOS的所有单例才可正常使用，以下是简单的示例脚本：

   ```GDScript
    extends Node

    # EOS参数，从你的Epic开发者门户中获取
    # 用于发布时最好不要明文存储
    @export var product_name: String = ""
    @export var product_version: String = ""
    @export var product_id: String = ""
    @export var sandbox_id: String = ""
    @export var deployment_id: String = ""
    @export var client_id: String = ""
    @export var client_secret: String = ""
    @export var encryption_key: String = ""

    func _ready() -> void:
        # 初始化 EOS
        var init_options := EOSInitializeOptions.new()
        init_options.product_name = product_name
        init_options.product_version = product_version
        var result_code: EOS.Result = EOS.initialize(init_options)
        if result_code != EOS.Success:
            printerr("初始化 EOS 失败: ", EOS.result_to_string(result_code))
            return

        # 设置日志回调
        EOS.set_logging_callback(_eos_log_callback)
        EOS.set_log_level(EOS.LC_ALL_CATEGORIES, EOS.LOG_Info)

        # 创建 platform
        var create_options := EOSPlatform_Options.new()
        create_options.product_id = product_id
        create_options.sandbox_id = sandbox_id
        create_options.deployment_id = deployment_id
        create_options.client_credentials = EOSPlatform_ClientCredentials.new()
        create_options.client_credentials.client_id = client_id
        create_options.client_credentials.client_secret = client_secret
        create_options.encryption_key = encryption_key
        create_options.flags = EOSPlatform.PF_WINDOWS_ENABLE_OVERLAY_OPENGL
        EOSPlatform.platform_create(create_options)


    # 日志回调
    static func _eos_log_callback(category: String, message: String, level: EOS.LogLevel) -> void:
        var msg: String = "[%s]: %s" % [category, message]
        if level >= EOS.LOG_Info:
            print(msg)
        elif level >= EOS.LOG_Warning:
            print_rich("[color=yellow]%s[/color]" % msg)
        elif level >= EOS.LOG_Error:
            print_rich("[color=orange]%s[/color]" % msg)
        else:
            printerr(msg)
   ```

4. 随后即可正常使用EOS的功能，具体使用请参考[Epic在线服务的文档](https://dev.epicgames.com/docs/zh-Hans)。

## 如何运行`demo`项目

**视频教程: <https://www.bilibili.com/video/BV1Dz421k7P6/>** (仓库拉取，EOS SDK 获取，编译，示例项目的运行)

1. 你需要在 Epic 开发者门户对你的产品开启必要的客户端策略特性，为方便起见，你可以开启所有的特性，或者使用预设 Peer2Peer 策略。
2. 在main场景的根节点中为你的产品设置相应的参数。
3. 准备两个 Epic 账号；或者使用一个 Epic 账号并同时使用下述的两种登陆方式。
4. 运行项目，启动两个实例，进行登陆。
   1. External Credential Type 使用 EPIC:
        1. Login Credential Type 使用 AccountPortal 方式进行登陆:
            - 要登陆的epic账号需要添加到你的开发者门户的组织里并赋予了一个合适的角色。
            - EPIC账号服务开启的许可需要有"Basic Profile", "Online Presence", "Friend", **注意"Country"必须保持禁用**。
            不需要填写 Id 与 Token，直接登陆将跳转网页端请求登陆。
        2. Login Credential Type 使用 Developer 进行登陆，你需要使用 EOS SDK 的 Tools 文件夹中的 DevAuthTool 登陆你的账号并添加Token。
        - Id 为 DevAuthTool 启动时绑定的本地址与端口，如 `localhost:8081`
        - Token 为你为你的账号设置的 Token。
   2. External Credential Type 使用 DEVICESSID_ACCESS_TOKEN:
        将创建基于设备的Token并登陆。
5. 其中一个实例使用 Create 按钮创建大厅，另一个实例使用 Refresh 按钮刷新大厅列表，并使用 Join 按钮加入大厅。
6. 此时两个实例已经可以正常联机。

## 如何编译

**视频教程: <https://www.bilibili.com/video/BV1Dz421k7P6/>** (仓库拉取，EOS SDK 获取，编译，示例项目的运行)

1. 将该仓库克隆到本地（包含 thirdparty/godot-cpp 等子模块）。
2. 从Epic开发者门户下载EOS的C SDK，并将其置于目录"thirdparty/eos-sdk"下（因为我没有重新分发的权利）.
3. [配置你的开发环境](https://docs.godotengine.org/en/latest/contributing/development/compiling/index.html#building-for-target-platforms). 换句话说，你需要`python3.9(或以上)`, `scons`, 以及一个合适的c++编译器。如果你需要为Android编译，你还需要NDK。
4. 在命令中导航到该项目根目录下，并运行下方命令:
    - For debug build:

        ``` shell
            scons platform=windows target=template_debug debug_symbols=yes
        ```

    - For release build:

        ``` shell
            scons platform=windows target=template_release
        ```

    - 可选：生成类型化回调重载，使方法可直接接收 lambda 或函数指针：

        ``` shell
            scons platform=windows target=template_release generate_typed_callable_bindings=yes
        ```

        该选项**默认关闭**。开启后，接收 `Callable` 的方法同时接受可调用对象：

        ``` cpp
        auth->login(credentials, scope_flags, login_flags, [](const auto &info) { /* ... */ });
        ```

        这类重载不会发射信号，且其方法体会内联进生成的头文件。

    关于更多编译命令的细节，请参考 godot-cpp 的编译系统。
    **如果你使用了其他将改变库名编译选项，注意修改"demo/addons/gd-eos/gdeos.gdextension"中相应的库名。**
5. 在编译完成后，你将在 "demo/addons/gd-eos/"获得该插件。

更进一步地，如果使用 godot-cpp 4.3(或以上) 进行编译并且使用 Godot 4.3(或以上) 的编辑器，你还可以生成该插件的编辑器文档进行编译：
6. 运行以下命令生成/更新该插件的文档:

``` shell
    Godot_v4.3-stable_win64.exe --path demo --doctool .. --gdextension-docs
```

你需要将“Godot_v4.3-stable_win64.exe”替换为你的Godot编辑器的可执行文件路径。

1. 像**第4步**中一样再次编译该插件。
2. 现在，你将可以像普通的 Godot 类一样在编辑器中的帮助文档中查看该插件相关类的具体描述。

**注意**: 生成的文档描述是程序化地从原始的 EOS-SDK 中提取并进行修改该的，因此**可能存在一些错误或不准确的地方，仅供参考**。

## **关于 AOOLU( Assume Only One Local User) 版本**

由于 EOS-SDK 本身是允许同时登录多用户的，你可以随处见到需要传入 `local_user_id` 的 API，以确定是哪个本地用户调用接口。但我们的游戏中一般只会使用一个本地用户，为了减少这一麻烦，该插件可以在编译时加入`assume_only_one_local_user=yes`标志来编译 AOOLU( Assume Only One Local User) 版本。

该版本在除了 `EOSAuth` 与 `EOSConnect` 接口外，绝大部分接口的API均会隐藏 `local_user_id` 参数，并在需要时从内部填充该参数(`EOSAuth` 与 `EOSConnect` 接口的使用与非 AOOLU 版本相同，因为你可能需要管理不同账号之间的连接)。

为了能够正常使用，你需要先使用 `EOSConnect.login()` 进行登录以在内部设置一个 `EOSProductUserId` 的本地用户ID，使用 `EOSAuth.login()` 进行登录以在内部设置一个 `EOSEpicAccountId` 的本地用户ID(多次登录不同账号时本地用户ID将被设置为最后一次登录的账号)，否则在调用其他接口的API时会返回 `EOS.Result.InvalidParameters` 并抛出相应的错误消息进行提示。

顺便一提，你可以使用 `EOSProductUserId.get_local()` 与 `EOSEpicAccountId.get_local()` 获取当前对应的本地用户ID，**但是千万不要手动释放这两个接口的返回值！！**

## **已知注意事项**

1. 如果你要使用覆层(仅Windows可用)，要注意渲染器的设置。
2. 关于安卓导出，如果你使用预编译的二进制库，你需要在开发者门户上下载`EOS-SDK-Android-32303053-v1.16.3`(注意版本号)，以获取其中的aar包(再次说明，我没有二次分发的权利)。
3. `XxxAttributeData` 的 `Key` 字段传输到远端时会被转为大写，因此你不应该使用小写字符作为键。
4. 不建议使用1.16.1及以下的SDK（1.16.2修复了大量的bug）。
5. 只有第一个使用`EOSConnect` 接口登录的用户能够正常使用 `EOSMultiplayerPeer` 与 `EOSMultiplayerMediator`（EOS SDK 允许同时登录多个账户，你可以随处见到需要传入 `local_user_id` 的 API，用以确定是哪个用户调用接口）。
6. `EOS_AntiCheatCommon_ClientHandle` 一律按普通整数处理。唯一需要注意的是 `EOSAntiCheatCommon_LogEventParamPair.ParamValue`：它的联合体既有 `ClientHandle` 成员、又有普通整数成员，单凭一个整数无法判断你想表达哪一种。因此该结构体额外提供 `int_at_client_handle` 属性：给 `param_value` 赋值时，若该值是客户端句柄就把 `int_at_client_handle` 置为 `true`，若是普通整数则保持 `false`。读回时该属性同样告诉你当前生效的是哪一种含义。
7. **当 EOS 接口返回 `EOS_EResult`、且只有一个对象型的传出参数时，本插件直接返回该对象，而不是返回结果码。** 失败时该对象为 `null`，务必判空：

    ```gdscript
    var details := EOSLobby.copy_lobby_details(lobby_id, user_id)
    if not is_instance_valid(details):
        printerr("Failed: ", EOS.result_to_string(EOS.get_last_result_code()))
        return
    ```

    调用失败时可通过 `EOS.get_last_result_code()` 获取最后一次失败调用的错误码。注意：对象非空只代表这次调用拿到了返回值，其余语义上的失败仍需以结果码为准。

8. `EOSEpicAccountId`、`EOSProductUserId`、`EOSContinuanceToken` 覆写了 `_to_string()`，因此 `to_string()` 返回 EOS SDK 中的 ID 字符串，而不是 `<ClassName#instance_id>`。返回空字符串表示句柄为 `nullptr` 或 SDK 转换失败（可查 `EOS.get_last_result_code()`）。`is_valid()` 不能替代这个判断：EOS 认为任何非空句柄都有效。

## 安卓导出

### 自动配置（GD-EOS 导出插件）

如果你使用预编译插件（或自行编译），GD-EOS 内置了一个 `EditorExportPlugin`（`EOSAndroidExportPlugin`）来自动完成下述的安卓导出步骤。这是默认且推荐的安卓导出方式。你只需要：

1. 通过以下**任意一种**方式提供你的 EOS ClientId（按此顺序查找）：
   - **方式 A — `res://.env` 文件（推荐本地开发）：** 在编辑器中打开 `项目` 菜单 → `GD-EOS: generate "res://.env"`，这会在工程根目录创建 `res://.env` 文件。请至少填写 `CLIENT_ID` 为你的 Epic 产品 ClientId。（**除非是私有仓库，否则请把 `.env` 添加到 `.gitignore` 中进行忽略，防止泄漏你的凭据**。）
   - **方式 B — 系统环境变量（推荐 CI/CD）：** 在系统环境变量中设置 `EOS_CLIENT_ID`（或 `CLIENT_ID`）。仅当 `res://.env` 未提供 `CLIENT_ID` 时才会使用它。
2. 照常安装安卓构建模板（`项目` → `安装安卓构建模板`）。
3. 正常导出安卓即可。插件会在导出过程中自动：
   - 注入 EOS 的 `aar` 依赖（`eossdk-StaticSTDC-release.aar`，已随插件打包在 `addons/gd-eos/bin/android/` 中）作为 `implementation files(...)` 依赖，你无需自己拷贝 aar。
   - 添加所需的 Gradle 依赖（`androidx.appcompat`、`androidx.constraintlayout`、`androidx.security:security-crypto`、`androidx.browser:browser`，以及用于 Java 8 desugaring 的 `androidx.webkit:webkit`）。
   - 将 `eos_login_protocol_scheme` 字符串资源（`eos.<你的client-id小写>`）注入到 `res://android/build/res/values/strings.xml`，EOS Android SDK 的登录回调需要它。

如果 `res://.env` 和系统环境变量都没有提供 ClientId，导出时会打印错误提醒你设置；除此之外构建仍会进行，但登录可能失败。

### 手动配置（仅供参考）

以下手动步骤仅作为参考保留，或用于不使用 GD-EOS 导出插件的情况。如果你使用插件（默认行为），则无需遵循这些步骤。

**视频教程：<https://www.bilibili.com/video/BV19M4m1D7dH/>** （安卓导出）

1. 从[Epic开发者门户](https://dev.epicgames.com/portal)下载 EOS Android SDK 1.16.3（或1.16.2，但是建议不使用低版本），解压并将其中的`SDK`文件夹置于`thirdparty/eos-sdk`目录下，并进行安卓编译：

   ```shell
   scons platform=android target=tempalte_debug ANDROID_HOME="path/to/your/android/sdk"
   scons platform=android target=tempalte_release ANDROID_HOME="path/to/your/android/sdk"
   ```

    并将编译好的插件拷贝到你的工程中。
2. 根据[Gradle builds for Andriod](https://docs.godotengine.org/en/stable/tutorials/export/android_gradle_build.html)，在`res://android/build`生成你的安卓项目。
3. 遵循[Epic在线服务的文档](https://dev.epicgames.com/docs/epic-online-services/platforms/android#4-add-the-eos-sdk-to-your-android-studio-project)配置你的安卓工程。
   1. 将 EOS Android SDK 中的 `SDK/Bin/Android/static-stdc++/aar/eossdk-StaticSTDC-release.aar` 以 `implementation` 形式作为依赖添加到你的项目中。
   2. 将 EOS Android SDK 需要的其他依赖添加到 `build.gradle` 中.
    最终你的`build.gradle`文件`dependencies`小节将像这样:

        ```gradle
        dependencies {
            // Other dependencies...

            // EOS dependencies...
            implementation files('path\\to\\static-stdc++\\aar\\eossdk-StaticSTDC-release.aar')
            implementation 'androidx.appcompat:appcompat:1.5.1'
            implementation 'androidx.constraintlayout:constraintlayout:2.1.4'
            implementation 'androidx.security:security-crypto:1.0.0'
            implementation 'androidx.browser:browser:1.4.0'
        }
        ```

   3. 将你的应用在Epic开发者门户上的 ClientId 添加到配置中:
       1. 遵循Epic的文档添加到`string.xml`中。
       2. **或者**添加到`build.gradle`的`android`中的`defaultConfig`小节：

            ```gradle
            android {
                ... other code

                defaultConfig {
                    ... other code
                
                    // This is needed by EOS Android SDK
                    String ClientId = "PUT YOUR EOS CLIENT ID HERE"
                    resValue("string", "eos_login_protocol_scheme", "eos." + ClientId.toLowerCase())
                }
            }
            ```

   4. 根据 EOS Android SDK 的要求，在 `config.gradle` 中将 `minSdk` 改为`23`或以上。
   5. 修改`src/com/godot/game/GodotApp.java`:
      1. 加载`EOSSDK`库。
      2. 使用初始化`EOSSDK`。
        最终该文件将如下所示：

        ```java
        package com.godot.game;

        import com.epicgames.mobile.eossdk.EOSSDK;     // added
        import org.godotengine.godot.GodotActivity;

        import android.os.Bundle;

        public class GodotApp extends GodotActivity {
            static {                                   // added
                System.loadLibrary("EOSSDK");          // added
            }                                          // added
        
            @Override
            public void onCreate(Bundle savedInstanceState) {
                EOSSDK.init(getActivity());             // added

                setTheme(R.style.GodotAppMainTheme);
                super.onCreate(savedInstanceState);
                }
            }
        ```

4. 在你的Godot工程中添加Android导出预设，确保在`Gradle构建`中开启`Use Gradle Build`，并将`最小SDK`同步为你在`config.gradle`中设置的`minSdk`。在`权限`中开启必要的权限:
`ACESSS_NETWORK_STATE`, `ACCESS_WIFI_STATE` 以及 `INTERNET`，并填写其他必要信息。
5. 现在，你应该能够正常进行安卓导出。

## **注意**

该仓库仍未稳定，接口命名可能在后续版本中发生改变。

## 其他

1. 感谢Delano Lourenco。目前的Godot多人网络机制是基于该仓库[epic-online-servies-godot](https://github.com/3ddelano/epic-online-services-godot)实现。
2. 欢迎提交任何bug修复或功能优化的pr。
