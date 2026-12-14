//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <scenes.h>
#include <software_rasterizer.h>

#include <numeric>
using namespace gfx;

//=============================================================================
//Construction / Destruction
//=============================================================================
SoftwareRasterizer::SoftwareRasterizer(Context* const context)
	: Renderer(context)
{
}

SoftwareRasterizer::~SoftwareRasterizer() = default;

void SoftwareRasterizer::RasterizeObject
(
	const Matrix& view,
	const Matrix& projection,
	const SceneObject& object,
	const bool is_opaque_pass
)
{
	const auto& scene {GetScene()};
	const auto world {
		object.instance_transformation.has_value()
		? object.instance_transformation.value()
		: Matrix::CreateIdentity()
	};
	const auto mesh_clone {
		scene.Scene::primitives_factory.GetAs<TriangleMesh>
		(object.primitive_index)->CloneAs<TriangleMesh>()
	};
	TransformMesh(*mesh_clone, world, view, projection);
	RasterizeMesh(*mesh_clone, object.primitive_index, is_opaque_pass);
}

//=============================================================================
//Public Functions
//=============================================================================
void SoftwareRasterizer::Render()
{
	assert(context_ && "Context not available!");
	const auto& scene {GetScene()};
	ClearFrame(ColorRgba {.19f, .21f, .26f});

	const auto& camera {scene.camera};
	const auto aspect_ratio {
		static_cast<float>(context_->surface_info.width) / static_cast<float>(
			context_->surface_info.height)
	};
	const auto fov_angle {
		camera.GetFovAngle() * std::numbers::pi_v<float> / 180.f
	};
	const auto tan_half_fov {std::tanf(fov_angle * 0.5f)};
	const auto view {camera.GetView().GetInverse()};
	const auto projection {camera.GetProjection(tan_half_fov, aspect_ratio)};

	inv_projection_ = projection.GetInverse();
	inv_view_ = view.GetInverse();
	camera_position_ = Vector3 {camera.GetPosition()};

	const auto is_transparent {
		[this](const SceneObject& obj)
		{
			return GetMaterial(obj).GetAlphaMode() == AlphaMode::kBlend;
		}
	};
	std::vector<uint32_t> opaque_indices {};
	std::vector<uint32_t> transparent_indices {};
	for (size_t i = 0; i < scene.objects.size(); ++i)
	{
		if (is_transparent(scene.objects.at(i))) transparent_indices.push_back(i);
		else opaque_indices.push_back(i);
	}
	const auto sqrDistance {
		[this](const SceneObject& obj)
		{
			const auto translation {
				obj.instance_transformation.has_value()
				? obj.instance_transformation->GetTranslation()
				: Vector3 {}
			};
			return (translation - camera_position_).SqrMagnitude();
		}
	};
	std::sort
	(
		transparent_indices.begin(),
		transparent_indices.end(),
		[&sqrDistance, &scene](const uint32_t i, const uint32_t j)
		{
			return sqrDistance(scene.objects.at(i)) < sqrDistance
				(scene.objects.at(j));
		}
	);
	for (const auto& index : opaque_indices) RasterizeObject
		(view, projection, scene.objects.at(index), true);
	for (const auto& index : transparent_indices) RasterizeObject
		(view, projection, scene.objects.at(index), false);
	if (context_->debug_params.visualization_mode == VisualizationMode::kDepth)
		for (size_t i {0}; i < depth_buffer.size(); ++i)
			WriteColorToScreen
				(i, ColorRgba {std::clamp(depth_buffer.at(i) * 50.f, 0.f, 1.f)});
}

void SoftwareRasterizer::ClearFrame(const ColorRgba& background_color)
{
	std::fill_n
	(
		context_->surface_info.pixel_buffer,
		context_->surface_info.width * context_->surface_info.height,
		SDL_MapRGB
		(
			context_->surface_info.pixel_format_details,
			nullptr,
			static_cast<uint8_t>(background_color.r * 255.f),
			static_cast<uint8_t>(background_color.g * 255.f),
			static_cast<uint8_t>(background_color.b * 255.f)
		)
	);
	depth_buffer = std::vector
	(
		static_cast<size_t>(context_->surface_info.width) * static_cast<size_t>(
			context_->surface_info.height),
		kClearDepth
	);
}

void SoftwareRasterizer::RasterizeMesh
(const TriangleMesh& mesh_clone, uint32_t object_id, bool is_opaque_pass)
{
	const auto is_strip {
		mesh_clone.primitive_topology == PrimitiveTopology::kTriangleStrip
	};
	auto step {3};
	auto max {mesh_clone.indices.size()};
	if (is_strip)
	{
		step = 1;
		max -= 2;
	}
	for (size_t i {0}; i < max; i += step)
	{
		const auto i1 {is_strip && i % 2 == 1 ? i + 2 : i + 1};
		const auto i2 {is_strip && i % 2 == 1 ? i + 1 : i + 2};
		auto v0 {mesh_clone.vertices.at(mesh_clone.indices.at(i))};
		auto v1 {mesh_clone.vertices.at(mesh_clone.indices.at(i1))};
		auto v2 {mesh_clone.vertices.at(mesh_clone.indices.at(i2))};
		if (NotInFrustum(v0.position) || NotInFrustum(v1.position) || NotInFrustum
			(v2.position)) continue;
		NdcToScreen(v0.position);
		NdcToScreen(v1.position);
		NdcToScreen(v2.position);
		RasterizeTriangle
			(v0, v1, v2, mesh_clone.cull_mode, object_id, is_opaque_pass);
	}
}

void SoftwareRasterizer::RasterizeTriangle
(
	const Vertex& v0,
	const Vertex& v1,
	const Vertex& v2,
	const CullMode cull_mode,
	uint32_t object_id,
	bool is_opaque_pass
)
{
	const auto& surface_info = context_->surface_info;
	const auto x0 {static_cast<uint32_t>(v0.position.x)};
	const auto x1 {static_cast<uint32_t>(v1.position.x)};
	const auto x2 {static_cast<uint32_t>(v2.position.x)};
	const auto y0 {static_cast<uint32_t>(v0.position.y)};
	const auto y1 {static_cast<uint32_t>(v1.position.y)};
	const auto y2 {static_cast<uint32_t>(v2.position.y)};
	const auto min_x {std::min({x0, x1, x2, surface_info.width - 1})};
	const auto max_x {std::max({x0, x1, x2, 0u})};
	const auto min_y {std::min({y0, y1, y2, surface_info.height - 1})};
	const auto max_y {std::max({y0, y1, y2, 0u})};

	for (uint32_t screen_y {min_y}; screen_y < max_y + 1; ++screen_y)
		for (uint32_t screen_x {min_x}; screen_x < max_x + 1; ++screen_x)
		{
			// if (context_->debug_params.show_bounding_boxes)
			// {
			// 	WriteColorToScreen(screen_x, screen_y, ColorRgba {v0.position});
			// 	continue;
			// }
			Vector2 position {
				static_cast<float>(screen_x) + .5f,
				static_cast<float>(screen_y) + .5f
			};
			RasterHitRecord hit {};
			if (!PointInTriangle(v0, v1, v2, position, cull_mode, hit)) continue;
			assert
			(hit.barycentric_coordinates.has_value() && "no barycentric coordinates");
			const auto bary {hit.barycentric_coordinates.value()};
			const auto depth {
				InterpolateAttribute
				(std::array {v0.position.z, v1.position.z, v2.position.z}, bary)
			};
			if (depth < depth_buffer.at(GetPixelIndex(screen_x, screen_y))) continue;
			const std::optional<std::array<float, 3>> vertex_depths {
				{v0.position.w, v1.position.w, v2.position.w}
			};
			const auto inv_interpolated_depth_w {
				1.f / InterpolateAttribute
				(
					std::array {
						1.f / v0.position.w,
						1.f / v1.position.w,
						1.f / v2.position.w
					},
					bary
				)
			};
			ShadingInput shading_input {};
			InterpolateAllAttributes
			(
				v0,
				v1,
				v2,
				hit,
				vertex_depths,
				inv_interpolated_depth_w,
				shading_input
			);
			shading_input.world_position = GetWorldPositionFromDepth
				(depth, screen_x, screen_y, inv_projection_, inv_view_);
			shading_input.view_direction = (camera_position_ - shading_input.
				world_position).Normalized();
			// #define VIS_WORLD_POS
			#ifdef VIS_WORLD_POS
			const Vector3& vd {shading_input.view_direction}; ColorRgba debug_color {
				(vd.x + 1.f) * 0.5f,
				(vd.y + 1.f) * 0.5f,
				(vd.z + 1.f) * 0.5f
			}; debug_color.Clamp(); WriteColorToScreen
				(screen_x, screen_y, debug_color); continue;
			#endif
			auto color {ShadeFragment(shading_input, object_id)};
			if (!color.has_value()) continue;
			if (is_opaque_pass)
				depth_buffer.at(GetPixelIndex(screen_x, screen_y)) = depth;
			if (!is_opaque_pass && color->a < 1.f)
			{
				const auto existing {
					surface_info.pixel_buffer[GetPixelIndex(screen_x, screen_y)]
				};
				uint8_t dst_r {};
				uint8_t dst_g {};
				uint8_t dst_b {};
				SDL_GetRGB
				(
					existing,
					surface_info.pixel_format_details,
					nullptr,
					&dst_r,
					&dst_g,
					&dst_b
				);
				const float inv_a {1.f - color->a};
				// Blend in linear space: convert src and dst from sRGB to linear, blend, convert back.
				const ColorRgba src_lin {color->ToLinear()};
				const ColorRgba dst_lin {
					ColorRgba {
						static_cast<float>(dst_r) / 255.f,
						static_cast<float>(dst_g) / 255.f,
						static_cast<float>(dst_b) / 255.f
					}.ToLinear()
				};
				const ColorRgba blended {
					src_lin.r * color->a + dst_lin.r * inv_a,
					src_lin.g * color->a + dst_lin.g * inv_a,
					src_lin.b * color->a + dst_lin.b * inv_a
				};
				color = blended.ToSrgb();
			}
			color->Clamp();
			WriteColorToScreen(screen_x, screen_y, color.value());
		}
}

bool SoftwareRasterizer::PointInTriangle
(
	const Vertex& v0,
	const Vertex& v1,
	const Vertex& v2,
	const Vector2& point,
	const CullMode cull_mode,
	RasterHitRecord& hit_record
)
{
	const auto signed_area {
		Vector2::Cross(v1.position - v0.position, v2.position - v0.position)
	};
	if (cull_mode == CullMode::kBackFaceCulling && signed_area <= 0.f)
		return false;
	if (cull_mode == CullMode::kFrontFaceCulling && signed_area >= 0.f)
		return false;
	if (std::abs(signed_area) < 1e-4f) return false;

	const Vector2 p0 {v0.position};
	const Vector2 p1 {v1.position};
	const Vector2 p2 {v2.position};
	const auto c0 {Vector2::Cross(point - p0, p0 - p1)};
	const auto c1 {Vector2::Cross(point - p1, p1 - p2)};
	const auto c2 {Vector2::Cross(point - p2, p2 - p0)};
	hit_record.barycentric_coordinates = {c2 / signed_area, c0 / signed_area};
	return (signed_area > 0.f && c0 > 0.f && c1 > 0.f && c2 > 0.f) || (signed_area
		< 0.f && c0 < 0.f && c1 < 0.f && c2 < 0.f);
}

void SoftwareRasterizer::TransformMesh
(
	TriangleMesh& mesh,
	const Matrix& world_matrix,
	const Matrix& view_matrix,
	const Matrix& projection_matrix
)
{
	const auto wvp {world_matrix * view_matrix * projection_matrix};
	for (auto& vertex : mesh.vertices)
	{
		vertex.position = wvp.TransformPoint(vertex.position);
		vertex.position.x /= vertex.position.w;
		vertex.position.y /= vertex.position.w;
		vertex.position.z /= vertex.position.w;
		if (vertex.normal.has_value())
			vertex.normal = world_matrix.TransformNormal(vertex.normal.value());
		if (vertex.tangent.has_value())
			vertex.tangent = world_matrix.TransformVector
				(vertex.tangent.value()).Normalized();
		if (vertex.bitangent.has_value())
			vertex.bitangent = world_matrix.TransformVector
				(vertex.bitangent.value()).Normalized();
	}
}

void SoftwareRasterizer::WriteColorToScreen
(const uint32_t pixel_index, const ColorRgba& color) const
{
	assert(color.r >= 0.f && color.g >= 0.f && color.b >= 0.f);
	assert(color.r <= 1.f && color.g <= 1.f && color.b <= 1.f);
	context_->surface_info.pixel_buffer[pixel_index] = SDL_MapRGB
	(
		context_->surface_info.pixel_format_details,
		nullptr,
		static_cast<uint8_t>(color.r * 255.f),
		static_cast<uint8_t>(color.g * 255.f),
		static_cast<uint8_t>(color.b * 255.f)
	);
}

std::optional<ColorRgba> SoftwareRasterizer::ShadeFragment
(ShadingInput& shading_input, const uint32_t object_id) const
{
	const auto& mat {GetMaterial(GetObject(object_id).material_index)};
	const auto& surface {
		mat.GetSurfaceProperties(shading_input, GetScene().textures_factory)
	};
	if (surface.alpha_params.mode == AlphaMode::kMask && surface.albedo.a <
		surface.alpha_params.cutoff) return {};
	shading_input.world_normal = surface.shading_normal;
	switch (context_->debug_params.visualization_mode)
	{
	case VisualizationMode::kNormals:
	{
		return {
			{
				shading_input.world_normal.x * 0.5f + 0.5f,
				shading_input.world_normal.y * 0.5f + 0.5f,
				shading_input.world_normal.z * 0.5f + 0.5f
			}
		};
	}
	break;
	case VisualizationMode::kUv:
	{
		if (!shading_input.texture_coordinates.has_value())
			return ColorRgba::Black();
		return {
			{
				shading_input.texture_coordinates->x,
				shading_input.texture_coordinates->y,
				0.f
			}
		};
	}
	break;
	case VisualizationMode::kAlbedo: { return surface.albedo.ToSrgb(); }
	break;
	case VisualizationMode::kMetallicRoughness:
	{
		return ColorRgba {surface.metallic, surface.roughness, 0.f};
	}
	break;
	case VisualizationMode::kAo: { return ColorRgba {surface.occlusion}; }
	break;
	default:
	{
		if (dynamic_cast<const UnlitMaterial*>(&mat))
			return mat.Shade(shading_input, surface).Tonemap
				(context_->debug_params.tone_map_operator).ToSrgb();
		ColorRgba color {};
		for (const auto& light : GetScene().lights_factory.GetAll())
		{
			const auto dir_to_light {
				light.type == LightType::kDirectional
				? -light.direction
				: (light.origin - shading_input.world_position).Normalized()
			};
			const auto observed_area {
				std::max(Vector3::Dot(shading_input.world_normal, dir_to_light), 0.f)
			};
			const auto radiance {
				CalculateRadiance(light, shading_input.world_position)
			};
			shading_input.light_direction = dir_to_light;
			const auto brdf {mat.Shade(shading_input, surface)};
			color += radiance * observed_area * brdf;
		}
		color *= surface.occlusion;
		if (mat.GetAlphaMode() == AlphaMode::kBlend) color.a = surface.albedo.a;
		return color.Tonemap(context_->debug_params.tone_map_operator).ToSrgb();
	}
	break;
	}
}

void SoftwareRasterizer::InterpolateAllAttributes
(
	const Vertex& v0,
	const Vertex& v1,
	const Vertex& v2,
	const RasterHitRecord& hit_record,
	const std::optional<std::array<float, 3>>& vertex_depths,
	const float inv_interpolated_depth_w,
	ShadingInput& shading_input
)
{
	(void)inv_interpolated_depth_w;
	if (!hit_record.barycentric_coordinates.has_value()) return;
	const auto bary {hit_record.barycentric_coordinates.value()};
	shading_input.world_position = InterpolateAttribute
	(
		std::array {
			Vector3 {v0.position},
			Vector3 {v1.position},
			Vector3 {v2.position}
		},
		bary,
		vertex_depths,
		inv_interpolated_depth_w
	);
	if (v0.color.has_value() && v1.color.has_value() && v2.color.has_value())
		shading_input.color = InterpolateAttribute
		(
			std::array {v0.color.value(), v1.color.value(), v2.color.value(),},
			bary,
			vertex_depths,
			inv_interpolated_depth_w
		);
	if (v0.texture_coordinates.has_value() && v1.texture_coordinates.has_value()
		&& v2.texture_coordinates.has_value())
		shading_input.texture_coordinates = InterpolateAttribute
		(
			std::array {
				v0.texture_coordinates.value(),
				v1.texture_coordinates.value(),
				v2.texture_coordinates.value(),
			},
			bary,
			vertex_depths,
			inv_interpolated_depth_w
		);
	if (v0.normal.has_value() && v1.normal.has_value() && v2.normal.has_value())
		shading_input.world_normal = InterpolateAttribute
		(
			std::array {v0.normal.value(), v1.normal.value(), v2.normal.value(),},
			bary,
			vertex_depths,
			inv_interpolated_depth_w
		).Normalized();
	if (v0.tangent.has_value() && v1.tangent.has_value() && v2.tangent.
		has_value())
		shading_input.world_tangent = InterpolateAttribute
		(
			std::array {v0.tangent.value(), v1.tangent.value(), v2.tangent.value(),},
			bary,
			vertex_depths,
			inv_interpolated_depth_w
		).Normalized();
	if (v0.bitangent.has_value() && v1.bitangent.has_value() && v2.bitangent.
		has_value())
		shading_input.world_bitangent = InterpolateAttribute
		(
			std::array {
				v0.bitangent.value(),
				v1.bitangent.value(),
				v2.bitangent.value(),
			},
			bary,
			vertex_depths,
			inv_interpolated_depth_w
		).Normalized();
}

Vector3 SoftwareRasterizer::GetWorldPositionFromDepth
(
	const float depth,
	const uint32_t screen_x,
	const uint32_t screen_y,
	const Matrix& inv_projection,
	const Matrix& inv_view
) const
{
	const auto width {static_cast<float>(context_->surface_info.width)};
	const auto height {static_cast<float>(context_->surface_info.height)};
	const auto norm_x {(static_cast<float>(screen_x) + 0.5f) / width};
	const auto norm_y {(static_cast<float>(screen_y) + 0.5f) / height};
	const Vector4 ndc {
		norm_x * 2.f - 1.f,
		(1.f - norm_y) * 2.f - 1.f,
		depth,
		1.f
	};
	auto view {inv_projection.TransformPoint(ndc)};
	view /= view.w;
	return Vector3 {inv_view.TransformPoint(view)};
}

ColorRgba SoftwareRasterizer::CalculateRadiance
(const Light& light, const Vector3& world_position)
{
	switch (light.type)
	{
	case LightType::kDirectional: return light.color * light.intensity;
	case LightType::kPoint: return light.color * light.intensity / (world_position
			- light.origin).SqrMagnitude();
	default: return ColorRgba::Black();
	}
}

template<typename T>
T SoftwareRasterizer::InterpolateAttribute
(
	const std::array<T, 3>& attributes,
	const Vector2& barycentric_coordinates,
	const std::optional<std::array<float, 3>>& depths,
	float inv_interpolated_depth_w
)
{
	const auto w1 {barycentric_coordinates.x};
	const auto w2 {barycentric_coordinates.y};
	const auto w0 {1.f - w1 - w2};
	if (!depths.has_value())
		return attributes.at(0) * w0 + attributes.at(1) * w1 + attributes.at
			(2) * w2;
	return (attributes.at(0) / depths->at(0) * w0 + attributes.at(1) / depths->at
		(1) * w1 + attributes.at(2) / depths->at
		(2) * w2) * inv_interpolated_depth_w;
}
