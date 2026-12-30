/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Included by AsyncView.cpp inside the Windows host. Engine thread records GL
// submissions. Only immutable draw data and resources kept until SceneOpen
// are used on the worker. No CUnit, CCamera, shader manager or Lua references.
namespace Scene {
using Matrix = std::array<float,16>;
struct Range {
	GLint id = 0;
	GLint64 start = 0, size = 0;
	void Read(GLenum target, unsigned i) {
		const bool u = target == GL_UNIFORM_BUFFER;
		glGetIntegeri_v(u ? GL_UNIFORM_BUFFER_BINDING : GL_SHADER_STORAGE_BUFFER_BINDING,i,&id);
		glGetInteger64i_v(u ? GL_UNIFORM_BUFFER_START : GL_SHADER_STORAGE_BUFFER_START,i,&start);
		glGetInteger64i_v(u ? GL_UNIFORM_BUFFER_SIZE : GL_SHADER_STORAGE_BUFFER_SIZE,i,&size);
	}
	void Bind(GLenum target, unsigned i) const {
		if (id && size > 0) glBindBufferRange(target,i,id,start,size);
		else glBindBufferBase(target,i,id);
	}
};
struct Uniform {
	GLenum type;
	GLint input, output;
	bool integral;
};
struct Value { GLfloat f[16]{}; GLint i[4]{}; };
struct Pipeline {
	GLuint program = 0;
	GLint square = -1, eye = -1, color = 0, screenY = -1;
	std::vector<Uniform> vars;
	// Link a private instance of the driver's actual compiled shader. None
	// of the worker's uniforms can change the producer's shader cache.
	bool Clone(GLuint source) {
		GLint length = 0;
		glGetProgramiv(source,GL_PROGRAM_BINARY_LENGTH,&length);
		if (length <= 0) return false;
		std::vector<unsigned char> bytes(length);
		GLenum fmt = 0;
		glGetProgramBinary(source,length,&length,&fmt,bytes.data());
		program = glCreateProgram();
		glProgramBinary(program,fmt,bytes.data(),length);
		GLint ok = 0, n = 0;
		glGetProgramiv(program,GL_LINK_STATUS,&ok);
		if (!ok) { glDeleteProgram(program); program = 0; return false; }
		glGetProgramiv(source,GL_ACTIVE_UNIFORMS,&n);
		for (int k=0; k<n; ++k) {
			GLchar name[256] = {};
			GLenum type = 0;
			GLint size = 0;
			glGetActiveUniform(source,k,sizeof(name),nullptr,&size,&type,name);
			const GLint from = glGetUniformLocation(source,name);
			if (from < 0) continue; // uniform blocks and fixed-function state
			const GLint to = glGetUniformLocation(program,name);
			if (to < 0 || size < 1 || size > 256) return false;
			// KT1 terrain stack exposes one repeat distance and normal strength
			// per layer. Query each active location, including on the clone.
			if (size > 1) {
				std::string base(name);
				if (type != GL_FLOAT || base.size()<3 || base.substr(base.size()-3)!="[0]") return false;
				base.resize(base.size()-3);
				for (int j=0;j<size;++j) {
					const auto item = base+"["+std::to_string(j)+"]";
					const GLint a=glGetUniformLocation(source,item.c_str());
					const GLint b=glGetUniformLocation(program,item.c_str());
					if (a<0 || b<0) return false;
					vars.push_back({type,a,b,false});
				}
				continue;
			}
			if (std::strcmp(name,"texSquare")==0) square = to;
			if (std::strcmp(name,"kt1ScreenY")==0) screenY = to;
			if (std::strcmp(name,"cameraPos")==0 && type==GL_FLOAT_VEC3) eye = to;
			bool integral = false;
			switch (type) {
				case GL_INT: case GL_BOOL: case GL_INT_VEC2: case GL_SAMPLER_2D: case GL_SAMPLER_CUBE:
				case GL_SAMPLER_2D_ARRAY: case GL_SAMPLER_2D_SHADOW: integral = true; break;
				case GL_FLOAT: case GL_FLOAT_VEC2: case GL_FLOAT_VEC3: case GL_FLOAT_VEC4:
				case GL_FLOAT_MAT4: case GL_FLOAT_MAT3: break;
				default: LOG("[KT1Mesh] unsupported %s type=%x",name,type); return false;
			}
			vars.push_back({type,from,to,integral});
		}
		const GLint combined = glGetFragDataLocation(source,"fragData[5]");
		if (combined == 5) color = combined;
		return true;
	}
};
struct Material {
	const Pipeline* pipeline = nullptr;
	std::vector<Value> values;
	struct Texture { int unit; GLenum target; GLuint id; GLint sampler; };
	std::vector<Texture> textures;
	bool culling = false;
	GLint face = GL_BACK, winding = GL_CCW, depth = GL_LEQUAL;
	void Record(GLuint source, const Pipeline& pipe) {
		pipeline = &pipe;
		values.resize(pipe.vars.size());
		textures.clear();
		GLint active = 0;
		glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
		culling = glIsEnabled(GL_CULL_FACE);
		glGetIntegerv(GL_CULL_FACE_MODE,&face);
		glGetIntegerv(GL_FRONT_FACE,&winding);
		glGetIntegerv(GL_DEPTH_FUNC,&depth);
		for (size_t i=0; i<pipe.vars.size(); ++i) {
			const auto& u = pipe.vars[i];
			auto& v = values[i];
			if (u.integral) glGetUniformiv(source,u.input,v.i);
			else glGetUniformfv(source,u.input,v.f);
			if (u.type != GL_SAMPLER_2D && u.type != GL_SAMPLER_CUBE && u.type != GL_SAMPLER_2D_ARRAY && u.type != GL_SAMPLER_2D_SHADOW) continue;
			const bool cube = u.type == GL_SAMPLER_CUBE;
			const bool array = u.type == GL_SAMPLER_2D_ARRAY;
			glActiveTexture(GL_TEXTURE0+v.i[0]);
			GLint id=0, sampler=0;
			glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : array ? GL_TEXTURE_BINDING_2D_ARRAY : GL_TEXTURE_BINDING_2D,&id);
			glGetIntegerv(GL_SAMPLER_BINDING,&sampler);
			textures.push_back({v.i[0],GLenum(cube ? GL_TEXTURE_CUBE_MAP : array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D),GLuint(id),sampler});
		}
		glActiveTexture(active);
	}
	void Bind(bool mirrored) const {
		glUseProgram(pipeline->program);
		if (culling) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
		glCullFace(face); glFrontFace(winding); glDepthFunc(depth);
		for (const auto& t: textures) {
			glActiveTexture(GL_TEXTURE0+t.unit);
			glBindTexture(t.target,t.id);
			glBindSampler(t.unit,t.sampler);
		}
		for (size_t i=0; i<pipeline->vars.size(); ++i) {
			const auto& u = pipeline->vars[i];
			const auto& v = values[i];
			switch (u.type) {
				case GL_FLOAT: glUniform1fv(u.output,1,v.f); break;
				case GL_FLOAT_VEC2: glUniform2fv(u.output,1,v.f); break;
				case GL_FLOAT_VEC3: glUniform3fv(u.output,1,v.f); break;
				case GL_FLOAT_VEC4: glUniform4fv(u.output,1,v.f); break;
				case GL_FLOAT_MAT3: glUniformMatrix3fv(u.output,1,GL_FALSE,v.f); break;
				case GL_FLOAT_MAT4: glUniformMatrix4fv(u.output,1,GL_FALSE,v.f); break;
				case GL_INT_VEC2: glUniform2iv(u.output,1,v.i); break;
				default: glUniform1i(u.output,v.i[0]); break;
			}
		}
		if (mirrored && pipeline->screenY >= 0) glUniform1f(pipeline->screenY,-1.f);
	}
};
struct Patch {
	GLint vertices, indices, texture, square[2];
	GLsizei count;
};
struct Batch {
	Material material;
	std::vector<SDrawElementsIndirectCommand> draws;
	std::vector<SInstanceData> instances;
};
struct Frame {
	std::map<GLuint,Pipeline> programs;
	Material ground;
	Matrix view{}, proj{};
	Vec4 fog{}, clear{};
	float fogStart=0, fogEnd=0, density=0;
	Range ubo[2], ssbo[2];
	std::vector<Patch> patches;
	std::vector<Batch> models;
	size_t used = 0;
	int unitCount = 0;
	GLint vertices = 0, indices = 0;
	bool marks = false, failed = false, opaque = false, sealed = false;
	int invalid = 0;
	void Reset() {
		patches.clear(); used = 0; unitCount = 0;
		marks = failed = opaque = sealed = false;
	}
	bool Capture(Material& mat, GLuint source) {
		auto [it,added] = programs.try_emplace(source);
		auto& pipe = it->second;
		if (added && !pipe.Clone(source)) {
			LOG("[KT1Mesh] cannot snapshot program %u",source);
			if (pipe.program) glDeleteProgram(pipe.program);
			pipe.program = 0;
		}
		if (!pipe.program) { failed = true; ++invalid; return false; }
		mat.Record(source,pipe);
		return true;
	}
	void Clear() {
		for (const auto& kv: programs) if (kv.second.program) glDeleteProgram(kv.second.program);
		programs.clear();
	}
};

// Geometry, color target, instance stream and presentation-time UBO belong
// to this context. Source vertex/index buffers are only read until release.
struct Renderer {
	GLuint target=0, color=0, depth=0, vao[2]={}, buf[3]={};
	GLuint smooth=0, smoothColor=0;   // with anti-aliasing the scene is drawn here and resolved into target
	int width=0, height=0, multi=0;
	bool BindTarget(int w, int h, int samples) {
		if (!target) {
			glGenVertexArrays(2,vao);
			glGenBuffers(3,buf);
			glGenFramebuffers(1,&target);
			glGenTextures(1,&color);
			glGenRenderbuffers(1,&depth);
		}
		glBindFramebuffer(GL_FRAMEBUFFER,target);
		if (w!=width || h!=height || samples!=multi) {
			if (samples>0 && !smooth) {
				glGenFramebuffers(1,&smooth);
				glGenRenderbuffers(1,&smoothColor);
			}
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D,color);
			glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
			glBindRenderbuffer(GL_RENDERBUFFER,depth);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_DEPTH_COMPONENT24,w,h);
			glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,samples>0 ? 0 : depth);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
			if (samples>0) {
				glBindRenderbuffer(GL_RENDERBUFFER,smoothColor);
				glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_RGBA8,w,h);
				glBindFramebuffer(GL_FRAMEBUFFER,smooth);
				glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,smoothColor);
				glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
				if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
			}
			width=w; height=h; multi=samples;
		}
		if (samples>0) glBindFramebuffer(GL_FRAMEBUFFER,smooth);
		return true;
	}
	void Destroy() {
		if (!target) return;
		glDeleteFramebuffers(1,&target);
		if (smooth) { glDeleteFramebuffers(1,&smooth); glDeleteRenderbuffers(1,&smoothColor); }
		glDeleteTextures(1,&color);
		glDeleteRenderbuffers(1,&depth);
		glDeleteBuffers(3,buf);
		glDeleteVertexArrays(2,vao);
	}
	template<typename RestoreMarks>
	bool Draw(const Frame& f,int w,int h,int samples,float at,bool zeroOne, const Core::DrawHost::CameraView* move, RestoreMarks restoreMarks) {
		if (!BindTarget(w,h,samples)) return false;
		// A window is stored top row first, a buffer bottom row first, and the card's sample points do not turn with it: the
		// same edge covers other samples in each. Drawn upside down and turned by the resolve, both have the same picture.
		const bool mirrored = samples>0 && zeroOne;
		if (zeroOne) glClipControl(mirrored ? GL_UPPER_LEFT : GL_LOWER_LEFT,GL_ZERO_TO_ONE);
		glViewport(0,0,w,h);
		glDrawBuffer(GL_COLOR_ATTACHMENT0);
		glClearColor(f.clear[0],f.clear[1],f.clear[2],f.clear[3]);
		glEnable(GL_DEPTH_TEST);
		glDepthMask(GL_TRUE);
		glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
		glMatrixMode(GL_PROJECTION); glLoadMatrixf(move ? move->proj.data() : f.proj.data());
		glMatrixMode(GL_MODELVIEW);
		glLoadMatrixf(move ? move->view.data() : f.view.data());
		glFogfv(GL_FOG_COLOR,f.fog.data());
		glFogf(GL_FOG_START,f.fogStart); glFogf(GL_FOG_END,f.fogEnd); glFogf(GL_FOG_DENSITY,f.density);
		glBindVertexArray(vao[0]);
		glEnableVertexAttribArray(0);
		f.ground.Bind(mirrored);
		if (move && f.ground.pipeline->eye>=0)
			glUniform3fv(f.ground.pipeline->eye,1,move->eye.data());
		if (f.ground.pipeline->color==5) {
			const GLenum mrt[] = {GL_NONE,GL_NONE,GL_NONE,GL_NONE,GL_NONE,GL_COLOR_ATTACHMENT0};
			glDrawBuffers(6,mrt);
		}
		glActiveTexture(GL_TEXTURE0);
		for (const auto& p: f.patches) {
			glBindTexture(GL_TEXTURE_2D,p.texture);
			if (f.ground.pipeline->square>=0) glUniform2iv(f.ground.pipeline->square,1,p.square);
			glBindBuffer(GL_ARRAY_BUFFER,p.vertices);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,p.indices);
			glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,nullptr);
			glDrawElements(GL_TRIANGLES,p.count,GL_UNSIGNED_INT,nullptr);
		}
		glDrawBuffer(GL_COLOR_ATTACHMENT0);
		if (f.marks) restoreMarks();
		if (move) {
			// Preserve the entire source range. Patch only the player
			// transforms on a private buffer in the worker context.
			const auto& source=f.ubo[0];
			glBindBuffer(GL_COPY_READ_BUFFER,source.id);
			glBindBuffer(GL_COPY_WRITE_BUFFER,buf[2]);
			glBufferData(GL_COPY_WRITE_BUFFER,source.size,nullptr,GL_STREAM_DRAW);
			glCopyBufferSubData(GL_COPY_READ_BUFFER,GL_COPY_WRITE_BUFFER,source.start,0,source.size);
			auto patch=[](size_t offset,const Matrix& value) {
				glBufferSubData(GL_COPY_WRITE_BUFFER,offset,sizeof(Matrix),value.data());
			};
			patch(offsetof(UniformMatricesBuffer,cameraView),move->view);
			patch(offsetof(UniformMatricesBuffer,cameraProj),move->proj);
			patch(offsetof(UniformMatricesBuffer,cameraViewProj),move->vp);
			patch(offsetof(UniformMatricesBuffer,cameraViewInv),move->viewInv);
			patch(offsetof(UniformMatricesBuffer,cameraProjInv),move->projInv);
			patch(offsetof(UniformMatricesBuffer,cameraViewProjInv),move->vpInv);
			glBindBufferBase(GL_UNIFORM_BUFFER,0,buf[2]);
		} else f.ubo[0].Bind(GL_UNIFORM_BUFFER,0);
		// UniformParamsBuffer starts with a 16-byte header, then vec4 timeInfo.
		// Preserve every other byte, including the palette and lighting.
		const auto& params=f.ubo[1];
		glBindBuffer(GL_COPY_READ_BUFFER,params.id);
		glBindBuffer(GL_COPY_WRITE_BUFFER,buf[0]);
		glBufferData(GL_COPY_WRITE_BUFFER,params.size,nullptr,GL_STREAM_DRAW);
		glCopyBufferSubData(GL_COPY_READ_BUFFER,GL_COPY_WRITE_BUFFER,params.start,0,params.size);
		glBufferSubData(GL_COPY_WRITE_BUFFER,28,sizeof(float),&at);
		glBindBufferBase(GL_UNIFORM_BUFFER,1,buf[0]);
		for (int k=0; k<2; ++k) f.ssbo[k].Bind(GL_SHADER_STORAGE_BUFFER,k);
		glBindVertexArray(vao[1]);
		glBindBuffer(GL_ARRAY_BUFFER,f.vertices);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,f.indices);
		for (unsigned a=0;a<7;++a) glEnableVertexAttribArray(a);
		auto attr=[](int k,int n,size_t offset) {
			glVertexAttribPointer(k,n,GL_FLOAT,GL_FALSE,sizeof(SVertexData),reinterpret_cast<const void*>(offset));
		};
		attr(0,3,offsetof(SVertexData,pos));
		attr(1,3,offsetof(SVertexData,normal));
		attr(2,3,offsetof(SVertexData,sTangent));
		attr(3,3,offsetof(SVertexData,tTangent));
		attr(4,4,offsetof(SVertexData,texCoords));
		glVertexAttribIPointer(5,3,GL_UNSIGNED_INT,sizeof(SVertexData),reinterpret_cast<const void*>(offsetof(SVertexData,boneIDsLow)));
		glBindBuffer(GL_ARRAY_BUFFER,buf[1]);
		glVertexAttribIPointer(6,4,GL_UNSIGNED_INT,sizeof(SInstanceData),nullptr);
		glVertexAttribDivisor(6,1);
		for (size_t k=0; k<f.used; ++k) {
			const auto& b=f.models[k];
			b.material.Bind(mirrored);
			glBufferData(GL_ARRAY_BUFFER,b.instances.size()*sizeof(SInstanceData),b.instances.data(),GL_STREAM_DRAW);
			glMultiDrawElementsIndirect(GL_TRIANGLES,GL_UNSIGNED_INT,b.draws.data(),GLsizei(b.draws.size()),sizeof(SDrawElementsIndirectCommand));
		}
		if (multi>0) {
			glBindFramebuffer(GL_READ_FRAMEBUFFER,smooth);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER,target);
			glBlitFramebuffer(0,0,w,h,0,mirrored ? h : 0,w,mirrored ? 0 : h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
		}
		if (mirrored) glClipControl(GL_LOWER_LEFT,GL_ZERO_TO_ONE);
		glBindFramebuffer(GL_FRAMEBUFFER,0);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		for (int i=0;i<8;++i) glBindSampler(i,0);
		return true;
	}
};
}
