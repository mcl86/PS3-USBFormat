#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "ui.h"
#include "nav.h"
enum { UP=1, DOWN=2, LEFT=4, RIGHT=8, X=32 };
int main(void)
{
	Ui u = { .count = 2 };
	navigate(&u, DOWN); assert(u.dcur == 1 && u.sel == 0);
	navigate(&u, X); assert(u.sel == 1);
	navigate(&u, RIGHT); navigate(&u, RIGHT); assert(u.right && u.fcur == 1 && u.fs == 0);
	navigate(&u, X); assert(u.fs == 1);
	navigate(&u, DOWN); assert(navigate(&u, X) == NAV_FORMAT);
	navigate(&u, UP); navigate(&u, UP); assert(u.on_lang && u.lcur == 0);
	navigate(&u, RIGHT); assert(u.ru == 0);
	assert(navigate(&u, X) == NAV_LANG && u.ru == 1);
	navigate(&u, DOWN); assert(!u.on_lang && u.right);
	navigate(&u, LEFT); assert(u.right && u.fcur == 0);
	navigate(&u, LEFT); assert(!u.right);
	puts("navigation ok");
	return 0;
}
