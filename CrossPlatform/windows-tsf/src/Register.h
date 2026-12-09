/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
#include "PrefsStore.h"

HRESULT RegisterServer();
HRESULT UnregisterServer();
HRESULT RegisterProfiles();
HRESULT UnregisterProfiles();
HRESULT RegisterCategories();
HRESULT UnregisterCategories();
HRESULT ActivateUserProfiles(bool forceLangListSync = false);
HRESULT DeactivateUserProfiles();
