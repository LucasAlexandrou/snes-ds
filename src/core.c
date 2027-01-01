/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* core.h on top of LakeSnes (third_party/lakesnes, MIT). */
#include "core.h"

#include <stdlib.h>
#include <string.h>

#include "snes.h"
#include "apu.h"
#include "dsp.h"


struct Core {
	Snes* snes;
	uint8_t* rom; /* LakeSnes keeps its own copy; ours is for the header */
	size_t romSize;
	char title[22];
	uint32_t frames;
	uint32_t frame[CORE_W * CORE_H];
	uint32_t split[CORE_W * CORE_H];
	uint8_t oam[544];
};

Core* core_new(void) {
	Core* c = calloc(1, sizeof(Core));
	if (!c) return NULL;
	c->snes = snes_init();
	if (!c->snes) {
		free(c);
		return NULL;
	}
	memset(c->snes->ppu->hideMask, 0, sizeof(c->snes->ppu->hideMask));
	memset(c->snes->ppu->splitMask, 0, sizeof(c->snes->ppu->splitMask));
	c->snes->ppu->splitBg = 0;
	return c;
}

void core_free(Core* c) {
	if (!c) return;
	snes_free(c->snes);
	free(c->rom);
	free(c);
}

/* the header title of whichever mapping the core picked */
static void read_title(Core* c) {
	const Cart* cart = c->snes->cart;
	/* 1 LoROM, 2 HiROM, 3 ExHiROM, 4 Super FX (laid out as LoROM) */
	uint32_t at = cart->type == 1 || cart->type == 4 ? 0x7FC0 : cart->type == 3 ? 0x40FFC0 : 0xFFC0;
	memset(c->title, 0, sizeof(c->title));
	if (!cart->rom || at + 21 > cart->romSize) return;
	for (int i = 0; i < 21; i++) {
		uint8_t ch = cart->rom[at + i];
		c->title[i] = ch >= 0x20 && ch < 0x7F ? (char)ch : '.';
	}
	for (int i = 20; i >= 0 && c->title[i] == ' '; i--) c->title[i] = 0;
}

bool core_load_rom(Core* c, const uint8_t* rom, size_t size) {
	if (!snes_loadRom(c->snes, rom, (int)size)) return false;
	free(c->rom);
	c->rom = malloc(size);
	if (c->rom) memcpy(c->rom, rom, size);
	c->romSize = size;
	c->frames = 0;
	read_title(c);
	return true;
}

const char* core_title(Core* c) { return c->title; }

void core_set_pad(Core* c, int player, uint16_t buttons) {
	Input* in = player == 1 ? c->snes->input2 : c->snes->input1;
	in->currentState = buttons;
}

void core_set_threaded(Core* c, bool on) { ppu_setAsync(c->snes->ppu, on); }

void core_render_stats(Core* c, double* drawMs, double* waitMs) { ppu_threadStats(c->snes->ppu, drawMs, waitMs); }

void core_set_render(Core* c, bool on) { c->snes->ppu->skipRender = !on; }

void core_run_frame(Core* c) {
	snes_runFrame(c->snes);
	ppu_sync(c->snes->ppu); /* every line drawn */
	c->frames++;
	/* the main screen's picture, as the PPU leaves it (snes-ds patch);
	 * overscan (239-line) frames lose 7 lines top and bottom */
	const Ppu* ppu = c->snes->ppu;
	int first = ppu->frameOverscan ? 7 : 0;
	memcpy(c->frame, ppu->outBuffer + first * 256, sizeof(c->frame));
	/* the split picture, cut the same way; lines not split are empty */
	for (int y = 0; y < CORE_H; y++) {
		uint32_t* dst = c->split + y * CORE_W;
		if (ppu->splitMask[first + y + 1]) memcpy(dst, ppu->splitBuffer + (first + y) * 256, CORE_W * 4);
		else memset(dst, 0, CORE_W * 4);
	}
}

uint32_t core_frame_count(Core* c) { return c->frames; }
const uint32_t* core_frame(Core* c) { return c->frame; }

bool core_pal(Core* c) { return c->snes->palTiming; }

int core_audio(Core* c, int16_t* out, int frames) {
	int max = c->snes->palTiming ? 960 : 800; /* 48000 / 50 or 60 */
	if (frames > max) frames = max;
	snes_setSamples(c->snes, out, frames);
	return frames;
}

uint8_t* core_wram(Core* c) { return c->snes->ram; }
const uint16_t* core_vram(Core* c) { return c->snes->ppu->vram; }
const uint16_t* core_cgram(Core* c) { return c->snes->ppu->cgram; }

const uint8_t* core_aram(Core* c) { return c->snes->apu->ram; }
const uint8_t* core_dsp(Core* c) { return c->snes->apu->dsp->ram; }

void core_apu_ports(Core* c, uint8_t toApu[4], uint8_t fromApu[4]) {
	memcpy(toApu, c->snes->apu->inPorts, 4);
	memcpy(fromApu, c->snes->apu->outPorts, 4);
}

const uint8_t* core_oam(Core* c) {
	/* LakeSnes keeps the low table as words and the high table apart */
	memcpy(c->oam, c->snes->ppu->oam, 512);
	memcpy(c->oam + 512, c->snes->ppu->highOam, 32);
	return c->oam;
}

/* WRAM behind a CPU address, or NULL */
static uint8_t* wram_at(Core* c, uint32_t addr) {
	uint8_t bank = addr >> 16;
	uint16_t a = addr & 0xFFFF;
	if (bank == 0x7E || bank == 0x7F) return &c->snes->ram[addr - 0x7E0000];
	if ((bank < 0x40 || (bank >= 0x80 && bank < 0xC0)) && a < 0x2000) return &c->snes->ram[a];
	return NULL;
}

uint8_t core_peek(Core* c, uint32_t addr) {
	uint8_t* w = wram_at(c, addr);
	if (w) return *w;
	uint8_t bank = addr >> 16;
	uint16_t a = addr & 0xFFFF;
	/* I/O isn't read: it would have side effects */
	if ((bank < 0x40 || (bank >= 0x80 && bank < 0xC0)) && a >= 0x2000 && a < 0x6000) return 0;
	return cart_read(c->snes->cart, bank, a);
}

uint8_t core_probe(Core* c, uint32_t addr) {
	if (addr < 0x1000000) return core_peek(c, addr);
	const Ppu* p = c->snes->ppu;
	if (addr >= AT_VRAM(0)) return addr < AT_VRAM(0x10000) ? p->vram[(addr & 0xFFFF) >> 1] >> (addr & 1 ? 8 : 0) & 0xFF : 0;
	if (addr == AT_MODE) return p->mode;
	uint8_t on = 0;
	for (int i = 0; addr == AT_LAYERS && i < 5; i++) on |= (p->layer[i].mainScreenEnabled || p->layer[i].subScreenEnabled) << i;
	return on;
}

uint16_t core_tile(Core* c, int bg, int column, int row) {
	const Ppu* p = c->snes->ppu;
	return p->vram[(p->bgLayer[bg - 1].tilemapAdr + row * 32 + column) & 0x7fff];
}

void core_poke(Core* c, uint32_t addr, uint8_t val) {
	uint8_t* w = wram_at(c, addr);
	if (w) *w = val;
	else cart_write(c->snes->cart, addr >> 16, addr & 0xFFFF, val);
}

void core_hide_layers(Core* c, uint8_t mask, int y0, int y1) {
	uint8_t* m = c->snes->ppu->hideMask;
	if (y0 < 0) y0 = 0;
	/* the PPU counts visible lines from 1 */
	if (y1 > 239) y1 = 239;
	for (int y = y0; y < y1; y++) m[y + 1] = mask;
}

void core_split_layers(Core* c, uint8_t mask, int y0, int y1) {
	uint8_t* m = c->snes->ppu->splitMask;
	if (y0 < 0) y0 = 0;
	if (y1 > 239) y1 = 239;
	for (int y = y0; y < y1; y++) m[y + 1] = mask;
}

void core_keep_sprites(Core* c, int lo, int hi) {
	Ppu* p = c->snes->ppu;
	p->objKeep = hi > 0;
	p->objKeepLo = (uint16_t)lo;
	p->objKeepHi = (uint16_t)hi;
}

void core_keep_sprite_attr(Core* c, uint8_t mask, uint8_t attr) {
	c->snes->ppu->objKeepMask = mask;
	c->snes->ppu->objKeepAttr = attr;
}

void core_split_sprites(Core* c, uint8_t count, uint8_t mask, uint8_t attr) {
	Ppu* p = c->snes->ppu;
	p->objSplitCount = count;
	p->objSplitMask = mask;
	p->objSplitAttr = attr;
}

const uint32_t* core_split_frame(Core* c) { return c->split; }

void core_split_map(Core* c, int bg, uint16_t map) {
	c->snes->ppu->splitBg = (uint8_t) bg;
	c->snes->ppu->splitMap = map;
}

void core_split_lit(Core* c, bool on) { c->snes->ppu->splitLit = on; }

bool core_split_whole(Core* c, int y0, int y1) {
	const Ppu* p = c->snes->ppu;
	for (int y = y0 + 1; y <= y1; y++) if (!p->lineLight[y] || p->splitOff[y]) return false;
	return true;
}

int core_light(Core* c) {
	const uint8_t* l = c->snes->ppu->lineLight;
	int most = 0;
	for (int y = 1; y <= CORE_H; y++) most = l[y] > most ? l[y] : most;
	return most;
}

size_t core_state_size(Core* c) { return (size_t)snes_saveState(c->snes, NULL); }

bool core_save_state(Core* c, uint8_t* out) {
	snes_saveState(c->snes, out);
	return true;
}

bool core_load_state(Core* c, const uint8_t* data, size_t size) {
	return snes_loadState(c->snes, (uint8_t*)data, (int)size);
}

bool core_copy_state(Core* dst, Core* src) {
	size_t n = core_state_size(src);
	uint8_t* buf = malloc(n);
	if (!buf) return false;
	core_save_state(src, buf);
	bool ok = core_load_state(dst, buf, n);
	free(buf);
	if (ok) dst->frames = src->frames;
	return ok;
}

uint64_t core_memory_hash(Core* c) {
	const struct { const void* p; size_t n; } parts[] = {
		{ c->snes->ram, 0x20000 }, { c->snes->ppu->vram, 0x10000 }, { c->snes->ppu->cgram, 0x200 }, { c->snes->apu->ram, 0x10000 },
	};
	uint64_t h[4] = { 1, 2, 3, 4 };
	for (size_t k = 0; k < 4; k++) {
		const uint8_t* p = parts[k].p;
		for (size_t i = 0; i < parts[k].n; i += 32) {
			uint64_t v[4];
			memcpy(v, p + i, 32);
			for (int j = 0; j < 4; j++) {
				h[j] = (h[j] ^ v[j]) * 0x9E3779B97F4A7C15u;
				h[j] ^= h[j] >> 32;
			}
		}
	}
	for (int j = 1; j < 4; j++) h[0] = (h[0] ^ h[j]) * 0x9E3779B97F4A7C15u, h[0] ^= h[0] >> 29;
	return h[0];
}

size_t core_sram(Core* c, uint8_t* out) { return (size_t)snes_saveBattery(c->snes, out); }

const uint8_t* core_sram_live(Core* c, uint32_t* size) {
	*size = c->snes->cart->ram ? c->snes->cart->ramSize : 0;
	return *size ? c->snes->cart->ram : NULL;
}

bool core_load_sram(Core* c, const uint8_t* data, size_t size) {
	return snes_loadBattery(c->snes, (uint8_t*)data, (int)size);
}
