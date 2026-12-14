//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <hardware_rasterizer.h>
using namespace gfx;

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
}

HardwareRasterizer::~HardwareRasterizer()
{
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

	glClearColor(.19f, .21f, .26f, 1.f);
	glClear(GL_COLOR_BUFFER_BIT);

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

void HardwareRasterizer::SwapBuffers()
{
	SDL_GL_SwapWindow(context_->surface_info.sdl_window);
}
