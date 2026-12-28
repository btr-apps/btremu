// The BTREmu menu and the toast as RGBA bytes in the 384x468 menu texture: a 5x7 font, the rows with
// the BEZEL and SHADER values, and the toast band at the top. No GL; the post-UI pass uploads it.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* BTREMU_STRUCT_FWDS */
struct RendererPostUiState;
/* BTREMU_PROTOS */
int RendererMenuRaster_rowCharacters(void);
int RendererMenuRaster_toastTop(void);
int RendererMenuRaster_toastBottom(void);
const char* RendererMenuRaster_glyph(char value);
void RendererMenuRaster_pixel(unsigned char* pixels, int left, int top, unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha);
void RendererMenuRaster_rectangle(unsigned char* pixels, int left, int top, int width, int height, unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha);
void RendererMenuRaster_text(unsigned char* pixels, const char* value, int left, int top, int scale, unsigned char red, unsigned char green, unsigned char blue);
int RendererMenuRaster_textWidth(const char* value, int scale);
char* RendererMenuRaster_rowValue(struct RendererPostUiState* state, int item);
int RendererMenuRaster_height(struct RendererPostUiState* state);
void RendererMenuRaster_rowText(struct RendererPostUiState* state, int item, char* buffer, int capacity);
bool RendererMenuRaster_buffer(struct RendererPostUiState* state);
bool RendererMenuRaster_render(struct RendererPostUiState* state, long long now);
unsigned long long RendererMenuRaster_mix(unsigned long long hash, unsigned long long value);
unsigned long long RendererMenuRaster_mixText(unsigned long long hash, char* text);
unsigned long long RendererMenuRaster_contentKey(struct RendererPostUiState* state, bool toastOnly, long long now);
bool RendererMenuRaster_renderToast(struct RendererPostUiState* state);

int RendererMenuRaster_rowCharacters(void) { return 28; }
  // scale-2 glyphs from x 30 inside the 352-pixel row

int RendererMenuRaster_toastTop(void) { return 8; }
  // the toast band's first and last rows in the texture

int RendererMenuRaster_toastBottom(void) { return 55; }


const char* RendererMenuRaster_glyph(char value) {
		if (value == 'A') { return "01110100011000111111100011000110001"; }
		if (value == 'B') { return "11110100011000111110100011000111110"; }
		if (value == 'C') { return "01111100001000010000100001000001111"; }
		if (value == 'D') { return "11110100011000110001100011000111110"; }
		if (value == 'E') { return "11111100001000011110100001000011111"; }
		if (value == 'F') { return "11111100001000011110100001000010000"; }
		if (value == 'G') { return "01111100001000010111100011000101111"; }
		if (value == 'H') { return "10001100011000111111100011000110001"; }
		if (value == 'I') { return "11111001000010000100001000010011111"; }
		if (value == 'J') { return "00111000100001000010000101001001100"; }
		if (value == 'K') { return "10001100101010011000101001001010001"; }
		if (value == 'L') { return "10000100001000010000100001000011111"; }
		if (value == 'M') { return "10001110111010110101100011000110001"; }
		if (value == 'N') { return "10001110011010110011100011000110001"; }
		if (value == 'O') { return "01110100011000110001100011000101110"; }
		if (value == 'P') { return "11110100011000111110100001000010000"; }
		if (value == 'Q') { return "01110100011000110001101011001001101"; }
		if (value == 'R') { return "11110100011000111110101001001010001"; }
		if (value == 'S') { return "01111100001000001110000010000111110"; }
		if (value == 'T') { return "11111001000010000100001000010000100"; }
		if (value == 'U') { return "10001100011000110001100011000101110"; }
		if (value == 'V') { return "10001100011000110001100010101000100"; }
		if (value == 'W') { return "10001100011000110101101011101110001"; }
		if (value == 'X') { return "10001010100010000100001000101010001"; }
		if (value == 'Y') { return "10001010100010000100001000010000100"; }
		if (value == 'Z') { return "11111000010001000100010001000011111"; }
		if (value == '0') { return "01110100011001110101110011000101110"; }
		if (value == '1') { return "00100011000010000100001000010001110"; }
		if (value == '2') { return "01110100010000100110010001000011111"; }
		if (value == '3') { return "11110000010000101110000010000111110"; }
		if (value == '4') { return "00010001100101010010111110001000010"; }
		if (value == '5') { return "11111100001111000001000011000101110"; }
		if (value == '6') { return "00110010001000011110100011000101110"; }
		if (value == '7') { return "11111000010001000100010000100001000"; }
		if (value == '8') { return "01110100011000101110100011000101110"; }
		if (value == '9') { return "01110100011000101111000010001001100"; }
		if (value == '/') { return "00001000100001000100010000100010000"; }
		if (value == '-') { return "00000000000000011111000000000000000"; }
		if (value == ':') { return "00000001000000000000000000010000000"; }
		if (value == '+') { return "00000001000010011111001000010000000"; }
		if (value == ',') { return "00000000000000000000001100010001000"; }
		if (value == '.') { return "00000000000000000000000000110001100"; }
		if (value == '(') { return "00010001000100001000010000010000010"; }
		if (value == ')') { return "01000001000001000010000100010001000"; }
		return "00000000000000000000000000000000000";
	}


void RendererMenuRaster_pixel(unsigned char* pixels, int left, int top, unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha) {
		if (pixels == NULL || left < 0 || top < 0 || left >= BTREMU_RENDER_MENU_WIDTH || top >= BTREMU_RENDER_MENU_HEIGHT) { return; }
		int offset = (top * BTREMU_RENDER_MENU_WIDTH + left) * 4;
		pixels[offset] = red;
		pixels[offset + 1] = green;
		pixels[offset + 2] = blue;
		pixels[offset + 3] = alpha;
	}


void RendererMenuRaster_rectangle(unsigned char* pixels, int left, int top, int width, int height, unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha) {
		for (int row = top; row < top + height; row++) {
			for (int column = left; column < left + width; column++) {
				RendererMenuRaster_pixel(pixels, column, row, red, green, blue, alpha);
			}
		}
	}


void RendererMenuRaster_text(unsigned char* pixels, const char* value, int left, int top, int scale, unsigned char red, unsigned char green, unsigned char blue) {
		if (value == NULL) { return; }
		for (int character = 0; value[character] != 0; character++) {
			const char* glyph = RendererMenuRaster_glyph(value[character]);
			for (int row = 0; row < 7; row++) {
				for (int column = 0; column < 5; column++) {
					if (glyph[row * 5 + column] == '1') {
						RendererMenuRaster_rectangle(pixels, left + character * 6 * scale + column * scale, top + row * scale, scale, scale, red, green, blue, 255);
					}
				}
			}
		}
	}


int RendererMenuRaster_textWidth(const char* value, int scale) {  // the drawn width, without the last glyph's spacing
		int length = value == NULL ? 0 : (int)strlen(value);
		return length < 1 ? 0 : length * 6 * scale - scale;
	}


char* RendererMenuRaster_rowValue(struct RendererPostUiState* state, int item) {  // a value row's current choice (BEZEL, SHADER, FIT, ASPECT, CONTROLLER), else ""
		char* action = state->actions + item * 32;
		if (strcmp(action, "visual.bezel.next") == 0) { return RendererVariantFile_label(&state->catalog, true, state->bezel_shown); }
		if (strcmp(action, "visual.shader.next") == 0) { return RendererVariantFile_label(&state->catalog, false, state->shader_shown); }
		if (strcmp(action, "visual.placement.next") == 0) { return RendererVariantFile_choiceLabel(&state->catalog, BtrEmuActions_placementSelect(), state->placement_shown); }
		if (strcmp(action, "visual.output.next") == 0) { return RendererVariantFile_choiceLabel(&state->catalog, BtrEmuActions_outputSelect(), state->output_shown); }
		if (strcmp(action, "visual.scale.next") == 0) { return RendererVariantFile_choiceLabel(&state->catalog, BtrEmuActions_scaleSelect(), state->scale_shown); }
		if (strcmp(action, "controller.layout.next") == 0 && state->layout_shown >= 0 && state->layout_shown < state->layout_count) { return state->layouts + state->layout_shown * 24; }  // player 1's
		return "";
	}


int RendererMenuRaster_height(struct RendererPostUiState* state) {  // the rows the menu draws: header, rows, slot line; never under the eight-row size, so a short menu keeps its scale
		int rows = RendererMenuModel_itemCount(state);
		if (rows < 8) { rows = 8; }
		if (rows > BTREMU_RENDER_MENU_ROWS) { rows = BTREMU_RENDER_MENU_ROWS; }
		return 72 + rows * 43 + 52;
	}


void RendererMenuRaster_rowText(struct RendererPostUiState* state, int item, char* buffer, int capacity) {  // "BEZEL  DUIMON SHELL", cut to the row
		char* value = RendererMenuRaster_rowValue(state, item);
		snprintf(buffer, (size_t)capacity, value[0] != 0 ? "%s  %s" : "%s", state->labels + item * 24, value);
		if ((int)strlen(buffer) > RendererMenuRaster_rowCharacters()) { buffer[RendererMenuRaster_rowCharacters()] = 0; }
	}


bool RendererMenuRaster_buffer(struct RendererPostUiState* state) {  // the texture's bytes, cleared to transparent
		size_t bytes = (size_t)BTREMU_RENDER_MENU_WIDTH * (size_t)BTREMU_RENDER_MENU_HEIGHT * (size_t)4;
		if (state->menu_pixels == NULL) {
			state->menu_pixels = (unsigned char*)malloc(bytes);
		}
		if (state->menu_pixels == NULL) { return false; }
		memset(state->menu_pixels, 0, bytes);
		return true;
	}


bool RendererMenuRaster_render(struct RendererPostUiState* state, long long now) {  // the menu; a toast takes the header's place
		if (state == NULL || !RendererMenuRaster_buffer(state)) { return false; }
		RendererMenuRaster_rectangle(state->menu_pixels, 0, 0, BTREMU_RENDER_MENU_WIDTH, RendererMenuRaster_height(state), 14, 18, 22, 242);
		RendererMenuRaster_rectangle(state->menu_pixels, 0, 0, BTREMU_RENDER_MENU_WIDTH, 58, 18, 112, 120, 255);
		if (RendererToast_active(state, now)) {
			RendererMenuRaster_text(state->menu_pixels, state->toast, (BTREMU_RENDER_MENU_WIDTH - RendererMenuRaster_textWidth(state->toast, 2)) / 2, 22, 2, 245, 249, 250);
		} else {
			RendererMenuRaster_text(state->menu_pixels, "BTREMU", 24, 16, 4, 245, 249, 250);
		}

		int count = RendererMenuModel_itemCount(state);
		char row[64];
		for (int item = 0; item < count; item++) {
			int top = 72 + item * 43;
			if (item == state->selected) {
				RendererMenuRaster_rectangle(state->menu_pixels, 16, top, BTREMU_RENDER_MENU_WIDTH - 32, 35, 32, 134, 142, 255);
			} else {
				RendererMenuRaster_rectangle(state->menu_pixels, 16, top, BTREMU_RENDER_MENU_WIDTH - 32, 35, 29, 35, 40, 232);
			}
			RendererMenuRaster_rowText(state, item, row, (int)sizeof(row));
			RendererMenuRaster_text(state->menu_pixels, row, 30, top + 8, 2, 238, 242, 244);
		}
		char slotText[16];
		if (state->page == 0 && BtrEmuSlotLabel_text(slotText, (int)sizeof(slotText), state->first_slot, state->slot_count, state->slot)) {  // no line without a slot to choose, nor on the players page
			RendererMenuRaster_text(state->menu_pixels, slotText, 268, 72 + count * 43 + 10, 2, 164, 180, 184);
		}
		return true;
	}


unsigned long long RendererMenuRaster_mix(unsigned long long hash, unsigned long long value) { return (hash ^ value) * 1099511628211ULL; }


unsigned long long RendererMenuRaster_mixText(unsigned long long hash, char* text) {
		unsigned long long mixed = hash;
		for (int index = 0; text != NULL && text[index] != 0; index++) { mixed = RendererMenuRaster_mix(mixed, (unsigned long long)(unsigned char)text[index]); }
		return RendererMenuRaster_mix(mixed, 0ULL);
	}


unsigned long long RendererMenuRaster_contentKey(struct RendererPostUiState* state, bool toastOnly, long long now) {  // everything render and renderToast draw from; never 0 or 1
		unsigned long long hash = 1469598103934665603ULL;
		hash = RendererMenuRaster_mix(hash, toastOnly ? 2ULL : 3ULL);
		hash = RendererMenuRaster_mixText(hash, state->toast);
		if (!toastOnly) {
			hash = RendererMenuRaster_mix(hash, RendererToast_active(state, now) ? 1ULL : 0ULL);
			int count = RendererMenuModel_itemCount(state);
			int fields[7] = { state->selected, state->page, state->slot, state->first_slot, state->slot_count, count, RendererMenuRaster_height(state) };
			for (int index = 0; index < 7; index++) { hash = RendererMenuRaster_mix(hash, (unsigned long long)(long long)fields[index]); }
			char row[64];
			for (int item = 0; item < count; item++) {
				RendererMenuRaster_rowText(state, item, row, (int)sizeof(row));
				hash = RendererMenuRaster_mixText(hash, row);
			}
		}
		return hash < 2ULL ? hash + 2ULL : hash;
	}


bool RendererMenuRaster_renderToast(struct RendererPostUiState* state) {  // one band near the texture's top, the rest transparent
		if (state == NULL || !RendererMenuRaster_buffer(state)) { return false; }
		int width = RendererMenuRaster_textWidth(state->toast, 2) + 32;
		if (width > BTREMU_RENDER_MENU_WIDTH) { width = BTREMU_RENDER_MENU_WIDTH; }
		int left = (BTREMU_RENDER_MENU_WIDTH - width) / 2;
		int top = RendererMenuRaster_toastTop();
		RendererMenuRaster_rectangle(state->menu_pixels, left, top, width, RendererMenuRaster_toastBottom() - top + 1, 18, 112, 120, 236);
		RendererMenuRaster_text(state->menu_pixels, state->toast, (BTREMU_RENDER_MENU_WIDTH - RendererMenuRaster_textWidth(state->toast, 2)) / 2, top + 17, 2, 245, 249, 250);
		return true;
	}


