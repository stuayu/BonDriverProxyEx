// 同じ b_cas_card.c を ARIB STD-B1 (スカパー！プレミアムサービス) 用にもう一度コンパイルする
#define _CRT_SECURE_NO_WARNINGS
#include "scard_redirect.h"
#define ENABLE_ARIB_STD_B1
#define create_b_cas_card create_b1_cas_card_base
#define override_card_reader_name_pattern override_b1_card_reader_name_pattern
#include "../aribb25/b_cas_card.c"

static TCHAR b1_reader[1024];

void set_b1_card_reader_name(const wchar_t *name)
{
	_tcsncpy(b1_reader, name, 1023);
}

// 元の init は ini の [CardReader] Name (B-CAS 用) を読むので、B1 用の名前を直接渡す
static int init_b1(void *bcas)
{
	return init_b_cas_card_with_name(bcas, b1_reader);
}

// libaribb1 のビルドでは arib_std_b25.c がカード ID を取得しない。
// ここでは arib_std_b25.c を共用するので、空の ID を返して同じ扱いにする
static int get_id_b1(void *bcas, B_CAS_ID *dst)
{
	(void)bcas;
	dst->data = NULL;
	dst->count = 0;
	return 0;
}

B_CAS_CARD *create_b1_cas_card(void)
{
	B_CAS_CARD *r = create_b1_cas_card_base();
	if (r != NULL)
	{
		r->init = init_b1;
		r->get_id = get_id_b1;
	}
	return r;
}
