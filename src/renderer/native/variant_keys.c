// The BTREMU_RENDER_* keys that change with the bezel or shader choice, and the grammar of the
// variants file that holds them for every combination. Shared by the launcher, which writes the
// file, and the renderer, which reads one section live; plain C strings, no GL.

#include <stdio.h>
#include <string.h>


/* BTREMU_PROTOS */
int RendererVariantKeys_schema(void);
const char* RendererVariantKeys_systemKey(void);
const char* RendererVariantKeys_bezelsKey(void);
const char* RendererVariantKeys_bezelLabelsKey(void);
const char* RendererVariantKeys_shadersKey(void);
const char* RendererVariantKeys_shaderLabelsKey(void);
const char* RendererVariantKeys_placementsKey(void);
const char* RendererVariantKeys_placementLabelsKey(void);
const char* RendererVariantKeys_outputsKey(void);
const char* RendererVariantKeys_outputLabelsKey(void);
const char* RendererVariantKeys_scalesKey(void);
const char* RendererVariantKeys_scaleLabelsKey(void);
const char* RendererVariantKeys_currentKey(void);
const char* RendererVariantKeys_tokenKey(void);
const char* RendererVariantKeys_tokenVariable(void);
int RendererVariantKeys_labelCapacity(void);
int RendererVariantKeys_choiceCapacity(void);
bool RendererVariantKeys_prefixed(const char* rest, const char* prefix);
bool RendererVariantKeys_scoped(const char* name);
bool RendererVariantKeys_scopedName(char* name);
bool RendererVariantKeys_scopedLine(const char* line);

int RendererVariantKeys_schema(void) { return 2; }
  // the file's first line: schema=2 (placements and outputs joined bezels and shaders)

const char* RendererVariantKeys_systemKey(void) { return "system"; }
  // the system the file was written for; a stale one is ignored

const char* RendererVariantKeys_bezelsKey(void) { return "bezels"; }
  // variant ids, then none, joined by '|'

const char* RendererVariantKeys_bezelLabelsKey(void) { return "bezel_labels"; }
  // toast-safe upper-case labels in the same order

const char* RendererVariantKeys_shadersKey(void) { return "shaders"; }


const char* RendererVariantKeys_shaderLabelsKey(void) { return "shader_labels"; }


const char* RendererVariantKeys_placementsKey(void) { return "placements"; }
  // the Fit states in cycle order: game, bezel, game_fractional, bezel_fractional

const char* RendererVariantKeys_placementLabelsKey(void) { return "placement_labels"; }


const char* RendererVariantKeys_outputsKey(void) { return "outputs"; }
  // the system's outputs, e.g. standard and widescreen; empty with one

const char* RendererVariantKeys_outputLabelsKey(void) { return "output_labels"; }


const char* RendererVariantKeys_scalesKey(void) { return "scales"; }
  // the render scales the launch's emulator takes, 1x first; empty with one

const char* RendererVariantKeys_scaleLabelsKey(void) { return "scale_labels"; }


const char* RendererVariantKeys_currentKey(void) { return "current"; }
  // bezel,shader,placement,output,scale indices the launch started on (-1: nothing to choose)

const char* RendererVariantKeys_tokenKey(void) { return "token"; }
  // equals the launch's BTREMU_MENU_VARIANTS_TOKEN: another session's file is ignored

const char* RendererVariantKeys_tokenVariable(void) { return "BTREMU_MENU_VARIANTS_TOKEN"; }


int RendererVariantKeys_labelCapacity(void) { return 31; }
  // one toast line; the composed toast is cut to the toast's width

int RendererVariantKeys_choiceCapacity(void) { return 10; }
  // the most choices of one kind the renderer keeps labels for

bool RendererVariantKeys_prefixed(const char* rest, const char* prefix) { return strncmp(rest, prefix, strlen(prefix)) == 0; }


bool RendererVariantKeys_scoped(const char* name) {  // a key one combination sets and another may not
		if (name == NULL) { return false; }
		char copy[96];
		snprintf(copy, sizeof(copy), "%s", name);
		return RendererVariantKeys_scopedName(copy);
	}


bool RendererVariantKeys_scopedName(char* name) {  // the same judgement on a raw buffer the caller owns
		if (name == NULL || strncmp(name, "BTREMU_", 7) != 0 || strncmp(name + 7, "RENDER_", 7) != 0) { return false; }
		char* rest = name + 14;
		if (strcmp(rest, "SHADERS") == 0 || strcmp(rest, "BEZELS") == 0) { return true; }
		if (strcmp(rest, "FRAME") == 0 || strcmp(rest, "FRAME_B") == 0) { return true; }  // never FRAME_INTEGER or FRAME_DELTA_MS
		return RendererVariantKeys_prefixed(rest, "SHADER_PRESET") || RendererVariantKeys_prefixed(rest, "BEZEL_ID") || RendererVariantKeys_prefixed(rest, "ART") || RendererVariantKeys_prefixed(rest, "BACKGROUND") || RendererVariantKeys_prefixed(rest, "LAYOUT") || RendererVariantKeys_prefixed(rest, "CANVAS") || RendererVariantKeys_prefixed(rest, "LAYER_") || RendererVariantKeys_prefixed(rest, "SCREEN_");
	}


bool RendererVariantKeys_scopedLine(const char* line) {  // NAME=value: only the name decides
		char name[96];
		snprintf(name, sizeof(name), "%s", line);
		int length = 0;
		while (name[length] != 0 && name[length] != '=') { length++; }
		if (name[length] != '=') { return false; }  // no value, or a name too long to be ours
		name[length] = 0;
		return RendererVariantKeys_scopedName(name);
	}


