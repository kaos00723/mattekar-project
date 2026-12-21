#pragma once

#include "HAL/Platform.h"

struct FAcNativeAppraisal;
struct FAcUiAppraisalEvent;

/**
 * Add the native reply's character or creature text in the retail examination entry format. ViewerSocietyMembership is
 * the player's own int 281, which tones a character's Society row as retail's (own or rival society).
 */
void AcProjectNativeActorExamine(const FAcNativeAppraisal& Source, int32 ViewerSocietyMembership, FAcUiAppraisalEvent& Out);
