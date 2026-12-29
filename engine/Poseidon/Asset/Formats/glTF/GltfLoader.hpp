#pragma once

#include <Poseidon/World/Model/Model.hpp>

#include <cstddef>
#include <string>

namespace Poseidon::Asset::Formats::GltfLoader
{

// Load a glTF 2.0 JSON (.gltf) or binary (.glb) document into the engine's
// static model representation. External buffer and image URIs are resolved
// relative to filePath. Node transforms are applied to the generated geometry.
bool LoadFromFile(const std::string& filePath, Model::Model& output, std::string* error = nullptr);

// Load an in-memory GLB. This is intended for OpenXR render-model assets;
// external URIs cannot be resolved by this overload. Embedded image bytes are
// retained in Model::embeddedImages.
bool LoadFromMemory(const void* bytes, size_t byteCount, const std::string& sourcePath,
                    Model::Model& output, std::string* error = nullptr);

} // namespace Poseidon::Asset::Formats::GltfLoader
