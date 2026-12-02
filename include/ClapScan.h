/*
 * ClapScan.h - discover CLAP bundles and their plugin classes
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#ifndef LMMS_CLAP_SCAN_H
#define LMMS_CLAP_SCAN_H

#include <vector>

#include <QString>
#include <QStringList>

#include "PluginScanResult.h"
#include "lmms_export.h"

namespace lmms
{

//! Default directories searched for `.clap` bundles.
LMMS_EXPORT QStringList clapSearchPaths();

//! Scan one `.clap` bundle and return one entry per plugin class.
LMMS_EXPORT std::vector<PluginScanEntry> scanClapBundle(const QString& path);

//! Scan all default directories (non-recursive).
LMMS_EXPORT std::vector<PluginScanEntry> scanClapBundles();

//! Scan, update the CLAP scan cache and return the number of classes found.
LMMS_EXPORT int refreshClapScanCache();

} // namespace lmms

#endif // LMMS_CLAP_SCAN_H
