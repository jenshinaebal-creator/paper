#pragma once

#include "ast.h"

#include <string>

namespace paper {

bool isCCompatibleType(const TypePtr &type);
std::string cTypeName(const TypePtr &type);
std::string cWrapperName(const std::string &prefix, const std::string &name);

bool programNeedsCBridge(const Program &program);
// `publicBodies` emits embedded C bodies with external linkage so runtime-mode
// Paper assembly can call them directly (used by the Paper-hosted runtime).
std::string buildCBridge(const Program &program, const std::string &prefix,
                         bool publicBodies = false);

} // namespace paper
