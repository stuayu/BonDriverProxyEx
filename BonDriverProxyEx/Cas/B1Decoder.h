// B25Decoder クラスをもう一組、B1Decoder という名前で宣言する
#pragma once
#include "../aribb25/B25Decoder.h"
#undef __B25DECODER_H__
#define B25Decoder B1Decoder
#include "../aribb25/B25Decoder.h"
#undef B25Decoder
