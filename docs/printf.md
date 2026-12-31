# UART への printf 出力

CubeMX が生成する `syscalls.c` をそのまま使用し、`main.c` に
`__io_putchar()` を追加せずに標準の `printf()` を使えます。
移行前に手書きした `__io_putchar()` がある場合は、移行時に一度だけ削除してください。

## CubeMX でコードを再生成する場合

通常の MCU / カスタム基板向け UART 初期化コード生成では、`main.c` に
`__io_putchar()` の本体は自動生成されません。生成される `syscalls.c` には
次の宣言と、その関数を呼び出す `_write()` があります。

```c
extern int __io_putchar(int ch) __attribute__((weak));
```

これは外部関数の宣言であり、送信処理の定義ではありません。
削除せずにそのまま残してください。`mslh::printf` が定義を提供します。
Picolibc 構成の `starm_putc()` も同じ外部関数を呼び出します。

このプロジェクトの `.ioc` は CubeMX 6.17.0、`board=custom`、
`ProjectManager.KeepUserCode=true` です。インストール済み CubeMX の
`db/templates/tpl_main_c.ftl` と、実行ファイル内の `templates/syscalls.c` を確認し、
前者にはこの関数の定義がなく、後者には上記の宣言と呼び出しがあることを確認しました。
この通常構成では、再生成のたびに `main.c` から関数を削除する作業は不要です。
`Keep User Code` は手書きコードを保持する設定であり、削除済みの関数を復元する機能ではありません。

### BSP の COM ログ機能を使う場合の例外

NUCLEO / Discovery などのボード向け BSP では、COM ログ機能を有効にすると
BSP 側が `__io_putchar()` を定義するものがあります。例えば ST の BSP 開発ガイド
[UM2298 §5.2.11](https://www.st.com/resource/en/user_manual/um2298-stm32cube-bsp-drivers-development-guidelines-stmicroelectronics.pdf)
には、`USE_COM_LOG > 0` のときにこの関数を定義する例があります。
通常の UART 初期化と、BSP による printf の出力先設定は別の機能です。

`mslh::printf` を使う場合は、CubeMX / BSP の設定で COM ログの出力先設定を無効にし、
出力関数の定義を mslh に一本化してください。ボードによっては Virtual Com Port の
`Generate demonstration code` 設定も確認してください。
BSP 側の printf を使う場合は、`mslh::mslh` のみをリンクし、
浮動小数点出力のリンク設定はプロジェクト側で行ってください。
生成された BSP の関数を再生成のたびに手動削除する運用は不要です。

参考: ST の[UART printf の設定例](https://community.st.com/stm32-mcus-60/how-to-implement-the-usb-host-in-stm32-using-the-azure-usbx-package-124201)では、
コード生成後にユーザーが `__io_putchar()` を追加しています。

## CMake

実行ファイルのターゲット作成後に追加します。
`mslh::printf` は `mslh::mslh` もリンクします。

```cmake
add_subdirectory(Core/Src/mslh)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE mslh::printf)
```

CubeMX の生成コードがキーワードなしの `target_link_libraries()` を使う場合は、
同じターゲットに対する上記の呼び出しでも `PRIVATE` を省略してください。
`find_package(mslh CONFIG REQUIRED)` で読み込んだ場合も `mslh::printf` を使用できます。

## 使用例

CubeMX で USART2 を有効にし、生成された `MX_USART2_UART_Init()` の呼び出し後に
実行してください。通信速度・ピンなどは CubeMX 側で設定します。

```cpp
#include "mslh.h"  // printf だけなら <cstdio> でも可

void print_sensor(float value)
{
    printf("sensor = %.3f\r\n", value);
}
```

C のファイルでは `<stdio.h>` を include してください。
UART 初期化前やグローバル変数のコンストラクターからは出力しないでください。

## 送信先・タイムアウトの変更

既定値は `huart2`、1 文字の送信タイムアウトは 100 ms です。
例えば USART1 を使う場合は、CubeMX で USART1 を有効にして初期化したうえで
アプリケーションのターゲットに指定します。

```cmake
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    MSLH_PRINTF_UART_HANDLE=huart1
    MSLH_PRINTF_UART_TIMEOUT_MS=50
)
```

`usart.h` の生成有無に依存せず、指定した UART ハンドルのグローバル変数を参照します。
送信処理は 1 文字ずつのブロッキング方式です。同じ UART を割り込みや複数タスクから
同時に使う場合の排他制御はアプリケーション側で行ってください。
改行の自動変換は行わないため、端末に合わせて `\r\n` を指定します。

## 浮動小数点の出力

GNU Arm / newlib-nano では、`mslh::printf` が `_printf_float` をリンクするため、
`%f`・`%e`・`%g` が使えます。`float` の引数は C/C++ の規則で `double` に変換されます。
この設定は FPU の有効化とは別で、コードサイズが増加します。
`scanf()` の浮動小数点入力はこの設定の対象外です。

容量を優先して無効にする場合は、`add_subdirectory()` より前に設定します。

```cmake
set(MSLH_PRINTF_FLOAT OFF CACHE BOOL "Enable float printf")
```

Clang では `_printf_float` を自動追加しません。使用する C ライブラリ側で
浮動小数点の書式出力を有効にしてください。
CubeMX の Picolibc 用 `starm_putc()` からも同じ UART 出力関数を利用できますが、
この構成での浮動小数点出力は実機未検証です。

UART 出力が不要なプロジェクトは `mslh::mslh` のみをリンクすれば、
この出力処理と浮動小数点 printf のリンク設定は追加されません。
