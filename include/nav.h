/* The D-pad only moves the cursor; Cross applies what the cursor is on. */
enum { NAV_NONE, NAV_LANG, NAV_FORMAT };

static int navigate(Ui *p, unsigned down)
{
	int up = down & 1, dn = down & 2, left = down & 4, right = down & 8, x = down & 32, back = down & 256;

	if (p->on_lang) {
		if (left) p->lcur = 0;
		if (right) p->lcur = 1;
		if (dn || back) p->on_lang = 0;
		else if (x && p->lcur != p->ru) {
			p->ru = p->lcur;
			return NAV_LANG;
		}
		return NAV_NONE;
	}
	if (up && (p->right ? p->rrow == 0 : p->dcur == 0)) {
		p->on_lang = 1;
		p->lcur = p->ru;
		return NAV_NONE;
	}
	if (!p->right) {
		if (up) p->dcur--;
		if (dn && p->dcur + 1 < p->count) p->dcur++;
		if (x && p->count) p->sel = p->dcur;
		if (right) { p->right = 1; p->rrow = 0; p->fcur = p->fs; }
		return NAV_NONE;
	}
	if (up) { p->rrow = 0; p->fcur = p->fs; }
	if (dn) p->rrow = 1;
	if (back || (left && (p->rrow == 1 || p->fcur == 0))) {
		p->right = 0;
		return NAV_NONE;
	}
	if (p->rrow == 0) {
		if (left) p->fcur--;
		if (right && p->fcur < 2) p->fcur++;
		if (x) p->fs = p->fcur;
	} else if (x && p->count)
		return NAV_FORMAT;
	return NAV_NONE;
}
