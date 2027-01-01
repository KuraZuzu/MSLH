# 単輪の速度制御

`mslh::WheelController` は、1つの車輪の指令速度生成、エンコーダー速度計測、
速度・加速度フィードフォワード（FF）、速度PI、アンチワインドアップ、PWM出力を担当する。
計算本体はハードウェアに依存しない `mslh::WheelVelocityControl` に分離しているが、
両方ともmslhの公開APIであり、アプリケーションのヘッダーや定数には依存しない。

アプリケーションは機体パラメーターとゲインを与え、走行区間の選択や左右輪の指令を管理する。
周期タイマーへの登録もアプリケーション側の責務。mslhはTIM7や1 msなどに固定しない。

## 使用方法

`Motor`、`Encoder`、`Battery` と、SI単位の `WheelControlParams` を渡す。
コンストラクタはハードウェアのレジスターを操作しない。
`MX_*_Init()` 後に車輪を開始し、その後に周期コールバックを有効にする。

```cpp
#include "mslh.h"

mslh::WheelControlParams params;
params.model = {
    0.065825f,       // 車輪が負担する質量 [kg]（例: 131.65 gの機体の半分）
    0.01225f,       // 車輪半径 [m]
    42.0f / 13.0f, // モーター回転数 / 車輪回転数
    1.07f,          // モーター抵抗 [ohm]
    0.00198f,       // Kt [Nm/A]
    0.0019767044f   // Ke [V/(rad/s)]
};
params.kp_volts_per_mps = 1.0f;
params.ki_volts_per_m = 4.0f;

// motor, encoder, battery, htim7は利用側が初期化したデバイス。
mslh::WheelController wheel(motor, encoder, battery, params, 0.001f);
wheel.start();
wheel.setVelocity(500.0f, 500.0f);  // 加速度 [mm/s^2]、最終速度 [mm/s]

mslh::PeriodicTimer timer(htim7);
if (timer.start<mslh::WheelController, &mslh::WheelController::controlWheelISR>(wheel) != HAL_OK) {
    wheel.stop();
    Error_Handler();
}

// ... メイン処理。指令更新時はwheel.setVelocity()を呼ぶ。
// 終了時はタイマーを止めてからデバイスを停止する。
timer.stop();
wheel.stop();
```

この数値は使用例であり、機体で調整済みの値ではない。
`controlWheelISR()` はコンストラクタに渡した周期で毎回呼び出す。
呼び出し側が毎周期の指令速度を積分したり、FFやPIを重ねて計算する必要はない。
従来の `WheelParams` の単位が曖昧なビルダーと、速度を毎回渡す
`controlWheelISR(velocity)` からは、このAPIへ移行する。

## 制御式と単位

公開指令はmm/s²・mm/s、`getVelocity()` もmm/s。
`WheelControlParams` と `WheelControlSample` はkg・m・s・V・AのSI単位。
`addCorrectionVelocity()` は外部の速度補正 [mm/s] を次回の更新に加える。
補正を含めた目標も、mslh内の同じ速度・加速度制限を通る。

```text
I_ff = m_wheel * a_ref * r / G / Kt
V_ff = velocity_ff_gain * Ke * G * v_ref / r
     + acceleration_ff_gain * R * I_ff
error = v_ref - filtered_velocity
V_PI = Kp * error + integral_voltage
V_output = clip(V_ff + V_PI, -battery_voltage * max_duty, battery_voltage * max_duty)
```

指令速度は前周期の**指令速度**から生成し、実測速度の行き過ぎで軌道を切り替えない。
加速度FFは、その周期の指令速度の増分を周期で割った値を使う。
速度・加速度FFとPIには同じ周期の参照値を渡す。

積分は `Ki * error * dt`。積分電圧上限を設け、FF＋P＋候補Iの合計が飽和を
悪化させる方向の積分更新を止める。飽和から戻す更新は許可する。
電池電圧の変化も毎周期反映する。電流は推定値で、電流の閉ループ制御ではない。

`parameter.h` の秤の値 `WEIGHT` [g] は `MASS = WEIGHT * 0.001` [kg] と換算する。
車輪制御クラス自体はこの機体定数を参照せず、呼び出し側からモデルを受け取る。
旧グローバルのPIゲインや `FEED_FORWARD_FLAG` も使わず、インスタンスの設定を使う。

## 停止・計測

- `setVelocity(500, 0)` は加速度制限を守る減速停止。速度PIは維持する。
- `setVelocity(0, 0)` は指令・積分をクリアしてPWM0。後続の外部速度補正は受け付ける。
- `stop()` はPWM・エンコーダーを停止し、以後の `controlWheelISR()` は出力しない。
- 不正なモデル、周期、非有限の速度・電池電圧などに対して出力を0にする。
- `getControlSample()` で指令速度・加速度、実測・フィルター速度、FF・P・I、
  飽和前後の電圧、duty、飽和・積分抑制状態を取得できる。UART出力は利用側で行う。

ライブラリが担うのは、設定条件の下で単輪を追従制御する処理である。
電圧・トルクの限界、摩擦、負荷、スリップがあるため、任意の加速度・速度への
物理的追従を無条件に保証するものではない。負担質量の割り当てや旋回時の
慣性モデル、パラメーター同定と実機での追従性評価は利用側で行う。

## ライブラリ単体での検証

`-DMSLH_BUILD_TESTS=ON` で `tests/wheel_velocity_control_test.cpp` をコンパイルし、
`static_assert` によって単位・軌道・PI・飽和回復・モデル誤差を含む数値応答を検証する。
このテストはアプリケーションの定数・ヘッダーを使わない。

新しい公開ヘッダーも通常のCMakeインストール対象である。
`tests/package_consumer` は、インストールしたmslhの `find_package(mslh CONFIG REQUIRED)`
と公開ヘッダーだけで単輪APIを使えることをコンパイル確認するプロジェクト。
最終的なファームウェアのリンクでは、利用する基板のHAL実装が必要。
