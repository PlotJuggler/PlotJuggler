# SPDX-License-Identifier: MPL-2.0

include(CMakeFindDependencyMacro)

# These targets are part of plotjuggler_qwt's public link interface.
find_dependency(Qt5 COMPONENTS Core Gui Widgets Concurrent Svg Xml)
