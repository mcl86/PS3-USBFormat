/* Screen layout. No PS3 calls, so it can be rendered on a PC too. */
#include "gfx.h"
#include "info.h"

typedef struct {
	int count, sel, fs, confirm, yes, progress;
	int right, dcur, rrow, fcur, lcur;	/* cursor: column, drive, right row, file system, language */
	struct { uint32_t sectors; int port; int no_access; FsInfo fsi; } d[8];
	int ru, on_lang;	/* language, and cursor on the language switch */
	char msg[240];
	unsigned msg_color;
} Ui;

#define TR(en, rus) (u->ru ? rus : en)

static const char *fs_name[] = { "FAT32", "exFAT", "NTFS" };

static void centered(float cx, float y, float size, unsigned col, const char *t)
{
	text(cx - text_w(t, size) / 2, y, size, col, t);
}

static void button(float x, float y, float w, float h, unsigned face, int focus, float size, const char *t)
{
	if (focus)
		rrect(x - 4, y - 4, w + 8, h + 8, 18, 0xFFFFFF);
	rrect(x, y, w, h, 14, face);
	centered(x + w / 2, y + (h - size * 1.2f) / 2, size, 0xFFFFFF, t);
}

/* A row of the info panel; rows with nothing to show are left out. */
static void row_text(float *y, const char *name, const char *value)
{
	float size = 21;
	if (!value[0])
		return;
	text(85, *y, size, 0x8B93A7, name);
	if (text_w(value, size) > 320)
		size = size * 320 / text_w(value, size);
	text(275, *y, size, 0xFFFFFF, value);
	*y += 32;
}

/* Parts that never change; drawn once and cached by ui_draw. */
static void ui_static(const Ui *u)
{
	int x, y;
	for (y = 0; y < ch; y++) {
		unsigned col = ((14 + 16 * y / ch) << 16) | ((17 + 14 * y / ch) << 8) | (30 + 34 * y / ch);
		for (x = 0; x < cw; x++)
			cv[y * cw + x] = col;
	}
	text(60, 22, 40, 0xFFFFFF, TR("USB Format Tool", "Форматирование USB"));
	rrect(60, 85, 560, 525, 24, 0x171A24);
	rrect(645, 85, 575, 525, 24, 0x171A24);
	text(85, 95, 20, 0x8B93A7, TR("USB DEVICES", "USB-УСТРОЙСТВА"));
	text(670, 105, 20, 0x8B93A7, TR("FILE SYSTEM", "ФАЙЛОВАЯ СИСТЕМА"));
	centered(640, 672, 19, 0xA8AEC0, TR("D-pad: move    ✕: select    ○: back    △: rescan    START: exit",
		"Крестовина: перемещение    ✕: выбрать    ○: назад    △: обновить    START: выход"));
}

static void ui_draw(const Ui *u, unsigned *canvas, int width, int height)
{
	static unsigned *base;
	static int base_ru = -1;
	char line[240];
	int i;

	cv = canvas;
	cw = width;
	ch = height;
	sc = height / 720.0f;
	ox = (width - 1280 * sc) / 2;
	oy = 0;
	if (!base)
		base = malloc(width * height * 4);
	if (base_ru != u->ru || !base) {	/* redraw the fixed layer when the language changes */
		ui_static(u);
		if (base) {
			memcpy(base, canvas, width * height * 4);
			base_ru = u->ru;
		}
	} else
		memcpy(canvas, base, width * height * 4);

	/* language switch, top right */
	button(1025, 28, 92, 42, u->ru ? 0x2B3040 : 0x3D7BFF, u->on_lang && u->lcur == 0, 22, "EN");
	button(1127, 28, 92, 42, u->ru ? 0x3D7BFF : 0x2B3040, u->on_lang && u->lcur == 1, 22, "RU");

	if (!u->count)
		text(85, 140, 22, 0xFFD866, TR("No drives found. Press △.", "Накопители не найдены. Нажмите △."));
	for (i = 0; i < u->count && i < 4; i++) {
		float y = 125 + i * 48;
		if (!u->on_lang && !u->right && u->dcur == i)
			rrect(77, y - 3, 526, 46, 12, 0xFFFFFF);
		rrect(80, y, 520, 40, 10, u->sel == i ? 0x25408A : 0x2B3040);
		snprintf(line, sizeof line, TR("USB drive, port %d", "USB-накопитель, порт %d"), u->d[i].port);
		text(95, y + 8, 21, 0xFFFFFF, line);
		snprintf(line, sizeof line, TR("%.1f GB", "%.1f ГБ"), u->d[i].sectors / 2097152.0);
		text(585 - text_w(line, 21), y + 8, 21, 0x39FF14, line);
	}
	if (u->count) {
		const FsInfo *f = &u->d[u->sel].fsi;
		float y = 340;
		snprintf(line, sizeof line, "%d", u->d[u->sel].port);
		row_text(&y, TR("Port", "Порт"), line);
		snprintf(line, sizeof line, TR("%.2f GB", "%.2f ГБ"), u->d[u->sel].sectors / 2097152.0);
		row_text(&y, TR("Capacity", "Объём"), line);
		row_text(&y, TR("Partitioning", "Разметка"), f->table);
		row_text(&y, TR("File system", "Файловая система"), u->d[u->sel].no_access ?
			TR("no access", "нет доступа") : f->fs);
		row_text(&y, TR("Volume label", "Метка тома"), f->label);
		row_text(&y, TR("Created", "Дата создания"), f->created);
		row_text(&y, TR("Volume serial", "Серийный № тома"), f->serial);
		line[0] = 0;
		if (f->cluster)
			snprintf(line, sizeof line, TR("%u KB", "%u КБ"), f->cluster / 1024);
		row_text(&y, TR("Cluster", "Кластер"), line);
	}
	for (i = 0; i < 3; i++)
		button(670 + i * 178, 140, 164, 56, i == u->fs ? 0x3D7BFF : 0x2B3040,
			!u->on_lang && u->right && u->rrow == 0 && i == u->fcur, 26, fs_name[i]);
	text(670, 225, 19, 0xA8AEC0, TR("Fast format: creates an empty file system.",
		"Быстрое форматирование: пустая файловая система."));
	text(670, 253, 19, 0xA8AEC0, TR("One partition over the whole drive.", "Один раздел на весь диск."));
	button(670, 340, 520, 70, u->count ? 0xE53935 : 0x4A5064, !u->on_lang && u->right && u->rrow == 1, 30, TR("FORMAT", "ФОРМАТИРОВАТЬ"));

	text(60, 628, 17, u->msg_color, u->msg);
	if (u->confirm || u->progress >= 0) {
		rrect(216, 196, 848, 328, 30, 0xE53935);
		rrect(220, 200, 840, 320, 28, 0x0B0D13);
	}
	if (u->confirm) {
		centered(640, 225, 36, 0xFFFFFF, TR("Are you sure?", "Вы уверены?"));
		centered(640, 285, 24, 0xFF8A80, TR("All data on the USB drive will be erased!", "Все данные с USB накопителя будут удалены!"));
		snprintf(line, sizeof line, TR("USB port %d, %.1f GB  →  %s", "USB порт %d, %.1f ГБ  →  %s"), u->d[u->sel].port,
			u->d[u->sel].sectors / 2097152.0, fs_name[u->fs]);
		centered(640, 335, 22, 0xA8AEC0, line);
		button(360, 410, 240, 70, u->yes ? 0xE53935 : 0x2B3040, u->yes, 30, TR("Yes", "Да"));
		button(680, 410, 240, 70, u->yes ? 0x2B3040 : 0x3D7BFF, !u->yes, 30, TR("No", "Нет"));
	} else if (u->progress >= 0) {
		centered(640, 218, 26, 0xFFFFFF, u->progress < 100 ? TR("Creating the file system...",
			"Создание файловой системы...") : TR("Done", "Готово"));
		snprintf(line, sizeof line, "%d%%", u->progress);
		centered(640, 256, 58, 0x39FF14, line);
		rrect(340, 340, 600, 30, 15, 0x2B3040);
		rrect(340, 340, 30 + 5.7f * u->progress, 30, 15, 0x39FF14);
		centered(640, 400, 22, 0xFF8A80, TR("Do not remove the drive", "Не извлекайте накопитель"));
	}
}
