# パラメータの定義と検証

mslhには機体固有の定数や調整値を置かない。利用側が必要な機能の設定だけを
定義し、コンストラクタに値として渡す。`parameter.h` と
`mslh::machine_parameter` は削除した。利用側の設定ヘッダーをmslhからincludeする
仕組みや、全機能をまとめたグローバル設定は不要。

`WheelModel` と `WheelControlParams` の全数値、および `MotorParams` の全数値は
必須であり、初期値は `UNSET_PARAMETER`（NaN）。ゼロが有効な項目も省略せず、
明示的にゼロを代入する。`valid()` は設定漏れ・非有限値・範囲をまとめて検証する。
NaN/Inf検査を無効にする `-ffast-math` / `-ffinite-math-only` は使用できない。

利用側では `constexpr` 設定関数と `static_assert(params.valid(), "...")` を組み合わせる。
C++17では、関数内で構造体の各フィールドに代入する形で記述できる。
`MotorParams` のsetterも `constexpr` なので、次の検証が可能。

```cpp
constexpr auto motor = mslh::MotorParams{}
    .setResistance(1.0f)  // [ohm] 使用例
    .setKt(0.002f)       // [Nm/A]
    .setKe(0.0f);        // [V/(rad/s)] 明示したゼロは有効
static_assert(motor.valid(), "Missing or invalid motor model parameter");
```

`.setKe()` を省略すると上の `static_assert` が失敗する。
`validate()` は `ConfigurationStatus` を返し、`error` で `MissingParameter` と
`InvalidParameter` を、`parameter` で最初の不正項目名を取得できる。
`ok()` が成功を表す。NaNは明示的に渡しても未設定として扱う。

`WheelController::configurationStatus()` は、モデル・ゲイン・制限値に加えて、
周期、エンコーダの分解能、モータに渡したモデル、電池の換算設定も検証する。
コンストラクタはハードウェアへアクセスしない。
`init()` / `start()` は `[[nodiscard]] ConfigurationStatus` を返し、設定が不正なら
ADC・エンコーダ・PWMの開始前に失敗する。戻り値を無視しても、設定不正の車輪は
制御ISRや方向確認APIから出力できない。検証は `NDEBUG` に依存しない。

```cpp
const auto status = wheel.start();  // MX_*_Init() の後
if (!status.ok()) {
    // 必要ならstatus.parameterとstatus.errorをUART等へ出力する。
    Error_Handler();               // 停止方針は利用側で決める。
}
```

左右輪を一緒に起動する場合は、両方の `configurationStatus()` を先に確認する。
設定はインスタンスごとに保持するので、異なる機体・左右輪の設定を同時に使用できる。

PWM操作だけなら `Motor(timer, channel, port, pin, direction)` を使う。
この場合は電気モデルが不要で、ダミーの `MotorParams` を用意する必要はない。
従来の `Motor(..., MotorParams)` も利用できるが、全項目の設定が必須。
不正なモデルでは `start()` が失敗し、`update()` はdutyをゼロにする。
モデルなしのMotorのモデル取得APIは未設定値を返すため、FF等には利用しない。

`Battery(stream, adc_ratio, adc_reference_volts)` は分圧比とADC基準電圧を
利用側に要求する。ADCは12bitを前提とする。`init()` は換算設定が不正なら開始せず、
`readVoltage()` はゼロを返す。以前の2引数の生成箇所には基準電圧を追加すること。

外部ファイルや通信から設定する場合も、利用側で同じ設定型に変換して検証する。
mslhにYAMLローダや機体別の既定値を追加する必要はない。

## テスト

`MSLH_BUILD_TESTS=ON` は全必須項目の設定漏れ・明示的なゼロ・範囲外入力の
`static_assert` と、HALを置き換えた起動テストのコンパイルを行う。
起動テストを実行する場合は、ネイティブC++コンパイラで独立に構成する。
テストは `assert()` に依存せず、Releaseでも検査を実行する。

```sh
cmake -S tests/configuration -B build/configuration-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build/configuration-tests
ctest --test-dir build/configuration-tests --output-on-failure
```
