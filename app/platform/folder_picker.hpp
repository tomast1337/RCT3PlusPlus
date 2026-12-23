// SPDX-License-Identifier: GPL-3.0-or-later
//
// The system's dialog for choosing a folder.
#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace rct3::platform
{

    /// Shows the system's folder dialog titled `title` and waits for it to close: the folder chosen, nothing
    /// when the player cancelled it, or why no dialog could be shown. Blocks, so run it off the frame loop.
    [[nodiscard]] std::expected<std::optional<std::filesystem::path>, std::string> pick_folder(const std::string* title);

} // namespace rct3::platform
