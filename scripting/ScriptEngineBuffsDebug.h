// AutoReflex - ScriptEngineBuffsDebug.h

#pragma once

#include "plugin_sdk/PluginSDK.h"

#include <string>
#include <vector>

namespace AutoReflex::Scripting::Internal {

void AppendBuffsDebugDumpLine(
    const PluginSDK::Entity& entity,
    const std::vector<PluginSDK::Buff>* buffsOrNull,
    const char* tag);

void SetBuffsDebugDumpFilePath(const std::string& buffsDumpFilePath);

void SetBuffsDebugDumpEnabled(bool isBuffsDebugDumpEnabled);

bool GetIsBuffsDebugDumpEnabled();

} // namespace AutoReflex::Scripting::Internal
