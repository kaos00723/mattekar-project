#pragma once

#include "Containers/UnrealString.h"

namespace MattekarContentBootstrapPrivate
{

// An empty DAT directory asks for the lobby default. A missing index is a legacy install.
bool HasLocalSourceIndex(const FString& LocalRoot);
bool ReadLocalSourceKey(const FString& LocalRoot, const FString& DatDirectory,
	const FString& OverlayDirectory, FString& OutKey, FString& OutError);

// The editor's custom-DAT index (editor-sources.json, written by tools/dev_custom_world.py) beside
// a legacy Local: slots only, no default. An empty key means the session keeps the legacy set.
bool HasEditorLocalSourceIndex(const FString& LocalRoot);
bool ReadEditorLocalSourceKey(const FString& LocalRoot, const FString& DatDirectory,
	const FString& OverlayDirectory, FString& OutKey, FString& OutError);

}
