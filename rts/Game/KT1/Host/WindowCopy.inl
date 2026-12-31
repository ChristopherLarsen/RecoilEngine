/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Included by AsyncView.cpp inside the Windows host. Copies and reads of a window with anti-aliasing: glCopyTexSubImage2D and
// glReadPixels refuse one, so its samples are resolved by a blit first. Framebuffer objects are not shared between contexts: each
// context has its own instance.
namespace WindowCopy {
// a blit obeys the scissor test and needs the framebuffer bindings
struct Bindings {
	GLint read = 0, draw = 0;
	GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
	Bindings() {
		glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
		glDisable(GL_SCISSOR_TEST);
	}
	~Bindings() {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
		if (scissor) glEnable(GL_SCISSOR_TEST);
	}
	Bindings(const Bindings&) = delete;
	Bindings& operator=(const Bindings&) = delete;
};

// Diagnostics: pixels of the bound read framebuffer. Several samples are resolved into a small buffer first.
struct PixelReader {
	GLuint fbo = 0, color = 0;
	int width = 0, height = 0;
	void Read(int x, int y, int w, int h, int samples, void* out) {
		if (samples == 0) { glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out); return; }
		Bindings bindings;
		if (!fbo) {
			glGenFramebuffers(1, &fbo);
			glGenRenderbuffers(1, &color);
		}
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
		if (w > width || h > height) {
			width = std::max(w, width); height = std::max(h, height);
			glBindRenderbuffer(GL_RENDERBUFFER, color);
			glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
			glBindRenderbuffer(GL_RENDERBUFFER, 0);
			glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
		}
		glBlitFramebuffer(x, y, x+w, y+h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out);
	}
	void Destroy() {
		if (!fbo) return;
		glDeleteFramebuffers(1, &fbo);
		glDeleteRenderbuffers(1, &color);
		fbo = color = 0; width = height = 0;
	}
};

struct Resolver {
	GLuint color = 0, depth = 0;
	GLenum depthFormat = 0;
	PixelReader reader;
	void Attach(GLuint tex, bool isDepth) {
		GLuint& fbo = isDepth ? depth : color;
		const bool fresh = !fbo;
		if (fresh) glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
		if (!isDepth) {
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
			return;
		}
		if (fresh) glDrawBuffer(GL_NONE);
		const bool stencil = depthFormat == GL_DEPTH24_STENCIL8 || depthFormat == GL_DEPTH32F_STENCIL8;
		glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
		glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, tex, 0);
	}
	// from the bound read framebuffer
	void Copy(GLuint tex, bool isDepth, int w, int h) {
		Bindings bindings;
		Attach(tex, isDepth);
		glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, isDepth ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT, GL_NEAREST);
	}
	// A depth blit needs the window's own depth format, which the driver does not name: the first one it accepts is kept.
	bool FitDepth(GLuint tex, int w, int h) {
		struct Kind { GLenum internal, format, type; };
		static constexpr Kind kinds[] = {
			{GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8},
			{GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV},
			{GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT},
			{GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT},
		};
		for (int i = 0; i < 64 && glGetError() != GL_NO_ERROR; ++i) {}   // only this blit is asked about
		for (const Kind& kind: kinds) {
			depthFormat = kind.internal;
			glBindTexture(GL_TEXTURE_2D, tex);
			glTexImage2D(GL_TEXTURE_2D, 0, kind.internal, w, h, 0, kind.format, kind.type, nullptr);
			Copy(tex, true, w, h);
			if (glGetError() == GL_NO_ERROR) return true;
		}
		depthFormat = 0;
		return false;
	}
	void Destroy() {
		if (color) glDeleteFramebuffers(1, &color);
		if (depth) glDeleteFramebuffers(1, &depth);
		color = depth = 0;
		reader.Destroy();
	}
};
}
