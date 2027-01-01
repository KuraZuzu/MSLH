# FLASHへのファイル保存

`mslh::FlashFileStore<Flash>` は、同じ大きさの消去領域2つを交互に使い、
最新の1ファイルを保存する。CSV・TXT・バイナリなど、本文の形式には依存しない。
ファイル名を変えて保存した場合も、同じ保存先の新しい世代として扱う。
フォルダー、名前による検索、複数ファイルの一覧管理は提供しない。

## 使用例

```cpp
#include "flash_file_store.h"

// BoardLogFlash implements the backend contract below.
BoardLogFlash flash;
mslh::FlashFileStore<BoardLogFlash> store(flash);

const bool saved = store.save("status.txt", [](auto& writer) {
    constexpr char text[] = "robot stopped\n";
    return writer.append(text, sizeof(text) - 1);
});

const mslh::FlashFileInfo info = store.latest();
if (info.valid) {
    // info.name, info.size, info.checksum, info.sequence, info.slot
    uint8_t buffer[32];
    const size_t count = info.size < sizeof(buffer) ? info.size : sizeof(buffer);
    store.readPayload(info, 0, buffer, count);
}
```

ファイル名は終端NULを除いて1〜35バイト。空名・長すぎる名前・nullは、
FLASHを消去する前に拒否する。拡張子による本文の変換や検証は行わない。
本文は1バイト以上、最大 `PAYLOAD_CAPACITY` バイト。従来の保存方式と同じく空ファイルは拒否する。
`append(const char*, size_t)` は明示されたサイズを使うため、本文中のNULも保存できる。

Producerは `append()` の結果を確認し、成功時にtrue、失敗時にfalseを返す。
例外を送出せず、保存中に別のFLASH操作を開始しないこと。
4バイトに満たない端数は0xffで埋めるが、本文サイズには含めない。
動的メモリ確保・仮想関数を使わず、本文全体をRAMに複製しない。

## FLASHバックエンド

`Flash` 型は次の定数・メソッドを提供する。

| API | 契約 |
| --- | --- |
| `static constexpr uint32_t SLOT_BYTES` | 各区画の大きさ。68以上、4の倍数 |
| `bool read(uint32_t offset, uint8_t* data, size_t size) const` | 2区画を連結した領域の先頭からの相対オフセットで読み出す |
| `bool beginWrite()` | 書き込みを許可。失敗時はfalseを返し、自身で後始末する |
| `void endWrite()` | 書き込みを禁止。beginWrite成功後は処理結果にかかわらず呼ばれる |
| `bool erase(unsigned slot)` | 区画0または1だけを消去。もう一方を変更しない |
| `bool programWord(uint32_t offset, uint32_t value)` | 4バイト境界の位置へ32 bitを書き込む |

区画は独立して消去可能でなければならない。アドレス・セクター番号・実チップの容量確認・
リンカースクリプトとの整合性はバックエンドで管理する。

STM32F4用の低水準部品 `mslh::Stm32F4Flash` は、read・beginWrite・endWrite・
eraseSector・programWordを提供する。アプリケーション固有のアドレスやリンカーシンボルには依存しない。
read/programWordのチップ容量チェックと、eraseSectorのHAL引数チェックを行うが、
アプリケーション専用領域への制限は行わない。呼び出し側でセクターの割り当てとアクセス範囲を検証する。
マイコン電源2.7〜3.6 Vでのワード書き込みを前提とし、消去時の電圧レンジは呼び出し側が指定する。

FLASH消去・書き込みはCPUを待たせることがある。制御タイマー・モーターを停止してから呼び出し、
ISR内では使わない。複数の保存処理を同時に実行しない。

## 保存形式と失敗時の扱い

各区画は64バイトのヘッダーと本文を持つ。本文を書いて読み戻し検証した後、
ヘッダーと最後の完了マーカーを記録する。最新の有効ファイルがある区画は消去しない。
未完了の保存やチェックサム不一致の区画は無効とし、以前の有効な世代を選ぶ。
初回保存の途中で失敗した場合は、有効ファイルがない状態になる。

旧fast-respectの車輪ログと互換性を保つため、v1形式・`WCV1`識別子・
名前領域・非暗号のFNV-1aチェックサムを維持する。`WCV1`は形式の識別子であり、CSV限定を意味しない。

## 検証

`MSLH_BUILD_TESTS=ON` で `tests/flash_file_store_test.cpp` のstatic_assertを評価する。
再起動、区画交替、各ワードでの保存失敗、破損、容量・名前の境界、TXT・バイナリ、旧形式との互換性を確認する。
`tests/package_consumer` はインストールしたヘッダーと `mslh::mslh` だけで公開APIをコンパイルする。
実機での電源断・消去・書き込みの確認は別途必要。
