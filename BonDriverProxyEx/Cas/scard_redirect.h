// これより後に書かれた SCard* 呼び出しを scard_shim に向ける
#pragma once
#include "scard_shim.h"

#undef SCardListReaders
#undef SCardConnect
#define SCardEstablishContext bdp_SCardEstablishContext
#define SCardReleaseContext bdp_SCardReleaseContext
#define SCardListReaders bdp_SCardListReaders
#define SCardConnect bdp_SCardConnect
#define SCardTransmit bdp_SCardTransmit
// 応答形式の違うカードを調べた後などにカードをリセットすると、
// そのカードを使用中の他のデコーダが失敗するので、常に状態を残して切断する
#define SCardDisconnect(card, disposition) bdp_SCardDisconnect((card), SCARD_LEAVE_CARD)
