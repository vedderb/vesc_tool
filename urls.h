/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

#ifndef URLS_H
#define URLS_H

// The servers that VESC Tool connects to, when it does that and what is missing without them. Everything that was
// downloaded is kept, so that it works without internet later. Links that only open in a browser are not here.
namespace Urls {

// The number of the newest VESC Tool, read once after the start. Without it there is no message about a new version.
inline constexpr char version[] = "https://vesc-project.com/vesctool-version.html";

// Every firmware since 3.55, with Download Firmware. Without it only files from the computer can be uploaded.
inline constexpr char firmware[] = "https://vesc-project.com/vesc_fw_archive/res_fw_all.rcc";

// The parameters of every firmware since 3.55, with Download Firmware and when a device has parameters that are not
// known, such as those of a test version. Those of stable versions are built in.
inline constexpr char configs[] = "https://vesc-project.com/vesc_fw_archive/res_config_all.rcc.zst";

// The VESC Packages, with Update Archive. A version of them is built in, by update_packages.sh, which has this address too.
inline constexpr char packages[] = "https://vesc-project.com/vesc_pkg/vesc_pkg_all.rcc";

// The documentation, the examples and the LispBM reference, with Update Documentation. A version of them is built in.
// The first one has the number of the newest commit, so that they are only downloaded when they are new.
// update_documentation.sh has the address of the repository too.
inline constexpr char documentationCommit[] =
        "https://github.com/vedderb/vesc_documentation/info/refs?service=git-upload-pack";
inline constexpr char documentation[] = "https://github.com/vedderb/vesc_documentation/archive/refs/heads/main.zip";

// The FAQ of VESC Labs in the help panel, with Update Documentation. A version of it is built in, by
// update_documentation.sh, which has this address too.
inline constexpr char vescLabs[] = "https://www.vesclabs.com/wp-json/wp/v2/";

// The maps under logs, while they are shown. Without them the track is shown without a map.
inline constexpr char mapTiles[] = "http://tiles.vedder.se";
inline constexpr char mapTilesHiRes[] = "http://c.osm.rrze.fau.de/osmhd"; // Also https

// Connects to devices that are somewhere else, only when that is chosen. Another server can be set.
inline constexpr char tcpHub[] = "veschub.vedder.se";

// The language model and the program that runs it, when they are downloaded in the preferences. All else works without
// them, and a server or a file from the computer can be used instead.
inline constexpr char languageModels[] = "https://huggingface.co/unsloth/";
inline constexpr char languageModelServer[] = "https://github.com/ggml-org/llama.cpp/releases/download/";

}

#endif // URLS_H
