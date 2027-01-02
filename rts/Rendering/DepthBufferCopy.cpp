#include "DepthBufferCopy.h"

#include <array>
#include <cassert>
#include <string>

#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GL/FBO.h"
#include "Rendering/GL/SceneTarget.h"

std::unique_ptr<DepthBufferCopy> depthBufferCopy = nullptr;

DepthBufferCopy::DepthBufferCopy()
	: CEventClient("[DepthBufferCopy]", 012345, false)
	, depthFormat(CGlobalRendering::DepthBitsToFormat(globalRendering->supportDepthBufferBitDepth))
{
	eventHandler.AddClient(this);
	ViewResize();
}

DepthBufferCopy::~DepthBufferCopy()
{
	assert(consumersCount[false] == 0);
	assert(consumersCount[true ] == 0);

	eventHandler.RemoveClient(this);
	autoLinkedEvents.clear();
}

void DepthBufferCopy::Init()
{
	depthBufferCopy = std::make_unique<DepthBufferCopy>();
}

void DepthBufferCopy::Kill()
{
	depthBufferCopy = nullptr;
}

void DepthBufferCopy::AddConsumer(bool ms)
{
	if (consumersCount[ms] == 0)
		CreateTextureAndFBO(ms);

	consumersCount[ms]++;
}

void DepthBufferCopy::DelConsumer(bool ms)
{
	consumersCount[ms]--;

	if (consumersCount[ms] == 0)
		DestroyTextureAndFBO(ms);
}

void DepthBufferCopy::ViewResize()
{
	const std::array<int, 4> r = sceneTarget.DrawRect();
	madeSize = { r[2], r[3] };
	for (size_t ms = 0; ms < depthFBOs.size(); ++ms) {
		if (consumersCount[ms] == 0)
			continue;

		RecreateTextureAndFBO(static_cast<bool>(ms));
	}
}

bool DepthBufferCopy::IsValid(bool ms) const {
	const auto& depthFBO = depthFBOs[ms];
	return depthFBO && depthFBO->IsValid() && depthTextures[ms] > 0;
}

void DepthBufferCopy::MakeDepthBufferCopy()
{
	if (consumersCount[false] == 0 && consumersCount[true] == 0)
		return;

	if (const int32_t copyFormat = sceneTarget.GetDepthCopyFormat(); copyFormat != depthFormat) {
		depthFormat = copyFormat;
		ViewResize();
	}

	const std::array<int, 4> r = sceneTarget.DrawRect();
	if (madeSize != std::array<int, 2>{ r[2], r[3] }) // KT1SceneShare changed
		ViewResize();

	const bool check = sceneTarget.IsSmall() && !copyChecked;
	if (check)
		while (glGetError() != GL_NO_ERROR) {}

	const std::array<int, 4> srcScreenRect = { r[0], r[1], r[0] + r[2], r[1] + r[3] };
	const std::array<int, 4> dstScreenRect = { 0, 0, r[2], r[3] };

	/*
	for (size_t ms = 0; ms < depthFBOs.size(); ++ms) {
		if (references[ms].empty())
			continue;

		FBO::Blit(-1, depthFBOs[ms]->GetId(), srcScreenRect, dstScreenRect, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	}
	*/
	if (consumersCount[true ] > 0)
		FBO::Blit(      -1, depthFBOs[true ]->GetId(), srcScreenRect, dstScreenRect, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

	if (consumersCount[false] > 0) {
		const auto srcFboID = depthFBOs[true] ? depthFBOs[true]->GetId() : -1;
		FBO::Blit(srcFboID, depthFBOs[false]->GetId(), srcScreenRect, dstScreenRect, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	}

	if (check) {
		copyChecked = true;
		if (const GLenum err = glGetError(); err != GL_NO_ERROR)
			sceneTarget.RefuseSmall("the card does not copy the ground's depth (GL error " + std::to_string(err) + ")");
		else
			LOG("[DepthBufferCopy] depth copied out of the smaller picture, %dx%d", r[2], r[3]);
	}
}

void DepthBufferCopy::DestroyTextureAndFBO(bool ms)
{
	auto& depthFBO = depthFBOs[ms];
	auto& depthTexture = depthTextures[ms];

	assert(depthFBO);
	if (depthFBO) {
		if (depthFBO->IsValid()) {
			depthFBO->Bind();
			depthFBO->DetachAll();
			depthFBO->Unbind();
		}
		depthFBO->Kill();
		depthFBO = nullptr;
	}

	assert(depthTexture);
	if (depthTexture) {
		glDeleteTextures(1, &depthTexture);
		depthTexture = 0u;
	}
}

void DepthBufferCopy::CreateTextureAndFBO(bool ms)
{
	auto& depthTexture = depthTextures[ms];
	auto& depthFBO     = depthFBOs[ms];
	const auto target = ms ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

	assert(depthTexture == 0);
	glGenTextures(1, &depthTexture);
	copyChecked = false;

	glEnable(target);
	glBindTexture(target, depthTexture);

	glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(target, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
	glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
	glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
	glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_NONE);

	if (target == GL_TEXTURE_2D)
		glTexImage2D(target, 0, depthFormat, madeSize[0], madeSize[1], 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	else
		glTexImage2DMultisample(target, globalRendering->msaaLevel, depthFormat, madeSize[0], madeSize[1], GL_TRUE);

	glBindTexture(target, 0);
	glDisable(target);

	assert(depthFBO == nullptr);
	depthFBO = std::make_unique<FBO>(true);
	depthFBO->Init(false);

	depthFBO->Bind();
	depthFBO->AttachTexture(depthTexture, target, GL_DEPTH_ATTACHMENT);
	glDrawBuffer(GL_NONE);
	depthFBO->CheckStatus(ms ? "DEPTH-BUFFER-COPY-FBO-MULTISAMPLED" : "DEPTH-BUFFER-COPY-FBO");
	depthFBO->Unbind();
}
