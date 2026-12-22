#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

class FMaterialResource;
class UMaterialInterface;

namespace AcHoltburgShaderGuard
{
/**
 * Compile and check the shaders of every distinct quality Material supports on the running platform, one line per
 * problem. Active is the resource the material holds for the active quality, checked in place. Every other quality
 * compiles on a temporary resource, so the active quality setting never changes. A material without a quality switch
 * or platform override has one resource that all qualities share, and costs no more than checking Active. A null
 * Active puts every quality on a temporary resource, which also works in a process that never renders.
 */
TArray<FString> CheckQualities(UMaterialInterface& Material, const FMaterialResource* Active);
}
