
#include <Poseidon/World/Model/ModelCache.hpp>
#include <Poseidon/World/Model/Model.hpp>
#include <Poseidon/Asset/Formats/Common/FormatDetector.hpp>
#include <utility>
#include <Poseidon/Foundation/Types/Pointers.hpp>
#include <Poseidon/Asset/Formats/P3D/ODOLLoader.hpp>
#include <Poseidon/Asset/Formats/P3D/MLODLoader.hpp>
#include <Poseidon/Asset/Formats/glTF/GltfLoader.hpp>
#include <Poseidon/IO/FileServer.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <cstring>
#include <filesystem>

namespace Poseidon
{
using namespace Asset::Formats;

std::string ModelCache::normalizePath(const std::string& path) const
{
    std::string normalized = path;

    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char c) { return std::tolower(c); });

#ifdef _WIN32
    std::replace(normalized.begin(), normalized.end(), '/', '\\');
#else
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
#endif

    return normalized;
}

std::shared_ptr<Poseidon::Model::Model> ModelCache::load(const std::string& filePath)
{
    _stats.totalLoads++;

    std::string key = normalizePath(filePath);

    auto it = _cache.find(key);
    if (it != _cache.end())
    {
        _stats.cacheHits++;
        return it->second;
    }

    _stats.cacheMisses++;

    auto model = loadFromFile(filePath);
    if (!model)
    {
        _stats.loadFailures++;
        return nullptr;
    }

    _cache[key] = model;
    _stats.cachedModels = _cache.size();
    return model;
}

std::shared_ptr<Poseidon::Model::Model> ModelCache::loadFromFile(const std::string& filePath)
{
    std::string extension = std::filesystem::path(filePath).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == ".gltf" || extension == ".glb")
    {
        auto model = std::make_shared<Poseidon::Model::Model>();
        if (GltfLoader::LoadFromFile(filePath, *model))
            return model;
        // A PBO may contain an embedded .glb or a .gltf with data-URI buffers.
        // The VFS fallback feeds its bytes into the loader's memory entry point.
        if (GFileServer)
            return loadFromFileServer(filePath);
        return nullptr;
    }

    std::ifstream file(filePath, std::ios::binary);
    if (!file)
    {
        // Fallback to PBO archives
        if (GFileServer)
        {
            return loadFromFileServer(filePath);
        }
        return nullptr;
    }

    FormatInfo info = P3DFormatDetector::DetectFormat(file);
    if (!info.isSupported)
    {
        return nullptr;
    }

    auto model = std::make_shared<Poseidon::Model::Model>();

    try
    {
        if (info.signature == "ODOL")
        {
            *model = Poseidon::Asset::Formats::ODOLLoader::load(filePath);
        }
        else if (info.signature == "MLOD")
        {
            *model = Poseidon::Asset::Formats::MLODLoader::load(filePath);
        }
        else
        {
            return nullptr;
        }
    }
    catch (...)
    {
        return nullptr;
    }

    if (!model->compile() || !model->isCompiled())
    {
        return nullptr;
    }

    return model;
}

std::shared_ptr<Poseidon::Model::Model> ModelCache::loadFromFileServer(const std::string& filePath)
{
    QIFStream f;
    GFileServer->Open(f, filePath.c_str());
    if (f.fail())
        return nullptr;

    const char* data = f.act();
    int dataSize = f.rest();
    if (dataSize < 8)
        return nullptr;

    std::string extension = std::filesystem::path(filePath).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == ".gltf" || extension == ".glb")
    {
        auto model = std::make_shared<Poseidon::Model::Model>();
        if (!GltfLoader::LoadFromMemory(data, static_cast<size_t>(dataSize), filePath, *model))
            return nullptr;
        return model;
    }

    char sig[5] = {};
    memcpy(sig, data, 4);
    std::string signature(sig);

    auto model = std::make_shared<Poseidon::Model::Model>();
    try
    {
        if (signature == "ODOL")
            *model = Poseidon::Asset::Formats::ODOLLoader::loadFromBuffer(data, dataSize, filePath);
        else if (signature == "MLOD")
            *model = Poseidon::Asset::Formats::MLODLoader::loadFromBuffer(data, dataSize, filePath);
        else
            return nullptr;
    }
    catch (...)
    {
        return nullptr;
    }

    if (!model->compile() || !model->isCompiled())
        return nullptr;

    return model;
}

bool ModelCache::isLoaded(const std::string& filePath) const
{
    std::string key = normalizePath(filePath);
    return _cache.find(key) != _cache.end();
}

std::shared_ptr<Poseidon::Model::Model> ModelCache::get(const std::string& filePath) const
{
    std::string key = normalizePath(filePath);
    auto it = _cache.find(key);
    return (it != _cache.end()) ? it->second : nullptr;
}

bool ModelCache::unload(const std::string& filePath)
{
    std::string key = normalizePath(filePath);
    auto it = _cache.find(key);
    if (it != _cache.end())
    {
        _cache.erase(it);
        _stats.cachedModels = _cache.size();
        return true;
    }
    return false;
}

void ModelCache::clear()
{
    _cache.clear();
    _stats.cachedModels = 0;
}

} // namespace Poseidon
