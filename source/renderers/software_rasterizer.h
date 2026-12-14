//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#ifndef SOFTWARE_RASTERIZER_HEADER
#define SOFTWARE_RASTERIZER_HEADER

//--- Standard Includes ---

//--- Framework Includes ---
#include <renderer.h>

namespace gfx
{
	//--- Software Rasterizer ---
	class SoftwareRasterizer final : public Renderer
	{
	public:
		//--- Construction / Destruction ---
		explicit SoftwareRasterizer(Context* context);
		~SoftwareRasterizer() override;


		SoftwareRasterizer(const SoftwareRasterizer&) = delete;
		SoftwareRasterizer& operator=(const SoftwareRasterizer&) = delete;
		SoftwareRasterizer(SoftwareRasterizer&&) = delete;
		SoftwareRasterizer& operator=(SoftwareRasterizer&&) = delete;

		//--- Public Functions ---
		void Render() override;

	private:
		std::vector<float> depth_buffer {};
		static constexpr float kClearDepth {0.f};

		Matrix inv_projection_ {};
		Matrix inv_view_ {};
		Vector3 camera_position_ {};

		[[nodiscard]] const Scene& GetScene() const
		{
			return *context_->scene_manager->GetActiveScene();
		}

		[[nodiscard]] const SceneObject& GetObject(const size_t index) const
		{
			return GetScene().objects.at(index);
		}

		[[nodiscard]] const SceneObject& GetObject(const RayHitRecord& hit) const
		{
			return GetObject(hit.object_index);
		}

		[[nodiscard]] const Primitive& GetPrimitive(const uint32_t index) const
		{
			return *GetScene().primitives_factory.Get(index);
		}

		[[nodiscard]] const Primitive& GetPrimitive(const RayHitRecord& hit) const
		{
			return GetPrimitive(GetObject(hit).primitive_index);
		}

		[[nodiscard]] const Material& GetMaterial(const uint32_t index) const
		{
			return *GetScene().materials_factory.Get(index);
		}

		[[nodiscard]] const Material& GetMaterial(const SceneObject& obj) const
		{
			return GetMaterial(obj.material_index);
		}

		[[nodiscard]] const Material& GetMaterial(const RayHitRecord& hit) const
		{
			return GetMaterial(GetObject(hit));
		}

		[[nodiscard]] uint32_t GetPixelIndex
		(const uint32_t screen_x, const uint32_t screen_y) const
		{
			return screen_x + context_->surface_info.width * screen_y;
		}

		void NdcToScreen(Vector4& ndc) const
		{
			ndc.x = (ndc.x + 1.f) / 2.f * static_cast<float>(context_->surface_info.
				width);
			ndc.y = (1.f - ndc.y) / 2.f * static_cast<float>(context_->surface_info.
				height);
		}

		static bool OutOfRange(const float value, const float min, const float max)
		{
			return value < min || value > max;
		}

		static bool NotInFrustum(const Vector4& ndc)
		{
			return OutOfRange(ndc.x, -1.f, 1.f) || OutOfRange
				(ndc.y, -1.f, 1.f) || OutOfRange(ndc.z, 0.f, 1.f);
		}

		void ClearFrame(const ColorRgba& background_color);

		void RasterizeObject
		(
			const Matrix& view,
			const Matrix& projection,
			const SceneObject& object,
			bool is_opaque_pass = true
		);

		void RasterizeMesh
		(
			const TriangleMesh& mesh_clone,
			uint32_t object_id,
			bool is_opaque_pass = true
		);

		void RasterizeTriangle
		(
			const Vertex& v0,
			const Vertex& v1,
			const Vertex& v2,
			CullMode cull_mode,
			uint32_t object_id,
			bool is_opaque_pass = true
		);

		static bool PointInTriangle
		(
			const Vertex& v0,
			const Vertex& v1,
			const Vertex& v2,
			const Vector2& point,
			CullMode cull_mode,
			RasterHitRecord& hit_record
		);

		static void TransformMesh
		(
			TriangleMesh& mesh,
			const Matrix& world_matrix,
			const Matrix& view_matrix,
			const Matrix& projection_matrix
		);

		void WriteColorToScreen(uint32_t pixel_index, const ColorRgba& color) const;

		void WriteColorToScreen
		(
			const uint32_t screen_x,
			const uint32_t screen_y,
			const ColorRgba& color
		) const { WriteColorToScreen(GetPixelIndex(screen_x, screen_y), color); }

		[[nodiscard]] std::optional<ColorRgba> ShadeFragment
		(ShadingInput& shading_input, uint32_t object_id) const;

		static void InterpolateAllAttributes
		(
			const Vertex& v0,
			const Vertex& v1,
			const Vertex& v2,
			const RasterHitRecord& hit_record,
			const std::optional<std::array<float, 3>>& vertex_depths,
			float inv_interpolated_depth_w,
			ShadingInput& shading_input
		);

		template<typename T>
		static T InterpolateAttribute
		(
			const std::array<T, 3>& attributes,
			const Vector2& barycentric_coordinates,
			const std::optional<std::array<float, 3>>& depths = {},
			float inv_interpolated_depth_w = 1.f
		);

		Vector3 GetWorldPositionFromDepth
		(
			float depth,
			uint32_t screen_x,
			uint32_t screen_y,
			const Matrix& inv_projection,
			const Matrix& inv_view
		) const;

		static ColorRgba CalculateRadiance
		(const Light& light, const Vector3& world_position);
	};
} //namespace gfx
#endif //SOFTWARE_RASTERIZER_HEADER
