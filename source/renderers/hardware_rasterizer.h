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

//--- External Includes ---
#include <glad/gl.h>

//--- Framework Includes ---
#include <renderer.h>

namespace gfx
{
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

		void CreateGLContext();
		void DestroyGLContext();
		void SwapBuffers() const;

		GLuint CompileShader(GLenum type, const std::string& source) const;
		GLuint CreateShaderProgram
		(
			const std::string& vertex_source,
			const std::string& fragment_source
		) const;
		static std::string LoadShaderFile(const std::string& path);
	};
} //namespace gfx
#endif //HARDWARE_RASTERIZER_HEADER
