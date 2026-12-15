//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#ifndef HARDWARE_RASTERIZER_HEADER
#define HARDWARE_RASTERIZER_HEADER

//--- Standard Includes ---
#include <string>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

//--- External Includes ---
#include <glad/gl.h>

//--- Framework Includes ---
#include <renderer.h>
#include <gpu_material_data.h>

namespace gfx
{
	struct GpuTexture final
	{
		GLuint id {0};
	};

	struct GpuMesh final
	{
		GLuint vao {0};
		GLuint vbo {0};
		GLuint ibo {0};
		GLsizei index_count {0};
	};

	struct GpuVertex final
	{
		std::array<float, 3> position {};
		std::array<float, 3> color {};
		std::array<float, 2> tex_coord {};
		std::array<float, 3> normal {};
		std::array<float, 3> tangent {};
		std::array<float, 3> bitangent {};
	};

	//--- Hardware Rasterizer ---
	class HardwareRasterizer final : public Renderer
	{
	public:
		//--- Construction / Destruction ---
		explicit HardwareRasterizer(Context* context);
		~HardwareRasterizer() override;

		HardwareRasterizer(const HardwareRasterizer&) = delete;
		HardwareRasterizer& operator=(const HardwareRasterizer&) = delete;
		HardwareRasterizer(HardwareRasterizer&&) = delete;
		HardwareRasterizer& operator=(HardwareRasterizer&&) = delete;

		//--- Public Functions ---
		void Render() override;

	private:
		void* gl_context_ {nullptr};
		GLuint shader_program_ {0};
		std::unordered_map<uint32_t, GpuMesh> mesh_cache_ {};
		const Scene* cached_scene_ {nullptr};
		std::unordered_map<uint32_t, GpuTexture> texture_cache_ {};
		float max_anisotropy_ {1.f};

		void CreateGLContext();
		void DestroyGLContext();
		void SwapBuffers() const;

		[[nodiscard]] GLuint CompileShader
		(GLenum type, const std::string& source) const;
		[[nodiscard]] GLuint CreateShaderProgram
		(
			const std::string& vertex_source,
			const std::string& fragment_source
		) const;
		static std::string LoadShaderFile(const std::string& path);

		static GpuMesh UploadMesh(const TriangleMesh& mesh);
		void DrawObject(const SceneObject& object, const Scene& scene);
		void UploadSceneToGpu(const Scene& scene);
		void ReleaseGpuResources();

		static GpuTexture UploadTexture(const Texture& texture);

		void SetMaterialUniforms(const Material& material);
	};
} //namespace gfx
#endif //HARDWARE_RASTERIZER_HEADER
