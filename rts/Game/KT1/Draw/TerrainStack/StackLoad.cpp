/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TerrainStack: reads maps/<map>_stack.json (game-build tools/map/pilot_ground.py export_stack) through the VFS and
// uploads what it names: the layer albedo and normal PNGs as two texture arrays, the masks, the top layer, the map-wide
// normal tiles (an array, row-major) and the water map. Draw only; no sim state.

#include "Game/KT1/Draw/TerrainStack/TerrainStack.h"

#include <algorithm>

#include "Game/KT1/Core/DrawHost/SunRelief.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/Bitmap.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"

namespace KT1 {
namespace TerrainStack {
namespace {

constexpr const char* MAP_DIR = "maps/";                          // DESIGN: the stack and its images sit beside the .smf
constexpr const char* SHADER_VERT = "shaders/terrain_stack.vert"; // DESIGN: game-build code/shaders/terrain_stack.vert
constexpr const char* SHADER_FRAG = "shaders/terrain_stack.frag"; // DESIGN: game-build code/shaders/terrain_stack.frag
constexpr int RGBA = 4;                                           // DESIGN: bytes per texel of the colour and normal images

std::string Text(const Data::Node* n) { return (n != nullptr && n->kind == Data::Node::Kind::String) ? n->text : std::string(); }

bool Num(const Data::Node* n, float& v) {
	return n != nullptr && n->kind == Data::Node::Kind::Number && Data::ReadNumber(n->text, v) == Data::NumberError::Ok;
}

bool Int(const Data::Node* n, int& v) {
	return n != nullptr && n->kind == Data::Node::Kind::Number && Data::ReadNumber(n->text, v) == Data::NumberError::Ok;
}

bool Pair(const Data::Node* n, int (&v)[2]) {
	return n != nullptr && n->kind == Data::Node::Kind::List && n->items.size() == 2 && Int(&n->items[0], v[0]) && Int(&n->items[1], v[1]);
}

std::vector<std::string> Strings(const Data::Node* n) {
	std::vector<std::string> out;
	if (n == nullptr || n->kind != Data::Node::Kind::List) return out;
	for (const Data::Node& i : n->items) out.push_back(Text(&i));
	return out;
}

// bytes of a full mip chain (each level halves, down to 1 x 1), times the slices
uint64_t MipBytes(int w, int h, int bytesPerTexel, int slices, bool mips) {
	uint64_t sum = 0;
	for (;;) {
		sum += static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * static_cast<uint64_t>(bytesPerTexel);
		if (!mips || (w == 1 && h == 1)) break;
		w = std::max(1, w / 2);     // DESIGN: GL's level size rule
		h = std::max(1, h / 2);
	}
	return sum * static_cast<uint64_t>(slices);
}

void Sampling(GLenum target, GLenum wrap, bool mips) {
	glTexParameteri(target, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
}

// one array of RGBA8 slices from the files; every file the same size unless `allowSmaller` (the edge normal tiles)
bool MakeArray(const std::vector<std::string>& files, GLenum wrap, int side, bool allowSmaller, uint32_t& tex, uint64_t& bytes,
               std::string& why) {
	std::vector<CBitmap> bmps(files.size());
	int w = side, h = side;
	for (size_t i = 0; i < files.size(); ++i) {
		if (!bmps[i].Load(MAP_DIR + files[i], 1.0f, RGBA)) { why = "cannot load " + files[i]; return false; }
		if (w <= 0) { w = bmps[i].xsize; h = bmps[i].ysize; }
		const bool fits = allowSmaller ? (bmps[i].xsize <= w && bmps[i].ysize <= h) : (bmps[i].xsize == w && bmps[i].ysize == h);
		if (!fits) { why = "size of " + files[i] + " differs from the first"; return false; }
		if (bmps[i].xsize != w || bmps[i].ysize != h) {
			// The shader addresses the whole slice. A partial upload would sample uninitialised
			// texels at the edge, also contaminating the mip chain.
			bmps[i] = bmps[i].CreateRescaled(w, h);
		}
	}
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
	glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, static_cast<GLsizei>(files.size()), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	for (size_t i = 0; i < files.size(); ++i)
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(i), bmps[i].xsize, bmps[i].ysize, 1, GL_RGBA, GL_UNSIGNED_BYTE,
		                bmps[i].GetRawMem());
	glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
	Sampling(GL_TEXTURE_2D_ARRAY, wrap, true);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	bytes += MipBytes(w, h, RGBA, static_cast<int>(files.size()), true);
	return true;
}

// one 2D texture; an empty name gives a black 1 x 1 (a map with four strata or fewer has no second mask)
bool Make2D(const std::string& file, int channels, GLenum wrap, bool mips, uint32_t& tex, uint64_t& bytes, std::string& why) {
	CBitmap bmp;
	const uint8_t black[RGBA] = {0, 0, 0, 0};
	int w = 1, h = 1;
	const uint8_t* data = black;
	if (!file.empty()) {
		const bool ok = (channels == 1) ? bmp.LoadGrayscale(MAP_DIR + file) : bmp.Load(MAP_DIR + file, 1.0f, RGBA);
		if (!ok) { why = "cannot load " + file; return false; }
		w = bmp.xsize;
		h = bmp.ysize;
		data = bmp.GetRawMem();
	}
	const bool grey = (channels == 1) && !file.empty();
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, grey ? GL_R8 : GL_RGBA8, w, h, 0, grey ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, data);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);     // DESIGN: GL's default
	if (mips) glGenerateMipmap(GL_TEXTURE_2D);
	Sampling(GL_TEXTURE_2D, wrap, mips);
	glBindTexture(GL_TEXTURE_2D, 0);
	bytes += MipBytes(w, h, grey ? 1 : RGBA, 1, mips);
	return true;
}

} // namespace

bool ReadStack(const std::string& stem, Stack& out, std::string& why) {
	why.clear();
	CFileHandler file(MAP_DIR + stem + "_stack.json", SPRING_VFS_ZIP);
	std::string text, error;
	if (!file.FileExists()) return false;     // no stack: the map draws as before
	Data::Node root;
	if (!file.LoadStringData(text) || !Data::ReadObject(text, root, error)) { why = "json: " + error; return false; }
	const Data::Node* layers = root.Find("layers");
	if (layers == nullptr || layers->kind != Data::Node::Kind::List || layers->items.empty()) { why = "no layers"; return false; }
	if (static_cast<int>(layers->items.size()) > MAX_LAYERS) { why = "more than 9 layers"; return false; }
	for (const Data::Node& n : layers->items) {
		Layer l;
		l.rule = Text(n.Find("rule"));
		l.file = Text(n.Find("file"));
		l.normal = Text(n.Find("normal"));
		if (!Num(n.Find("tile"), l.tile) || l.tile <= 0.0f || !Num(n.Find("bump"), l.bump) || l.file.empty() || l.normal.empty()) {
			why = "layer " + l.rule + ": file, normal, tile or bump missing";
			return false;
		}
		if (n.Find("mask") != nullptr && (!Int(n.Find("mask"), l.mask) || !Int(n.Find("channel"), l.channel))) { why = "layer mask"; return false; }
		out.layers.push_back(l);
	}
	out.masks = Strings(root.Find("masks"));
	out.normals = Strings(root.Find("normals"));
	if (out.masks.empty() || static_cast<int>(out.masks.size()) > MAX_MASKS) { why = "masks: one or two"; return false; }
	if (!Pair(root.Find("mask_size"), out.maskSize) || !Pair(root.Find("normal_tiles"), out.normalTiles) ||
	    !Int(root.Find("normal_tile_size"), out.normalTileSize) || !HasNormalGrid(out)) {
		why = "mask_size, normals, normal_tiles or normal_tile_size";
		return false;
	}
	if (!Num(root.Find("second_scale"), out.secondScale) || out.secondScale <= 0.0f) out.secondScale = 1.0f;     // DESIGN: one scale when absent
	if (const Data::Node* top = root.Find("top"); top != nullptr && top->kind == Data::Node::Kind::Object) {
		out.top = Text(top->Find("file"));
		if (!Num(top->Find("tile"), out.topTile) || !Num(top->Find("strength"), out.topStrength)) out.top.clear();
	}
	if (const Data::Node* top = root.Find("top"); top != nullptr && top->kind == Data::Node::Kind::Object)
		out.topMode = (Text(top->Find("mode")) == "alpha") ? 1 : 0;
	if (out.top.empty()) out.topTile = 0.0f;     // DESIGN: the shader's "no top layer"
	out.water = Text(root.Find("water"));
	Pair(root.Find("water_size"), out.waterSize);
	// the shader: a "shader" object { vert, frag } in the json names other archive paths; else the fixed ones
	out.vertPath = SHADER_VERT;
	out.fragPath = SHADER_FRAG;
	if (const Data::Node* sh = root.Find("shader"); sh != nullptr && sh->kind == Data::Node::Kind::Object) {
		if (!Text(sh->Find("vert")).empty()) out.vertPath = Text(sh->Find("vert"));
		if (!Text(sh->Find("frag")).empty()) out.fragPath = Text(sh->Find("frag"));
	}
	return true;
}

bool LoadTextures(const Stack& s, Textures& t, std::string& why) {
	std::vector<std::string> albedo, normal;
	for (const Layer& l : s.layers) {
		albedo.push_back(l.file);
		normal.push_back(l.normal);
	}
	const bool ok = MakeArray(albedo, GL_REPEAT, 0, false, t.layers, t.layerBytes, why) &&
	                MakeArray(normal, GL_REPEAT, 0, false, t.normals, t.layerBytes, why) &&
	                Make2D(s.masks[0], RGBA, GL_CLAMP_TO_EDGE, false, t.masks[0], t.maskBytes, why) &&
	                Make2D(s.masks.size() > 1 ? s.masks[1] : std::string(), RGBA, GL_CLAMP_TO_EDGE, false, t.masks[1], t.maskBytes, why) &&
	                (s.top.empty() || Make2D(s.top, RGBA, GL_REPEAT, true, t.top, t.layerBytes, why)) &&
	                MakeArray(s.normals, GL_CLAMP_TO_EDGE, s.normalTileSize, true, t.mapNormal, t.normalBytes, why) &&
	                (s.water.empty() || Make2D(s.water, 1, GL_CLAMP_TO_EDGE, false, t.water, t.waterBytes, why));
	if (!ok) FreeTextures(t);
	return ok;
}

bool BakeSun(const Stack& s, const Textures& t, const float (&sun)[3], float (&low)[MAX_LAYERS], float (&span)[MAX_LAYERS], std::string& why) {
	std::vector<CBitmap> colours(s.layers.size());
	for (size_t k = 0; k < s.layers.size(); ++k) {
		CBitmap normal;
		if (!colours[k].Load(MAP_DIR + s.layers[k].file, 1.0f, RGBA) || !normal.Load(MAP_DIR + s.layers[k].normal, 1.0f, RGBA)) { why = "cannot load layer " + s.layers[k].rule; return false; }
		if (colours[k].xsize != normal.xsize || colours[k].ysize != normal.ysize) { why = "colour and normal of " + s.layers[k].rule + " differ in size"; return false; }
		const auto r = Core::DrawHost::SunRelief::Bake(colours[k].GetRawMem(), normal.GetRawMem(), static_cast<size_t>(normal.xsize) * normal.ysize, sun);
		low[k] = r.low;
		span[k] = r.span;
	}
	glBindTexture(GL_TEXTURE_2D_ARRAY, t.layers);
	for (size_t k = 0; k < colours.size(); ++k)
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(k), colours[k].xsize, colours[k].ysize, 1, GL_RGBA, GL_UNSIGNED_BYTE, colours[k].GetRawMem());
	glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	return true;
}

void FreeTextures(Textures& t) {
	const uint32_t ids[] = {t.layers, t.normals, t.masks[0], t.masks[1], t.top, t.mapNormal, t.water};
	for (const uint32_t id : ids)
		if (id != 0) glDeleteTextures(1, &id);
	t = Textures{};
}

void BindTextures(const Textures& t, bool bind) {
	const struct { int unit; GLenum target; uint32_t id; } units[] = {
		{UNIT_LAYER, GL_TEXTURE_2D_ARRAY, t.layers}, {UNIT_NORMAL, GL_TEXTURE_2D_ARRAY, t.normals},
		{UNIT_MASK0, GL_TEXTURE_2D, t.masks[0]}, {UNIT_MASK1, GL_TEXTURE_2D, t.masks[1]}, {UNIT_TOP, GL_TEXTURE_2D, t.top},
		{UNIT_MAPNRM, GL_TEXTURE_2D_ARRAY, t.mapNormal}, {UNIT_WATER, GL_TEXTURE_2D, t.water}};
	for (const auto& u : units) {
		glActiveTexture(GL_TEXTURE0 + u.unit);
		glBindTexture(u.target, bind ? u.id : 0);
	}
	glActiveTexture(GL_TEXTURE0);
}

} // namespace TerrainStack
} // namespace KT1
