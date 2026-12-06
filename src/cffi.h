#pragma once

#include "ast.h"

#include <string>

namespace paper {

bool isCCompatibleType(const TypePtr &type);
std::string cTypeName(const TypePtr &type);
std::string cWrapperName(const std::string &name);
bool programNeedsCBridge(const Program &program);
std::string buildCBridge(const Program &program);

} // namespace paper
