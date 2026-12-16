/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComLuaMapShadows.h"

#include "Rendering/GL/myGL.h"
#include "Rendering/ShadowHandler.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Log/ILog.h"
#include "Sim/Misc/GlobalSynced.h"

namespace SupComLuaMapShadows {
	static bool bound = false;
	static GLuint mapSizeOwner = 0; // TerrainStack handles both vec2 and vec4 in its hook

	// the inputs SMFVertProg reads, which the engine sets only on its own SMF shader: the heightmap on unit 1 (heightMapTex),
	// specularTexGen (1 / map size in elmos), mapSize (size, 1 / size) and mapHeights (current min, max); each only if declared
	static void MapInputs(Shader::IProgramObject* prog)
	{
		const GLuint id = prog->GetObjID();
		const GLint locHM = glGetUniformLocation(id, "heightMapTex");
		const GLint locTG = glGetUniformLocation(id, "specularTexGen");
		const GLint locMS = (id == mapSizeOwner) ? -1 : glGetUniformLocation(id, "mapSize");
		const GLint locMH = glGetUniformLocation(id, "mapHeights");
		const float sx = mapDims.mapx * SQUARE_SIZE, sz = mapDims.mapy * SQUARE_SIZE;
		if (locHM >= 0) {
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, readMap->GetHeightMapTexture());
			glActiveTexture(GL_TEXTURE0);
			glUniform1i(locHM, 1);
		}
		if (locTG >= 0) glUniform2f(locTG, 1.0f / sx, 1.0f / sz);
		if (locMS >= 0) glUniform4f(locMS, sx, sz, 1.0f / sx, 1.0f / sz);
		if (locMH >= 0) glUniform2f(locMH, readMap->GetCurrMinHeight(), readMap->GetCurrMaxHeight());
	}

	static Extra extraHook = nullptr; // KT1 hook: TerrainStack

	void SetExtra(Extra extra, unsigned program)
	{
		extraHook = extra;
		mapSizeOwner = (extra != nullptr) ? program : 0;
	}

	static void BindShadows(Shader::IProgramObject* prog);

	void Enable(Shader::IProgramObject* prog)
	{
		bound = false;
		if (prog == nullptr)
			return;
		MapInputs(prog);
		BindShadows(prog);
		if (extraHook != nullptr) extraHook(prog, true); // KT1 hook: TerrainStack
	}

	static void BindShadows(Shader::IProgramObject* prog)
	{
		if (!shadowHandler.ShadowsLoaded())
			return;

		const GLuint id = prog->GetObjID();
		const GLint locTex = glGetUniformLocation(id, "shadowTex");
		const GLint locCol = glGetUniformLocation(id, "shadowColorTex");
		const GLint locMat = glGetUniformLocation(id, "shadowMat");
		if (locTex < 0 && locCol < 0 && locMat < 0)
			return;

		// the program is in use (EnableRaw ran just before)
		shadowHandler.SetupShadowTexSampler(GL_TEXTURE4, false);
		glActiveTexture(GL_TEXTURE19);
		glBindTexture(GL_TEXTURE_2D, shadowHandler.GetColorTextureID());
		glActiveTexture(GL_TEXTURE0);

		if (locTex >= 0) glUniform1i(locTex, 4);
		if (locCol >= 0) glUniform1i(locCol, 19);
		if (locMat >= 0) glUniformMatrix4fv(locMat, 1, GL_FALSE, shadowHandler.GetShadowMatrixRaw());
		bound = true;
	}

	void Disable(Shader::IProgramObject* prog)
	{
		if (extraHook != nullptr && prog != nullptr) extraHook(prog, false); // KT1 hook: TerrainStack
		if (!bound)
			return;
		bound = false;
		shadowHandler.ResetShadowTexSampler(GL_TEXTURE4, false);
		glActiveTexture(GL_TEXTURE19);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}
}
