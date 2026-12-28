// The launch's variants file as the renderer reads it: the header's choices and labels (the catalog)
// and one [bezel,shader] section as an overlay of variant-scoped keys. Plain C strings and files, no
// GL, so the contracts read the same file the launcher wrote.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int BTREMU_RENDER_OVERLAY_CAPACITY = 256;  // a section holds at most 36 keys today
int BTREMU_RENDER_LABEL_WIDTH = 32;  // one label and its terminator

struct RendererVariantOverlay {  // one section: names and values point into text, which the overlay owns
	int count;
	int bezel;
	int shader;
	char* names[256];
	char* values[256];
	char* text;
};

struct RendererVariantCatalog {  // the header: what each kind offers, in the supervisor's index order
	int loaded;  // 1 when the file is this launch's: schema, system and token all match
	int bezel_count;
	int shader_count;
	int bezel_none;  // the index of none, -1 without one
	int shader_none;
	int current_bezel;  // the section the launch started on
	int current_shader;
	int placement_count;  // the placements: the toggle's, then the default outside it
	int output_count;
	int current_placement;  // -1 with nothing to choose
	int current_output;
	int scale_count;  // the render scales: 1x first
	int current_scale;  // -1 with nothing to choose, or a file written before scales
	char bezel_labels[10 * 32];
	char shader_labels[10 * 32];
	char placement_ids[10 * 32];  // game, bezel, game_fractional, bezel_fractional: what RendererConfiguration.placementCode reads
	char placement_labels[10 * 32];
	char output_labels[10 * 32];
	char scale_ids[10 * 32];  // 1x, 2x, 3x: the factor RendererRenderScaling reads
	char scale_labels[10 * 32];
	char* cached_text;  // full variants file kept in memory so live switches slice sections with zero disk I/O
};

  // $BTREMU_RENDER_STATE_DIR: the journal, the variants file and the evidence live there
/* BTREMU_STRUCT_FWDS */
struct RendererVariantCatalog;
struct RendererVariantOverlay;
/* BTREMU_PROTOS */
char* RendererStatePaths_root(void);
bool RendererStatePaths_path(char* output, size_t capacity, const char* fileName);
char* RendererVariantFile_read(const char* path);
char* RendererVariantFile_field(char* text, const char* key);
bool RendererVariantFile_matches(char* text, const char* key, const char* expected);
int RendererVariantFile_labels(char* value, char* output, int* noneIndex, bool ids);
bool RendererVariantFile_catalog(const char* path, const char* systemId, const char* token, struct RendererVariantCatalog* catalog);
void RendererVariantFile_discardCatalog(struct RendererVariantCatalog* catalog);
char* RendererVariantFile_choiceLabel(struct RendererVariantCatalog* catalog, int action, int index);
int RendererVariantFile_scaleFactor(struct RendererVariantCatalog* catalog, int index);
char* RendererVariantFile_placementId(struct RendererVariantCatalog* catalog, int index);
int RendererVariantFile_count(struct RendererVariantCatalog* catalog, int action);
char* RendererVariantFile_label(struct RendererVariantCatalog* catalog, bool bezel, int index);
bool RendererVariantFile_sectionFromText(char* text, int bezel, int shader, struct RendererVariantOverlay* overlay);
bool RendererVariantFile_sectionCached(struct RendererVariantCatalog* catalog, char* path, int bezel, int shader, struct RendererVariantOverlay* overlay);
bool RendererVariantFile_section(char* path, int bezel, int shader, struct RendererVariantOverlay* overlay);
char* RendererVariantFile_value(struct RendererVariantOverlay* overlay, char* name);
void RendererVariantFile_discard(struct RendererVariantOverlay* overlay);

char* RendererStatePaths_root(void) {
		char* root = getenv("BTREMU_RENDER_STATE_DIR");
		return root == NULL || root[0] == 0 ? NULL : root;
	}


bool RendererStatePaths_path(char* output, size_t capacity, const char* fileName) {
		char* root = RendererStatePaths_root();
		if (output == NULL || capacity == (size_t)0 || root == NULL || fileName == NULL || fileName[0] == 0) { return false; }
		int written = snprintf(output, capacity, "%s/%s", root, fileName);
		return written >= 0 && (size_t)written < capacity;
	}




char* RendererVariantFile_read(const char* path) {  // the whole file, malloc'd and terminated, or null
		if (path == NULL || path[0] == 0) { return NULL; }
		FILE* file = fopen(path, "rb");
		if (file == NULL) { return NULL; }
		char* text = NULL;
		if (fseek(file, 0L, SEEK_END) == 0) {
			long length = ftell(file);
			if (length >= 0L && length < 4194304L && fseek(file, 0L, SEEK_SET) == 0) {
				text = (char*)malloc((size_t)length + (size_t)1);
				if (text != NULL) { text[(int)fread(text, 1, (size_t)length, file)] = 0; }
			}
		}
		fclose(file);
		return text;
	}


char* RendererVariantFile_field(char* text, const char* key) {  // KEY's header value (up to the line's end), or null
		size_t length = strlen(key);
		char* line = text;
		while (line != NULL && *line != 0 && *line != '[') {
			if (strncmp(line, key, length) == 0 && line[length] == '=') { return line + length + 1; }
			line = strchr(line, (int)'\n');
			if (line != NULL) { line++; }
		}
		return NULL;
	}


bool RendererVariantFile_matches(char* text, const char* key, const char* expected) {  // the header's KEY is exactly EXPECTED
		char* value = RendererVariantFile_field(text, key);
		if (value == NULL || expected == NULL || expected[0] == 0) { return false; }
		size_t length = strlen(expected);
		return strncmp(value, expected, length) == 0 && (value[length] == '\n' || value[length] == 0);
	}


int RendererVariantFile_labels(char* value, char* output, int* noneIndex, bool ids) {  // a '|' list into 32-byte slots; the count
		int count = 0;
		int column = 0;
		for (int index = 0; value != NULL && value[index] != 0 && value[index] != '\n' && count < RendererVariantKeys_choiceCapacity(); index++) {
			if (value[index] == '|') {
				output[count * BTREMU_RENDER_LABEL_WIDTH + column] = 0;
				if (ids && strcmp(output + count * BTREMU_RENDER_LABEL_WIDTH, "none") == 0) { *noneIndex = count; }
				count++;
				column = 0;
			} else if (column < BTREMU_RENDER_LABEL_WIDTH - 1) {
				output[count * BTREMU_RENDER_LABEL_WIDTH + column] = value[index];
				column++;
			}
		}
		if (column > 0 && count < RendererVariantKeys_choiceCapacity()) {
			output[count * BTREMU_RENDER_LABEL_WIDTH + column] = 0;
			if (ids && strcmp(output + count * BTREMU_RENDER_LABEL_WIDTH, "none") == 0) { *noneIndex = count; }
			count++;
		}
		return count;
	}


bool RendererVariantFile_catalog(const char* path, const char* systemId, const char* token, struct RendererVariantCatalog* catalog) {  // false for another system's, another launch's or another schema's file
		if (catalog == NULL) { return false; }
		memset(catalog, 0, sizeof(struct RendererVariantCatalog));
		catalog->bezel_none = -1;
		catalog->shader_none = -1;
		char* text = RendererVariantFile_read(path);
		if (text == NULL) { return false; }
		char schema[16];
		snprintf(schema, sizeof(schema), "%d", RendererVariantKeys_schema());
		bool ours = RendererVariantFile_matches(text, "schema", schema) && RendererVariantFile_matches(text, RendererVariantKeys_systemKey(), systemId) && RendererVariantFile_matches(text, RendererVariantKeys_tokenKey(), token);
		if (ours) {
			char ids[320];
			int bezels = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_bezelsKey()), ids, &catalog->bezel_none, true);
			int shaders = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_shadersKey()), ids, &catalog->shader_none, true);
			int unused = -1;
			catalog->bezel_count = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_bezelLabelsKey()), catalog->bezel_labels, &unused, false);
			catalog->shader_count = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_shaderLabelsKey()), catalog->shader_labels, &unused, false);
			int placements = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_placementsKey()), catalog->placement_ids, &unused, false);
			int outputs = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_outputsKey()), ids, &unused, false);
			catalog->placement_count = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_placementLabelsKey()), catalog->placement_labels, &unused, false);
			catalog->output_count = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_outputLabelsKey()), catalog->output_labels, &unused, false);
			int scales = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_scalesKey()), catalog->scale_ids, &unused, false);
			catalog->scale_count = RendererVariantFile_labels(RendererVariantFile_field(text, RendererVariantKeys_scaleLabelsKey()), catalog->scale_labels, &unused, false);
			char* current = RendererVariantFile_field(text, RendererVariantKeys_currentKey());
			catalog->current_scale = -1;
			int fields = current == NULL ? 0 : sscanf(current, "%d,%d,%d,%d,%d", &catalog->current_bezel, &catalog->current_shader, &catalog->current_placement, &catalog->current_output, &catalog->current_scale);
			if (fields < 4) { ours = false; }  // a file from before the scale has four
			ours = ours && bezels == catalog->bezel_count && shaders == catalog->shader_count && placements == catalog->placement_count && outputs == catalog->output_count && scales == catalog->scale_count;  // every id has its label
		}
		if (ours) { catalog->cached_text = text; }
		else { free(text); }
		catalog->loaded = ours ? 1 : 0;
		return ours;
	}


void RendererVariantFile_discardCatalog(struct RendererVariantCatalog* catalog) {
		if (catalog == NULL) { return; }
		if (catalog->cached_text != NULL) {
			free(catalog->cached_text);
			catalog->cached_text = NULL;
		}
	}


char* RendererVariantFile_choiceLabel(struct RendererVariantCatalog* catalog, int action, int index) {  // a select record's label: its kind's list, "" when unknown
		if (catalog == NULL || catalog->loaded == 0 || index < 0) { return ""; }
		if (action == BtrEmuActions_placementSelect()) { return index < catalog->placement_count ? catalog->placement_labels + index * BTREMU_RENDER_LABEL_WIDTH : ""; }
		if (action == BtrEmuActions_outputSelect()) { return index < catalog->output_count ? catalog->output_labels + index * BTREMU_RENDER_LABEL_WIDTH : ""; }
		if (action == BtrEmuActions_scaleSelect()) { return index < catalog->scale_count ? catalog->scale_labels + index * BTREMU_RENDER_LABEL_WIDTH : ""; }
		return RendererVariantFile_label(catalog, action == BtrEmuActions_bezelSelect(), index);
	}


int RendererVariantFile_scaleFactor(struct RendererVariantCatalog* catalog, int index) {  // 2 for "2x"; 0 when unknown
		if (catalog == NULL || catalog->loaded == 0 || index < 0 || index >= catalog->scale_count) { return 0; }
		int factor = atoi(catalog->scale_ids + index * BTREMU_RENDER_LABEL_WIDTH);
		return factor >= 1 && factor <= 8 ? factor : 0;
	}


char* RendererVariantFile_placementId(struct RendererVariantCatalog* catalog, int index) {  // bezel, game or fit; "" when unknown
		if (catalog == NULL || catalog->loaded == 0 || index < 0 || index >= catalog->placement_count) { return ""; }
		return catalog->placement_ids + index * BTREMU_RENDER_LABEL_WIDTH;
	}


int RendererVariantFile_count(struct RendererVariantCatalog* catalog, int action) {  // how many choices a select's kind offers
		if (catalog == NULL || catalog->loaded == 0) { return 0; }
		if (action == BtrEmuActions_bezelSelect()) { return catalog->bezel_count; }
		if (action == BtrEmuActions_shaderSelect()) { return catalog->shader_count; }
		if (action == BtrEmuActions_placementSelect()) { return catalog->placement_count; }
		if (action == BtrEmuActions_scaleSelect()) { return catalog->scale_count; }
		return action == BtrEmuActions_outputSelect() ? catalog->output_count : 0;
	}


char* RendererVariantFile_label(struct RendererVariantCatalog* catalog, bool bezel, int index) {  // the toast-safe label, "" when unknown
		if (catalog == NULL || catalog->loaded == 0 || index < 0) { return ""; }
		if (bezel) { return index < catalog->bezel_count ? catalog->bezel_labels + index * BTREMU_RENDER_LABEL_WIDTH : ""; }
		return index < catalog->shader_count ? catalog->shader_labels + index * BTREMU_RENDER_LABEL_WIDTH : "";
	}


bool RendererVariantFile_sectionFromText(char* text, int bezel, int shader, struct RendererVariantOverlay* overlay) {  // parse [bezel,shader] directly from in-memory text without touching disk
		if (overlay == NULL) { return false; }
		memset(overlay, 0, sizeof(struct RendererVariantOverlay));
		if (text == NULL) { return false; }
		char heading[32];
		snprintf(heading, sizeof(heading), "[%d,%d]\n", bezel, shader);
		char* start = strstr(text, heading);
		if (start == NULL || (start != text && *(start - 1) != '\n')) { return false; }
		start = start + strlen(heading);
		char* end = strstr(start, "\n[");
		size_t length = end == NULL ? strlen(start) : (size_t)(end - start) + (size_t)1;
		overlay->text = (char*)malloc(length + (size_t)1);
		if (overlay->text == NULL) { return false; }
		memcpy(overlay->text, start, length);
		overlay->text[length] = 0;
		overlay->bezel = bezel;
		overlay->shader = shader;
		char* line = overlay->text;
		while (*line != 0 && overlay->count < BTREMU_RENDER_OVERLAY_CAPACITY) {
			char* next = strchr(line, (int)'\n');
			if (next != NULL) { *next = 0; }
			char* equals = strchr(line, (int)'=');
			if (equals != NULL && equals != line) {
				*equals = 0;
				overlay->names[overlay->count] = line;
				overlay->values[overlay->count] = equals + 1;
				overlay->count++;
			}
			if (next == NULL) { break; }
			line = next + 1;
		}
		return true;
	}


bool RendererVariantFile_sectionCached(struct RendererVariantCatalog* catalog, char* path, int bezel, int shader, struct RendererVariantOverlay* overlay) {  // prefer cached RAM text; fall back to disk only if no catalog text was preloaded
		if (catalog != NULL && catalog->cached_text != NULL) {
			return RendererVariantFile_sectionFromText(catalog->cached_text, bezel, shader, overlay);
		}
		return RendererVariantFile_section(path, bezel, shader, overlay);
	}


bool RendererVariantFile_section(char* path, int bezel, int shader, struct RendererVariantOverlay* overlay) {  // the [bezel,shader] block, split in place
		if (overlay == NULL) { return false; }
		memset(overlay, 0, sizeof(struct RendererVariantOverlay));
		char* text = RendererVariantFile_read(path);
		if (text == NULL) { return false; }
		bool parsed = RendererVariantFile_sectionFromText(text, bezel, shader, overlay);
		free(text);
		return parsed;
	}


char* RendererVariantFile_value(struct RendererVariantOverlay* overlay, char* name) {  // NAME's value in the section, or null when it sets none
		if (overlay == NULL || name == NULL) { return NULL; }
		for (int index = 0; index < overlay->count; index++) {
			if (strcmp(overlay->names[index], name) == 0) { return overlay->values[index]; }
		}
		return NULL;
	}


void RendererVariantFile_discard(struct RendererVariantOverlay* overlay) {
		if (overlay == NULL) { return; }
		if (overlay->text != NULL) { free(overlay->text); }
		memset(overlay, 0, sizeof(struct RendererVariantOverlay));
	}


