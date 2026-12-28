// B25Decoder.cpp を、B1 用カードを使う B1Decoder としてコンパイルする
#include "B1Decoder.h"
extern "C" B_CAS_CARD *create_b1_cas_card(void);
#define B25Decoder B1Decoder
#define create_b_cas_card create_b1_cas_card
#include "../aribb25/B25Decoder.cpp"
