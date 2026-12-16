//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <hardware_rasterizer.h>
using namespace gfx;
#ifdef GFX_DEBUG
namespace
{
	// The driver calls this for every error, warning and performance hint it has
	// to report, instead of us polling glGetError() after each call ourselves.
	void GLAD_API_PTR GLDebugCallback
	(
		const GLenum source,
		const GLenum type,
		GLuint id,
		const GLenum severity,
		GLsizei /*length*/,
		const GLchar* message,
		const void* user_param
	)
	{
		const auto* ctx = static_cast<const Context*>(user_param);
		if (!ctx || !ctx->logger) return;

		const char* source_text = "Other";
		switch (source)
		{
		case GL_DEBUG_SOURCE_API: source_text = "API";
			break;
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM: source_text = "WindowSystem";
			break;
		case GL_DEBUG_SOURCE_SHADER_COMPILER: source_text = "Shader";
			break;
		case GL_DEBUG_SOURCE_THIRD_PARTY: source_text = "ThirdParty";
			break;
		case GL_DEBUG_SOURCE_APPLICATION: source_text = "Application";
			break;
		default: break;
		}

		const char* type_text = "Other";
		switch (type)
		{
		case GL_DEBUG_TYPE_ERROR: type_text = "Error";
			break;
		case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: type_text = "Deprecated";
			break;
		case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: type_text = "Undefined";
			break;
		case GL_DEBUG_TYPE_PORTABILITY: type_text = "Portability";
			break;
		case GL_DEBUG_TYPE_PERFORMANCE: type_text = "Performance";
			break;
		case GL_DEBUG_TYPE_MARKER: type_text = "Marker";
			break;
		default: break;
		}

		// Severity picks the log level, so errors stand out from hints.
		switch (severity)
		{
		case GL_DEBUG_SEVERITY_HIGH: ctx->logger->LogError
				("[GL] {} {} ({}): {}", source_text, type_text, id, message);
			break;
		case GL_DEBUG_SEVERITY_MEDIUM: ctx->logger->LogWarning
				("[GL] {} {} ({}): {}", source_text, type_text, id, message);
			break;
		default: ctx->logger->LogInfo
				("[GL] {} {} ({}): {}", source_text, type_text, id, message);
			break;
		}
	}
}
#endif

//=============================================================================
//Construction / Destruction
//=============================================================================
HardwareRasterizer::HardwareRasterizer(Context* const context)
	: Renderer(context)
{
	CreateGLContext();

	const int gl_version {gladLoaderLoadGL()};
	if (!gl_version)
	{
		context_->logger->LogCritical
			("[HW Rasterizer] Failed to load OpenGL functions via Glad");
		return;
	}

	context->logger->LogInfo
	(
		"[HW Rasterizer] OpenGL {}.{} initialized",
		GLAD_VERSION_MAJOR(gl_version),
		GLAD_VERSION_MINOR(gl_version)
	);
	context_->logger->LogInfo
	(
		"[HW Rasterizer] Renderer: {}",
		reinterpret_cast<const char*>(glGetString(GL_RENDERER))
	);

	#if defined(GFX_DEBUG)
	if (GLAD_GL_VERSION_4_3 || GLAD_GL_KHR_debug)
	{
		glEnable(GL_DEBUG_OUTPUT);
		glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
		glDebugMessageCallback(GLDebugCallback, context_);
		glDebugMessageControl
		(
			GL_DEBUG_SOURCE_API,
			GL_DONT_CARE,
			GL_DEBUG_SEVERITY_NOTIFICATION,
			0,
			nullptr,
			GL_FALSE
		);

		// Send one message of our own through the pipeline we just built. Output is
		// synchronous, so the callback runs before this returns: the line it logs is
		// proof of the whole path. No line in the log = debug output is not working.
		glDebugMessageInsert
		(
			GL_DEBUG_SOURCE_APPLICATION,
			GL_DEBUG_TYPE_OTHER,
			0,
			GL_DEBUG_SEVERITY_NOTIFICATION,
			-1,
			"GL debug output enabled"
		);
	}
	else
		context_->logger->LogWarning
		(
			"[HW Rasterizer] GL debug output unavailable "
			"(needs GL 4.3 or KHR_debug), GL errors will be silent."
		);
	#endif

	glEnable(GL_FRAMEBUFFER_SRGB);

	if (glClipControl)
		glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
	else
		context_->logger->LogWarning
		(
			"[HW Rasterizer] glClipControl unavailable (needs GL 4.5), depth range stays [-1,1]."
		);

	glEnable(GL_DEPTH_TEST);
	glClearDepth(0.0);
	glDepthFunc(GL_GREATER);

	glFrontFace(GL_CW);

	if (GLAD_GL_VERSION_4_6 || GLAD_GL_EXT_texture_filter_anisotropic)
		glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &max_anisotropy_);
	else
		context->logger->LogWarning
		(
			"[HW Rasterizer] Anisotropic filtering unavailable (needs GL 4.6 or EXT_texture_filtering_anisotropic), falling back to linear"
		);

	// Load and compile shaders.
	const std::string vert_source = LoadShaderFile
		("resources/shaders/scene.vert");
	const std::string frag_source = LoadShaderFile
		("resources/shaders/scene.frag");
	if (vert_source.empty() || frag_source.empty())
	{
		context_->logger->LogError("[HW Rasterizer] Failed to load shader files!");
		return;
	}
	shader_program_ = CreateShaderProgram(vert_source, frag_source);
	if (!shader_program_) return;
	UploadSceneToGpu(*context->scene_manager->GetActiveScene());
}

HardwareRasterizer::~HardwareRasterizer()
{
	ReleaseGpuResources();
	if (shader_program_)
		glDeleteProgram(shader_program_);
	gladLoaderUnloadGL();
	DestroyGLContext();
}

//=============================================================================
//Public Functions
//=============================================================================
void HardwareRasterizer::Render()
{
	assert(context_ && "Context not available");

	const auto& surface_info {context_->surface_info};
	glViewport
	(
		0,
		0,
		static_cast<GLsizei>(surface_info.width),
		static_cast<GLsizei>(surface_info.height)
	);

	const auto clear_color {ColorRgba {.19f, .21f, .26f}.ToLinear()};
	glClearColor(clear_color.r, clear_color.g, clear_color.b, 1.f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	if (!shader_program_)
	{
		SwapBuffers();
		return;
	}

	const auto scene {context_->scene_manager->GetActiveScene()};
	if (!scene)
	{
		SwapBuffers();
		return;
	}

	if (cached_scene_ != scene) UploadSceneToGpu(*scene);

	{
		GLenum min_filter {GL_NEAREST};
		GLenum mag_filter {GL_NEAREST};
		const FilterMode fm {context_->debug_params.filter_mode};
		if (fm == FilterMode::kLinear || fm == FilterMode::kAnisotropic)
		{
			min_filter = GL_LINEAR_MIPMAP_LINEAR;
			mag_filter = GL_LINEAR;
		}

		const float anisotropy {
			fm == FilterMode::kAnisotropic ? std::min(16.f, max_anisotropy_) : 1.f
		};

		for (auto& gpu_tex : texture_cache_ | std::views::values)
		{
			glBindTexture(GL_TEXTURE_2D, gpu_tex.id);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);

			if (max_anisotropy_ > 1.f)
				glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, anisotropy);
		}
		glBindTexture(GL_TEXTURE_2D, 0);
	}

	glUseProgram(shader_program_);

	const auto aspect_ratio {
		static_cast<float>(surface_info.width) / static_cast<float>(surface_info.
			height)
	};
	const auto tan_half_fov {
		std::tan
		(scene->camera.GetFovAngle() * std::numbers::pi_v<float> / 180.f / 2.f)
	};
	const auto& view {scene->camera.GetView().GetInverse()};
	const auto& projection {
		scene->camera.GetProjection(tan_half_fov, aspect_ratio)
	};
	Matrix view_proj {view * projection};
	const GLint vp_loc {
		glGetUniformLocation(shader_program_, "u_ViewProjection")
	};
	glUniformMatrix4fv(vp_loc, 1, GL_FALSE, &view_proj[0][0]);

	int light_count = 0;
	for (const Light& light : scene->lights_factory.GetAll())
	{
		if (light_count >= 8) break;
		if (light.type != LightType::kDirectional) continue;

		const std::string prefix {"u_Lights[" + std::to_string(light_count) + "]"};
		glUniform3f
		(
			glGetUniformLocation(shader_program_, (prefix + ".direction").c_str()),
			light.direction.x,
			light.direction.y,
			light.direction.z
		);
		glUniform3f
		(
			glGetUniformLocation(shader_program_, (prefix + ".color").c_str()),
			light.color.r,
			light.color.g,
			light.color.b
		);
		glUniform1f
		(
			glGetUniformLocation(shader_program_, (prefix + ".intensity").c_str()),
			light.intensity
		);
		++light_count;
	}
	glUniform1i
		(glGetUniformLocation(shader_program_, "u_LightCount"), light_count);

	const Vector4 cam_pos {scene->camera.GetPosition()};
	glUniform3f
	(
		glGetUniformLocation(shader_program_, "u_CameraPosition"),
		cam_pos.x,
		cam_pos.y,
		cam_pos.z
	);

	glUniform1i
	(
		glGetUniformLocation(shader_program_, "u_ToneMapOperator"),
		static_cast<int>(context_->debug_params.tone_map_operator)
	);

	const auto vis_mode {context_->debug_params.visualization_mode};
	glUniform1i
	(
		glGetUniformLocation(shader_program_, "u_VisualizationMode"),
		static_cast<int>(vis_mode)
	);
	const bool is_data_view {
		vis_mode == VisualizationMode::kNormals || vis_mode ==
		VisualizationMode::kDepth || vis_mode == VisualizationMode::kUv || vis_mode
		== VisualizationMode::kMetallicRoughness
	};
	if (is_data_view)
		glDisable(GL_FRAMEBUFFER_SRGB);

	for (const auto& object : scene->objects)
	{
		const auto& mat {scene->materials_factory.Get(object.material_index)};
		if (mat->GetAlphaMode() == AlphaMode::kBlend) continue;
		DrawObject(object, *scene);
	}

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);

	for (const auto& object : scene->objects)
	{
		const auto& mat {scene->materials_factory.Get(object.material_index)};
		if (mat->GetAlphaMode() != AlphaMode::kBlend) continue;
		DrawObject(object, *scene);
	}

	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);

	glUseProgram(0);

	if (is_data_view)
		glEnable(GL_FRAMEBUFFER_SRGB);

	SwapBuffers();
}

void HardwareRasterizer::CreateGLContext()
{
	assert(context_ && "Context not available");
	SDL_Window* window {context_->surface_info.sdl_window};
	assert(window && "no valid sdl_window");

	SDL_GLContext glContext {SDL_GL_CreateContext(window)};
	if (!glContext)
	{
		context_->logger->LogCritical
			("[HW Rasterizer] SDL_GL_CreateContext failed: {}", SDL_GetError());
		return;
	}

	if (!SDL_GL_MakeCurrent(window, glContext))
	{
		context_->logger->LogCritical
			("[HW Rasterizer] SDL_GL_MakeCurrent failed: {}", SDL_GetError());
		SDL_GL_DestroyContext(glContext);
		return;
	}
	gl_context_ = static_cast<void*>(gl_context_);
	context_->logger->LogInfo("[HW Rasterizer] GL context created (SDL)");
}

void HardwareRasterizer::DestroyGLContext()
{
	if (gl_context_)
	{
		SDL_GL_DestroyContext(static_cast<SDL_GLContext>(gl_context_));
		gl_context_ = nullptr;
	}
}

void HardwareRasterizer::SwapBuffers() const
{
	SDL_GL_SwapWindow(context_->surface_info.sdl_window);
}

GLuint HardwareRasterizer::CompileShader
(GLenum type, const std::string& source) const
{
	assert(context_ && "Context not available");
	const auto shader {glCreateShader(type)};
	const auto src {source.c_str()};
	glShaderSource(shader, 1, &src, nullptr);
	glCompileShader(shader);

	GLint success {0};
	glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
	if (!success)
	{
		std::array<char, 512> info_log {};
		glGetShaderInfoLog(shader, 512, nullptr, info_log.data());
		context_->logger->LogError
			("[HW Rasterizer] Shader compilation failed: {}", info_log.data());
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

GLuint HardwareRasterizer::CreateShaderProgram
(const std::string& vertex_source, const std::string& fragment_source) const
{
	assert(context_ && "Context not available");
	const GLuint vert = CompileShader(GL_VERTEX_SHADER, vertex_source);
	const GLuint frag = CompileShader(GL_FRAGMENT_SHADER, fragment_source);
	if (!vert || !frag)
	{
		if (vert)
			glDeleteShader(vert);
		if (frag)
			glDeleteShader(frag);
		return 0;
	}

	const GLuint program = glCreateProgram();
	glAttachShader(program, vert);
	glAttachShader(program, frag);
	glLinkProgram(program);

	glDeleteShader(vert);
	glDeleteShader(frag);

	GLint success = 0;
	glGetProgramiv(program, GL_LINK_STATUS, &success);
	if (!success)
	{
		std::array<char, 512> info_log {};
		glGetProgramInfoLog(program, 512, nullptr, info_log.data());
		context_->logger->LogError
			("[HW Rasterizer] Shader linking failed:\n{}", info_log.data());
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

std::string HardwareRasterizer::LoadShaderFile(const std::string& path)
{
	std::ifstream file {path};
	if (!file.is_open()) return {};
	std::stringstream ss {};
	ss << file.rdbuf();
	return ss.str();
}

GpuMesh HardwareRasterizer::UploadMesh(const TriangleMesh& mesh)
{
	GpuMesh gpu {};
	std::vector<GpuVertex> gpu_vertices {};
	gpu_vertices.reserve(mesh.vertices.size());
	for (const auto& vertex : mesh.vertices)
	{
		GpuVertex gv {};
		gv.position.at(0) = vertex.position.x;
		gv.position.at(1) = vertex.position.y;
		gv.position.at(2) = vertex.position.z;

		const Vector3 default_color {ColorRgba::White()};
		gv.color.at(0) = vertex.color.value_or(default_color).x;
		gv.color.at(1) = vertex.color.value_or(default_color).y;
		gv.color.at(2) = vertex.color.value_or(default_color).z;

		if (vertex.texture_coordinates.has_value())
		{
			gv.tex_coord.at(0) = vertex.texture_coordinates->x;
			gv.tex_coord.at(1) = vertex.texture_coordinates->y;
		}

		if (vertex.normal.has_value())
		{
			gv.normal.at(0) = vertex.normal->x;
			gv.normal.at(1) = vertex.normal->y;
			gv.normal.at(2) = vertex.normal->z;
		}

		if (vertex.tangent.has_value())
		{
			gv.tangent.at(0) = vertex.tangent->x;
			gv.tangent.at(1) = vertex.tangent->y;
			gv.tangent.at(2) = vertex.tangent->z;
		}

		if (vertex.bitangent.has_value())
		{
			gv.bitangent.at(0) = vertex.bitangent->x;
			gv.bitangent.at(1) = vertex.bitangent->y;
			gv.bitangent.at(2) = vertex.bitangent->z;
		}

		gpu_vertices.push_back(gv);
	}
	glGenVertexArrays(1, &gpu.vao);
	glGenBuffers(1, &gpu.vbo);
	glGenBuffers(1, &gpu.ibo);

	glBindVertexArray(gpu.vao);

	glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
	glBufferData
	(
		GL_ARRAY_BUFFER,
		static_cast<GLsizeiptr>(gpu_vertices.size() * sizeof(GpuVertex)),
		gpu_vertices.data(),
		GL_STATIC_DRAW
	);

	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
	glBufferData
	(
		GL_ELEMENT_ARRAY_BUFFER,
		static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)),
		mesh.indices.data(),
		GL_STATIC_DRAW
	);
	gpu.index_count = static_cast<GLsizei>(mesh.indices.size());

	constexpr GLsizei stride {sizeof(GpuVertex)};
	glEnableVertexAttribArray(0);
	glVertexAttribPointer
	(
		0,
		3,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, position))
	);

	glEnableVertexAttribArray(1);
	glVertexAttribPointer
	(
		1,
		3,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, color))
	);

	glEnableVertexAttribArray(2);
	glVertexAttribPointer
	(
		2,
		2,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, tex_coord))
	);

	glEnableVertexAttribArray(3);
	glVertexAttribPointer
	(
		3,
		3,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, normal))
	);
	glEnableVertexAttribArray(4);
	glVertexAttribPointer
	(
		4,
		3,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, tangent))
	);
	glEnableVertexAttribArray(5);
	glVertexAttribPointer
	(
		5,
		3,
		GL_FLOAT,
		GL_FALSE,
		stride,
		reinterpret_cast<void*>(offsetof(GpuVertex, bitangent))
	);

	glBindVertexArray(0);

	return gpu;
}

void HardwareRasterizer::DrawObject
(const SceneObject& object, const Scene& scene)
{
	const auto it {mesh_cache_.find(object.primitive_index)};
	if (it == mesh_cache_.end()) return;
	const GpuMesh& gpu_mesh {it->second};

	auto world {
		object.instance_transformation.value_or(Matrix::CreateIdentity())
	};
	const GLint world_loc {glGetUniformLocation(shader_program_, "u_World")};
	glUniformMatrix4fv(world_loc, 1, GL_FALSE, &world[0][0]);

	const auto& mat {*scene.materials_factory.Get(object.material_index)};
	SetMaterialUniforms(mat);

	glBindVertexArray(gpu_mesh.vao);
	const auto& mesh {
		*scene.primitives_factory.GetAs<TriangleMesh>(object.primitive_index)
	};
	if (mesh.cull_mode == CullMode::kNoCulling)
		glDisable(GL_CULL_FACE);
	else
	{
		glEnable(GL_CULL_FACE);
		glCullFace
			(mesh.cull_mode == CullMode::kFrontFaceCulling ? GL_FRONT : GL_BACK);
	}
	const GLenum mode {
		static_cast<GLenum>(mesh.primitive_topology ==
												PrimitiveTopology::kTriangleStrip
												? GL_TRIANGLE_STRIP
												: GL_TRIANGLES)
	};
	glDrawElements(mode, gpu_mesh.index_count, GL_UNSIGNED_INT, nullptr);
	glBindVertexArray(0);
}

void HardwareRasterizer::UploadSceneToGpu(const Scene& scene)
{
	ReleaseGpuResources();
	cached_scene_ = &scene;

	for (const auto& object : scene.objects)
	{
		if (mesh_cache_.contains(object.primitive_index)) continue;
		const auto& mesh {
			*scene.primitives_factory.GetAs<TriangleMesh>(object.primitive_index)
		};
		mesh_cache_[object.primitive_index] = UploadMesh(mesh);
	}

	const auto textures {scene.textures_factory.GetAll()};
	for (uint32_t i {0}; i < static_cast<uint32_t>(textures.size()); ++i)
		if (!texture_cache_.contains(i)) texture_cache_[i] = UploadTexture
			(textures[i]);

	context_->logger->LogInfo
	(
		"[HW Rasterizer] Uploaded {} meshes, {} textures to GPU",
		mesh_cache_.size(),
		texture_cache_.size()
	);
}

void HardwareRasterizer::ReleaseGpuResources()
{
	for (auto& gpu_mesh : mesh_cache_ | std::views::values)
	{
		if (gpu_mesh.vao)
			glDeleteVertexArrays(1, &gpu_mesh.vao);
		if (gpu_mesh.vbo)
			glDeleteBuffers(1, &gpu_mesh.vbo);
		if (gpu_mesh.ibo)
			glDeleteBuffers(1, &gpu_mesh.vbo);
	}
	mesh_cache_.clear();
	for (auto& gpu_tex : texture_cache_ | std::views::values)
		if (gpu_tex.id)
			glDeleteTextures(1, &gpu_tex.id);
	texture_cache_.clear();
	cached_scene_ = nullptr;
}

GpuTexture HardwareRasterizer::UploadTexture(const Texture& texture)
{
	GpuTexture gpu {};

	glGenTextures(1, &gpu.id);
	glBindTexture(GL_TEXTURE_2D, gpu.id);

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	const int w {texture.GetWidth()};
	const int h {texture.GetHeight()};
	const int channels {texture.GetChannels()};

	GLenum format {GL_RGBA};
	if (channels == 1) format = GL_RED;
	else if (channels == 2) format = GL_RG;
	else if (channels == 3) format = GL_RGB;

	const GLint internal_format {texture.IsSrgb() ? GL_SRGB8_ALPHA8 : GL_RGBA16F};

	glTexImage2D
	(
		GL_TEXTURE_2D,
		0,
		internal_format,
		w,
		h,
		0,
		format,
		GL_FLOAT,
		texture.GetData()
	);

	glGenerateMipmap(GL_TEXTURE_2D);

	glBindTexture(GL_TEXTURE_2D, 0);
	return gpu;
}

void HardwareRasterizer::SetMaterialUniforms(const Material& material)
{
	const GpuMaterialData data {ExtractMaterialData(&material)};

	glUniform4f
	(
		glGetUniformLocation(shader_program_, "u_AlbedoFactor"),
		data.albedo_factor.r,
		data.albedo_factor.g,
		data.albedo_factor.b,
		data.albedo_factor.a
	);
	glUniform1f
	(
		glGetUniformLocation(shader_program_, "u_MetallicFactor"),
		data.metallic_factor
	);
	glUniform1f
	(
		glGetUniformLocation(shader_program_, "u_RoughnessFactor"),
		data.roughness_factor
	);
	glUniform1f(glGetUniformLocation(shader_program_, "u_IOR"), data.ior);

	glUniform1i
	(
		glGetUniformLocation(shader_program_, "u_AlphaMode"),
		static_cast<int>(data.alpha_params.mode)
	);
	glUniform1f
	(
		glGetUniformLocation(shader_program_, "u_AlphaCutoff"),
		data.alpha_params.cutoff
	);

	uint32_t texture_flags {0};
	constexpr int slot_count {static_cast<int>(TextureSlot::kCount)};
	for (int i {0}; i < slot_count; ++i)
	{
		const int32_t index {data.textures[i]};
		if (index >= 0 && texture_cache_.contains(static_cast<uint32_t>(index)))
		{
			glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
			glBindTexture
				(GL_TEXTURE_2D, texture_cache_[static_cast<uint32_t>(index)].id);
			texture_flags |= 1u << i;
		}
	}
	glUniform1ui
		(glGetUniformLocation(shader_program_, "u_TextureFlags"), texture_flags);
}
