#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include <Poseidon/Asset/Formats/glTF/GltfLoader.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Poseidon::Asset::Formats::GltfLoader
{
namespace
{
using DataPtr = std::unique_ptr<cgltf_data, decltype(&cgltf_free)>;

struct LoadContext
{
    cgltf_data* data = nullptr;
    Model::Model* model = nullptr;
    Model::Mesh* mesh = nullptr;
    std::filesystem::path sourceDirectory;
    std::unordered_map<const cgltf_material*, uint32_t> materialIndices;
    std::unordered_map<const cgltf_image*, int32_t> imageIndices;
    std::string* error = nullptr;
    bool failed = false;
};

void SetError(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
}

std::string ResultMessage(const char* operation, cgltf_result result)
{
    return std::string(operation) + " failed (cgltf result " + std::to_string(static_cast<int>(result)) + ")";
}

void TransformPoint(const cgltf_float matrix[16], const float in[3], float out[3])
{
    out[0] = matrix[0] * in[0] + matrix[4] * in[1] + matrix[8] * in[2] + matrix[12];
    out[1] = matrix[1] * in[0] + matrix[5] * in[1] + matrix[9] * in[2] + matrix[13];
    out[2] = matrix[2] * in[0] + matrix[6] * in[1] + matrix[10] * in[2] + matrix[14];
}

void TransformNormal(const cgltf_float matrix[16], const float in[3], float out[3])
{
    // Apply the inverse transpose of the world transform's upper 3x3 matrix.
    const float a00 = matrix[0], a01 = matrix[4], a02 = matrix[8];
    const float a10 = matrix[1], a11 = matrix[5], a12 = matrix[9];
    const float a20 = matrix[2], a21 = matrix[6], a22 = matrix[10];

    const float c00 = a11 * a22 - a12 * a21;
    const float c01 = a12 * a20 - a10 * a22;
    const float c02 = a10 * a21 - a11 * a20;
    const float c10 = a02 * a21 - a01 * a22;
    const float c11 = a00 * a22 - a02 * a20;
    const float c12 = a01 * a20 - a00 * a21;
    const float c20 = a01 * a12 - a02 * a11;
    const float c21 = a02 * a10 - a00 * a12;
    const float c22 = a00 * a11 - a01 * a10;
    const float determinant = a00 * c00 + a01 * c01 + a02 * c02;
    const float inverseDeterminant = std::fabs(determinant) > 1e-12f ? 1.0f / determinant : 1.0f;

    out[0] = (c00 * in[0] + c01 * in[1] + c02 * in[2]) * inverseDeterminant;
    out[1] = (c10 * in[0] + c11 * in[1] + c12 * in[2]) * inverseDeterminant;
    out[2] = (c20 * in[0] + c21 * in[1] + c22 * in[2]) * inverseDeterminant;

    const float lengthSquared = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
    if (lengthSquared > 1e-20f)
    {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        out[0] *= inverseLength;
        out[1] *= inverseLength;
        out[2] *= inverseLength;
    }
}

bool DecodeBase64(const std::string& encoded, std::vector<uint8_t>& output)
{
    static constexpr signed char kDecode[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-2,-1,-1,
        -1,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };

    output.clear();
    uint32_t accumulator = 0;
    int bits = 0;
    for (unsigned char c : encoded)
    {
        if (c == '=')
            break;
        const signed char value = kDecode[c];
        if (value == -1)
        {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                continue;
            return false;
        }
        accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            output.push_back(static_cast<uint8_t>((accumulator >> bits) & 0xff));
        }
    }
    return !output.empty();
}

int32_t AddImage(LoadContext& context, const cgltf_image* image)
{
    auto found = context.imageIndices.find(image);
    if (found != context.imageIndices.end())
        return found->second;

    if (!image)
        return -1;

    Model::EmbeddedImage embedded;
    if (image->name)
        embedded.name = image->name;
    if (image->mime_type)
        embedded.mimeType = image->mime_type;

    if (image->buffer_view)
    {
        const cgltf_buffer_view* view = image->buffer_view;
        if (view->data)
        {
            const auto* begin = static_cast<const uint8_t*>(view->data);
            embedded.data.assign(begin, begin + view->size);
        }
        else
        {
            if (!view->buffer || !view->buffer->data || view->offset > view->buffer->size ||
                view->size > view->buffer->size - view->offset)
            {
                context.failed = true;
                SetError(context.error, "glTF image buffer view is out of bounds");
                return -1;
            }
            const auto* begin = static_cast<const uint8_t*>(view->buffer->data) + view->offset;
            embedded.data.assign(begin, begin + view->size);
        }
    }
    else if (image->uri)
    {
        const std::string uri = image->uri;
        const size_t comma = uri.find(',');
        if (uri.rfind("data:", 0) == 0 && comma != std::string::npos &&
            uri.substr(0, comma).find(";base64") != std::string::npos)
        {
            const size_t mimeBegin = 5;
            const size_t mimeEnd = uri.find(';', mimeBegin);
            if (embedded.mimeType.empty() && mimeEnd != std::string::npos)
                embedded.mimeType = uri.substr(mimeBegin, mimeEnd - mimeBegin);
            if (!DecodeBase64(uri.substr(comma + 1), embedded.data))
            {
                context.failed = true;
                SetError(context.error, "glTF image data URI is not valid base64");
                return -1;
            }
        }
    }

    if (embedded.data.empty())
        return -1;

    const int32_t index = static_cast<int32_t>(context.model->embeddedImages.size());
    context.model->embeddedImages.push_back(std::move(embedded));
    context.imageIndices.emplace(image, index);
    return index;
}

uint32_t AddMaterial(LoadContext& context, const cgltf_material* source)
{
    if (!source)
        return 0;
    auto found = context.materialIndices.find(source);
    if (found != context.materialIndices.end())
        return found->second;

    Model::Material material;
    if (source->name)
        material.name = source->name;
    material.doubleSided = source->double_sided;
    material.alphaCutoff = source->alpha_cutoff;
    switch (source->alpha_mode)
    {
    case cgltf_alpha_mode_mask: material.alphaMode = "MASK"; break;
    case cgltf_alpha_mode_blend: material.alphaMode = "BLEND"; break;
    default: material.alphaMode = "OPAQUE"; break;
    }

    // cgltf initializes the core material defaults even when the optional PBR
    // object is omitted: white base color, metallic 1, and roughness 1.
    {
        const auto& pbr = source->pbr_metallic_roughness;
        std::copy(std::begin(pbr.base_color_factor), std::end(pbr.base_color_factor),
                  material.baseColorFactor.begin());
        material.metallic = pbr.metallic_factor;
        material.roughness = pbr.roughness_factor;
        if (pbr.base_color_texture.texture && pbr.base_color_texture.texture->image)
        {
            const cgltf_image* image = pbr.base_color_texture.texture->image;
            if (image->uri && std::string(image->uri).rfind("data:", 0) != 0)
            {
                material.texturePath = (context.sourceDirectory / std::filesystem::path(image->uri)).lexically_normal().string();
            }
            else
            {
                material.baseColorImage = AddImage(context, image);
            }
        }
    }

    if (source->has_emissive_strength)
    {
        const float strength = source->emissive_strength.emissive_strength;
        const float* factor = source->emissive_factor;
        material.emissive = std::max({factor[0], factor[1], factor[2]}) * strength;
    }
    else
    {
        material.emissive = std::max({source->emissive_factor[0], source->emissive_factor[1], source->emissive_factor[2]});
    }

    const uint32_t index = static_cast<uint32_t>(context.mesh->materials.size());
    context.mesh->materials.push_back(std::move(material));
    context.materialIndices.emplace(source, index);
    return index;
}

const cgltf_accessor* FindAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type, int setIndex)
{
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i)
    {
        const cgltf_attribute& attribute = primitive.attributes[i];
        if (attribute.type == type && attribute.index == setIndex)
            return attribute.data;
    }
    return nullptr;
}

bool UnpackAccessor(const cgltf_accessor* accessor, cgltf_size components, std::vector<float>& values)
{
    values.clear();
    if (!accessor)
        return true;
    if (cgltf_num_components(accessor->type) != components ||
        accessor->count > std::numeric_limits<size_t>::max() / components)
        return false;
    values.resize(static_cast<size_t>(accessor->count) * components);
    if (values.empty())
        return true;
    return cgltf_accessor_unpack_floats(accessor, values.data(), values.size()) == values.size();
}

bool AppendPrimitive(LoadContext& context, const cgltf_primitive& primitive, const cgltf_float world[16])
{
    const cgltf_accessor* positions = FindAttribute(primitive, cgltf_attribute_type_position, 0);
    if (!positions || positions->count == 0)
        return true;
    if (positions->count > std::numeric_limits<uint32_t>::max() - context.mesh->vertices.size())
    {
        SetError(context.error, "glTF mesh exceeds the engine's 32-bit vertex index limit");
        return false;
    }

    const cgltf_accessor* normals = FindAttribute(primitive, cgltf_attribute_type_normal, 0);
    const cgltf_accessor* texcoords = FindAttribute(primitive, cgltf_attribute_type_texcoord, 0);
    if (positions->type != cgltf_type_vec3 || (normals && normals->type != cgltf_type_vec3) ||
        (texcoords && texcoords->type != cgltf_type_vec2))
    {
        SetError(context.error, "glTF POSITION, NORMAL, or TEXCOORD_0 accessor has an unsupported shape");
        return false;
    }
    std::vector<float> positionValues;
    std::vector<float> normalValues;
    std::vector<float> texcoordValues;
    if (!UnpackAccessor(positions, 3, positionValues) ||
        (normals && !UnpackAccessor(normals, 3, normalValues)) ||
        (texcoords && !UnpackAccessor(texcoords, 2, texcoordValues)))
    {
        SetError(context.error, "glTF vertex accessor data could not be decoded");
        return false;
    }
    const uint32_t firstVertex = static_cast<uint32_t>(context.mesh->vertices.size());
    for (cgltf_size vertexIndex = 0; vertexIndex < positions->count; ++vertexIndex)
    {
        float position[3] = {positionValues[vertexIndex * 3], positionValues[vertexIndex * 3 + 1],
                             positionValues[vertexIndex * 3 + 2]};
        float transformedPosition[3];
        TransformPoint(world, position, transformedPosition);

        float normal[3] = {0, 0, 0};
        if (normals)
        {
            normal[0] = normalValues[vertexIndex * 3];
            normal[1] = normalValues[vertexIndex * 3 + 1];
            normal[2] = normalValues[vertexIndex * 3 + 2];
            float transformedNormal[3];
            TransformNormal(world, normal, transformedNormal);
            std::copy(std::begin(transformedNormal), std::end(transformedNormal), std::begin(normal));
        }

        float uv[4] = {0, 0, 0, 0};
        if (texcoords)
        {
            uv[0] = texcoordValues[vertexIndex * 2];
            uv[1] = texcoordValues[vertexIndex * 2 + 1];
        }

        context.mesh->vertices.emplace_back(
            Model::Vector3(transformedPosition[0], transformedPosition[1], transformedPosition[2]),
            Model::Vector3(normal[0], normal[1], normal[2]),
            Model::Vector2(uv[0], uv[1]));
    }

    const cgltf_size indexCount = primitive.indices ? primitive.indices->count : positions->count;
    auto readIndex = [&](cgltf_size i) -> uint32_t {
        return primitive.indices ? static_cast<uint32_t>(cgltf_accessor_read_index(primitive.indices, i)) : static_cast<uint32_t>(i);
    };
    if (primitive.indices && primitive.indices->is_sparse)
    {
        SetError(context.error, "sparse glTF index accessors are not supported");
        return false;
    }
    const uint32_t materialIndex = AddMaterial(context, primitive.material);
    const float determinant = world[0] * (world[5] * world[10] - world[9] * world[6]) -
                              world[4] * (world[1] * world[10] - world[9] * world[2]) +
                              world[8] * (world[1] * world[6] - world[5] * world[2]);
    auto addTriangle = [&](uint32_t a, uint32_t b, uint32_t c) -> bool {
        if (a >= positions->count || b >= positions->count || c >= positions->count)
        {
            SetError(context.error, "glTF primitive index is outside the POSITION accessor");
            return false;
        }
        if (determinant < 0.0f)
            std::swap(b, c);
        const uint32_t originalIndex = static_cast<uint32_t>(context.mesh->triangles.size());
        context.mesh->triangles.emplace_back(firstVertex + a, firstVertex + b, firstVertex + c, materialIndex);
        context.mesh->triangles.back().originalIndex = originalIndex;
        return true;
    };

    // The glTF primitive mode property is optional and defaults to TRIANGLES.
    const cgltf_primitive_type primitiveType =
        primitive.type == cgltf_primitive_type_invalid ? cgltf_primitive_type_triangles : primitive.type;
    switch (primitiveType)
    {
    case cgltf_primitive_type_triangles:
        for (cgltf_size i = 0; i + 2 < indexCount; i += 3)
            if (!addTriangle(readIndex(i), readIndex(i + 1), readIndex(i + 2))) return false;
        break;
    case cgltf_primitive_type_triangle_strip:
        for (cgltf_size i = 0; i + 2 < indexCount; ++i)
        {
            const uint32_t a = readIndex(i), b = readIndex(i + 1), c = readIndex(i + 2);
            if (i & 1)
            {
                if (!addTriangle(b, a, c)) return false;
            }
            else if (!addTriangle(a, b, c)) return false;
        }
        break;
    case cgltf_primitive_type_triangle_fan:
        for (cgltf_size i = 1; i + 1 < indexCount; ++i)
            if (!addTriangle(readIndex(0), readIndex(i), readIndex(i + 1))) return false;
        break;
    default:
        // Points and line primitives are valid glTF, but are not model surfaces.
        break;
    }
    return true;
}

void VisitNode(LoadContext& context, const cgltf_node* node)
{
    if (context.failed || !node)
        return;
    cgltf_float world[16];
    cgltf_node_transform_world(node, world);
    if (node->mesh)
    {
        for (cgltf_size primitiveIndex = 0; primitiveIndex < node->mesh->primitives_count; ++primitiveIndex)
        {
            if (!AppendPrimitive(context, node->mesh->primitives[primitiveIndex], world))
            {
                context.failed = true;
                return;
            }
        }
    }
    for (cgltf_size child = 0; child < node->children_count; ++child)
        VisitNode(context, node->children[child]);
}

bool BuildModel(cgltf_data* data, const std::string& sourcePath, Model::Model& output, std::string* error)
{
    if (cgltf_validate(data) != cgltf_result_success)
    {
        SetError(error, "glTF document failed structural validation");
        return false;
    }

    Model::Model model;
    model.sourcePath = sourcePath;
    model.sourceFormat = "glTF";
    model.sourceVersion = 2;
    model.metadata["format"] = "glTF 2.0";
    model.lodLevels.emplace_back(0.0f);
    model.lodLevels.front().mesh.properties.emplace_back("autocenter", "0");
    // Material zero is the default for primitives without an explicit material.
    model.lodLevels.front().mesh.materials.emplace_back("default");
    model.lodLevels.front().mesh.materials.front().metallic = 1.0f;
    LoadContext context;
    context.data = data;
    context.model = &model;
    context.mesh = &model.lodLevels.front().mesh;
    context.sourceDirectory = std::filesystem::path(sourcePath).parent_path();
    context.error = error;

    const cgltf_scene* activeScene = data->scene;
    if (!activeScene && data->scenes_count > 0)
        activeScene = &data->scenes[0];
    if (activeScene)
    {
        for (cgltf_size i = 0; i < activeScene->nodes_count; ++i)
            VisitNode(context, activeScene->nodes[i]);
    }
    else
    {
        for (cgltf_size i = 0; i < data->nodes_count; ++i)
            if (!data->nodes[i].parent)
                VisitNode(context, &data->nodes[i]);
    }

    // Some tools omit scenes. Preserve their meshes as identity-transformed geometry.
    if (context.mesh->triangles.empty() && data->nodes_count == 0)
    {
        const cgltf_float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        for (cgltf_size i = 0; i < data->meshes_count; ++i)
            for (cgltf_size p = 0; p < data->meshes[i].primitives_count; ++p)
                if (!AppendPrimitive(context, data->meshes[i].primitives[p], identity))
                    context.failed = true;
    }

    if (context.failed)
        return false;
    if (context.mesh->triangles.empty())
    {
        SetError(error, "glTF document contains no triangle geometry in its active scene");
        return false;
    }
    if (!model.compile() || !model.isCompiled())
    {
        SetError(error, "glTF geometry could not be compiled into an engine model");
        return false;
    }
    output = std::move(model);
    return true;
}

} // namespace

bool LoadFromFile(const std::string& filePath, Model::Model& output, std::string* error)
{
    if (error)
        error->clear();
    cgltf_options options{};
    cgltf_data* rawData = nullptr;
    cgltf_result result = cgltf_parse_file(&options, filePath.c_str(), &rawData);
    if (result != cgltf_result_success)
    {
        SetError(error, ResultMessage("glTF parse", result));
        return false;
    }
    DataPtr data(rawData, &cgltf_free);
    result = cgltf_load_buffers(&options, data.get(), filePath.c_str());
    if (result != cgltf_result_success)
    {
        SetError(error, ResultMessage("glTF buffer load", result));
        return false;
    }
    return BuildModel(data.get(), filePath, output, error);
}

bool LoadFromMemory(const void* bytes, size_t byteCount, const std::string& sourcePath,
                    Model::Model& output, std::string* error)
{
    if (error)
        error->clear();
    if (!bytes || byteCount == 0)
    {
        SetError(error, "glTF memory buffer is empty");
        return false;
    }
    cgltf_options options{};
    cgltf_data* rawData = nullptr;
    cgltf_result result = cgltf_parse(&options, bytes, byteCount, &rawData);
    if (result != cgltf_result_success)
    {
        SetError(error, ResultMessage("glTF memory parse", result));
        return false;
    }
    DataPtr data(rawData, &cgltf_free);
    // GLB's binary chunk is attached during parse. A null path deliberately
    // rejects external buffer URIs, which have no resolver for this overload.
    result = cgltf_load_buffers(&options, data.get(), nullptr);
    if (result != cgltf_result_success)
    {
        SetError(error, ResultMessage("glTF embedded buffer load", result));
        return false;
    }
    return BuildModel(data.get(), sourcePath, output, error);
}

} // namespace Poseidon::Asset::Formats::GltfLoader
