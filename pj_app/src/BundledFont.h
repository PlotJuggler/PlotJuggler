#pragma once

#include <QString>

namespace PJ {

/// Registers the bundled PlotJuggler Sans faces (Regular, and a Bold that is a 600 — see
/// resources/fonts/PlotJugglerSans/README.md) found in `directory`, and returns the family name the fonts declare,
/// or an empty string when the Regular face cannot be registered. Warns about every face that fails to load.
QString registerBundledFont(const QString& directory);

/// Registers a single bundled font resource file and returns its first declared family name, or an empty string on
/// failure. Warns when the font cannot be loaded.
QString registerBundledFontFile(const QString& resource_path);

}  // namespace PJ
