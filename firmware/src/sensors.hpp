#pragma once
#include <cstdint>
#include <readings.hpp>

namespace sensors {
void run(void *);
readings::Sample latest();

// SGP30 ベースラインの受け渡し。I2C は sensors タスクだけが触るため、
// ネットワーク側（upload タスク）とは要求と結果の郵便箱でやり取りする。
// 復元: サーバーから取得した値を requestBaselineRestore で渡すと、
// sensors 側が SGP30 の初期化後に適用し、バス復帰で失われた場合も
// 保持値から再適用する。適用結果は baselineRestoreState で返す
// （0=要求なし、1=適用待ち、2=適用済み、3=失敗）。
void requestBaselineRestore(uint16_t eco2Code, uint16_t tvocCode);
int baselineRestoreState();
// 現在値の読み取り: requestBaselineRead で要求し、完了したら
// takeBaselineRead が1回だけ結果を返す（1=成功、-1=失敗、0=未完了）。
void requestBaselineRead();
int takeBaselineRead(uint16_t &eco2Code, uint16_t &tvocCode);
}
