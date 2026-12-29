#pragma once

#include <openxr/openxr.h>

namespace Poseidon::GL33::Detail
{

// Small fallback for logs emitted before or without a live OpenXR instance.
// OpenXRGL::FailXR still asks the runtime for its full result string whenever
// an instance is available.
inline const char* OpenXRResultName(XrResult result)
{
    switch (result)
    {
        case XR_ERROR_VALIDATION_FAILURE:
            return "XR_ERROR_VALIDATION_FAILURE";
        case XR_ERROR_EXTENSION_NOT_PRESENT:
            return "XR_ERROR_EXTENSION_NOT_PRESENT";
        case XR_ERROR_API_VERSION_UNSUPPORTED:
            return "XR_ERROR_API_VERSION_UNSUPPORTED";
        case XR_ERROR_RUNTIME_FAILURE:
            return "XR_ERROR_RUNTIME_FAILURE";
        default:
            return "unknown OpenXR result";
    }
}

} // namespace Poseidon::GL33::Detail
